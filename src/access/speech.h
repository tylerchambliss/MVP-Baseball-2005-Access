#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace access {

struct ScreenTextEntry {
    std::string text;
    float x = 0.0f;
    float y = 0.0f;
    uint32_t color = 0xFFFFFFFF;
    bool highlighted = false;
};

// Initializes Prism speech (NVDA / JAWS / ZoomText / UIA / OneCore / SAPI)
// with an automatic SAPI5 fallback on a dedicated background worker thread.
void SpeechInit();
void SpeechShutdown();

// Runtime settings (wired to mvp05-settings.toml)
extern bool g_access_enabled;
extern bool g_speech_muted;
extern bool g_access_log;
extern bool g_pitch_cues;
extern bool g_batting_cues;
extern bool g_slow_pitch;
extern bool g_fielding_cues;
extern bool g_hints_mode;
extern bool g_auto_announce_events;
extern uint32_t g_cue_volume;  // 0..100

// Core speech API (non-blocking; safe to call from guest/render threads)
void Speak(const std::string& text, bool interrupt = true, const char* category = "speech", bool force = false);
void SpeakNotification(const std::string& text, bool speak_now = true);
void StopSpeech();

// History & notification review (NFL 2K5 Access shortcuts)
void RepeatLastSpeech();        // F1
void HistoryPrev();             // F3
void HistoryNext();             // Shift+F3
void RepeatNotification();      // F6
void NotificationPrev();        // Shift+F6
void NotificationNext();

// Returns active backend name (e.g. "NVDA", "JAWS", "SAPI5", or "None")
const char* ActiveSpeechBackend();

// Cleans EA Sports markup, format tokens, and control characters into readable UTF-8.
std::string SanitizeText(const std::string& raw);

}  // namespace access
