#include "access/controls.h"
#include "access/audio_cues.h"
#include "access/speech.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <sstream>

#include "app/app.h"
#include "core/input.h"
#include "core/log.h"

namespace access {

// Weak fallback if game-specific hooks aren't linked yet
__attribute__((weak)) GameSnapshot GetGameSnapshot() {
    return {};
}

namespace {

constexpr uint16_t kBtnUp = 1 << 0;
constexpr uint16_t kBtnDown = 1 << 1;
constexpr uint16_t kBtnLeft = 1 << 2;
constexpr uint16_t kBtnRight = 1 << 3;
constexpr uint16_t kBtnStart = 1 << 4;
constexpr uint16_t kBtnBack = 1 << 5;
constexpr uint16_t kAnalogA = 0;
constexpr uint16_t kAnalogB = 1;
constexpr uint16_t kAnalogX = 2;
constexpr uint16_t kAnalogY = 3;
constexpr uint16_t kAnalogRB = 4;  // Black
constexpr uint16_t kAnalogLB = 5;  // White
constexpr uint16_t kAnalogLT = 6;
constexpr uint16_t kAnalogRT = 7;

constexpr int64_t kHoldViewMs = 450;

std::atomic<bool> g_access_mode{false};
std::atomic<bool> g_settings_menu{false};
std::atomic<float> g_player_lx{0.0f};
std::atomic<float> g_player_ly{0.0f};
std::atomic<bool> g_pitch_aim_active{false};
std::atomic<int64_t> g_pitch_aim_ms{0};
std::atomic<int64_t> g_batting_swing_bell_ms{0};
std::atomic<bool> g_batting_flight_active{false};
std::atomic<uint32_t> g_batting_btn_events{0};
std::atomic<int> g_latch_frames[6]{};
std::atomic<int64_t> g_latch_expire_ms[6]{};
std::atomic<float> g_batting_swing_lx{0.0f};
std::atomic<float> g_batting_swing_ly{0.0f};
std::atomic<bool> g_batting_swing_stick_valid{false};

int64_t SteadyNowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
int g_menu_index = 0;

bool g_view_held_prev = false;
bool g_view_entered_this_hold = false;
std::chrono::steady_clock::time_point g_view_down_time{};

uint16_t g_prev_buttons = 0;
uint8_t g_prev_analog[8] = {};

struct MenuItem {
    const char* name;
    bool* flag;
    int kind;  // 0=bool toggle, 1=volume, 2=action(cue self-test)
};

constexpr int kMenuItems = 9;
MenuItem GetMenuItem(int idx) {
    switch (idx) {
        case 0: return {"Speech output", &g_speech_muted, 0};  // inverted display
        case 1: return {"Accessibility hints", &g_hints_mode, 0};
        case 2: return {"Pitching audio cues", &g_pitch_cues, 0};
        case 3: return {"Batting audio cues", &g_batting_cues, 0};
        case 4: return {"Slow-motion batting and pitching", &g_slow_pitch, 0};
        case 5: return {"Fielding audio cues", &g_fielding_cues, 0};
        case 6: return {"Auto announce game events", &g_auto_announce_events, 0};
        case 7: return {"Cue volume", nullptr, 1};
        default: return {"Test all audio cues", nullptr, 2};
    }
}

std::string DescribeMenuItem(int idx) {
    MenuItem item = GetMenuItem(idx);
    if (item.kind == 1) {
        return std::string(item.name) + ": " + std::to_string(g_cue_volume) + " percent";
    }
    if (item.kind == 2) {
        return "Test all audio cues. Press A to play demonstration.";
    }
    bool on = (idx == 0) ? !(*item.flag) : *item.flag;
    return std::string(item.name) + ": " + (on ? "On" : "Off");
}

void ToggleMenuItem(int idx, int dir = 1) {
    MenuItem item = GetMenuItem(idx);
    if (item.kind == 1) {
        int v = int(g_cue_volume) + dir * 10;
        if (v > 100) v = 0;
        if (v < 0) v = 100;
        g_cue_volume = uint32_t(v);
        PlayUiTick();
        Speak(DescribeMenuItem(idx), true, "menu", true);
        return;
    }
    if (item.kind == 2) {
        PlayCueSelfTest();
        return;
    }
    *item.flag = !(*item.flag);
    bool on = (idx == 0) ? !(*item.flag) : *item.flag;
    PlayToggleTone(on);
    Speak(DescribeMenuItem(idx), true, "menu", true);
}

std::string FormatOrdinal(int n) {
    if (n % 100 >= 11 && n % 100 <= 13) return std::to_string(n) + "th";
    switch (n % 10) {
        case 1: return std::to_string(n) + "st";
        case 2: return std::to_string(n) + "nd";
        case 3: return std::to_string(n) + "rd";
        default: return std::to_string(n) + "th";
    }
}

std::string FormatBases(const GameSnapshot& s) {
    int count = (s.runner_1st ? 1 : 0) + (s.runner_2nd ? 1 : 0) + (s.runner_3rd ? 1 : 0);
    if (count == 0) return "Bases empty.";
    if (count == 3) return "Bases loaded.";
    std::string out = "Runners on ";
    bool first = true;
    auto add = [&](const char* b) {
        if (!first) out += " and ";
        out += b;
        first = false;
    };
    if (s.runner_1st) add("first");
    if (s.runner_2nd) add("second");
    if (s.runner_3rd) add("third");
    out += ".";
    return out;
}

std::string FormatScore(const GameSnapshot& s) {
    std::ostringstream oss;
    oss << (s.top_inning ? "Top of the " : "Bottom of the ") << FormatOrdinal(s.inning) << ". ";
    std::string away = s.away_team.empty() ? "Away" : s.away_team;
    std::string home = s.home_team.empty() ? "Home" : s.home_team;
    oss << away << " " << s.away_score << ", " << home << " " << s.home_score << ".";
    return oss.str();
}

std::string FormatCount(const GameSnapshot& s) {
    std::ostringstream oss;
    oss << s.balls << " and " << s.strikes << ", " << s.outs << (s.outs == 1 ? " out." : " outs.");
    return oss.str();
}

void HandleAccessibilityButton(uint16_t pressed, const bool apressed[8]) {
    if (g_settings_menu.load()) {
        if (pressed & kBtnUp) {
            g_menu_index = (g_menu_index + kMenuItems - 1) % kMenuItems;
            PlayUiTick();
            Speak(DescribeMenuItem(g_menu_index), true, "menu", true);
        } else if (pressed & kBtnDown) {
            g_menu_index = (g_menu_index + 1) % kMenuItems;
            PlayUiTick();
            Speak(DescribeMenuItem(g_menu_index), true, "menu", true);
        } else if (pressed & kBtnLeft) {
            ToggleMenuItem(g_menu_index, -1);
        } else if (pressed & kBtnRight || apressed[kAnalogA]) {
            ToggleMenuItem(g_menu_index, 1);
        } else if (apressed[kAnalogB] || (pressed & kBtnStart)) {
            g_settings_menu.store(false);
            PlayUiTick();
            Speak("Accessibility mode.", true, "mode", true);
        }
        return;
    }

    if (apressed[kAnalogX]) RepeatLastSpeech();
    else if (apressed[kAnalogA]) ReadCurrentScreen();
    else if (apressed[kAnalogY]) ReadContextHelp();
    else if (pressed & kBtnLeft) HistoryPrev();
    else if (pressed & kBtnRight) HistoryNext();
    else if (pressed & kBtnUp) ReadPitcherStamina();
    else if (pressed & kBtnDown) ReadPitchInfo();
    else if (apressed[kAnalogLB]) ReadMatchup();
    else if (apressed[kAnalogRB]) {
        ReadScoreAndInning();
    } else if (apressed[kAnalogRT]) RepeatNotification();
    else if (apressed[kAnalogLT]) NotificationPrev();
    else if (pressed & kBtnStart) {
        g_settings_menu.store(true);
        g_menu_index = 0;
        PlayUiTick();
        Speak("Accessibility settings. Up and Down to choose, A to toggle, B to close. " + DescribeMenuItem(0),
              true, "menu", true);
    }
}

void ClearPadState(input::Pad& p) {
    p.buttons = 0;
    for (int i = 0; i < 8; i++) p.analog[i] = 0;
    p.lx = p.ly = p.rx = p.ry = 0;
    for (int i = 0; i < 10; i++) p.pressure[i] = 0;
}

}  // namespace

void ControlsInit() {
    SpeechInit();
    AudioCuesInit();
    std::atexit(ControlsShutdown);
    LOGR("access: controls initialized (speech worker starting)");
}

void ControlsShutdown() {
    AudioCuesShutdown();
    SpeechShutdown();
}

bool InAccessibilityMode() {
    return g_access_mode.load();
}

void GetPlayerLeftStick(float& lx, float& ly) {
    lx = g_player_lx.load(std::memory_order_relaxed);
    ly = g_player_ly.load(std::memory_order_relaxed);
}

void SetPitchAimActive(bool active) {
    g_pitch_aim_active.store(active, std::memory_order_relaxed);
    if (active) {
        g_pitch_aim_ms.store(SteadyNowMs(), std::memory_order_relaxed);
    }
}

void NotifyBattingSwingBell() {
    g_batting_swing_bell_ms.store(SteadyNowMs(), std::memory_order_relaxed);
}

void SetBattingFlightActive(bool active) {
    g_batting_flight_active.store(active, std::memory_order_relaxed);
    if (!active) {
        g_batting_btn_events.store(0, std::memory_order_relaxed);
        g_batting_swing_stick_valid.store(false, std::memory_order_relaxed);
    }
}

void GetBattingSwingStick(float& lx, float& ly, bool& valid) {
    valid = g_batting_swing_stick_valid.load(std::memory_order_acquire);
    lx = g_batting_swing_lx.load(std::memory_order_relaxed);
    ly = g_batting_swing_ly.load(std::memory_order_relaxed);
}

void ResetBattingSwingStick() {
    g_batting_swing_lx.store(0.0f, std::memory_order_relaxed);
    g_batting_swing_ly.store(0.0f, std::memory_order_relaxed);
    g_batting_swing_stick_valid.store(false, std::memory_order_release);
}

void LatchAnalogButton(int analog_idx, int hold_frames, int max_ms) {
    if (analog_idx < 0 || analog_idx >= 6 || hold_frames <= 0) return;
    int cur = g_latch_frames[analog_idx].load(std::memory_order_relaxed);
    while (cur < hold_frames &&
           !g_latch_frames[analog_idx].compare_exchange_weak(cur, hold_frames, std::memory_order_acq_rel)) {
    }
    int64_t exp = SteadyNowMs() + std::clamp(max_ms, 80, 1200);
    g_latch_expire_ms[analog_idx].store(exp, std::memory_order_release);
}

void AdvanceAnalogLatchFrames() {
    int64_t now_ms = SteadyNowMs();
    for (int i = 0; i < 6; i++) {
        int cur = g_latch_frames[i].load(std::memory_order_relaxed);
        if (cur <= 0) continue;
        if (now_ms >= g_latch_expire_ms[i].load(std::memory_order_acquire)) {
            g_latch_frames[i].store(0, std::memory_order_release);
        } else {
            int next = cur - 1;
            g_latch_frames[i].store(next > 0 ? next : 0, std::memory_order_release);
        }
    }
}

void ClearAnalogButtonLatches() {
    for (int i = 0; i < 6; i++) {
        g_latch_frames[i].store(0, std::memory_order_release);
        g_latch_expire_ms[i].store(0, std::memory_order_release);
    }
}

uint32_t ConsumeBattingButtonEvents() {
    return g_batting_btn_events.exchange(0, std::memory_order_acq_rel);
}

void ReadCurrentScreen() {
    GameSnapshot s = GetGameSnapshot();
    if (s.in_game && !s.menu_open) {
        std::ostringstream oss;
        oss << FormatScore(s) << " " << FormatCount(s) << " " << FormatBases(s);
        if (!s.batter_name.empty()) oss << " Batting: " << s.batter_name << ".";
        if (!s.pitcher_name.empty()) {
            oss << " Pitching: " << s.pitcher_name;
            if (!s.pitcher_stamina.empty()) oss << ", stamina " << s.pitcher_stamina;
            oss << ".";
        } else if (!s.pitcher_stamina.empty()) {
            oss << " Pitcher stamina: " << s.pitcher_stamina << ".";
        }
        if (!s.pitch_selected.empty()) oss << " Selected pitch: " << s.pitch_selected << ".";
        Speak(oss.str(), true, "summary", true);
        return;
    }

    if (!s.full_screen_text.empty()) {
        std::string out;
        if (!s.screen_name.empty()) out += s.screen_name + ". ";
        if (!s.focused_item.empty()) out += "Selected: " + s.focused_item + ". ";
        out += s.full_screen_text;
        if (s.phase == GamePhase::Title && out.find("Press Start or A") == std::string::npos) {
            out += ". Press Start or A to continue.";
        }
        Speak(out, true, "screen", true);
        return;
    }

    if (!s.focused_item.empty()) {
        std::string out;
        if (!s.screen_name.empty()) out += s.screen_name + ". ";
        out += s.focused_item;
        if (s.phase == GamePhase::Title && out.find("Press Start or A") == std::string::npos) {
            out += ". Press Start or A to continue.";
        }
        Speak(out, true, "screen", true);
        return;
    }

    if (!s.screen_name.empty()) {
        std::string out = s.screen_name;
        if (s.phase == GamePhase::Title && out.find("Press Start or A") == std::string::npos) {
            out += ". Press Start or A to continue.";
        }
        Speak(out, true, "screen", true);
    } else {
        Speak("No readable screen text captured yet.", true, "screen", true);
    }
}

void ReadScoreAndInning() {
    GameSnapshot s = GetGameSnapshot();
    if (!s.in_game) {
        ReadCurrentScreen();
        return;
    }
    Speak(FormatScore(s), true, "summary", true);
}

void ReadCountAndOuts() {
    GameSnapshot s = GetGameSnapshot();
    if (!s.in_game) {
        ReadCurrentScreen();
        return;
    }
    Speak(FormatCount(s), true, "summary", true);
}

void ReadBases() {
    GameSnapshot s = GetGameSnapshot();
    if (!s.in_game) {
        ReadCurrentScreen();
        return;
    }
    Speak(FormatBases(s), true, "summary", true);
}

void ReadMatchup() {
    GameSnapshot s = GetGameSnapshot();
    if (!s.in_game) {
        ReadCurrentScreen();
        return;
    }
    std::ostringstream oss;
    if (!s.batter_name.empty()) oss << "Batter: " << s.batter_name << ". ";
    if (!s.pitcher_name.empty()) {
        oss << "Pitcher: " << s.pitcher_name;
        if (!s.pitcher_stamina.empty()) oss << ", stamina " << s.pitcher_stamina;
        oss << ". ";
    } else if (!s.pitcher_stamina.empty()) {
        oss << "Pitcher stamina: " << s.pitcher_stamina << ". ";
    }
    if (oss.str().empty()) oss << "Matchup data not available yet.";
    Speak(oss.str(), true, "matchup", true);
}

void ReadPitcherStamina() {
    GameSnapshot s = GetGameSnapshot();
    if (!s.in_game) {
        ReadCurrentScreen();
        return;
    }
    if (!s.pitcher_stamina.empty()) {
        std::string msg = !s.pitcher_name.empty()
            ? ("Pitcher " + s.pitcher_name + ", stamina " + s.pitcher_stamina + ".")
            : ("Pitcher stamina: " + s.pitcher_stamina + ".");
        if (s.pitcher_stamina_pct >= 0 && s.pitcher_stamina_pct <= 15) {
            msg += " Exhausted.";
        } else if (s.pitcher_stamina_pct >= 0 && s.pitcher_stamina_pct <= 35) {
            msg += " Getting tired.";
        }
        Speak(msg, true, "stamina", true);
    } else {
        Speak("Pitcher stamina not available yet.", true, "stamina", true);
    }
}

void ReadPitchInfo() {
    GameSnapshot s = GetGameSnapshot();
    if (!s.in_game) {
        ReadCurrentScreen();
        return;
    }
    std::ostringstream oss;
    if (!s.pitcher_stamina.empty()) oss << "Pitcher stamina: " << s.pitcher_stamina << ". ";
    if (!s.pitch_selected.empty()) oss << "Selected pitch: " << s.pitch_selected << ". ";
    if (!s.pitch_repertoire.empty()) oss << "Repertoire: " << s.pitch_repertoire << ". ";
    if (!s.last_pitch_result.empty()) oss << "Last pitch: " << s.last_pitch_result << ".";
    if (oss.str().empty()) oss << "No pitch info available.";
    Speak(oss.str(), true, "pitch", true);
}

void ReadPhaseControlsHelp() {
    GameSnapshot s = GetGameSnapshot();
    switch (s.phase) {
        case GamePhase::Title:
            Speak("Title screen. Press Start or A on your controller, or Tab or Enter on your keyboard, to continue to the Main Menu.",
                  true, "help", true);
            break;
        case GamePhase::TeamSelect:
            Speak("Team select controls. Left controls Away (Player versus CPU), Center is CPU versus CPU, and Right controls Home (Player versus CPU). Move to either side and press Up or Down to pick that team, or Left and Right Trigger to change league. Leave your controller on Left or Right (not Center) and press A for uniforms (and A again to confirm), or Start to jump straight into the game.",
                  true, "help", true);
            break;
        case GamePhase::GameplayBatting:
            Speak("Batting controls. Press A for normal swing, hold and steer Left Stick to aim contact, X to swing with Right Stick power, hold Y to bunt. Listen for the 3-beat rhythm: release tone, mid-beat tick, and bell to swing. Press Shift plus F4 to toggle slow-motion batting.",
                  true, "help", true);
            break;
        case GamePhase::GameplayPitching:
            Speak("Pitching controls. Press A, B, X, Y, or R to choose a pitch. Steer Left Stick to aim inside the strike zone, listening to stereo pan and pitch height. Hold then release the pitch button at peak power, and tap again inside the green sweet spot cue. Press Shift plus F4 to toggle slow-motion assist for batting and pitching.",
                  true, "help", true);
            break;
        case GamePhase::GameplayFielding:
            Speak("Fielding controls. Listen for the stereo hit ping for direction and height. Steer Left Stick toward the ball. Press A for home, B for first, Y for second, X for third to throw.",
                  true, "help", true);
            break;
        case GamePhase::GameplayBaserunning:
            Speak("Baserunning controls. Use Left Trigger to advance all runners, Right Trigger to retreat, or select a runner with D-pad and press face button for destination base.",
                  true, "help", true);
            break;
        default:
            Speak("Menu controls. D-pad or Left Stick to move, A to select, B to go back, Start for options or pause. Hold View for half a second for Accessibility Mode.",
                  true, "help", true);
            break;
    }
}

void ReadContextHelp() {
    GameSnapshot s = GetGameSnapshot();
    std::string msg = "MVP Baseball 2005 Access help. ";
    if (s.in_game) {
        msg += "F5 reads full game summary. S reads score, C count and outs, B bases, M batter and pitcher matchup, E pitcher stamina, P pitch info and stamina, H phase controls. ";
    } else {
        msg += "F5 reads the full screen. ";
    }
    if (!s.button_legend.empty()) {
        msg += "Screen buttons: " + s.button_legend + ". ";
    }
    msg += "F1 repeats last speech. F2 stops speech, Shift plus F2 toggles mute. F3 and Shift plus F3 browse speech history. ";
    msg += "F6 repeats last notification, Shift plus F6 steps back. ";
    msg += "Shift plus F4 toggles slow-motion assist for batting and pitching. Shift plus F7 toggles batting cues, Shift plus F8 pitching cues, Shift plus F9 fielding cues, Shift plus F10 tests all audio cues, Shift plus F11 toggles accessibility hints. ";
    msg += "On a controller, hold View for half a second for Accessibility Mode, then press X to repeat, A to read screen, Y for help, D-pad Up for pitcher stamina, D-pad Down for pitch info, LB for matchup, RB for score, Menu for settings, or tap View to return to game controls.";
    Speak(msg, true, "help", true);
}

bool ControlsMessage(void*, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result) {
    if (msg != WM_KEYDOWN && msg != WM_SYSKEYDOWN) return false;
    const bool repeated = (lp & (1LL << 30)) != 0;
    if (repeated) return false;

    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool alt = (lp & (1LL << 29)) != 0;

    // Never steal Ctrl+Alt or Alt+Tab/Enter combos
    if (alt) return false;
    if (wp >= VK_F1 && wp <= VK_F12) {
        LOGR("access: key F%d (shift=%d ctrl=%d)", int(wp - VK_F1 + 1), shift ? 1 : 0, ctrl ? 1 : 0);
    }

    if (wp == VK_F1) {
        RepeatLastSpeech();
        if (result) *result = 0;
        return true;
    }
    if (wp == VK_F2) {
        if (shift) {
            g_speech_muted = !g_speech_muted;
            PlayToggleTone(!g_speech_muted);
            Speak(g_speech_muted ? "Speech muted." : "Speech on.", true, "system", true);
        } else {
            StopSpeech();
        }
        if (result) *result = 0;
        return true;
    }
    if (wp == VK_F3 && !ctrl) {
        if (shift) HistoryNext();
        else HistoryPrev();
        if (result) *result = 0;
        return true;
    }
    if (wp == VK_F4 && shift) {
        g_slow_pitch = !g_slow_pitch;
        PlayToggleTone(g_slow_pitch);
        Speak(g_slow_pitch ? "Slow-motion assist on." : "Slow-motion assist off.", true, "system", true);
        if (result) *result = 0;
        return true;
    }
    if (wp == VK_F5) {
        ReadCurrentScreen();
        if (result) *result = 0;
        return true;
    }
    if (wp == VK_F6) {
        if (shift) NotificationPrev();
        else RepeatNotification();
        if (result) *result = 0;
        return true;
    }
    if (wp == VK_F7 && shift) {
        g_batting_cues = !g_batting_cues;
        PlayToggleTone(g_batting_cues);
        Speak(g_batting_cues ? "Batting audio cues on." : "Batting audio cues off.", true, "system", true);
        if (result) *result = 0;
        return true;
    }
    if (wp == VK_F8 && shift) {
        g_pitch_cues = !g_pitch_cues;
        PlayToggleTone(g_pitch_cues);
        Speak(g_pitch_cues ? "Pitching audio cues on." : "Pitching audio cues off.", true, "system", true);
        if (result) *result = 0;
        return true;
    }
    if (wp == VK_F9 && shift) {
        g_fielding_cues = !g_fielding_cues;
        PlayToggleTone(g_fielding_cues);
        Speak(g_fielding_cues ? "Fielding audio cues on." : "Fielding audio cues off.", true, "system", true);
        if (result) *result = 0;
        return true;
    }
    if (wp == VK_F10 && shift) {
        PlayCueSelfTest();
        if (result) *result = 0;
        return true;
    }
    if (wp == VK_F11 && shift) {
        g_hints_mode = !g_hints_mode;
        PlayToggleTone(g_hints_mode);
        Speak(g_hints_mode ? "Accessibility hints on." : "Accessibility hints off.", true, "system", true);
        if (result) *result = 0;
        return true;
    }
    if (wp == VK_F12 && !ctrl) {
        ReadContextHelp();
        if (result) *result = 0;
        return true;
    }

    // Gameplay single-letter quick keys (guarded when keyboard acts as controller 1)
    if (input::HasRealPad() && !ctrl && !shift) {
        GameSnapshot s = GetGameSnapshot();
        if (s.in_game) {
            if (wp == 'S') { ReadScoreAndInning(); if (result) *result = 0; return true; }
            if (wp == 'C') { ReadCountAndOuts(); if (result) *result = 0; return true; }
            if (wp == 'B') { ReadBases(); if (result) *result = 0; return true; }
            if (wp == 'M') { ReadMatchup(); if (result) *result = 0; return true; }
            if (wp == 'E') { ReadPitcherStamina(); if (result) *result = 0; return true; }
            if (wp == 'P') { ReadPitchInfo(); if (result) *result = 0; return true; }
            if (wp == 'H') { ReadPhaseControlsHelp(); if (result) *result = 0; return true; }
        }
    }

    return false;
}

void ControlsPad(int port, input::Pad& pad) {
    if (port != 0 || !pad.connected) return;

    // Optional automated self-test driver (ONLY active when MVP05_SELFTEST=1 is set).
    // Advances past intro movies into the Main Menu, moves focus, tests hotkeys & cues,
    // and tests Controller Accessibility Mode end-to-end without requiring physical input.
    static const int s_selftest = []() {
        char buf[16] = {};
        if (GetEnvironmentVariableA("MVP05_SELFTEST", buf, sizeof(buf)) > 0) {
            return std::atoi(buf);
        }
        return 0;
    }();
    if (s_selftest == 6) {
        // Live on-field baseball verification (MVP05_SELFTEST=6):
        // Title -> Main Menu -> Play Now -> Team Select -> Live Exhibition Game ->
        // test F5/S/C/B/M/P/H + live pitching aim/meter OR batting timing/swings!
        static auto s_phase_start = std::chrono::steady_clock::time_point{};
        static auto s_last_pulse = std::chrono::steady_clock::time_point{};
        static auto s_aim_start = std::chrono::steady_clock::time_point{};
        static bool s_aim_started = false;
        static int s_phase = 0;
        static int s_step = 0;
        static std::string s_last_screen;
        auto tnow = std::chrono::steady_clock::now();
        auto pulse = [&](uint16_t btn) { pad.buttons |= btn; };
        auto pulseA = [&](int idx) { pad.analog[idx] = 255; };
        auto ms_since = [&](std::chrono::steady_clock::time_point t) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(tnow - t).count();
        };

        GameSnapshot gs = GetGameSnapshot();
        if (!gs.screen_name.empty() && gs.screen_name != s_last_screen) {
            s_last_screen = gs.screen_name;
            LOGR("selftest6: screen '%s' (phase=%d in_game=%d menu_open=%d phase_enum=%d)",
                 gs.screen_name.c_str(), s_phase, gs.in_game ? 1 : 0, gs.menu_open ? 1 : 0, int(gs.phase));
        }

        if (s_phase == 0) {
            if (!gs.screen_name.empty()) { s_phase_start = tnow; s_last_pulse = tnow; s_phase = (gs.screen_name == "Title Screen") ? 1 : 2; }
            else {
                int64_t mod = std::chrono::duration_cast<std::chrono::milliseconds>(tnow.time_since_epoch()).count() % 2000;
                if (mod < 200) pulse(kBtnStart);
            }
        } else if (s_phase == 1) {
            if (!gs.screen_name.empty() && gs.screen_name != "Title Screen") { s_phase = 2; s_phase_start = tnow; s_step = 0; }
            else {
                int64_t slot = ms_since(s_last_pulse);
                if (slot < 220) pulse(kBtnStart);
                else if (slot >= 1200 && slot < 1420) pulseA(kAnalogA);
                else if (slot >= 2400) s_last_pulse = tnow;
            }
        } else if (s_phase == 2) {
            // Dismiss Profile popup -> Main Menu -> Play Now -> Team Select -> Start game
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 3500 && ms < 3700) pulse(kBtnDown);
            else if (ms >= 4400 && ms < 4620) pulseA(kAnalogA);
            else if (ms >= 5800 && ms < 6020) pulseA(kAnalogA);  // Play Now
            else if (ms >= 7600 && ms < 7850) pulse(kBtnStart);  // Team Select advance
            else if (ms >= 9600 && ms < 9850) pulse(kBtnStart);  // Confirm / Start
            else if (ms >= 11600 && ms < 11850) pulse(kBtnStart);
            else if (ms >= 13600 && ms < 13850) pulse(kBtnStart);
            else if (ms >= 16500) {
                s_phase = 3;
                s_phase_start = tnow;
                s_step = 0;
                s_aim_started = false;
                LOGR("selftest6: entering live gameplay watch (in_game=%d menu_open=%d phase=%d)",
                     gs.in_game ? 1 : 0, gs.menu_open ? 1 : 0, int(gs.phase));
            }
        } else if (s_phase == 3) {
            // Live baseball test (triggered relative to when pitch aiming actually becomes live)
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 2000 && s_step == 0) { s_step = 1; LOGR("selftest6: Live F5 (phase=%d)", int(gs.phase)); ReadCurrentScreen(); }
            else if (ms >= 3200 && s_step == 1) { s_step = 2; LOGR("selftest6: S/C/B/M/P/H"); ReadScoreAndInning(); }
            else if (ms >= 4200 && s_step == 2) { s_step = 3; ReadCountAndOuts(); }
            else if (ms >= 5200 && s_step == 3) { s_step = 4; ReadBases(); }
            else if (ms >= 6200 && s_step == 4) { s_step = 5; ReadMatchup(); }
            else if (ms >= 7200 && s_step == 5) { s_step = 6; ReadPitchInfo(); }
            else if (ms >= 7800 && s_step == 6) { s_step = 7; ReadPitcherStamina(); }
            else if (ms >= 8400 && s_step == 7) { s_step = 8; ReadPhaseControlsHelp(); }

            // Skip any pre-game intro cutscenes if still loading
            if (ms >= 1000 && ms < 4000 && gs.menu_open) {
                if ((ms % 1200) < 180) pulse(kBtnStart);
            }

            if (gs.phase == GamePhase::GameplayPitching) {
                // Pick pitch 1 (A tap enters meter_state == 1 so stick aiming is live!)
                if (!s_aim_started && ms >= 12200 && ms < 12420) pulseA(kAnalogA);
                if (!s_aim_started && ms >= 10000 && g_pitch_aim_active.load(std::memory_order_relaxed)) {
                    s_aim_started = true;
                    s_aim_start = tnow;
                    LOGR("selftest6: pitch aim live at ms=%lld", (long long)ms);
                }
                if (s_aim_started) {
                    int64_t ams = ms_since(s_aim_start);
                    if (ams >= 300 && ams < 1200) pad.lx = -29500;       // ~90% left -> MUST stay in_zone=1
                    else if (ams >= 1200 && ams < 2500) pad.lx = 29500;  // ~90% right -> glide smoothly, stay in_zone=1
                    else if (ams >= 2500 && ams < 3300) pad.lx = 32767;  // 100% right -> MUST exit in_zone=0
                    else if (ams >= 3300 && ams < 4400) pad.ly = -29500; // ~90% down -> MUST stay in_zone=1
                    else if (ams >= 4400 && ams < 5200) pad.ly = -32767; // 100% down -> MUST exit in_zone=0
                    // Throw pitch (A hold 900ms -> locks ~66% power -> tap inside slow-mo green sweet spot ~1240ms)
                    else if (ams >= 5700 && ams < 6600) pulseA(kAnalogA);
                    else if (ams >= 8800 && ams < 9000) pulseA(kAnalogA);
                }
            } else if (!s_aim_started && ms < 22500) {
                // If batting (or watching): let CPU pitch 1 arrive for timing cue, swing on pitches 2/3
                if (ms >= 14500 && ms < 14700) pulseA(kAnalogA);
                else if (ms >= 20500 && ms < 20700) pulseA(kAnalogA);
            }

            // At end of live pitching/batting (after pitch 1+ unlocks Roster Options), test
            // Pause -> Roster Options -> View Your Bullpen (BULLPEN) live!
            int64_t pms = s_aim_started ? (ms_since(s_aim_start) - 10600) : (ms - 26000);
            if (pms >= 0) {
                if (pms < 240) { if (s_step < 10) { s_step = 10; LOGR("selftest6: Pause for Bullpen (Start)"); } pulse(kBtnStart); }
                else if (pms >= 1800 && pms < 2000) { if (s_step < 11) { s_step = 11; LOGR("selftest6: Pause Up -> Game Options"); } pulse(kBtnUp); }
                else if (pms >= 2600 && pms < 2800) { if (s_step < 12) { s_step = 12; LOGR("selftest6: Pause Up -> Roster Options"); } pulse(kBtnUp); }
                else if (pms >= 3500 && pms < 3720) { if (s_step < 13) { s_step = 13; LOGR("selftest6: Open Roster Options (A)"); } pulseA(kAnalogA); }
                else if (pms >= 5300 && pms < 5500) { if (s_step < 14) { s_step = 14; LOGR("selftest6: Roster Down -> Pitching/Defense"); } pulse(kBtnDown); }
                else if (pms >= 6100 && pms < 6300) { if (s_step < 15) { s_step = 15; LOGR("selftest6: Roster Down -> View Your Bullpen"); } pulse(kBtnDown); }
                else if (pms >= 7000 && pms < 7220) { if (s_step < 16) { s_step = 16; LOGR("selftest6: Open View Your Bullpen (A)"); } pulseA(kAnalogA); }
                else if (pms >= 9500 && s_step < 20) {
                    s_step = 20;
                    LOGR("selftest6: DONE (inning=%d %s %d-%d count=%d-%d outs=%d phase=%d screen='%s')",
                         gs.inning, gs.top_inning ? "Top" : "Bot", gs.away_score, gs.home_score,
                         gs.balls, gs.strikes, gs.outs, int(gs.phase), gs.screen_name.c_str());
                }
            }
        }
    } else if (s_selftest == 10) {
        // Live human batting verification (MVP05_SELFTEST=10):
        // Title -> Main Menu -> Play Now -> Team Select -> Left x2 (Away team, bats Top 1st!) -> Start ->
        // watch CPU pitches with slow-motion batting, real pitch coords, 3-beat cue & timed "Swing!" hint.
        static auto s_phase_start = std::chrono::steady_clock::time_point{};
        static auto s_last_pulse = std::chrono::steady_clock::time_point{};
        static int s_phase = 0;
        static int s_step = 0;
        static std::string s_last_screen;
        auto tnow = std::chrono::steady_clock::now();
        auto pulse = [&](uint16_t btn) { pad.buttons |= btn; };
        auto pulseA = [&](int idx) { pad.analog[idx] = 255; };
        auto ms_since = [&](std::chrono::steady_clock::time_point t) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(tnow - t).count();
        };

        GameSnapshot gs = GetGameSnapshot();
        if (!gs.screen_name.empty() && gs.screen_name != s_last_screen) {
            s_last_screen = gs.screen_name;
            LOGR("selftest10: screen '%s' (phase=%d in_game=%d menu_open=%d phase_enum=%d)",
                 gs.screen_name.c_str(), s_phase, gs.in_game ? 1 : 0, gs.menu_open ? 1 : 0, int(gs.phase));
        }

        if (s_phase == 0) {
            if (!gs.screen_name.empty()) { s_phase_start = tnow; s_last_pulse = tnow; s_phase = (gs.screen_name == "Title Screen") ? 1 : 2; }
            else {
                int64_t mod = std::chrono::duration_cast<std::chrono::milliseconds>(tnow.time_since_epoch()).count() % 2000;
                if (mod < 200) pulse(kBtnStart);
            }
        } else if (s_phase == 1) {
            if (!gs.screen_name.empty() && gs.screen_name != "Title Screen") { s_phase = 2; s_phase_start = tnow; s_step = 0; }
            else {
                int64_t slot = ms_since(s_last_pulse);
                if (slot < 220) pulse(kBtnStart);
                else if (slot >= 1200 && slot < 1420) pulseA(kAnalogA);
                else if (slot >= 2400) s_last_pulse = tnow;
            }
        } else if (s_phase == 2) {
            // Dismiss Profile popup -> Main Menu -> Play Now -> Team Select (Left x2 -> Away) -> Start game
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 3500 && ms < 3700) pulse(kBtnDown);
            else if (ms >= 4400 && ms < 4620) pulseA(kAnalogA);
            else if (ms >= 5800 && ms < 6020) pulseA(kAnalogA);  // Play Now
            else if (ms >= 8000 && ms < 8220) { if (s_step < 1) { s_step = 1; LOGR("selftest10: Team Select Left #1 (Center)"); } pulse(kBtnLeft); }
            else if (ms >= 8900 && ms < 9120) { if (s_step < 2) { s_step = 2; LOGR("selftest10: Team Select Left #2 (Away)"); } pulse(kBtnLeft); }
            else if (ms >= 10000 && ms < 10250) { if (s_step < 3) { s_step = 3; LOGR("selftest10: Team Select Start #1"); } pulse(kBtnStart); }
            else if (ms >= 12000 && ms < 12250) pulse(kBtnStart);
            else if (ms >= 14000 && ms < 14250) pulse(kBtnStart);
            else if (ms >= 16500 && ms < 16750) pulse(kBtnStart);
            else if (ms >= 19000) {
                s_phase = 3;
                s_phase_start = tnow;
                s_step = 0;
                LOGR("selftest10: entering live batting watch (in_game=%d menu_open=%d phase=%d)",
                     gs.in_game ? 1 : 0, gs.menu_open ? 1 : 0, int(gs.phase));
            }
        } else if (s_phase == 3) {
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 1500 && ms < 6000 && gs.menu_open) {
                if ((ms % 1200) < 180) pulse(kBtnStart);
            }
            if (ms >= 4000 && s_step == 0) { s_step = 1; LOGR("selftest10: Live F5 (phase=%d)", int(gs.phase)); ReadCurrentScreen(); }
            else if (ms >= 6000 && s_step == 1) { s_step = 2; ReadPhaseControlsHelp(); }
            int64_t bell_ms = g_batting_swing_bell_ms.load(std::memory_order_relaxed);
            static int64_t s_last_swung_bell = 0;
            static int s_swing_num = 0;
            static int64_t s_swing_delay = 180;
            if (bell_ms > 0) {
                int64_t age = SteadyNowMs() - bell_ms;
                int cur_swing = (s_last_swung_bell == bell_ms) ? (s_swing_num - 1) : s_swing_num;
                int64_t delay = (s_last_swung_bell == bell_ms) ? s_swing_delay : ((s_swing_num % 2 == 0) ? 180 : 280);
                // Test both held-stick aim (Strike #1: UP-RIGHT through swing) and
                // release-on-tap aim (Strike #2: DOWN-LEFT up to A tap, then released to 0,0).
                if (cur_swing == 0 && age >= 0 && age < 600) {
                    pad.lx = 28000;
                    pad.ly = 28000;
                } else if (cur_swing == 1 && age >= 0 && age < delay + 50) {
                    pad.lx = -28000;
                    pad.ly = -28000;
                }
                if (age >= delay && age < delay + 50) {
                    pulseA(kAnalogA);
                    if (s_last_swung_bell != bell_ms) {
                        s_last_swung_bell = bell_ms;
                        s_swing_delay = delay;
                        s_swing_num++;
                        LOGR("selftest10: SWING #%d short-tap (delay=%lldms stick=%d,%d) on bell!",
                             s_swing_num, (long long)delay, int(pad.lx), int(pad.ly));
                    }
                }
            }
            if (ms >= 65000 && s_step < 10) {
                s_step = 10;
                LOGR("selftest10: DONE (inning=%d %s %d-%d count=%d-%d outs=%d phase=%d screen='%s')",
                     gs.inning, gs.top_inning ? "Top" : "Bot", gs.away_score, gs.home_score,
                     gs.balls, gs.strikes, gs.outs, int(gs.phase), gs.screen_name.c_str());
            }
        }
    } else if (s_selftest == 9) {
        // Pre-game + remaining Pause Menu stuck-trap audit (MVP05_SELFTEST=9):
        //   Pre-game: Team Select -> Stadium Select -> Starting Pitcher -> Starting Lineup (no blind Start spam)
        //   Pause Menu: Pitch/Swing Analysis -> Defensive Alignment -> Defensive Sub -> Game Options/Settings/Tuning -> Box Score -> Restart popup
        static auto s_phase_start = std::chrono::steady_clock::time_point{};
        static auto s_last_pulse = std::chrono::steady_clock::time_point{};
        static auto s_last_action = std::chrono::steady_clock::time_point{};
        static auto s_screen_enter = std::chrono::steady_clock::time_point{};
        static uint16_t s_hold_btn = 0;
        static int s_hold_analog = -1;
        static int s_phase = 0;
        static int s_step = 0;
        static int s_tries = 0;
        static int s_pre_sub = 0;
        static bool s_did_stadium = false, s_did_pitcher = false, s_did_lineup = false;
        static std::string s_last_screen;
        auto tnow = std::chrono::steady_clock::now();
        auto pulse = [&](uint16_t btn) { pad.buttons |= btn; };
        auto pulseA = [&](int idx) { pad.analog[idx] = 255; };
        auto ms_since = [&](std::chrono::steady_clock::time_point t) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(tnow - t).count();
        };
        auto ready = [&](int64_t cooldown_ms = 650) {
            if (ms_since(s_last_action) >= cooldown_ms) {
                s_last_action = tnow;
                s_hold_btn = 0;
                s_hold_analog = -1;
                return true;
            }
            return false;
        };
        auto tapBtn = [&](uint16_t btn) { s_hold_btn = btn; s_hold_analog = -1; pulse(btn); };
        auto tapA = [&](int idx) { s_hold_btn = 0; s_hold_analog = idx; pulseA(idx); };
        auto continueHold = [&]() {
            if (ms_since(s_last_action) < 150) {
                if (s_hold_btn) pulse(s_hold_btn);
                if (s_hold_analog >= 0) pulseA(s_hold_analog);
                return true;
            }
            return false;
        };
        auto setPhase = [&](int p, const char* label) {
            s_phase = p;
            s_phase_start = tnow;
            s_last_action = tnow;
            s_step = 0;
            s_tries = 0;
            s_hold_btn = 0;
            s_hold_analog = -1;
            LOGR("selftest9: === %s (phase=%d screen='%s') ===", label, p, GetGameSnapshot().screen_name.c_str());
        };

        GameSnapshot gs = GetGameSnapshot();
        if (!gs.screen_name.empty() && gs.screen_name != s_last_screen) {
            s_last_screen = gs.screen_name;
            s_screen_enter = tnow;
            s_pre_sub = 0;
            LOGR("selftest9: screen '%s' (phase=%d step=%d in_game=%d legend='%s' focus='%s')",
                 gs.screen_name.c_str(), s_phase, s_step, gs.in_game ? 1 : 0,
                 gs.button_legend.c_str(), gs.focused_item.c_str());
        }

        if (s_phase == 0) {
            if (!gs.screen_name.empty()) {
                s_phase_start = tnow; s_last_pulse = tnow;
                s_phase = (gs.screen_name == "Title Screen") ? 1 : 2;
            } else {
                int64_t mod = std::chrono::duration_cast<std::chrono::milliseconds>(tnow.time_since_epoch()).count() % 2000;
                if (mod < 200) pulse(kBtnStart);
            }
        } else if (s_phase == 1) {
            if (!gs.screen_name.empty() && gs.screen_name != "Title Screen") {
                setPhase(2, "Main Menu & Profile Popup");
            } else {
                int64_t slot = ms_since(s_last_pulse);
                if (slot < 220) pulse(kBtnStart);
                else if (slot >= 1200 && slot < 1420) pulseA(kAnalogA);
                else if (slot >= 2400) s_last_pulse = tnow;
            }
        } else if (s_phase == 2) {
            if (continueHold()) { /* hold active button */ }
            else if (s_step == 0 && ms_since(s_phase_start) >= 3500) {
                s_step = 1; s_last_action = tnow; LOGR("selftest9: Popup Down (No)"); tapBtn(kBtnDown);
            } else if (s_step == 1 && ready(900)) {
                s_step = 2; LOGR("selftest9: Popup A (No)"); tapA(kAnalogA);
            } else if (s_step == 2 && ready(1300)) {
                s_step = 3; LOGR("selftest9: Main Menu A (Play Now)"); tapA(kAnalogA);
            } else if (s_step == 3 && gs.screen_name == "Team Select" && ready(1500)) {
                s_step = 4; LOGR("selftest9: Team Select Start (once)"); tapBtn(kBtnStart);
            } else if (s_step == 4 && ready(1600)) {
                setPhase(3, "Pre-Game Walkthrough");
            } else if (s_step == 3 && ms_since(s_phase_start) >= 12000) {
                setPhase(3, "Pre-Game Walkthrough (timeout)");
            }
        } else if (s_phase == 3) {
            if (continueHold()) { /* hold active button */ }
            else if (gs.in_game && !gs.menu_open) {
                setPhase(4, "Live Gameplay -> Pitch -> Pause");
            } else if (gs.screen_name == "Team Select") {
                if (ms_since(s_screen_enter) >= 2000 && ready(1800)) {
                    LOGR("selftest9: Team Select Start"); tapBtn(kBtnStart);
                }
            } else if (gs.screen_name == "Stadium Select" && !s_did_stadium) {
                if (s_pre_sub == 0 && ms_since(s_screen_enter) >= 1500 && ready(900)) { s_pre_sub = 1; LOGR("selftest9: Stadium Right"); tapBtn(kBtnRight); }
                else if (s_pre_sub == 1 && ready(900)) { s_pre_sub = 2; LOGR("selftest9: Stadium Left"); tapBtn(kBtnLeft); }
                else if (s_pre_sub == 2 && ready(900)) { s_pre_sub = 3; LOGR("selftest9: Stadium Down"); tapBtn(kBtnDown); }
                else if (s_pre_sub == 3 && ready(900)) { s_pre_sub = 4; LOGR("selftest9: Stadium A"); tapA(kAnalogA); }
                else if (s_pre_sub == 4 && ready(1800)) { s_did_stadium = true; LOGR("selftest9: Stadium Start fallback"); tapBtn(kBtnStart); }
            } else if (gs.screen_name == "Starting Pitcher" && !s_did_pitcher) {
                if (s_pre_sub == 0 && ms_since(s_screen_enter) >= 1600 && ready(900)) { s_pre_sub = 1; LOGR("selftest9: Starter Down"); tapBtn(kBtnDown); }
                else if (s_pre_sub == 1 && ready(900)) { s_pre_sub = 2; LOGR("selftest9: Starter Up"); tapBtn(kBtnUp); }
                else if (s_pre_sub == 2 && ready(900)) { s_did_pitcher = true; LOGR("selftest9: Starter A"); tapA(kAnalogA); }
            } else if (gs.screen_name == "Starting Lineup" && !s_did_lineup) {
                if (s_pre_sub == 0 && ms_since(s_screen_enter) >= 1600 && ready(900)) { s_pre_sub = 1; LOGR("selftest9: Lineup Down"); tapBtn(kBtnDown); }
                else if (s_pre_sub == 1 && ready(900)) { s_pre_sub = 2; LOGR("selftest9: Lineup Up -> Done"); tapBtn(kBtnUp); }
                else if (s_pre_sub == 2 && ready(900)) { s_did_lineup = true; LOGR("selftest9: Lineup A (Start game)"); tapA(kAnalogA); }
            } else if (ms_since(s_screen_enter) >= 2400 && ready(2200)) {
                LOGR("selftest9: Pre-game Start on '%s'", gs.screen_name.c_str());
                tapBtn(kBtnStart);
            }
            if (ms_since(s_phase_start) >= 35000 && s_phase == 3) {
                setPhase(4, "Live Gameplay (pre-game timeout)");
            }
        } else if (s_phase == 4) {
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 1000 && ms < 4000 && gs.menu_open && (ms % 1200) < 180) pulse(kBtnStart);
            else if (ms >= 5000 && ms < 5550) pulseA(kAnalogA);
            else if (ms >= 6200 && ms < 6400) pulseA(kAnalogA);
            else if (ms >= 10500 && ms < 10720) {
                if (s_step < 1) { s_step = 1; LOGR("selftest9: Pause (Start)"); }
                pulse(kBtnStart);
            } else if (ms >= 12200) {
                setPhase(5, "Pause -> Pitch/Swing Analysis");
            }
        } else if (s_phase == 5) {
            // Pitch/Swing Analysis -> A -> wait -> B back to Pause Menu
            if (continueHold()) { /* hold active button */ }
            else if (s_step == 0) {
                if (gs.focused_item.find("Pitch/Swing Analysis") != std::string::npos) {
                    if (ready(800)) { s_step = 1; LOGR("selftest9: Open Pitch/Swing Analysis (A)"); tapA(kAnalogA); }
                } else if (s_tries < 10 && ready(650)) { s_tries++; tapBtn(kBtnUp); }
                else if (s_tries >= 10) { setPhase(6, "Roster -> DefAlign & DefSub (skipped analysis)"); }
            } else if (s_step == 1) {
                if (ready(2000)) { s_step = 2; LOGR("selftest9: Close Pitch/Swing Analysis (B)"); tapA(kAnalogB); }
            } else if (s_step == 2) {
                if (gs.screen_name == "Pause Menu" && ready(900)) {
                    setPhase(6, "Roster -> DefAlign & DefSub");
                } else if (ms_since(s_last_action) >= 2500 && ready(900)) {
                    s_tries++;
                    if (s_tries < 3) { LOGR("selftest9: Analysis B retry %d", s_tries); tapA(kAnalogB); }
                    else setPhase(6, "Roster -> DefAlign & DefSub (after retry)");
                }
            }
        } else if (s_phase == 6) {
            // Roster Options -> Pitching/Defense -> Change Defensive Alignment -> Defensive Substitution -> back to Pause Menu
            if (continueHold()) { /* hold active button */ }
            else if (s_step == 0) {
                if (gs.focused_item.find("Roster Options") != std::string::npos) {
                    if (ready(800)) { s_step = 1; LOGR("selftest9: Open Roster Options (A)"); tapA(kAnalogA); }
                } else if (s_tries < 10 && ready(650)) { s_tries++; tapBtn(kBtnDown); }
                else if (s_tries >= 10) { setPhase(7, "Game Options (no Roster Options)"); }
            } else if (s_step == 1) {
                if (gs.screen_name == "Roster Options" && ready(800)) { s_step = 2; s_tries = 0; }
                else if (ms_since(s_last_action) >= 3500) { setPhase(7, "Game Options (Roster timeout)"); }
            } else if (s_step == 2) {
                if (gs.focused_item.find("Pitching/Defense") != std::string::npos) {
                    if (ready(800)) { s_step = 3; LOGR("selftest9: Open Pitching/Defense (A)"); tapA(kAnalogA); }
                } else if (s_tries < 6 && ready(650)) { s_tries++; tapBtn(kBtnDown); }
                else if (s_tries >= 6) { s_step = 10; s_tries = 0; }
            } else if (s_step == 3) {
                if (gs.screen_name == "Pitching Roster Options" && ready(900)) { s_step = 4; s_tries = 0; }
                else if (ms_since(s_last_action) >= 3500) { s_step = 10; s_tries = 0; }
            } else if (s_step == 4) {
                if (gs.focused_item.find("Change Defensive Alignment") != std::string::npos) {
                    if (ready(800)) { s_step = 5; LOGR("selftest9: Open Change Defensive Alignment (A)"); tapA(kAnalogA); }
                } else if (s_tries < 8 && ready(650)) { s_tries++; tapBtn(kBtnDown); }
                else if (s_tries >= 8) { s_step = 7; s_tries = 0; }
            } else if (s_step == 5) {
                if (ready(1800)) { s_step = 6; LOGR("selftest9: DefAlign Down"); tapBtn(kBtnDown); }
            } else if (s_step == 6) {
                if (ready(1200)) { s_step = 7; s_tries = 0; LOGR("selftest9: Close DefAlign (B)"); tapA(kAnalogB); }
            } else if (s_step == 7) {
                if (gs.screen_name == "Pitching Roster Options" && ready(900)) { s_step = 8; s_tries = 0; }
                else if (ms_since(s_last_action) >= 2200 && s_tries < 3 && ready(900)) { s_tries++; tapA(kAnalogB); }
                else if (s_tries >= 3) { s_step = 8; s_tries = 0; }
            } else if (s_step == 8) {
                if (gs.focused_item.find("Defensive Substitution") != std::string::npos) {
                    if (ready(800)) { s_step = 9; LOGR("selftest9: Open Defensive Substitution (A)"); tapA(kAnalogA); }
                } else if (s_tries < 8 && ready(650)) { s_tries++; tapBtn(kBtnDown); }
                else if (s_tries >= 8) { s_step = 11; s_tries = 0; }
            } else if (s_step == 9) {
                if (ready(1800)) { s_step = 10; LOGR("selftest9: DefSub Down"); tapBtn(kBtnDown); }
            } else if (s_step == 10) {
                if (ready(1200)) { s_step = 11; s_tries = 0; LOGR("selftest9: Close DefSub (B)"); tapA(kAnalogB); }
            } else if (s_step == 11) {
                if (gs.screen_name == "Pause Menu" && ready(900)) {
                    setPhase(7, "Game Options");
                } else if (ready(1200)) {
                    if (s_tries < 6) { s_tries++; LOGR("selftest9: Back to Pause Menu try %d (screen='%s')", s_tries, gs.screen_name.c_str()); tapA(kAnalogB); }
                    else setPhase(7, "Game Options (back retry limit)");
                }
            }
        } else if (s_phase == 7) {
            // Game Options -> open Gameplay Options (INGAMESETTINGS) -> B -> Down -> Gameplay Tuning -> Pitching sliders (INGAMETUNING) -> B back to Pause Menu
            if (continueHold()) { /* hold active button */ }
            else if (s_step == 0) {
                if (gs.focused_item.find("Game Options") != std::string::npos) {
                    if (ready(800)) { s_step = 1; LOGR("selftest9: Open Game Options (A)"); tapA(kAnalogA); }
                } else if (s_tries < 10 && ready(650)) { s_tries++; tapBtn(kBtnDown); }
                else if (s_tries >= 10) { setPhase(8, "Box Score (no Game Options)"); }
            } else if (s_step == 1) {
                // Row 1 is Gameplay Options (INGAMESETTINGS)
                if (ready(1200)) { s_step = 2; LOGR("selftest9: Open Gameplay Options / INGAMESETTINGS (A)"); tapA(kAnalogA); }
            } else if (s_step == 2) {
                if (ready(1500)) { s_step = 3; LOGR("selftest9: INGAMESETTINGS Down"); tapBtn(kBtnDown); }
            } else if (s_step == 3) {
                if (ready(1000)) { s_step = 4; LOGR("selftest9: INGAMESETTINGS B (back)"); tapA(kAnalogB); }
            } else if (s_step == 4) {
                if (gs.screen_name == "Game Options" && ready(900)) { s_step = 5; LOGR("selftest9: Game Options Down -> Gameplay Tuning"); tapBtn(kBtnDown); }
                else if (gs.focused_item.find("cancel") != std::string::npos || gs.focused_item.find("unsaved") != std::string::npos) {
                    if (ready(1000)) { s_step = 10; tapBtn(kBtnDown); }
                } else if (ready(1800)) { s_step = 5; tapBtn(kBtnDown); }
            } else if (s_step == 5) {
                if (ready(1000)) { s_step = 6; LOGR("selftest9: Open Gameplay Tuning selector (A)"); tapA(kAnalogA); }
            } else if (s_step == 6) {
                // Open Pitching sliders (INGAMETUNING)
                if (ready(1300)) { s_step = 7; LOGR("selftest9: Open Pitching sliders / INGAMETUNING (A)"); tapA(kAnalogA); }
            } else if (s_step == 7) {
                if (ready(1500)) { s_step = 8; LOGR("selftest9: INGAMETUNING Down"); tapBtn(kBtnDown); }
            } else if (s_step == 8) {
                if (ready(900)) { s_step = 9; LOGR("selftest9: INGAMETUNING Right"); tapBtn(kBtnRight); }
            } else if (s_step == 9) {
                if (ready(900)) { s_step = 11; s_tries = 0; LOGR("selftest9: INGAMETUNING B (back)"); tapA(kAnalogB); }
            } else if (s_step == 10) {
                if (ready(900)) { s_step = 4; LOGR("selftest9: Cancel Popup Confirm Yes (A)"); tapA(kAnalogA); }
            } else if (s_step == 11) {
                if (gs.focused_item.find("cancel") != std::string::npos || gs.focused_item.find("unsaved") != std::string::npos) {
                    if (ready(1200)) { s_step = 12; LOGR("selftest9: Cancel Popup Down -> Yes"); tapBtn(kBtnDown); }
                } else if (gs.screen_name == "Pause Menu" && ready(900)) {
                    setPhase(8, "Box Score");
                } else if (ready(1400)) {
                    if (s_tries < 6) { s_tries++; LOGR("selftest9: GameOpt Back retry %d (screen='%s')", s_tries, gs.screen_name.c_str()); tapA(kAnalogB); }
                    else setPhase(8, "Box Score (after GameOpt retries)");
                }
            } else if (s_step == 12) {
                if (ready(900)) { s_step = 11; LOGR("selftest9: Cancel Popup Confirm Yes (A)"); tapA(kAnalogA); }
            }
        } else if (s_phase == 8) {
            // Box Score -> Right -> Down -> B back to Pause Menu
            if (continueHold()) { /* hold active button */ }
            else if (s_step == 0) {
                if (gs.focused_item.find("Box Score") != std::string::npos) {
                    if (ready(800)) { s_step = 1; LOGR("selftest9: Open Box Score (A)"); tapA(kAnalogA); }
                } else if (s_tries < 10 && ready(650)) { s_tries++; tapBtn(kBtnDown); }
                else if (s_tries >= 10) { setPhase(9, "Restart Game Popup (no Box Score)"); }
            } else if (s_step == 1) {
                if (ready(1800)) { s_step = 2; LOGR("selftest9: Box Score Right"); tapBtn(kBtnRight); }
            } else if (s_step == 2) {
                if (ready(1000)) { s_step = 3; LOGR("selftest9: Box Score Down"); tapBtn(kBtnDown); }
            } else if (s_step == 3) {
                if (ready(1000)) { s_step = 4; s_tries = 0; LOGR("selftest9: Close Box Score (B)"); tapA(kAnalogB); }
            } else if (s_step == 4) {
                if (gs.screen_name == "Pause Menu" && ready(900)) {
                    setPhase(9, "Restart Game Popup");
                } else if (ready(1600) && s_tries < 3) {
                    s_tries++; tapA(kAnalogB);
                } else if (s_tries >= 3) {
                    setPhase(9, "Restart Game Popup (after retries)");
                }
            }
        } else if (s_phase == 9) {
            // Restart Game -> verify popup -> Cancel (A) -> DONE
            if (continueHold()) { /* hold active button */ }
            else if (s_step == 0) {
                if (gs.focused_item.find("Restart Game") != std::string::npos) {
                    if (ready(800)) { s_step = 1; LOGR("selftest9: Open Restart Game popup (A)"); tapA(kAnalogA); }
                } else if (s_tries < 10 && ready(650)) { s_tries++; tapBtn(kBtnDown); }
                else if (s_tries >= 10) { s_phase = 10; LOGR("selftest9: DONE (Restart Game not found)"); }
            } else if (s_step == 1) {
                if (ready(1600)) { s_step = 2; LOGR("selftest9: Restart Popup Cancel (A)"); tapA(kAnalogA); }
            } else if (s_step == 2) {
                if (ready(1200)) {
                    s_phase = 10;
                    LOGR("selftest9: DONE (screen='%s' focus='%s')", gs.screen_name.c_str(), gs.focused_item.c_str());
                }
            }
        }
    } else if (s_selftest == 8) {
        // Live in-game Pause / Popup / Roster Options / Bullpen / Warm Up / Pitcher Sub test (MVP05_SELFTEST=8):
        // Uses focused_item checks so navigation never drifts across screens.
        static auto s_phase_start = std::chrono::steady_clock::time_point{};
        static auto s_last_pulse = std::chrono::steady_clock::time_point{};
        static auto s_last_action = std::chrono::steady_clock::time_point{};
        static uint16_t s_hold_btn = 0;
        static int s_hold_analog = -1;
        static int s_phase = 0;
        static int s_step = 0;
        static int s_tries = 0;
        static std::string s_last_screen;
        auto tnow = std::chrono::steady_clock::now();
        auto pulse = [&](uint16_t btn) { pad.buttons |= btn; };
        auto pulseA = [&](int idx) { pad.analog[idx] = 255; };
        auto ms_since = [&](std::chrono::steady_clock::time_point t) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(tnow - t).count();
        };
        auto ready = [&](int64_t cooldown_ms = 650) {
            if (ms_since(s_last_action) >= cooldown_ms) {
                s_last_action = tnow;
                s_hold_btn = 0;
                s_hold_analog = -1;
                return true;
            }
            return false;
        };
        auto tapBtn = [&](uint16_t btn) { s_hold_btn = btn; s_hold_analog = -1; pulse(btn); };
        auto tapA = [&](int idx) { s_hold_btn = 0; s_hold_analog = idx; pulseA(idx); };
        auto continueHold = [&]() {
            if (ms_since(s_last_action) < 150) {
                if (s_hold_btn) pulse(s_hold_btn);
                if (s_hold_analog >= 0) pulseA(s_hold_analog);
                return true;
            }
            return false;
        };

        GameSnapshot gs = GetGameSnapshot();
        if (!gs.screen_name.empty() && gs.screen_name != s_last_screen) {
            s_last_screen = gs.screen_name;
            LOGR("selftest8: screen '%s' (phase=%d step=%d in_game=%d focus='%s')",
                 gs.screen_name.c_str(), s_phase, s_step, gs.in_game ? 1 : 0, gs.focused_item.c_str());
        }

        if (s_phase == 0) {
            if (!gs.screen_name.empty()) {
                s_phase_start = tnow; s_last_pulse = tnow;
                s_phase = (gs.screen_name == "Title Screen") ? 1 : 2;
            } else {
                int64_t mod = std::chrono::duration_cast<std::chrono::milliseconds>(tnow.time_since_epoch()).count() % 2000;
                if (mod < 200) pulse(kBtnStart);
            }
        } else if (s_phase == 1) {
            if (!gs.screen_name.empty() && gs.screen_name != "Title Screen") {
                s_phase = 2; s_phase_start = tnow; s_last_action = tnow; s_step = 0;
            } else {
                int64_t slot = ms_since(s_last_pulse);
                if (slot < 220) pulse(kBtnStart);
                else if (slot >= 1200 && slot < 1420) pulseA(kAnalogA);
                else if (slot >= 2400) s_last_pulse = tnow;
            }
        } else if (s_phase == 2) {
            // Dismiss Profile popup -> Main Menu -> Play Now -> Team Select -> Start game
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 3500 && ms < 3700) pulse(kBtnDown);
            else if (ms >= 4400 && ms < 4620) pulseA(kAnalogA);
            else if (ms >= 5800 && ms < 6020) pulseA(kAnalogA);
            else if (ms >= 7600 && ms < 7850) pulse(kBtnStart);
            else if (ms >= 9600 && ms < 9850) pulse(kBtnStart);
            else if (ms >= 11600 && ms < 11850) pulse(kBtnStart);
            else if (ms >= 13600 && ms < 13850) pulse(kBtnStart);
            else if (ms >= 17500) {
                s_phase = 3; s_phase_start = tnow; s_last_action = tnow; s_step = 0;
                LOGR("selftest8: waiting for live gameplay (in_game=%d phase=%d)", gs.in_game ? 1 : 0, int(gs.phase));
            }
        } else if (s_phase == 3) {
            // Wait until live gameplay, throw 1 pitch so Roster Options unlocks, then pause
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 1000 && ms < 5000 && gs.menu_open && (ms % 1200) < 180) pulse(kBtnStart);
            else if (ms >= 6500 && ms < 7050) pulseA(kAnalogA);   // Start pitch meter
            else if (ms >= 7700 && ms < 7900) pulseA(kAnalogA);   // Release pitch
            else if (ms >= 12000 && ms < 12220) {
                if (s_step < 1) { s_step = 1; LOGR("selftest8: Pause (Start)"); }
                pulse(kBtnStart);
            } else if (ms >= 13800) {
                s_phase = 4; s_phase_start = tnow; s_last_action = tnow; s_step = 0; s_tries = 0;
            }
        } else if (s_phase == 4) {
            // Phase 4: Walk Pause Menu -> test Quit popup (Cancel) -> open Roster Options
            if (continueHold()) { /* hold active button */ }
            else if (s_step == 0) {
                if (s_tries < 7 && ready(650)) { s_tries++; tapBtn(kBtnDown); }
                else if (s_tries >= 7 && ready(700)) { s_step = 1; s_tries = 0; LOGR("selftest8: Seek Quit"); }
            } else if (s_step == 1) {
                if (gs.focused_item.find("Quit") != std::string::npos) {
                    if (ready(700)) { s_step = 2; LOGR("selftest8: Open Quit popup (A)"); tapA(kAnalogA); }
                } else if (s_tries < 10 && ready(600)) { s_tries++; tapBtn(kBtnDown); }
                else if (s_tries >= 10) { s_step = 5; s_tries = 0; }
            } else if (s_step == 2) {
                if (ready(1200)) { s_step = 3; LOGR("selftest8: Quit popup Down -> Ok"); tapBtn(kBtnDown); }
            } else if (s_step == 3) {
                if (ready(900)) { s_step = 4; LOGR("selftest8: Quit popup Up -> Cancel"); tapBtn(kBtnUp); }
            } else if (s_step == 4) {
                if (ready(900)) { s_step = 5; s_tries = 0; LOGR("selftest8: Quit popup confirm Cancel (A)"); tapA(kAnalogA); }
            } else if (s_step == 5) {
                if (gs.screen_name == "Roster Options") {
                    s_phase = 5; s_phase_start = tnow; s_step = 0; s_tries = 0;
                    LOGR("selftest8: Entered Roster Options (from step 5)");
                } else if (gs.focused_item.find("Roster Options") != std::string::npos) {
                    if (ready(800)) { s_step = 6; LOGR("selftest8: Open Roster Options (A)"); tapA(kAnalogA); }
                } else if (s_tries < 10 && ready(650)) { s_tries++; tapBtn(kBtnDown); }
                else if (s_tries >= 10) { s_phase = 9; LOGR("selftest8: FAILED to find Roster Options"); }
            } else if (s_step == 6) {
                if (gs.screen_name == "Roster Options" && ready(800)) {
                    s_phase = 5; s_phase_start = tnow; s_step = 0; s_tries = 0;
                    LOGR("selftest8: Entered Roster Options");
                } else if (ms_since(s_last_action) >= 4000) {
                    s_phase = 9; LOGR("selftest8: FAILED entering Roster Options (screen='%s')", gs.screen_name.c_str());
                }
            }
        } else if (s_phase == 5) {
            // Phase 5: Roster Options -> View Your Bullpen (empty) -> Back -> Pitching/Defense
            if (continueHold()) { /* hold active button */ }
            else if (s_step == 0) {
                if (gs.focused_item.find("View Your Bullpen") != std::string::npos) {
                    if (ready(800)) { s_step = 1; LOGR("selftest8: Open View Your Bullpen (empty)"); tapA(kAnalogA); }
                } else if (s_tries < 6 && ready(650)) { s_tries++; tapBtn(kBtnDown); }
                else if (s_tries >= 6) { s_step = 3; s_tries = 0; }
            } else if (s_step == 1) {
                if (ready(1800)) { s_step = 2; LOGR("selftest8: Close empty Bullpen (B)"); tapA(kAnalogB); }
            } else if (s_step == 2) {
                if (gs.screen_name == "Roster Options" && ready(900)) { s_step = 3; s_tries = 0; }
                else if (ms_since(s_last_action) >= 2500 && ready(900)) { s_step = 3; s_tries = 0; }
            } else if (s_step == 3) {
                if (gs.focused_item.find("Pitching/Defense") != std::string::npos) {
                    if (ready(800)) { s_step = 4; LOGR("selftest8: Open Pitching/Defense (A)"); tapA(kAnalogA); }
                } else if (s_tries < 6 && ready(650)) { s_tries++; tapBtn(kBtnUp); }
                else if (s_tries >= 6) { s_phase = 9; LOGR("selftest8: FAILED to find Pitching/Defense"); }
            } else if (s_step == 4) {
                if (gs.screen_name == "Pitching Roster Options" && ready(900)) {
                    s_phase = 6; s_phase_start = tnow; s_step = 0; s_tries = 0;
                    LOGR("selftest8: Entered Pitching Roster Options");
                } else if (ms_since(s_last_action) >= 4000) {
                    s_phase = 9; LOGR("selftest8: FAILED entering Pitching Roster Options (screen='%s')", gs.screen_name.c_str());
                }
            }
        } else if (s_phase == 6) {
            // Phase 6: IGROSTERPOPT sweep -> Warm Up Pitchers (2-step: A slot 1 -> Down -> A reliever -> A popup -> B back) -> check Bullpen -> Pitching/Defense
            if (continueHold()) { /* hold active button */ }
            else if (s_step == 0) {
                if (gs.focused_item.find("Warm Up Pitchers") != std::string::npos) {
                    if (ready(800)) { s_step = 1; LOGR("selftest8: Open Warm Up Pitchers (A)"); tapA(kAnalogA); }
                } else if (s_tries < 8 && ready(700)) { s_tries++; tapBtn(kBtnDown); }
                else if (s_tries >= 8) { s_phase = 7; s_step = 0; s_tries = 0; LOGR("selftest8: Skipping Warm Up (not found)"); }
            } else if (s_step == 1) {
                if (ready(1800)) { s_step = 2; LOGR("selftest8: Warm Up select slot 1 (A)"); tapA(kAnalogA); }
            } else if (s_step == 2) {
                if (ready(1200)) { s_step = 3; LOGR("selftest8: Warm Up reliever Down"); tapBtn(kBtnDown); }
            } else if (s_step == 3) {
                if (ready(1000)) { s_step = 4; LOGR("selftest8: Warm Up reliever confirm (A)"); tapA(kAnalogA); }
            } else if (s_step == 4) {
                if (ready(1600)) { s_step = 5; s_tries = 0; LOGR("selftest8: Dismiss Warm Up popup (A)"); tapA(kAnalogA); }
            } else if (s_step == 5) {
                if (gs.screen_name == "Pitching Roster Options" && ready(900)) {
                    s_step = 6; s_tries = 0; LOGR("selftest8: Back to Roster Options (B)"); tapA(kAnalogB);
                } else if (s_tries < 3 && ready(1200)) {
                    s_tries++;
                    LOGR("selftest8: Back from Warm Up try %d (B, screen='%s')", s_tries, gs.screen_name.c_str());
                    tapA(kAnalogB);
                } else if (s_tries >= 3) {
                    s_step = 6; s_tries = 0;
                }
            } else if (s_step == 6) {
                if (gs.screen_name == "Roster Options" && ready(900)) { s_step = 7; s_tries = 0; }
                else if (ms_since(s_last_action) >= 2500 && ready(900)) { s_step = 7; s_tries = 0; }
            } else if (s_step == 7) {
                if (gs.focused_item.find("View Your Bullpen") != std::string::npos) {
                    if (ready(800)) { s_step = 8; LOGR("selftest8: Open View Your Bullpen (warming up!)"); tapA(kAnalogA); }
                } else if (s_tries < 6 && ready(650)) { s_tries++; tapBtn(kBtnDown); }
                else if (s_tries >= 6) { s_step = 10; s_tries = 0; }
            } else if (s_step == 8) {
                if (ready(1800)) { s_step = 9; LOGR("selftest8: Close Bullpen (B)"); tapA(kAnalogB); }
            } else if (s_step == 9) {
                if (gs.screen_name == "Roster Options" && ready(900)) { s_step = 10; s_tries = 0; }
                else if (ms_since(s_last_action) >= 2500 && ready(900)) { s_step = 10; s_tries = 0; }
            } else if (s_step == 10) {
                if (gs.focused_item.find("Pitching/Defense") != std::string::npos) {
                    if (ready(800)) { s_step = 11; LOGR("selftest8: Re-open Pitching/Defense (A)"); tapA(kAnalogA); }
                } else if (s_tries < 6 && ready(650)) { s_tries++; tapBtn(kBtnUp); }
                else if (s_tries >= 6) { s_phase = 7; s_step = 0; s_tries = 0; }
            } else if (s_step == 11) {
                if (gs.screen_name == "Pitching Roster Options" && ready(900)) {
                    s_phase = 7; s_step = 0; s_tries = 0;
                    LOGR("selftest8: Ready for Pitcher Substitution test");
                } else if (ms_since(s_last_action) >= 4000) {
                    s_phase = 7; s_step = 0; s_tries = 0;
                }
            }
        } else if (s_phase == 7) {
            // Phase 7: Pitcher Substitution -> A on current pitcher -> Down -> A on reliever -> verify popup -> DONE!
            if (continueHold()) { /* hold active button */ }
            else if (s_step == 0) {
                if (gs.focused_item.find("Pitcher Substitution") != std::string::npos) {
                    if (ready(800)) { s_step = 1; LOGR("selftest8: Open Pitcher Substitution (A)"); tapA(kAnalogA); }
                } else if (s_tries < 8 && ready(650)) { s_tries++; tapBtn(kBtnDown); }
                else if (s_tries >= 8) { s_phase = 9; LOGR("selftest8: FAILED to find Pitcher Substitution"); }
            } else if (s_step == 1) {
                if (ready(1800)) { s_step = 2; LOGR("selftest8: Select current pitcher (A)"); tapA(kAnalogA); }
            } else if (s_step == 2) {
                if (ready(1200)) { s_step = 3; LOGR("selftest8: Bullpen Down"); tapBtn(kBtnDown); }
            } else if (s_step == 3) {
                if (ready(1000)) { s_step = 4; LOGR("selftest8: Bring in reliever (A)"); tapA(kAnalogA); }
            } else if (s_step == 4) {
                if (ready(1600)) { s_step = 5; LOGR("selftest8: Dismiss Sub Complete popup (A)"); tapA(kAnalogA); }
            } else if (s_step == 5) {
                if (ready(1200)) {
                    s_phase = 9;
                    LOGR("selftest8: DONE (screen='%s' focus='%s')", gs.screen_name.c_str(), gs.focused_item.c_str());
                }
            }
        }
    } else if (s_selftest == 7) {
        // Exhaustive front-end menu walkthrough (MVP05_SELFTEST=7):
        //   Branch A: My MVP (MM idx 2) -> My MVP Options (idx 1) -> walk items ->
        //             open item 0 (Gameplay Options / SMARTOPTIONS), next (Audio/Video/Tuning sliders), and 3rd submenu
        //   Branch B: Game Modes (MM idx 1) -> Mini-Games (idx 4) -> B -> Home Run Showdown (idx 5) -> DONE
        static auto s_phase_start = std::chrono::steady_clock::time_point{};
        static auto s_last_pulse = std::chrono::steady_clock::time_point{};
        static int s_phase = 0;
        static int s_step = 0;
        static std::string s_last_screen;
        static int s_b_tries = 0;
        auto tnow = std::chrono::steady_clock::now();
        auto pulse = [&](uint16_t btn) { pad.buttons |= btn; };
        auto pulseA = [&](int idx) { pad.analog[idx] = 255; };
        auto ms_since = [&](std::chrono::steady_clock::time_point t) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(tnow - t).count();
        };
        auto next_phase = [&](int p, const char* label) {
            s_phase = p;
            s_phase_start = tnow;
            s_step = 0;
            s_b_tries = 0;
            LOGR("selftest7: === %s (phase=%d, screen='%s') ===", label, p,
                 GetGameSnapshot().screen_name.c_str());
        };

        GameSnapshot gs = GetGameSnapshot();
        if (!gs.screen_name.empty() && gs.screen_name != s_last_screen) {
            s_last_screen = gs.screen_name;
            LOGR("selftest7: screen '%s' (phase=%d step=%d legend='%s')",
                 gs.screen_name.c_str(), s_phase, s_step, gs.button_legend.c_str());
        }

        if (s_phase == 0) {
            if (!gs.screen_name.empty()) {
                s_phase_start = tnow;
                s_last_pulse = tnow;
                s_phase = (gs.screen_name == "Title Screen") ? 1 : 2;
            } else {
                int64_t mod = std::chrono::duration_cast<std::chrono::milliseconds>(tnow.time_since_epoch()).count() % 2000;
                if (mod < 200) pulse(kBtnStart);
            }
        } else if (s_phase == 1) {
            if (!gs.screen_name.empty() && gs.screen_name != "Title Screen") {
                next_phase(2, "Dismiss Profile Popup");
            } else {
                int64_t slot = ms_since(s_last_pulse);
                if (slot < 220) pulse(kBtnStart);
                else if (slot >= 1200 && slot < 1420) pulseA(kAnalogA);
                else if (slot >= 2400) s_last_pulse = tnow;
            }
        } else if (s_phase == 2) {
            // Dismiss profile popup (Down -> A), open My MVP (idx 2: Down, Down -> A), open My MVP Options (idx 1: Down -> A)
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 3500 && ms < 3700) { if (s_step < 1) { s_step = 1; LOGR("selftest7: Popup Down (No)"); } pulse(kBtnDown); }
            else if (ms >= 4400 && ms < 4620) { if (s_step < 2) { s_step = 2; LOGR("selftest7: Popup A (No)"); } pulseA(kAnalogA); }
            else if (ms >= 5800 && ms < 6000) { if (s_step < 3) { s_step = 3; LOGR("selftest7: MM Down -> Game Modes"); } pulse(kBtnDown); }
            else if (ms >= 6600 && ms < 6800) { if (s_step < 4) { s_step = 4; LOGR("selftest7: MM Down -> My MVP"); } pulse(kBtnDown); }
            else if (ms >= 7500 && ms < 7720) { if (s_step < 5) { s_step = 5; LOGR("selftest7: Open My MVP (A)"); } pulseA(kAnalogA); }
            else if (ms >= 9200 && ms < 9400) { if (s_step < 6) { s_step = 6; LOGR("selftest7: My MVP Down -> My MVP Options"); } pulse(kBtnDown); }
            else if (ms >= 10100 && ms < 10320) { if (s_step < 7) { s_step = 7; LOGR("selftest7: Open My MVP Options (A)"); } pulseA(kAnalogA); }
            else if (ms >= 12000) { next_phase(3, "Branch A: My MVP Options Submenus"); }
        } else if (s_phase == 3) {
            int64_t ms = ms_since(s_phase_start);
            // Walk all items in My MVP Options, then open item 0, 1, 2
            if (ms >= 500 && s_step == 0) { s_step = 1; LOGR("selftest7: MyMVP Options F5 (screen='%s')", gs.screen_name.c_str()); ReadCurrentScreen(); }
            else if (ms >= 1300 && ms < 1500) { if (s_step < 2) { s_step = 2; LOGR("selftest7: Opt Down 1"); } pulse(kBtnDown); }
            else if (ms >= 2100 && ms < 2300) { if (s_step < 3) { s_step = 3; LOGR("selftest7: Opt Down 2"); } pulse(kBtnDown); }
            else if (ms >= 2900 && ms < 3100) { if (s_step < 4) { s_step = 4; LOGR("selftest7: Opt Down 3"); } pulse(kBtnDown); }
            else if (ms >= 3700 && ms < 3900) { if (s_step < 5) { s_step = 5; LOGR("selftest7: Opt Down 4"); } pulse(kBtnDown); }
            else if (ms >= 4500 && ms < 4700) { if (s_step < 6) { s_step = 6; LOGR("selftest7: Opt Down 5"); } pulse(kBtnDown); }
            else if (ms >= 5300 && ms < 5500) { if (s_step < 7) { s_step = 7; LOGR("selftest7: Opt Up back to top 1"); } pulse(kBtnUp); }
            else if (ms >= 6100 && ms < 6300) { if (s_step < 8) { s_step = 8; LOGR("selftest7: Opt Up back to top 2"); } pulse(kBtnUp); }
            else if (ms >= 6900 && ms < 7100) { if (s_step < 9) { s_step = 9; LOGR("selftest7: Opt Up back to top 3"); } pulse(kBtnUp); }
            else if (ms >= 7700 && ms < 7900) { if (s_step < 10) { s_step = 10; LOGR("selftest7: Opt Up back to top 4"); } pulse(kBtnUp); }
            else if (ms >= 8500 && ms < 8700) { if (s_step < 11) { s_step = 11; LOGR("selftest7: Opt Up back to top 5"); } pulse(kBtnUp); }
            // Submenu 0 (typically Gameplay Options / SMARTOPTIONS)
            else if (ms >= 9400 && ms < 9620) { if (s_step < 12) { s_step = 12; LOGR("selftest7: Opt Open Item 0 (A)"); } pulseA(kAnalogA); }
            else if (ms >= 11400 && s_step == 12) { s_step = 13; LOGR("selftest7: OptSub0 F5 (screen='%s')", gs.screen_name.c_str()); ReadCurrentScreen(); }
            else if (ms >= 12200 && ms < 12400) { if (s_step < 14) { s_step = 14; LOGR("selftest7: OptSub0 Down 1"); } pulse(kBtnDown); }
            else if (ms >= 13000 && ms < 13200) { if (s_step < 15) { s_step = 15; LOGR("selftest7: OptSub0 Right 1"); } pulse(kBtnRight); }
            else if (ms >= 13800 && ms < 14000) { if (s_step < 16) { s_step = 16; LOGR("selftest7: OptSub0 Left 1"); } pulse(kBtnLeft); }
            else if (ms >= 14600 && ms < 14800) { if (s_step < 17) { s_step = 17; LOGR("selftest7: OptSub0 Down 2"); } pulse(kBtnDown); }
            else if (ms >= 15400 && ms < 15600) { if (s_step < 18) { s_step = 18; LOGR("selftest7: OptSub0 Right 2"); } pulse(kBtnRight); }
            else if (ms >= 16200 && ms < 16400) { if (s_step < 19) { s_step = 19; LOGR("selftest7: OptSub0 Left 2"); } pulse(kBtnLeft); }
            else if (ms >= 17000 && ms < 17220) { if (s_step < 20) { s_step = 20; LOGR("selftest7: OptSub0 B (back)"); } pulseA(kAnalogB); }
            // Submenu 1 (Audio / Video / Tuning)
            else if (ms >= 18600 && ms < 18800) { if (s_step < 21) { s_step = 21; LOGR("selftest7: Opt Down -> Item 1"); } pulse(kBtnDown); }
            else if (ms >= 19500 && ms < 19720) { if (s_step < 22) { s_step = 22; LOGR("selftest7: Opt Open Item 1 (A)"); } pulseA(kAnalogA); }
            else if (ms >= 21400 && s_step == 22) { s_step = 23; LOGR("selftest7: OptSub1 F5 (screen='%s')", gs.screen_name.c_str()); ReadCurrentScreen(); }
            else if (ms >= 22200 && ms < 22400) { if (s_step < 24) { s_step = 24; LOGR("selftest7: OptSub1 Right 1"); } pulse(kBtnRight); }
            else if (ms >= 23000 && ms < 23200) { if (s_step < 25) { s_step = 25; LOGR("selftest7: OptSub1 Left 1"); } pulse(kBtnLeft); }
            else if (ms >= 23800 && ms < 24000) { if (s_step < 26) { s_step = 26; LOGR("selftest7: OptSub1 Down 1"); } pulse(kBtnDown); }
            else if (ms >= 24600 && ms < 24800) { if (s_step < 27) { s_step = 27; LOGR("selftest7: OptSub1 Right 2"); } pulse(kBtnRight); }
            else if (ms >= 25400 && ms < 25620) { if (s_step < 28) { s_step = 28; LOGR("selftest7: OptSub1 B (back)"); } pulseA(kAnalogB); }
            // Submenu 2
            else if (ms >= 27000 && ms < 27200) { if (s_step < 29) { s_step = 29; LOGR("selftest7: Opt Down -> Item 2"); } pulse(kBtnDown); }
            else if (ms >= 27900 && ms < 28120) { if (s_step < 30) { s_step = 30; LOGR("selftest7: Opt Open Item 2 (A)"); } pulseA(kAnalogA); }
            else if (ms >= 29800 && s_step == 30) { s_step = 31; LOGR("selftest7: OptSub2 F5 (screen='%s')", gs.screen_name.c_str()); ReadCurrentScreen(); }
            else if (ms >= 30600 && ms < 30800) { if (s_step < 32) { s_step = 32; LOGR("selftest7: OptSub2 Down 1"); } pulse(kBtnDown); }
            else if (ms >= 31400 && ms < 31600) { if (s_step < 33) { s_step = 33; LOGR("selftest7: OptSub2 Right 1"); } pulse(kBtnRight); }
            else if (ms >= 32200 && ms < 32400) { if (s_step < 34) { s_step = 34; LOGR("selftest7: OptSub2 Left 1"); } pulse(kBtnLeft); }
            else if (ms >= 33200) { next_phase(4, "Return to Main Menu for Game Modes"); }
        } else if (s_phase == 4) {
            if (gs.screen_name == "Main Menu") {
                next_phase(5, "Branch B: Game Modes -> Mini-Games & HR Showdown");
            } else {
                int64_t ms = ms_since(s_phase_start);
                int slot = int(ms / 1300);
                if (slot >= s_b_tries && s_b_tries < 6) {
                    s_b_tries = slot + 1;
                    LOGR("selftest7: Back B try %d (screen='%s')", s_b_tries, gs.screen_name.c_str());
                }
                if (slot < 6 && (ms % 1300) < 220) pulseA(kAnalogB);
                else if (slot >= 7) { next_phase(5, "Branch B: Game Modes (timeout)"); }
            }
        } else if (s_phase == 5) {
            // Game Modes (MM idx 1) -> Mini Games (GM idx 4) -> B -> Home Run Showdown (GM idx 5)
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 800 && ms < 1000) { if (s_step < 1) { s_step = 1; LOGR("selftest7: MM Down -> Game Modes"); } pulse(kBtnDown); }
            else if (ms >= 1700 && ms < 1920) { if (s_step < 2) { s_step = 2; LOGR("selftest7: Open Game Modes (A)"); } pulseA(kAnalogA); }
            else if (ms >= 3400 && ms < 3600) { if (s_step < 3) { s_step = 3; LOGR("selftest7: GM Down 1"); } pulse(kBtnDown); }
            else if (ms >= 4200 && ms < 4400) { if (s_step < 4) { s_step = 4; LOGR("selftest7: GM Down 2"); } pulse(kBtnDown); }
            else if (ms >= 5000 && ms < 5200) { if (s_step < 5) { s_step = 5; LOGR("selftest7: GM Down 3"); } pulse(kBtnDown); }
            else if (ms >= 5800 && ms < 6000) { if (s_step < 6) { s_step = 6; LOGR("selftest7: GM Down 4 -> Mini Games"); } pulse(kBtnDown); }
            else if (ms >= 6700 && ms < 6920) { if (s_step < 7) { s_step = 7; LOGR("selftest7: Open Mini Games (A)"); } pulseA(kAnalogA); }
            else if (ms >= 8800 && s_step == 7) { s_step = 8; LOGR("selftest7: MiniGames F5 (screen='%s')", gs.screen_name.c_str()); ReadCurrentScreen(); }
            else if (ms >= 9600 && ms < 9800) { if (s_step < 9) { s_step = 9; LOGR("selftest7: MiniGames Down 1"); } pulse(kBtnDown); }
            else if (ms >= 10400 && ms < 10600) { if (s_step < 10) { s_step = 10; LOGR("selftest7: MiniGames Up 1"); } pulse(kBtnUp); }
            else if (ms >= 11200 && ms < 11400) { if (s_step < 11) { s_step = 11; LOGR("selftest7: MiniGames Right"); } pulse(kBtnRight); }
            else if (ms >= 12000 && ms < 12220) { if (s_step < 12) { s_step = 12; LOGR("selftest7: MiniGames B (back)"); } pulseA(kAnalogB); }
            else if (ms >= 13800 && ms < 14000) { if (s_step < 13) { s_step = 13; LOGR("selftest7: GM Down -> Home Run Showdown"); } pulse(kBtnDown); }
            else if (ms >= 14700 && ms < 14920) { if (s_step < 14) { s_step = 14; LOGR("selftest7: Open HR Showdown (A)"); } pulseA(kAnalogA); }
            else if (ms >= 16800 && s_step == 14) { s_step = 15; LOGR("selftest7: HRShowdown F5 (screen='%s')", gs.screen_name.c_str()); ReadCurrentScreen(); }
            else if (ms >= 17600 && ms < 17800) { if (s_step < 16) { s_step = 16; LOGR("selftest7: HRShowdown Left"); } pulse(kBtnLeft); }
            else if (ms >= 18400 && ms < 18600) { if (s_step < 17) { s_step = 17; LOGR("selftest7: HRShowdown Right"); } pulse(kBtnRight); }
            else if (ms >= 19200 && ms < 19400) { if (s_step < 18) { s_step = 18; LOGR("selftest7: HRShowdown Down"); } pulse(kBtnDown); }
            else if (ms >= 20200 && s_step == 18) { s_step = 19; LOGR("selftest7: DONE"); }
        }
    } else if (s_selftest == 4 || s_selftest == 5) {
        // Automated Franchise walkthrough:
        //   MVP05_SELFTEST=4 -> Dynasty Mode (Game Modes -> Dynasty Mode -> Setup -> Team Select -> Hub)
        //   MVP05_SELFTEST=5 -> Owner Mode (Game Modes -> Owner Mode -> Setup -> Team Select -> Owner's Box)
        static auto s_phase_start = std::chrono::steady_clock::time_point{};
        static auto s_last_pulse = std::chrono::steady_clock::time_point{};
        static auto s_last_screen_t = std::chrono::steady_clock::time_point{};
        static int s_phase = 0;
        static int s_step = 0;
        static std::string s_last_screen;
        static int s_mode_nav = 0;
        const bool owner_mode = (s_selftest == 5);
        auto tnow = std::chrono::steady_clock::now();
        auto pulse = [&](uint16_t btn) { pad.buttons |= btn; };
        auto pulseA = [&](int idx) { pad.analog[idx] = 255; };
        auto ms_since = [&](std::chrono::steady_clock::time_point t) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(tnow - t).count();
        };

        GameSnapshot gs = GetGameSnapshot();
        if (!gs.screen_name.empty() && gs.screen_name != s_last_screen) {
            s_last_screen = gs.screen_name;
            s_last_screen_t = tnow;
            LOGR("selftest%d: screen '%s' (phase=%d legend='%s')", s_selftest, gs.screen_name.c_str(), s_phase, gs.button_legend.c_str());
        }

        if (s_phase == 0) {
            if (!gs.screen_name.empty()) { s_phase_start = tnow; s_last_pulse = tnow; s_phase = (gs.screen_name == "Title Screen") ? 1 : 2; }
            else {
                int64_t mod = std::chrono::duration_cast<std::chrono::milliseconds>(tnow.time_since_epoch()).count() % 2000;
                if (mod < 200) pulse(kBtnStart);
            }
        } else if (s_phase == 1) {
            if (!gs.screen_name.empty() && gs.screen_name != "Title Screen") { s_phase = 2; s_phase_start = tnow; s_step = 0; }
            else {
                int64_t slot = ms_since(s_last_pulse);
                if (slot < 220) pulse(kBtnStart);
                else if (slot >= 1200 && slot < 1420) pulseA(kAnalogA);
                else if (slot >= 2400) s_last_pulse = tnow;
            }
        } else if (s_phase == 2) {
            // Dismiss Profile popup -> Main Menu -> Down to Game Modes -> Open Game Modes
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 3500 && ms < 3700) { if (s_step < 1) { s_step = 1; LOGR("selftest%d: Popup Down (No)", s_selftest); } pulse(kBtnDown); }
            else if (ms >= 4400 && ms < 4620) { if (s_step < 2) { s_step = 2; LOGR("selftest%d: Popup A (No)", s_selftest); } pulseA(kAnalogA); }
            else if (ms >= 5600 && ms < 5800) { if (s_step < 3) { s_step = 3; LOGR("selftest%d: Main Menu Down (Game Modes)", s_selftest); } pulse(kBtnDown); }
            else if (ms >= 6600 && ms < 6820) { if (s_step < 4) { s_step = 4; LOGR("selftest%d: Open Game Modes (A)", s_selftest); } pulseA(kAnalogA); }
            else if (ms >= 8200) {
                s_phase = 3;
                s_phase_start = tnow;
                s_step = 0;
            }
        } else if (s_phase == 3) {
            // Game Modes: Exhibition=row 0, Dynasty Mode=row 1, Owner Mode=row 2
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 600 && ms < 780) { if (s_step < 1) { s_step = 1; LOGR("selftest%d: Game Modes Down 1 (Dynasty)", s_selftest); } pulse(kBtnDown); }
            else if (owner_mode && ms >= 1500 && ms < 1680) { if (s_step < 2) { s_step = 2; LOGR("selftest%d: Game Modes Down 2 (Owner)", s_selftest); } pulse(kBtnDown); }
            else if (ms >= 2500 && ms < 2720) { if (s_step < 3) { s_step = 3; LOGR("selftest%d: Enter %s (A)", s_selftest, owner_mode ? "Owner Mode" : "Dynasty Mode"); } pulseA(kAnalogA); }
            else if (ms >= 4200) {
                s_phase = 4;
                s_phase_start = tnow;
                s_last_screen_t = tnow;
                s_step = 0;
                s_mode_nav = 0;
            }
        } else if (s_phase == 4) {
            // Walk ALL the way through:
            //   Fnewload (New) -> Fsplashb (Intro) -> Options (Right/Left/Accept) -> Team Select -> Confirm -> Franchise/Owner Hub!
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 500 && ms < 720) { if (s_step < 1) { s_step = 1; LOGR("selftest%d: Fnewload -> New (A)", s_selftest); } pulseA(kAnalogA); }
            else if (ms >= 2400 && ms < 2620) { if (s_step < 2) { s_step = 2; LOGR("selftest%d: Fsplashb -> Options (A)", s_selftest); } pulseA(kAnalogA); }
            else if (ms >= 4600 && s_step == 2) { s_step = 3; LOGR("selftest%d: Franchise Options F5", s_selftest); ReadCurrentScreen(); }
            else if (ms >= 5600 && ms < 5780) { if (s_step < 4) { s_step = 4; LOGR("selftest%d: Options Down (row 2)", s_selftest); } pulse(kBtnDown); }
            else if (ms >= 6500 && ms < 6680) { if (s_step < 5) { s_step = 5; LOGR("selftest%d: Options Right", s_selftest); } pulse(kBtnRight); }
            else if (ms >= 7400 && ms < 7580) { if (s_step < 6) { s_step = 6; LOGR("selftest%d: Options Left", s_selftest); } pulse(kBtnLeft); }
            else if (ms >= 8400 && ms < 8650) { if (s_step < 7) { s_step = 7; LOGR("selftest%d: Options Accept (Start)", s_selftest); } pulse(kBtnStart); }
            else if (ms >= 10600 && ms < 10850) { if (s_step < 8) { s_step = 8; LOGR("selftest%d: Advance / Team Select (A)", s_selftest); } pulseA(kAnalogA); }
            else if (ms >= 12600 && ms < 12850) { if (s_step < 9) { s_step = 9; LOGR("selftest%d: Confirm Team (Start)", s_selftest); } pulse(kBtnStart); }
            else if (ms >= 14600 && ms < 14850) { if (s_step < 10) { s_step = 10; LOGR("selftest%d: Confirm Popup (A)", s_selftest); } pulseA(kAnalogA); }
            else if (ms >= 17000) {
                // We are now directly inside Franchise Hub (FMGRDECISION)! Sweep ALL 10 Hub items!
                int64_t hm = ms - 17000;
                if (hm >= 400 && s_mode_nav == 0) { s_mode_nav = 1; LOGR("selftest%d: Hub F5 (screen='%s')", s_selftest, gs.screen_name.c_str()); ReadCurrentScreen(); }
                else if (hm >= 1400 && hm < 1580) { if (s_mode_nav < 2) { s_mode_nav = 2; LOGR("selftest%d: Hub Down 1", s_selftest); } pulse(kBtnDown); }
                else if (hm >= 2300 && hm < 2480) { if (s_mode_nav < 3) { s_mode_nav = 3; LOGR("selftest%d: Hub Down 2", s_selftest); } pulse(kBtnDown); }
                else if (hm >= 3200 && hm < 3380) { if (s_mode_nav < 4) { s_mode_nav = 4; LOGR("selftest%d: Hub Down 3", s_selftest); } pulse(kBtnDown); }
                else if (hm >= 4100 && hm < 4280) { if (s_mode_nav < 5) { s_mode_nav = 5; LOGR("selftest%d: Hub Down 4", s_selftest); } pulse(kBtnDown); }
                else if (hm >= 5000 && hm < 5180) { if (s_mode_nav < 6) { s_mode_nav = 6; LOGR("selftest%d: Hub Down 5", s_selftest); } pulse(kBtnDown); }
                else if (hm >= 5900 && hm < 6080) { if (s_mode_nav < 7) { s_mode_nav = 7; LOGR("selftest%d: Hub Down 6", s_selftest); } pulse(kBtnDown); }
                else if (hm >= 6800 && hm < 6980) { if (s_mode_nav < 8) { s_mode_nav = 8; LOGR("selftest%d: Hub Down 7", s_selftest); } pulse(kBtnDown); }
                else if (hm >= 7700 && hm < 7880) { if (s_mode_nav < 9) { s_mode_nav = 9; LOGR("selftest%d: Hub Down 8", s_selftest); } pulse(kBtnDown); }
                else if (hm >= 8600 && hm < 8780) { if (s_mode_nav < 10) { s_mode_nav = 10; LOGR("selftest%d: Hub Down 9", s_selftest); } pulse(kBtnDown); }
                else if (hm >= 9600 && hm < 9820) { if (s_mode_nav < 11) { s_mode_nav = 11; LOGR("selftest%d: Hub Open Item 10/9 (A)", s_selftest); } pulseA(kAnalogA); }
                else if (hm >= 11600 && s_mode_nav == 11) { s_mode_nav = 12; LOGR("selftest%d: Hub Submenu F5 (screen='%s')", s_selftest, gs.screen_name.c_str()); ReadCurrentScreen(); }
                else if (hm >= 12600 && hm < 12780) { if (s_mode_nav < 13) { s_mode_nav = 13; LOGR("selftest%d: Submenu Down", s_selftest); } pulse(kBtnDown); }
                else if (hm >= 13500 && hm < 13680) { if (s_mode_nav < 14) { s_mode_nav = 14; LOGR("selftest%d: Submenu Right", s_selftest); } pulse(kBtnRight); }
                else if (hm >= 14500 && hm < 14720) { if (s_mode_nav < 15) { s_mode_nav = 15; LOGR("selftest%d: Submenu B (back)", s_selftest); } pulseA(kAnalogB); }
                else if (hm >= 16100 && s_mode_nav == 15) { s_mode_nav = 16; LOGR("selftest%d: DONE", s_selftest); }
            }
        }
    } else if (s_selftest == 3) {
        // Automated Options & Left/Right slider/value verification (MVP05_SELFTEST=3):
        // Title -> dismiss Profile popup -> Main Menu -> My MVP (3) -> MVP Options -> Gameplay Options -> Right/Left!
        static auto s_phase_start = std::chrono::steady_clock::time_point{};
        static auto s_last_pulse = std::chrono::steady_clock::time_point{};
        static int s_phase = 0;
        static int s_step = 0;
        auto tnow = std::chrono::steady_clock::now();
        auto pulse = [&](uint16_t btn) { pad.buttons |= btn; };
        auto pulseA = [&](int idx) { pad.analog[idx] = 255; };
        auto ms_since = [&](std::chrono::steady_clock::time_point t) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(tnow - t).count();
        };
        GameSnapshot gs = GetGameSnapshot();
        if (s_phase == 0) {
            if (!gs.screen_name.empty()) { s_phase_start = tnow; s_last_pulse = tnow; s_phase = (gs.screen_name == "Title Screen") ? 1 : 2; }
            else {
                int64_t mod = std::chrono::duration_cast<std::chrono::milliseconds>(tnow.time_since_epoch()).count() % 2000;
                if (mod < 200) pulse(kBtnStart);
            }
        } else if (s_phase == 1) {
            if (!gs.screen_name.empty() && gs.screen_name != "Title Screen") { s_phase = 2; s_phase_start = tnow; s_step = 0; }
            else {
                int64_t slot = ms_since(s_last_pulse);
                if (slot < 220) pulse(kBtnStart);
                else if (slot >= 1200 && slot < 1420) pulseA(kAnalogA);
                else if (slot >= 2400) s_last_pulse = tnow;
            }
        } else if (s_phase == 2) {
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 3500 && ms < 3700) { if (s_step < 1) { s_step = 1; LOGR("selftest3: Popup Down (No)"); } pulse(kBtnDown); }
            else if (ms >= 4400 && ms < 4620) { if (s_step < 2) { s_step = 2; LOGR("selftest3: Popup A (No)"); } pulseA(kAnalogA); }
            else if (ms >= 5600 && ms < 5800) { if (s_step < 3) { s_step = 3; LOGR("selftest3: Main Menu Down (Game Modes)"); } pulse(kBtnDown); }
            else if (ms >= 6500 && ms < 6700) { if (s_step < 4) { s_step = 4; LOGR("selftest3: Main Menu Down (My MVP)"); } pulse(kBtnDown); }
            else if (ms >= 7400 && ms < 7620) { if (s_step < 5) { s_step = 5; LOGR("selftest3: Open My MVP (A)"); } pulseA(kAnalogA); }
            else if (ms >= 8800 && ms < 9000) { if (s_step < 6) { s_step = 6; LOGR("selftest3: My MVP Down 1"); } pulse(kBtnDown); }
            else if (ms >= 9700 && ms < 9900) { if (s_step < 7) { s_step = 7; LOGR("selftest3: My MVP Down 2"); } pulse(kBtnDown); }
            else if (ms >= 10600 && ms < 10820) { if (s_step < 8) { s_step = 8; LOGR("selftest3: My MVP Open (A)"); } pulseA(kAnalogA); }
            else if (ms >= 12200 && s_step == 8) { s_step = 9; LOGR("selftest3: Options F5"); ReadCurrentScreen(); }
            else if (ms >= 13200 && ms < 13400) { if (s_step < 10) { s_step = 10; LOGR("selftest3: Options Down 1"); } pulse(kBtnDown); }
            else if (ms >= 14200 && ms < 14400) { if (s_step < 11) { s_step = 11; LOGR("selftest3: Options Right"); } pulse(kBtnRight); }
            else if (ms >= 15200 && ms < 15400) { if (s_step < 12) { s_step = 12; LOGR("selftest3: Options Left"); } pulse(kBtnLeft); }
            else if (ms >= 16200 && ms < 16400) { if (s_step < 13) { s_step = 13; LOGR("selftest3: Options Down 2"); } pulse(kBtnDown); }
            else if (ms >= 17200 && ms < 17400) { if (s_step < 14) { s_step = 14; LOGR("selftest3: Options Right 2"); } pulse(kBtnRight); }
            else if (ms >= 18200 && ms < 18420) { if (s_step < 15) { s_step = 15; LOGR("selftest3: Options B"); } pulseA(kAnalogB); }
            else if (ms >= 19800 && s_step == 15) { s_step = 16; LOGR("selftest3: DONE"); }
        }
    } else if (s_selftest == 2) {
        // Automated end-to-end PRE-GAME + LIVE GAME + IN-GAME PAUSE MENU walkthrough (MVP05_SELFTEST=2)
        static auto s_phase_start = std::chrono::steady_clock::time_point{};
        static auto s_last_pulse = std::chrono::steady_clock::time_point{};
        static auto s_last_screen_time = std::chrono::steady_clock::time_point{};
        static int s_phase = 0;
        static int s_step = 0;
        static std::string s_last_screen;
        static int s_pregame_navs = 0;
        auto tnow = std::chrono::steady_clock::now();
        auto pulse = [&](uint16_t btn) { pad.buttons |= btn; };
        auto pulseA = [&](int idx) { pad.analog[idx] = 255; };
        auto ms_since = [&](std::chrono::steady_clock::time_point t) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(tnow - t).count();
        };

        GameSnapshot gs = GetGameSnapshot();
        if (!gs.screen_name.empty() && gs.screen_name != s_last_screen) {
            s_last_screen = gs.screen_name;
            s_last_screen_time = tnow;
            s_pregame_navs = 0;
            LOGR("selftest2: screen '%s' (phase=%d in_game=%d menu_open=%d legend='%s')",
                 gs.screen_name.c_str(), s_phase, gs.in_game ? 1 : 0, gs.menu_open ? 1 : 0,
                 gs.button_legend.c_str());
        }

        if (s_phase == 0) {
            // Skip startup movies
            if (!gs.screen_name.empty()) {
                s_phase_start = tnow;
                s_last_pulse = tnow;
                s_phase = (gs.screen_name == "Title Screen") ? 1 : 2;
            } else {
                int64_t mod = std::chrono::duration_cast<std::chrono::milliseconds>(tnow.time_since_epoch()).count() % 2000;
                if (mod < 200) pulse(kBtnStart);
            }
        } else if (s_phase == 1) {
            // Advance past Title Screen
            if (!gs.screen_name.empty() && gs.screen_name != "Title Screen") {
                s_phase = 2;
                s_phase_start = tnow;
                s_step = 0;
            } else {
                int64_t slot = ms_since(s_last_pulse);
                if (slot < 220) pulse(kBtnStart);
                else if (slot >= 1200 && slot < 1420) pulseA(kAnalogA);
                else if (slot >= 2400) s_last_pulse = tnow;
            }
        } else if (s_phase == 2) {
            // Dismiss User Profile popup (Down -> No -> A), then press A on Play Now!
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 3500 && ms < 3700) { if (s_step < 1) { s_step = 1; LOGR("selftest2: Popup Down (No)"); } pulse(kBtnDown); }
            else if (ms >= 4400 && ms < 4620) { if (s_step < 2) { s_step = 2; LOGR("selftest2: Popup A (No)"); } pulseA(kAnalogA); }
            else if (ms >= 5800 && ms < 6020) { if (s_step < 3) { s_step = 3; LOGR("selftest2: Main Menu A (Play Now)"); } pulseA(kAnalogA); }
            else if (ms >= 7200) {
                s_phase = 3;
                s_phase_start = tnow;
                s_last_screen_time = tnow;
                s_step = 0;
                s_pregame_navs = 0;
            }
        } else if (s_phase == 3) {
            // Walk through EVERY pre-game screen (Controller/Team/Uniform/Stadium/Pitcher/Lineup),
            // testing Left/Right/Down/Up on each screen, then advancing until live gameplay starts!
            if (gs.in_game && !gs.menu_open) {
                LOGR("selftest2: LIVE GAMEPLAY DETECTED! (away=%d home=%d inning=%d)", gs.away_score, gs.home_score, gs.inning);
                s_phase = 4;
                s_phase_start = tnow;
                s_step = 0;
            } else {
                int64_t sm = ms_since(s_last_screen_time);
                if (gs.screen_name == "Team Select") {
                    if (s_pregame_navs == 0 && sm >= 1400) { s_pregame_navs = 1; LOGR("selftest2: Team Select Left (Center CPU vs CPU)"); }
                    else if (s_pregame_navs == 1 && sm >= 2300) { s_pregame_navs = 2; LOGR("selftest2: Team Select Left (Away Player vs CPU)"); }
                    else if (s_pregame_navs == 2 && sm >= 3200) { s_pregame_navs = 3; LOGR("selftest2: Team Select Down (Away team)"); }
                    else if (s_pregame_navs == 3 && sm >= 4100) { s_pregame_navs = 4; LOGR("selftest2: Team Select Right (Center CPU vs CPU)"); }
                    else if (s_pregame_navs == 4 && sm >= 5000) { s_pregame_navs = 5; LOGR("selftest2: Team Select Right (Home Player vs CPU)"); }
                    else if (s_pregame_navs == 5 && sm >= 5900) { s_pregame_navs = 6; LOGR("selftest2: Team Select Down (Home team)"); }
                    else if (s_pregame_navs == 6 && sm >= 6800) { s_pregame_navs = 7; LOGR("selftest2: Team Select A (Home Uniform Select)"); }
                    else if (s_pregame_navs == 7 && sm >= 7900) { s_pregame_navs = 8; LOGR("selftest2: Uniform Select Down"); }
                    else if (s_pregame_navs == 8 && sm >= 8900) { s_pregame_navs = 9; LOGR("selftest2: Uniform Select B (Back to Team Select)"); }
                    else if (s_pregame_navs == 9 && sm >= 9900) { s_pregame_navs = 10; LOGR("selftest2: Team Select F5"); ReadCurrentScreen(); }
                    else if (s_pregame_navs == 10 && sm >= 10800) { s_pregame_navs = 11; LOGR("selftest2: Team Select Advance Start"); }
                    else if (s_pregame_navs == 11 && sm >= 12600) { s_pregame_navs = 10; s_last_screen_time = tnow - std::chrono::milliseconds(10600); }

                    if (sm >= 1400 && sm < 1600) pulse(kBtnLeft);
                    else if (sm >= 2300 && sm < 2500) pulse(kBtnLeft);
                    else if (sm >= 3200 && sm < 3400) pulse(kBtnDown);
                    else if (sm >= 4100 && sm < 4300) pulse(kBtnRight);
                    else if (sm >= 5000 && sm < 5200) pulse(kBtnRight);
                    else if (sm >= 5900 && sm < 6100) pulse(kBtnDown);
                    else if (sm >= 6800 && sm < 7020) pulseA(kAnalogA);
                    else if (sm >= 7900 && sm < 8100) pulse(kBtnDown);
                    else if (sm >= 8900 && sm < 9120) pulseA(kAnalogB);
                    else if (sm >= 10800 && sm < 11040) pulse(kBtnStart);
                } else {
                    if (s_pregame_navs == 0 && sm >= 1400) { s_pregame_navs = 1; LOGR("selftest2: pregame[%s] Left", gs.screen_name.c_str()); }
                    else if (s_pregame_navs == 1 && sm >= 2100) { s_pregame_navs = 2; LOGR("selftest2: pregame[%s] Right", gs.screen_name.c_str()); }
                    else if (s_pregame_navs == 2 && sm >= 2800) { s_pregame_navs = 3; LOGR("selftest2: pregame[%s] Down", gs.screen_name.c_str()); }
                    else if (s_pregame_navs == 3 && sm >= 3500) { s_pregame_navs = 4; LOGR("selftest2: pregame[%s] Up", gs.screen_name.c_str()); }
                    else if (s_pregame_navs == 4 && sm >= 4200) { s_pregame_navs = 5; LOGR("selftest2: pregame[%s] F5", gs.screen_name.c_str()); ReadCurrentScreen(); }
                    else if (s_pregame_navs == 5 && sm >= 5000) { s_pregame_navs = 6; LOGR("selftest2: pregame[%s] Advance A", gs.screen_name.c_str()); }
                    else if (s_pregame_navs == 6 && sm >= 6200) { s_pregame_navs = 7; LOGR("selftest2: pregame[%s] Advance Start", gs.screen_name.c_str()); }
                    else if (s_pregame_navs == 7 && sm >= 7800) { s_pregame_navs = 5; s_last_screen_time = tnow - std::chrono::milliseconds(4600); }

                    if (sm >= 1400 && sm < 1600) pulse(kBtnLeft);
                    else if (sm >= 2100 && sm < 2300) pulse(kBtnRight);
                    else if (sm >= 2800 && sm < 3000) pulse(kBtnDown);
                    else if (sm >= 3500 && sm < 3700) pulse(kBtnUp);
                    else if (sm >= 5000 && sm < 5240) pulseA(kAnalogA);
                    else if (sm >= 6200 && sm < 6440) pulse(kBtnStart);
                }
            }
        } else if (s_phase == 4) {
            // In live gameplay: test F5 summary, wait briefly, then open Pause Menu!
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 3500 && s_step == 0) { s_step = 1; LOGR("selftest2: Live Gameplay F5"); ReadCurrentScreen(); }
            if (ms >= 5000 && ms < 5250) { if (s_step < 2) { s_step = 2; LOGR("selftest2: Open Pause Menu (Start)"); } pulse(kBtnStart); }
            if (ms >= 6800) {
                s_phase = 5;
                s_phase_start = tnow;
                s_step = 0;
            }
        } else if (s_phase == 5) {
            // Inside In-Game Pause Menu (starts on Box Score row 4):
            // Down -> Select Controller (row 5) -> open INGAMECTRLRMENU (Left/Right/Left/F5/B) ->
            // Up -> Box Score (row 4) -> open Box Score (F5/Right/B) -> Resume (Start)
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 500 && s_step == 0) { s_step = 1; LOGR("selftest2: Pause Menu F5 (menu_open=%d)", gs.menu_open ? 1 : 0); ReadCurrentScreen(); }
            else if (ms >= 1500 && ms < 1680) { if (s_step < 2) { s_step = 2; LOGR("selftest2: Pause Down -> Select Controller"); } pulse(kBtnDown); }
            else if (ms >= 2300 && ms < 2520) { if (s_step < 3) { s_step = 3; LOGR("selftest2: Open Select Controller (A)"); } pulseA(kAnalogA); }
            else if (ms >= 4200 && s_step == 3) { s_step = 4; LOGR("selftest2: Select Controller F5 (screen='%s')", gs.screen_name.c_str()); ReadCurrentScreen(); }
            else if (ms >= 5000 && ms < 5200) { if (s_step < 5) { s_step = 5; LOGR("selftest2: Ctrlr Left"); } pulse(kBtnLeft); }
            else if (ms >= 5900 && ms < 6100) { if (s_step < 6) { s_step = 6; LOGR("selftest2: Ctrlr Right"); } pulse(kBtnRight); }
            else if (ms >= 6800 && ms < 7000) { if (s_step < 7) { s_step = 7; LOGR("selftest2: Ctrlr Left 2"); } pulse(kBtnLeft); }
            else if (ms >= 7600 && ms < 7820) { if (s_step < 8) { s_step = 8; LOGR("selftest2: Ctrlr B (back)"); } pulseA(kAnalogB); }
            else if (ms >= 9400 && ms < 9600) { if (s_step < 9) { s_step = 9; LOGR("selftest2: Pause Up -> Box Score"); } pulse(kBtnUp); }
            else if (ms >= 10300 && ms < 10520) { if (s_step < 10) { s_step = 10; LOGR("selftest2: Open Box Score (A)"); } pulseA(kAnalogA); }
            else if (ms >= 12200 && s_step == 10) { s_step = 11; LOGR("selftest2: Box Score F5"); ReadCurrentScreen(); }
            else if (ms >= 13000 && ms < 13180) { if (s_step < 12) { s_step = 12; LOGR("selftest2: Box Score Right"); } pulse(kBtnRight); }
            else if (ms >= 13800 && ms < 14020) { if (s_step < 13) { s_step = 13; LOGR("selftest2: Box Score B (back)"); } pulseA(kAnalogB); }
            else if (ms >= 15400 && ms < 15650) { if (s_step < 14) { s_step = 14; LOGR("selftest2: Resume Game (Start)"); } pulse(kBtnStart); }
            else if (ms >= 17200 && s_step == 14) { s_step = 15; LOGR("selftest2: After Resume F5 (in_game=%d menu_open=%d)", gs.in_game ? 1 : 0, gs.menu_open ? 1 : 0); ReadCurrentScreen(); }
            else if (ms >= 18200 && s_step == 15) { s_step = 16; LOGR("selftest2: DONE"); }
        }
    } else if (s_selftest == 1) {
        static auto s_phase_start = std::chrono::steady_clock::time_point{};
        static int s_phase = 0;
        static int s_step = 0;
        static std::string s_last_screen;
        static auto s_last_title_pulse = std::chrono::steady_clock::time_point{};
        auto tnow = std::chrono::steady_clock::now();
        auto pulse = [&](uint16_t btn) { pad.buttons |= btn; };
        auto pulseA = [&](int idx) { pad.analog[idx] = 255; };
        auto ms_since = [&](std::chrono::steady_clock::time_point t) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(tnow - t).count();
        };

        GameSnapshot gs = GetGameSnapshot();
        if (!gs.screen_name.empty() && gs.screen_name != s_last_screen) {
            s_last_screen = gs.screen_name;
            LOGR("selftest: entered screen '%s' (phase=%d)", gs.screen_name.c_str(), s_phase);
        }

        if (s_phase == 0) {
            if (!gs.screen_name.empty()) {
                s_phase_start = tnow;
                s_last_title_pulse = tnow;
                s_phase = (gs.screen_name == "Title Screen") ? 1 : 2;
                LOGR("selftest: first screen '%s' -> phase %d", gs.screen_name.c_str(), s_phase);
            } else {
                int64_t mod = std::chrono::duration_cast<std::chrono::milliseconds>(tnow.time_since_epoch()).count() % 2000;
                if (mod < 200) pulse(kBtnStart);
            }
        } else if (s_phase == 1) {
            // Advance past Title Screen (or confirm any profile/save dialog) into Main Menu
            int64_t elapsed = ms_since(s_phase_start);
            if (!gs.screen_name.empty() && gs.screen_name != "Title Screen") {
                LOGR("selftest: left Title Screen -> '%s' after %lld ms", gs.screen_name.c_str(), (long long)elapsed);
                s_phase = 2;
                s_phase_start = tnow;
                s_step = 0;
            } else if (elapsed > 20000) {
                LOGR("selftest: timed out on Title Screen after %lld ms, running queue/mode tests", (long long)elapsed);
                s_phase = 3;
                s_phase_start = tnow;
                s_step = 0;
            } else {
                int64_t slot = ms_since(s_last_title_pulse);
                if (slot < 220) pulse(kBtnStart);
                else if (slot >= 1200 && slot < 1420) pulseA(kAnalogA);
                else if (slot >= 2400) s_last_title_pulse = tnow;
            }
        } else if (s_phase == 2) {
            // Wait for HDD check + User Profile popup, test popup Down/Up, dismiss to Main Menu,
            // and navigate Main Menu (Down, Down, Down, Up)
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 3500 && ms < 3700) { if (s_step < 1) { s_step = 1; LOGR("selftest: Popup Down (No)"); } pulse(kBtnDown); }
            else if (ms >= 4500 && ms < 4700) { if (s_step < 2) { s_step = 2; LOGR("selftest: Popup Up (Yes)"); } pulse(kBtnUp); }
            else if (ms >= 5500 && ms < 5700) { if (s_step < 3) { s_step = 3; LOGR("selftest: Popup Down (No again)"); } pulse(kBtnDown); }
            else if (ms >= 6500 && ms < 6720) { if (s_step < 4) { s_step = 4; LOGR("selftest: Confirm No -> Main Menu"); } pulseA(kAnalogA); }
            else if (ms >= 8200 && ms < 8400) { if (s_step < 5) { s_step = 5; LOGR("selftest: Main Menu Down 1"); } pulse(kBtnDown); }
            else if (ms >= 9400 && ms < 9600) { if (s_step < 6) { s_step = 6; LOGR("selftest: Main Menu Down 2"); } pulse(kBtnDown); }
            else if (ms >= 10600 && ms < 10800) { if (s_step < 7) { s_step = 7; LOGR("selftest: Main Menu Down 3"); } pulse(kBtnDown); }
            else if (ms >= 11800 && ms < 12000) { if (s_step < 8) { s_step = 8; LOGR("selftest: Main Menu Up 1"); } pulse(kBtnUp); }
            else if (ms >= 13000 && ms < 13200) { if (s_step < 9) { s_step = 9; LOGR("selftest: Main Menu Up 2"); } pulse(kBtnUp); }
            else if (ms >= 14400) {
                s_phase = 3;
                s_phase_start = tnow;
                s_step = 0;
            }
        } else if (s_phase == 3) {
            // Test all speech/history/notification queues, help, cues, and Controller Accessibility Mode
            int64_t ms = ms_since(s_phase_start);
            if (ms >= 400 && s_step == 0) { s_step = 1; LOGR("selftest: F5"); ReadCurrentScreen(); }
            else if (ms >= 1400 && s_step == 1) { s_step = 2; LOGR("selftest: F1"); RepeatLastSpeech(); }
            else if (ms >= 2200 && s_step == 2) { s_step = 3; LOGR("selftest: F3 #1"); HistoryPrev(); }
            else if (ms >= 3000 && s_step == 3) { s_step = 4; LOGR("selftest: F3 #2"); HistoryPrev(); }
            else if (ms >= 3800 && s_step == 4) { s_step = 5; LOGR("selftest: Shift+F3"); HistoryNext(); }
            else if (ms >= 4600 && s_step == 5) { s_step = 6; LOGR("selftest: Notification #1"); SpeakNotification("Self test notification one.", true); }
            else if (ms >= 5400 && s_step == 6) { s_step = 7; LOGR("selftest: Notification #2"); SpeakNotification("Self test notification two.", true); }
            else if (ms >= 6200 && s_step == 7) { s_step = 8; LOGR("selftest: F6"); RepeatNotification(); }
            else if (ms >= 7000 && s_step == 8) { s_step = 9; LOGR("selftest: Shift+F6"); NotificationPrev(); }
            else if (ms >= 7800 && s_step == 9) { s_step = 10; LOGR("selftest: F12"); ReadContextHelp(); }
            else if (ms >= 8800 && s_step == 10) { s_step = 11; LOGR("selftest: Shift+F10 cue test"); PlayCueSelfTest(); }
            else if (ms >= 13000 && ms < 13700) { if (s_step < 12) { s_step = 12; LOGR("selftest: Hold View (enter Accessibility Mode)"); } pulse(kBtnBack); }
            else if (ms >= 14200 && ms < 14400) { if (s_step < 13) { s_step = 13; LOGR("selftest: Access Mode X (repeat)"); } pulseA(kAnalogX); }
            else if (ms >= 15200 && ms < 15400) { if (s_step < 14) { s_step = 14; LOGR("selftest: Access Mode Menu (settings)"); } pulse(kBtnStart); }
            else if (ms >= 16200 && ms < 16400) { if (s_step < 15) { s_step = 15; LOGR("selftest: Settings Down"); } pulse(kBtnDown); }
            else if (ms >= 17200 && ms < 17400) { if (s_step < 16) { s_step = 16; LOGR("selftest: Settings B (close)"); } pulseA(kAnalogB); }
            else if (ms >= 18200 && ms < 18400) { if (s_step < 17) { s_step = 17; LOGR("selftest: Tap View (exit Accessibility Mode)"); } pulse(kBtnBack); }
            else if (ms >= 19200 && s_step == 17) { s_step = 18; LOGR("selftest: DONE"); }
        }
    }

    // Check directly for View (Back) button hold to toggle Accessibility Mode
    bool view_down = (pad.buttons & kBtnBack) != 0;
    auto now = std::chrono::steady_clock::now();

    if (view_down && !g_view_held_prev) {
        g_view_down_time = now;
        g_view_entered_this_hold = false;
    }

    if (view_down && !g_access_mode.load() && !g_view_entered_this_hold) {
        auto held_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_view_down_time).count();
        if (held_ms >= kHoldViewMs) {
            g_access_mode.store(true);
            g_settings_menu.store(false);
            g_view_entered_this_hold = true;
            PlayModeEnterChime();
            Speak("Accessibility. X repeat, A read screen, Y help, Menu settings, View exits.", true, "mode", true);
        }
    }

    // In Accessibility Mode: consume View tap on release to return to game controls
    if (g_access_mode.load()) {
        if (!view_down && g_view_held_prev && !g_view_entered_this_hold) {
            g_access_mode.store(false);
            g_settings_menu.store(false);
            PlayModeExitChime();
            Speak("Game controls.", true, "mode", true);
            g_view_held_prev = view_down;
            ClearPadState(pad);
            return;
        }
        if (!view_down) g_view_entered_this_hold = false;

        uint16_t pressed = uint16_t(pad.buttons & ~g_prev_buttons);
        bool apressed[8] = {};
        for (int i = 0; i < 8; i++) {
            bool cur = pad.analog[i] >= 128;
            bool prev = g_prev_analog[i] >= 128;
            apressed[i] = cur && !prev;
            g_prev_analog[i] = pad.analog[i];
        }
        g_prev_buttons = pad.buttons;
        g_view_held_prev = view_down;

        HandleAccessibilityButton(pressed, apressed);
        ClearPadState(pad);
        return;
    }

    if (g_batting_flight_active.load(std::memory_order_relaxed)) {
        for (int i = 0; i < 4; i++) {
            if (pad.analog[i] >= 128 && g_prev_analog[i] < 128) {
                g_batting_btn_events.fetch_or(1u << i, std::memory_order_acq_rel);
                if (i == kAnalogA) {
                    float slx = std::clamp(pad.lx / 32767.0f, -1.0f, 1.0f);
                    float sly = std::clamp(pad.ly / 32767.0f, -1.0f, 1.0f);
                    if (std::hypot(slx, sly) >= 0.18f) {
                        g_batting_swing_lx.store(slx, std::memory_order_relaxed);
                        g_batting_swing_ly.store(sly, std::memory_order_relaxed);
                        g_batting_swing_stick_valid.store(true, std::memory_order_release);
                    }
                    LatchAnalogButton(kAnalogA, 16, 650);
                }
            }
        }
    }

    g_prev_buttons = pad.buttons;
    for (int i = 0; i < 8; i++) g_prev_analog[i] = pad.analog[i];
    g_view_held_prev = view_down;
    g_player_lx.store(std::clamp(pad.lx / 32767.0f, -1.0f, 1.0f), std::memory_order_relaxed);
    g_player_ly.store(std::clamp(pad.ly / 32767.0f, -1.0f, 1.0f), std::memory_order_relaxed);

    int64_t now_ms = SteadyNowMs();
    for (int i = 0; i < 6; i++) {
        if (g_latch_frames[i].load(std::memory_order_relaxed) > 0) {
            if (now_ms < g_latch_expire_ms[i].load(std::memory_order_acquire)) {
                pad.analog[i] = 255;
            } else {
                g_latch_frames[i].store(0, std::memory_order_release);
            }
        }
    }

    // Pitch-aiming smoothing and 0–94% strike-zone / 95–100% ball-zone shaping are applied
    // directly inside PitchTarget::Update (sub_0025DDE0) from the raw physical stick.

    // Real strike-zone aiming audio cues are driven by PitchTarget::Update (sub_0025DDE0)
    // in src/game/access_hooks.cpp using the game's actual strike-zone target coordinates.
}

}  // namespace access
