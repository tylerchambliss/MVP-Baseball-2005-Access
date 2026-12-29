#pragma once
#include <cstdint>

namespace access {

// Dedicated stereo XAudio2 cue synthesizer for blind accessibility.
// Runs independently of Xbox DirectSound mixing.
void AudioCuesInit();
void AudioCuesShutdown();

// UI & Accessibility Mode earcons (sequential notes, never overlapped at t=0)
void PlayModeEnterChime();
void PlayModeExitChime();
void PlayUiTick();
void PlayToggleTone(bool on);

// Pitching cues (stereo pan = inside/outside, pitch = high/low, timbre = ball vs strike)
void PlayStrikeZoneCue(float norm_x, float norm_y, bool in_strike_zone);
void PlayPitchMeterTick(float progress, bool sweet_spot, bool peak);
void PlayPitchMeterLock(float power);
void PlayPitchMeterReturnBeat(int beat);
void PlayPitchMeterResult(bool green, bool perfect);

// Batting cues (triggered at pitch release & plate arrival)
void PlayPitchReleaseCue(float norm_x, float norm_y, int pitch_category);  // 0=fastball, 1=breaking, 2=offspeed
void PlayPlateArrivalCue(bool is_strike);
// Sample-accurate 2-beat stereo sequence: release tone (location/height/strike-vs-ball) + arrival SWING NOW tick
void PlayBattingTimingSequence(float pan_x, float height_y, int flight_ms, bool is_strike);
// Individual physics-locked batting beats (1=release, 2=mid-flight tick, 3=SWING NOW bell).
void PlayBattingBeat(float pan_x, float height_y, int beat, bool is_strike);
// Batting Left-Stick aim feedback (stereo pan = left/right, pitch = high/low, locked_on = lined up with incoming strike)
void PlayBattingAimCue(float norm_x, float norm_y, bool locked_on);

// Fielding / ball-in-play directional ping (pan = L/C/R field, pitch = grounder/liner/fly)
void PlayBallInPlayCue(float pan, int trajectory);  // 0=grounder, 1=liner, 2=flyball
void PlayFieldingRadarPing(float pan_x, float height_y, float dist_norm);
void PlayBallFieldedCue();

// Umpire / Manager Argument Meter rising-pitch cue (0.0=safe green .. 1.0=max red/ejection risk)
void PlayArgumentMeterTone(float level);

// Plays a short sequential demonstration of every audio cue category (Shift+F10 / Settings Menu).
void PlayCueSelfTest();

// Play arbitrary short stereo tone with optional start delay (safe from any thread)
void PlayStereoTone(float freq_hz, float pan, float duration_ms, float gain = 0.5f, int waveform = 0, float delay_ms = 0.0f);

}  // namespace access
