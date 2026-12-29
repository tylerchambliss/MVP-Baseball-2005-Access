#pragma once
#include <cstdint>
#include <string>

namespace input {
struct Pad;
}

namespace access {

// Live game state interface populated by src/game/access_hooks.cpp.
enum class GamePhase : int {
    Unknown = 0,
    Menu,
    Title,
    TeamSelect,
    Options,
    ControllerSetup,
    Pause,
    GameplayPitching,
    GameplayBatting,
    GameplayFielding,
    GameplayBaserunning,
    Cutscene
};

struct GameSnapshot {
    GamePhase phase = GamePhase::Menu;
    std::string screen_name;
    std::string focused_item;
    std::string full_screen_text;
    std::string button_legend;

    bool in_game = false;
    bool menu_open = true;
    int away_score = 0;
    int home_score = 0;
    int inning = 1;
    bool top_inning = true;
    int outs = 0;
    int balls = 0;
    int strikes = 0;
    bool runner_1st = false;
    bool runner_2nd = false;
    bool runner_3rd = false;

    std::string away_team;
    std::string home_team;
    std::string batter_name;
    std::string pitcher_name;
    std::string pitcher_stamina;
    int pitcher_stamina_pct = -1;
    std::string pitch_selected;
    std::string pitch_repertoire;
    std::string last_pitch_result;
};

// Implemented by src/game/access_hooks.cpp (weak default provided in controls.cpp).
GameSnapshot GetGameSnapshot();

// Lifecycle hooks wired into app::kGame (src/common/game_info.cpp).
void ControlsInit();
void ControlsShutdown();

// Window message hook (returns true when a key event is consumed).
bool ControlsMessage(void* hwnd, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result);

// Controller poll hook (runs BEFORE Xbox game receives pad input).
// Handles Hold View (Back) -> Accessibility Mode and suppresses game buttons while active.
void ControlsPad(int port, input::Pad& pad);

// High-level spoken readouts (shared by keyboard & controller Accessibility Mode).
void ReadCurrentScreen();       // F5
void ReadContextHelp();         // F12
void ReadScoreAndInning();      // S
void ReadCountAndOuts();        // C
void ReadBases();               // B
void ReadMatchup();             // M
void ReadPitchInfo();           // P
void ReadPitcherStamina();      // E
void ReadPhaseControlsHelp();   // H

// Returns true when Accessibility Mode is currently capturing controller 1.
bool InAccessibilityMode();

// Returns the latest normalized Left Stick position for player 1 (-1..1, +y up).
void GetPlayerLeftStick(float& lx, float& ly);

// Marks whether human pre-pitch strike-zone aiming is actively running (for forgiving stick curve).
void SetPitchAimActive(bool active);

// Signals that the batting Swing Bell fired on a strike (used by selftest10 live contact check).
void NotifyBattingSwingBell();

// Zero-drop button latch and batting-flight button edge bridge (shared between controls & access_hooks).
void SetBattingFlightActive(bool active);
void LatchAnalogButton(int analog_idx, int hold_frames, int max_ms = 650);
void AdvanceAnalogLatchFrames();
void ClearAnalogButtonLatches();
uint32_t ConsumeBattingButtonEvents();

// Snapshots Player 1 left stick at A-press during batting pitch flight.
void GetBattingSwingStick(float& lx, float& ly, bool& valid);
void ResetBattingSwingStick();

}  // namespace access
