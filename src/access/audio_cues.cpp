#include "access/audio_cues.h"
#include "access/speech.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <xaudio2.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#include "core/log.h"

namespace access {

namespace {

constexpr uint32_t kSampleRate = 48000;
constexpr float kTwoPi = 6.28318530717958647692f;

struct ToneNote {
    float freq_hz = 440.0f;
    float pan = 0.0f;          // -1 left .. +1 right
    float duration_ms = 80.0f;
    float gain = 0.5f;
    int waveform = 0;          // 0=sine, 1=triangle, 2=soft bell
    float start_ms = 0.0f;     // offset within the rendered PCM buffer
};

struct ToneCmd {
    std::vector<ToneNote> notes;
};

std::mutex g_mutex;
std::condition_variable g_cv;
std::deque<ToneCmd> g_cmds;
std::thread g_thread;
std::atomic<bool> g_running{false};
std::atomic<bool> g_init{false};

std::vector<float> SynthesizeSequence(const std::vector<ToneNote>& notes, float master_gain) {
    float total_ms = 10.0f;
    for (const auto& n : notes) {
        total_ms = std::max(total_ms, n.start_ms + n.duration_ms);
    }
    size_t total_frames = std::max<size_t>(64, size_t(kSampleRate * (total_ms / 1000.0f)));
    std::vector<float> pcm(total_frames * 2, 0.0f);

    for (const auto& c : notes) {
        size_t start_frame = size_t(kSampleRate * (std::max(0.0f, c.start_ms) / 1000.0f));
        size_t frames = std::max<size_t>(64, size_t(kSampleRate * (c.duration_ms / 1000.0f)));
        if (start_frame >= total_frames) continue;
        frames = std::min(frames, total_frames - start_frame);

        float pan = std::clamp(c.pan, -1.0f, 1.0f);
        float angle = (pan + 1.0f) * 0.25f * 3.14159265358979323846f;
        float gl = std::cos(angle) * c.gain * master_gain;
        float gr = std::sin(angle) * c.gain * master_gain;

        float fade_samples = std::min<float>(float(frames) * 0.25f, float(kSampleRate) * 0.006f);
        float phase = 0.0f;
        float inc = kTwoPi * std::clamp(c.freq_hz, 80.0f, 4000.0f) / float(kSampleRate);

        for (size_t i = 0; i < frames; i++) {
            float env = 1.0f;
            if (float(i) < fade_samples) env = float(i) / fade_samples;
            else if (float(frames - 1 - i) < fade_samples) env = float(frames - 1 - i) / fade_samples;
            if (c.waveform == 2) {
                float t = float(i) / float(frames);
                env *= std::exp(-3.2f * t);
            }

            float s = 0.0f;
            if (c.waveform == 0) {
                s = std::sin(phase);
            } else if (c.waveform == 1) {
                float t = phase / kTwoPi;
                s = 4.0f * std::abs(t - std::floor(t + 0.5f)) - 1.0f;
            } else {
                s = 0.7f * std::sin(phase) + 0.3f * std::sin(phase * 2.0f);
            }

            s *= env;
            size_t idx = (start_frame + i) * 2;
            pcm[idx] = std::clamp(pcm[idx] + s * gl, -0.95f, 0.95f);
            pcm[idx + 1] = std::clamp(pcm[idx + 1] + s * gr, -0.95f, 0.95f);

            phase += inc;
            if (phase >= kTwoPi) phase -= kTwoPi;
        }
    }
    return pcm;
}

class VoiceSlot {
public:
    IXAudio2SourceVoice* voice = nullptr;
    std::vector<float> buffer;

    void Release() {
        if (voice) {
            voice->Stop(0);
            voice->FlushSourceBuffers();
            voice->DestroyVoice();
            voice = nullptr;
        }
        buffer.clear();
    }
};

void EnqueueSequence(std::vector<ToneNote> notes) {
    if (!g_access_enabled || g_cue_volume == 0 || notes.empty()) return;
    {
        std::lock_guard lock(g_mutex);
        if (g_cmds.size() > 16) g_cmds.pop_front();
        g_cmds.push_back({std::move(notes)});
    }
    g_cv.notify_one();
}

void AudioWorker() {
    HRESULT hr_com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IXAudio2* xa = nullptr;
    IXAudio2MasteringVoice* master = nullptr;

    HRESULT hr = XAudio2Create(&xa, 0, XAUDIO2_DEFAULT_PROCESSOR);
    if (SUCCEEDED(hr) && xa) {
        hr = xa->CreateMasteringVoice(&master, 2, kSampleRate);
    }
    if (FAILED(hr) || !xa || !master) {
        LOGW("access: XAudio2 cue synth unavailable (hr=0x%08lX)", (unsigned long)hr);
        if (master) master->DestroyVoice();
        if (xa) xa->Release();
        if (SUCCEEDED(hr_com)) CoUninitialize();
        return;
    }

    LOGR("access: XAudio2 stereo cue synthesizer initialized (48 kHz)");

    WAVEFORMATEX wf{};
    wf.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    wf.nChannels = 2;
    wf.nSamplesPerSec = kSampleRate;
    wf.wBitsPerSample = 32;
    wf.nBlockAlign = 8;
    wf.nAvgBytesPerSec = kSampleRate * 8;

    constexpr size_t kPool = 8;
    VoiceSlot pool[kPool];
    for (auto& slot : pool) {
        xa->CreateSourceVoice(&slot.voice, &wf);
    }

    size_t rr = 0;
    while (true) {
        ToneCmd cmd;
        {
            std::unique_lock lock(g_mutex);
            g_cv.wait(lock, [] { return !g_cmds.empty() || !g_running.load(); });
            if (g_cmds.empty() && !g_running.load()) break;
            cmd = std::move(g_cmds.front());
            g_cmds.pop_front();
        }

        if (!g_access_enabled || g_cue_volume == 0) continue;
        float master_gain = std::clamp(float(g_cue_volume) / 100.0f, 0.0f, 1.0f) * 0.45f;

        VoiceSlot& slot = pool[rr];
        rr = (rr + 1) % kPool;
        if (!slot.voice) continue;

        slot.voice->Stop(0);
        slot.voice->FlushSourceBuffers();
        slot.buffer = SynthesizeSequence(cmd.notes, master_gain);

        XAUDIO2_BUFFER xb{};
        xb.AudioBytes = UINT32(slot.buffer.size() * sizeof(float));
        xb.pAudioData = reinterpret_cast<const BYTE*>(slot.buffer.data());
        xb.Flags = XAUDIO2_END_OF_STREAM;
        if (SUCCEEDED(slot.voice->SubmitSourceBuffer(&xb))) {
            slot.voice->Start(0);
        }
    }

    for (auto& slot : pool) slot.Release();
    if (master) master->DestroyVoice();
    if (xa) xa->Release();
    if (SUCCEEDED(hr_com)) CoUninitialize();
}

}  // namespace

void AudioCuesInit() {
    if (g_init.exchange(true)) return;
    g_running.store(true);
    g_thread = std::thread(AudioWorker);
}

void AudioCuesShutdown() {
    if (!g_init.exchange(false)) return;
    g_running.store(false);
    g_cv.notify_all();
    if (g_thread.joinable()) g_thread.join();
}

void PlayStereoTone(float freq_hz, float pan, float duration_ms, float gain, int waveform, float delay_ms) {
    EnqueueSequence({{freq_hz, pan, duration_ms, gain, waveform, delay_ms}});
}

void PlayModeEnterChime() {
    EnqueueSequence({
        {523.25f, 0.0f, 75.0f, 0.55f, 0, 0.0f},
        {783.99f, 0.0f, 110.0f, 0.55f, 0, 80.0f},
    });
}

void PlayModeExitChime() {
    EnqueueSequence({
        {659.25f, 0.0f, 75.0f, 0.50f, 0, 0.0f},
        {440.00f, 0.0f, 110.0f, 0.50f, 0, 80.0f},
    });
}

void PlayUiTick() {
    EnqueueSequence({{620.0f, 0.0f, 22.0f, 0.25f, 0, 0.0f}});
}

void PlayToggleTone(bool on) {
    if (on) {
        EnqueueSequence({
            {587.33f, 0.0f, 60.0f, 0.45f, 0, 0.0f},
            {880.00f, 0.0f, 90.0f, 0.45f, 0, 65.0f},
        });
    } else {
        EnqueueSequence({
            {440.00f, 0.0f, 65.0f, 0.45f, 0, 0.0f},
            {329.63f, 0.0f, 95.0f, 0.45f, 0, 70.0f},
        });
    }
}

void PlayStrikeZoneCue(float norm_x, float norm_y, bool in_strike_zone) {
    if (!g_pitch_cues) return;
    float pan = std::clamp(norm_x, -1.0f, 1.0f);
    float y01 = std::clamp((norm_y + 1.0f) * 0.5f, 0.0f, 1.0f);
    float freq = 280.0f + y01 * 480.0f;
    if (in_strike_zone) {
        EnqueueSequence({{freq, pan, 55.0f, 0.56f, 0, 0.0f}});
    } else {
        EnqueueSequence({
            {freq, pan, 60.0f, 0.48f, 1, 0.0f},
            {freq * 1.1892f, pan, 60.0f, 0.30f, 1, 0.0f},
        });
    }
}

void PlayPitchMeterTick(float progress, bool sweet_spot, bool peak) {
    if (!g_pitch_cues) return;
    float p = std::clamp(progress, 0.0f, 1.0f);
    if (peak) {
        EnqueueSequence({{1046.5f, 0.0f, 85.0f, 0.80f, 2, 0.0f}});
    } else if (sweet_spot) {
        EnqueueSequence({
            {880.0f, 0.0f, 55.0f, 0.85f, 2, 0.0f},
            {1318.5f, 0.0f, 85.0f, 0.82f, 2, 58.0f},
        });
    } else {
        float freq = 280.0f + p * 600.0f;
        EnqueueSequence({{freq, 0.0f, 36.0f, 0.56f, 0, 0.0f}});
    }
}

void PlayPitchMeterLock(float power) {
    if (!g_pitch_cues) return;
    float p = std::clamp(power, 0.0f, 1.0f);
    EnqueueSequence({{700.0f + p * 140.0f, 0.0f, 35.0f, 0.55f, 2, 0.0f}});
}

void PlayPitchMeterReturnBeat(int beat) {
    if (!g_pitch_cues) return;
    if (beat == 1) {
        EnqueueSequence({{660.0f, 0.0f, 38.0f, 0.62f, 1, 0.0f}});
    } else if (beat == 2) {
        EnqueueSequence({{520.0f, 0.0f, 38.0f, 0.68f, 1, 0.0f}});
    }
}

void PlayPitchMeterResult(bool green, bool perfect) {
    if (!g_pitch_cues) return;
    if (perfect) {
        EnqueueSequence({
            {1174.66f, 0.0f, 45.0f, 0.72f, 2, 0.0f},
            {1567.98f, 0.0f, 70.0f, 0.72f, 2, 48.0f},
        });
    } else if (green) {
        EnqueueSequence({{1046.5f, 0.0f, 55.0f, 0.65f, 2, 0.0f}});
    } else {
        EnqueueSequence({{220.0f, 0.0f, 75.0f, 0.55f, 1, 0.0f}});
    }
}

void PlayPitchReleaseCue(float norm_x, float norm_y, int pitch_category) {
    if (!g_batting_cues) return;
    float pan = std::clamp(norm_x, -1.0f, 1.0f);
    float y01 = std::clamp((norm_y + 1.0f) * 0.5f, 0.0f, 1.0f);
    float freq = 300.0f + y01 * 500.0f;
    int wf = (pitch_category == 0) ? 0 : (pitch_category == 1 ? 1 : 2);
    EnqueueSequence({{freq, pan, 85.0f, 0.55f, wf, 0.0f}});
}

void PlayPlateArrivalCue(bool is_strike) {
    if (!g_batting_cues) return;
    EnqueueSequence({{is_strike ? 960.0f : 340.0f, 0.0f, 45.0f, 0.50f, 2, 0.0f}});
}

void PlayArgumentMeterTone(float level) {
    float lv = std::clamp(level, 0.0f, 1.0f);
    float freq = 280.0f + lv * 640.0f;  // 280 Hz at 0% .. 920 Hz at 100%
    if (lv < 0.33f) {
        PlayStereoTone(freq, 0.0f, 55.0f, 0.45f, 0, 0.0f);
    } else if (lv < 0.66f) {
        PlayStereoTone(freq, 0.0f, 65.0f, 0.55f, 1, 0.0f);
    } else {
        PlayStereoTone(freq, 0.0f, 55.0f, 0.60f, 2, 0.0f);
        PlayStereoTone(freq * 1.18f, 0.0f, 60.0f, 0.60f, 2, 65.0f);
    }
}

void PlayBattingTimingSequence(float pan_x, float height_y, int flight_ms, bool is_strike) {
    if (!g_batting_cues) return;
    float pan = std::clamp(pan_x, -1.0f, 1.0f);
    float y01 = std::clamp((height_y + 1.0f) * 0.5f, 0.0f, 1.0f);
    float rel_freq = 360.0f + y01 * 560.0f;  // 360 Hz low .. 920 Hz high
    int clamped_flight = std::clamp(flight_ms, 220, 4200);
    float swing_ms = (clamped_flight >= 1800)
        ? float(std::clamp(clamped_flight - 620, 900, 3200))
        : ((clamped_flight >= 850)
               ? float(std::clamp(clamped_flight - 360, 300, 1800))
               : float(std::clamp(clamped_flight - 135, 110, 850)));
    float mid_ms = swing_ms * 0.50f;

    std::vector<ToneNote> seq;
    if (is_strike) {
        seq.push_back({rel_freq, pan, 65.0f, 0.62f, 0, 0.0f});
        seq.push_back({784.0f, pan, 42.0f, 0.64f, 1, mid_ms});
        seq.push_back({1320.0f, pan, 65.0f, 0.85f, 2, swing_ms});
    } else {
        // Dissonant dual-harmonic buzz for ball
        seq.push_back({rel_freq, pan, 65.0f, 0.50f, 1, 0.0f});
        seq.push_back({rel_freq * 1.1892f, pan, 65.0f, 0.32f, 1, 0.0f});
        seq.push_back({440.0f, pan, 35.0f, 0.36f, 1, mid_ms});
        seq.push_back({520.0f, pan, 50.0f, 0.50f, 1, swing_ms});
    }
    EnqueueSequence(std::move(seq));
}

void PlayBattingBeat(float pan_x, float height_y, int beat, bool is_strike) {
    if (!g_batting_cues) return;
    float pan = std::clamp(pan_x, -1.0f, 1.0f);
    float y01 = std::clamp((height_y + 1.0f) * 0.5f, 0.0f, 1.0f);
    float rel_freq = 360.0f + y01 * 560.0f;  // 360 Hz low .. 920 Hz high
    if (beat == 1) {
        if (is_strike) {
            EnqueueSequence({{rel_freq, pan, 65.0f, 0.65f, 0, 0.0f}});
        } else {
            EnqueueSequence({
                {rel_freq, pan, 65.0f, 0.50f, 1, 0.0f},
                {rel_freq * 1.1892f, pan, 65.0f, 0.32f, 1, 0.0f},
            });
        }
    } else if (beat == 2) {
        if (is_strike) {
            EnqueueSequence({{784.0f, pan, 42.0f, 0.68f, 1, 0.0f}});
        } else {
            EnqueueSequence({{440.0f, pan, 35.0f, 0.36f, 1, 0.0f}});
        }
    } else if (beat == 3) {
        if (is_strike) {
            EnqueueSequence({{1320.0f, pan, 70.0f, 0.90f, 2, 0.0f}});
        } else {
            EnqueueSequence({{520.0f, pan, 50.0f, 0.45f, 1, 0.0f}});
        }
    }
}

void PlayBattingAimCue(float norm_x, float norm_y, bool locked_on) {
    if (!g_batting_cues) return;
    float pan = std::clamp(norm_x, -1.0f, 1.0f);
    float y01 = std::clamp((norm_y + 1.0f) * 0.5f, 0.0f, 1.0f);
    float freq = 320.0f + y01 * 440.0f;
    if (locked_on) {
        EnqueueSequence({
            {freq, pan, 36.0f, 0.58f, 2, 0.0f},
            {freq * 1.5f, pan, 55.0f, 0.64f, 2, 38.0f},
        });
    } else {
        EnqueueSequence({{freq, pan, 36.0f, 0.40f, 0, 0.0f}});
    }
}

void PlayBallInPlayCue(float pan, int trajectory) {
    if (!g_fielding_cues) return;
    float freq = (trajectory == 0) ? 260.0f : (trajectory == 1 ? 520.0f : 860.0f);
    EnqueueSequence({{freq, std::clamp(pan, -1.0f, 1.0f), 120.0f, 0.60f, trajectory == 2 ? 2 : 1, 0.0f}});
}

void PlayFieldingRadarPing(float pan_x, float height_y, float dist_norm) {
    if (!g_fielding_cues) return;
    float pan = std::clamp(pan_x, -1.0f, 1.0f);
    float d = std::clamp(dist_norm, 0.0f, 1.0f);
    float gain = 0.22f + (1.0f - d) * 0.44f;  // louder as ball nears fielder/infield
    float freq = 260.0f;
    int wf = 1;
    if (height_y > 18.0f) {
        freq = 860.0f;  // fly ball
        wf = 2;
    } else if (height_y >= 4.0f) {
        freq = 540.0f;  // line drive
        wf = 0;
    }
    EnqueueSequence({{freq, pan, 65.0f, gain, wf, 0.0f}});
}

void PlayBallFieldedCue() {
    if (!g_fielding_cues) return;
    EnqueueSequence({
        {880.0f, 0.0f, 35.0f, 0.62f, 2, 0.0f},
        {1174.66f, 0.0f, 45.0f, 0.65f, 2, 40.0f},
    });
}

void PlayCueSelfTest() {
    LOGR("access: playing full audio cue self-test sequence");
    Speak("Testing all audio cues: strike zone, pitch meter, batting release and arrival, fielding direction.",
          true, "cue-test", true);
    EnqueueSequence({
        // 1. Strike zone: left/low (ball), center (strike), right/high (strike)
        {300.0f, -0.85f, 110.0f, 0.45f, 1, 0.0f},
        {520.0f,  0.00f, 110.0f, 0.45f, 0, 150.0f},
        {720.0f,  0.85f, 110.0f, 0.45f, 0, 300.0f},
        // 2. Pitch meter: rising sweep -> peak bell -> sweet spot double bell
        {300.0f,  0.00f,  55.0f, 0.35f, 0, 560.0f},
        {480.0f,  0.00f,  55.0f, 0.38f, 0, 625.0f},
        {680.0f,  0.00f,  55.0f, 0.40f, 0, 690.0f},
        {1046.5f, 0.00f,  95.0f, 0.62f, 2, 760.0f},
        {880.0f,  0.00f,  65.0f, 0.65f, 2, 920.0f},
        {1318.5f, 0.00f, 110.0f, 0.65f, 2, 990.0f},
        // 3. Batting release + plate arrival tick
        {560.0f, -0.45f,  95.0f, 0.55f, 1, 1220.0f},
        {960.0f,  0.00f,  55.0f, 0.55f, 2, 1460.0f},
        // 4. Fielding directional pings: left grounder, center liner, right flyball
        {260.0f, -0.90f, 120.0f, 0.60f, 1, 1660.0f},
        {520.0f,  0.00f, 120.0f, 0.60f, 1, 1830.0f},
        {860.0f,  0.90f, 150.0f, 0.60f, 2, 2000.0f},
    });
}

}  // namespace access
