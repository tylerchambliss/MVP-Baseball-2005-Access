// MVP Baseball 2005 Access — complete menu, UI, and live baseball hooks for default.xbe (0x45410056).
// Every hook calls __imp__sub_XXXXXXXX to preserve original game behavior and guards every
// guest memory read with IsGuestReadable().

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "access/audio_cues.h"
#include "access/controls.h"
#include "access/speech.h"
#include "core/input.h"
#include "core/log.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// Localization & Dialogs
X86_EXTERN_FUNC(__imp__sub_001A3D20);  // LocManager::Load(int lang, bool is_frontend)
X86_EXTERN_FUNC(__imp__sub_001A3DB0);  // LocManager::GetString(uint32_t id) -> UTF-16LE*
X86_EXTERN_FUNC(__imp__sub_0028B670);  // MC_ENG.loc GetString(uint32_t id) -> UTF-16LE*
X86_EXTERN_FUNC(__imp__sub_001FF150);  // FEPopup::SetMessageAndButtons(...)

// FE Text, Grid, Highlight, Screen Activation & Legends
X86_EXTERN_FUNC(__imp__sub_00210170);  // FEText::SetTextUtf16(const uint16_t* text)
X86_EXTERN_FUNC(__imp__sub_001DAE80);  // FEText::SetTextAscii(const char* text)
X86_EXTERN_FUNC(__imp__sub_001D8890);  // FEGrid::SetCellText(row, col, utf16, flags)
X86_EXTERN_FUNC(__imp__sub_001D8930);  // FEGrid::SetCellText(row, col, utf16, flags)
X86_EXTERN_FUNC(__imp__sub_001D85A0);  // FEGrid::SetCellText variant
X86_EXTERN_FUNC(__imp__sub_001D83E0);  // FEGrid::MoveRow(bool up)
X86_EXTERN_FUNC(__imp__sub_001D84C0);  // FEGrid::MoveCol(bool left)
X86_EXTERN_FUNC(__imp__sub_001D7E80);  // FEGrid::SetHighlight(bool on)
X86_EXTERN_FUNC(__imp__sub_001F3A80);  // FEGrid vtable +0xC4 (MoveUp)
X86_EXTERN_FUNC(__imp__sub_001F3B80);  // FEGrid vtable +0xC8 (MoveLeft/Scroll)
X86_EXTERN_FUNC(__imp__sub_001F3BD0);  // FEGrid vtable +0xCC (MoveDown)
X86_EXTERN_FUNC(__imp__sub_001F3CD0);  // FEGrid vtable +0xD0 (MoveRight/Scroll)
X86_EXTERN_FUNC(__imp__sub_001E63F0);  // FEScreen D-pad forwarder 1 (+0xC4)
X86_EXTERN_FUNC(__imp__sub_001E6410);  // FEScreen D-pad forwarder 2 (+0xC8)
X86_EXTERN_FUNC(__imp__sub_001E6430);  // FEScreen D-pad forwarder 3 (+0xCC)
X86_EXTERN_FUNC(__imp__sub_001E6450);  // FEScreen D-pad forwarder 4 (+0xD0)
X86_EXTERN_FUNC(__imp__sub_001D9770);  // FEGroup::SetHighlight(bool on) [vtable +0x34]
X86_EXTERN_FUNC(__imp__sub_001D7950);  // FEText/FEWidget::SetHighlight(bool on) [vtable +0x34]
X86_EXTERN_FUNC(__imp__sub_001DB250);  // FEText2::SetHighlight(bool on) [vtable +0x34]
X86_EXTERN_FUNC(__imp__sub_001DA740);  // FEWidget3::SetHighlight(bool on) [vtable +0x34] (last 3 vtables)
X86_EXTERN_FUNC(__imp__sub_001F2530);  // FEWrapper::SetHighlight(bool on) [vtable +0x34]
X86_EXTERN_FUNC(__imp__sub_00216700);  // FEScreen::Update()
X86_EXTERN_FUNC(__imp__sub_001F8760);  // FEScreen::OnEnter() (153 screens)
X86_EXTERN_FUNC(__imp__sub_001E0DF0);  // FEOverlay::OnEnter() (71 in-game screens/overlays)
X86_EXTERN_FUNC(__imp__sub_001E6760);  // FEScreen::SetButtonLegend(int idx, int icon, const uint16_t* text)
X86_EXTERN_FUNC(__imp__sub_00217320);  // MainMenu setup
X86_EXTERN_FUNC(__imp__sub_00216D30);  // PauseMenu setup
X86_EXTERN_FUNC(__imp__sub_0020EB50);  // HUD overlay template preload
X86_EXTERN_FUNC(__imp__sub_004D8B00);  // Manage / Sim At-Bat overlay
X86_EXTERN_FUNC(__imp__sub_0050BD50);  // Title screen Start button handler (temp diag)
X86_EXTERN_FUNC(__imp__sub_004F0610);  // TEAMSELECT::OnEnter()
X86_EXTERN_FUNC(__imp__sub_004E84A0);  // TeamCarousel::SetTeam(uint32_t team_id)
X86_EXTERN_FUNC(__imp__sub_004B7EA0);  // TeamCarousel::SetLeague(uint32_t league_idx)
X86_EXTERN_FUNC(__imp__sub_001EB180);  // CNTRLSELECT::MoveLeft(uint32_t player)
X86_EXTERN_FUNC(__imp__sub_001EB300);  // CNTRLSELECT::MoveRight(uint32_t player)
X86_EXTERN_FUNC(__imp__sub_004B6DC0);  // TeamSelect SidePanel::AdvanceStep() (Team -> Uniform)
X86_EXTERN_FUNC(__imp__sub_004B6E00);  // TeamSelect SidePanel::PrevStep() (Uniform -> Team)
X86_EXTERN_FUNC(__imp__sub_0050AD30);  // TeamSelect::SetReady(uint32_t side)
X86_EXTERN_FUNC(__imp__sub_0022ADD0);  // BULLPEN::OnEnter()
X86_EXTERN_FUNC(__imp__sub_00248D50);  // INGAMEROSTER::OnEnter()
X86_EXTERN_FUNC(__imp__sub_0022DD70);  // INGAMEROSTER::UpdateNavBar(bool)
X86_EXTERN_FUNC(__imp__sub_004B70E0);  // SmartOptions::SetTitle(uint32_t loc_id)
X86_EXTERN_FUNC(__imp__sub_0023CD90);  // INGAMESETTINGS::OnEnter()
X86_EXTERN_FUNC(__imp__sub_0023C320);  // INGAMETUNING::OnEnter()

// Universal FE Widget Hooks (full 227-screen / 258-widget audit)
X86_EXTERN_FUNC(__imp__sub_001F60A0);  // FEText::SetLocID(uint32_t loc_id)
X86_EXTERN_FUNC(__imp__sub_001F3D20);  // FEGrid::MoveRight (vtable +0xD4)
X86_EXTERN_FUNC(__imp__sub_001F3EF0);  // FEGrid::MoveLeft (vtable +0xDC)
X86_EXTERN_FUNC(__imp__sub_001F5F30);  // FEScrollGroup::Next (vtable +0x88)
X86_EXTERN_FUNC(__imp__sub_001F5FD0);  // FEScrollGroup::Prev (vtable +0x8C)
X86_EXTERN_FUNC(__imp__sub_001DA280);  // FESlider::Decrement (vtable +0x94)
X86_EXTERN_FUNC(__imp__sub_001DA2D0);  // FESlider::Increment (vtable +0x9C)
X86_EXTERN_FUNC(__imp__sub_004B89B0);  // UniformSelect::Update()
X86_EXTERN_FUNC(__imp__sub_00204FE0);  // INGAMECTRLRMENU::MoveLeft(uint32_t player)
X86_EXTERN_FUNC(__imp__sub_00204D80);  // INGAMECTRLRMENU::MoveRight(uint32_t player)
X86_EXTERN_FUNC(__imp__sub_001EBB40);  // TKeyboard/IGKeyboard::MoveVertical(int dir)

// Live Baseball HUD, Scoreboard, Pitch Meter, Events, Strike Zone & Ball 3D
X86_EXTERN_FUNC(__imp__sub_001FCC90);  // Scoreboard updater (inning/outs/balls/strikes/scores)
X86_EXTERN_FUNC(__imp__sub_00219EB0);  // Live in-game HUD tick
X86_EXTERN_FUNC(__imp__sub_0025DDE0);  // PitchTarget::Update (strike-zone target x,y)
X86_EXTERN_FUNC(__imp__sub_00265110);  // PitchMeter HUD updater (target x,y, meter state)
X86_EXTERN_FUNC(__imp__sub_00265810);  // PitchMeter human delivery state machine (real needle & phases)
X86_EXTERN_FUNC(__imp__sub_00289520);  // EventQueue::Schedule (BASEBALLEVENT / BALLEVENT / PLAYEREVENT)
X86_EXTERN_FUNC(__imp__sub_000B46A0);  // Ball::GetPosition(vec3* out, float dt)
X86_EXTERN_FUNC(__imp__sub_0022B2C0);  // Batter/Pitcher display updater (BATTERNAME)
X86_EXTERN_FUNC(__imp__sub_00211A90);  // Player name formatter
X86_EXTERN_FUNC(__imp__sub_000B0A30);  // ManagerArgument::KickItUpANotch()
X86_EXTERN_FUNC(__imp__sub_000BEEF0);  // ManagerArgument::Finish(float level, bool* ejected, int* boost)
X86_EXTERN_FUNC(__imp__sub_00017920);  // BatterAI::GetStickAim(float* out_x, float* out_y)
X86_EXTERN_FUNC(__imp__sub_0001CC80);  // BatterAI::CommitSwingAim()
X86_EXTERN_FUNC(__imp__sub_000229B0);  // BatterAI::EvaluateSwingContact()

namespace {

using SteadyClock = std::chrono::steady_clock;

thread_local int g_hook_depth = 0;
thread_local int g_in_grid_move = 0;

struct DepthGuard {
    bool entered = false;
    DepthGuard() {
        if (g_hook_depth == 0) {
            g_hook_depth++;
            entered = true;
        }
    }
    ~DepthGuard() {
        if (entered) g_hook_depth--;
    }
};

struct GridMoveGuard {
    GridMoveGuard() { g_in_grid_move++; }
    ~GridMoveGuard() { g_in_grid_move--; }
};

struct CellKey {
    uint32_t grid;
    uint32_t row;
    uint32_t col;
    bool operator<(const CellKey& o) const {
        if (grid != o.grid) return grid < o.grid;
        if (row != o.row) return row < o.row;
        return col < o.col;
    }
};

std::mutex g_state_lock;
access::GameSnapshot g_snap;

constexpr uint32_t kFETextGetTextAddr = 0x001DAE50u;
constexpr uint32_t kFEGroupSetHighlightAddr = 0x001D9770u;
constexpr uint32_t kFEGroupSetDimmedAddr = 0x001D98B0u;
constexpr uint32_t kFEWrapperSetHighlightAddr = 0x001F2530u;

// Widget, localization & grid text caches
std::unordered_map<uint32_t, std::string> g_loc_cache;
std::unordered_map<uint32_t, std::string> g_widget_text;
std::map<CellKey, std::string> g_grid_cells;
std::map<uint32_t, std::string> g_button_legends;
std::deque<std::string> g_screen_lines;
std::unordered_set<std::string> g_screen_seen;
constexpr size_t kMaxScreenLines = 48;

uint32_t g_last_grid = 0;
uint32_t g_last_grid_row = 0xFFFFFFFFu;
uint32_t g_last_grid_col = 0xFFFFFFFFu;
uint32_t g_active_screen = 0;
uint32_t g_active_screen_grid = 0;

// Debounce / anti-spam timing
SteadyClock::time_point g_last_screen_change{};
SteadyClock::time_point g_last_menu_frame{};
SteadyClock::time_point g_last_grid_speak{};
SteadyClock::time_point g_last_highlight_speak{};
SteadyClock::time_point g_last_popup_speak{};
SteadyClock::time_point g_last_focus_time{};
uint32_t g_ingame_roster_screen = 0;
int32_t g_ingame_roster_step = -1;
SteadyClock::time_point g_last_strike_zone_cue{};
SteadyClock::time_point g_last_meter_cue{};
SteadyClock::time_point g_last_aim_sample{};
std::string g_last_focus_text;
std::string g_last_screen_raw;
bool g_queued_initial_focus = false;
bool g_intro_announced = false;
bool g_title_ready_announced = false;
SteadyClock::time_point g_last_title_wait_speak{};

// Live baseball event tracking
bool g_have_live_state = false;
int g_prev_inning = -1;
bool g_prev_top = true;
int g_prev_outs = -1;
int g_prev_balls = -1;
int g_prev_strikes = -1;
int g_prev_away = -1;
int g_prev_home = -1;
int g_prev_play_state = -1;
uint32_t g_last_stamina_pitcher = 0;
int g_last_logged_stamina = -1;
int g_stamina_alert_tier = 100;
uint32_t g_last_named_pitcher = 0;
uint32_t g_last_named_batter = 0;
bool g_prev_meter_active = false;
uint32_t g_prev_meter_phase = 0;
uint32_t g_prev_needle_phase = 0;
bool g_pm_peak_cued = false;
bool g_pm_peak_hinted = false;
int g_pm_return_beat = 0;
bool g_pm_tap_hinted = false;
bool g_pm_result_cued = false;
SteadyClock::time_point g_pm_return_start{};
SteadyClock::time_point g_pm_last_slow_tick{};

// Live on-field 3D cues & BASEBALLEVENT state
bool g_human_batting = false;
bool g_human_pitching = false;
bool g_ball_in_play = false;
bool g_have_pitch_target = false;
float g_last_pitch_target_x = 0.0f;
float g_last_pitch_target_y = 0.0f;
float g_prev_aim_x = 99.0f;
float g_prev_aim_y = 99.0f;
bool g_prev_aim_in_zone = true;
float g_pitch_release_time = 0.0f;
bool g_batting_timing_played = false;
bool g_batting_pitch_in_flight = false;
SteadyClock::time_point g_batting_pitch_start{};
SteadyClock::time_point g_last_slow_tick{};
int g_batting_pitch_real_flight_ms = 0;
int g_batting_swing_hint_delay_ms = 0;
bool g_batting_swing_hint_pending = false;
bool g_batting_slow_active = false;
bool g_batting_ball_released = false;
float g_batting_flight_sec = 0.48f;
float g_batting_ball_t = 0.0f;
int g_batting_sim_frames = 0;
float g_batting_pan_x = 0.0f;
float g_batting_height_y = 0.0f;
bool g_batting_is_strike = true;
bool g_batting_cue_rel = false;
bool g_batting_cue_mid = false;
bool g_batting_cue_swing_speech = false;
bool g_batting_cue_bell = false;
bool g_batting_swung_this_pitch = false;
bool g_batting_wrong_btn_b = false;
float g_batting_swing_rem = 0.0f;
bool g_batting_have_grade = false;
float g_batting_grade_timing_q = 0.0f;
float g_batting_grade_timing_err = 0.0f;
float g_batting_grade_timing_norm = 0.0f;
uint8_t g_batting_prev_raw_face = 0;
uint8_t g_pm_prev_raw_face = 0;
float g_batting_flight_aim_x = 0.0f;
float g_batting_flight_aim_y = 0.0f;
bool g_batting_flight_aim_valid = false;
float g_batting_slice_swing_x = 0.0f;
float g_batting_slice_swing_y = 0.0f;
bool g_batting_slice_swing_valid = false;
int g_batting_target_hx = 0;
int g_batting_target_vy = 0;
int g_batting_flight_sx = 0;
int g_batting_flight_sy = 0;
bool g_batting_flight_moved = false;
bool g_batting_aim_locked_cued = false;
SteadyClock::time_point g_last_bat_flight_aim_cue{};
int g_batting_ball_log_count = 0;
float g_last_ball_x = 0.0f;
float g_last_ball_y = 0.0f;
float g_last_ball_z = 0.0f;
SteadyClock::time_point g_last_radar_ping{};
SteadyClock::time_point g_last_event_announce{};
uint32_t g_last_event_id = 0;
uint32_t g_event_log_count = 0;

// Umpire / Manager Argument Meter state
bool g_arg_active = false;
int g_arg_last_pct = -1;
int g_arg_last_spoken_pct = -1;
int g_arg_last_zone = -1;
SteadyClock::time_point g_arg_last_change{};
SteadyClock::time_point g_arg_last_speak{};
SteadyClock::time_point g_last_arg_finish_speak{};

// Accessibility Hints Mode state (protected by g_state_lock)
SteadyClock::time_point g_last_zone_hint{};
std::string g_prev_zone_hint_key;
SteadyClock::time_point g_last_bat_aim_hint{};
int g_prev_bat_aim_sx = 0;
int g_prev_bat_aim_sy = 0;
bool g_bat_aim_initialized = false;
float g_max_ball_height = 0.0f;
float g_max_ball_dist = 0.0f;
bool g_ball_flight_hint_spoken = false;
int g_last_phase_hint_half = -1;

// Team Select, Uniform Select & Controller Select state (protected by g_state_lock)
uint32_t g_teamselect_obj = 0;
std::unordered_map<uint32_t, std::string> g_carousel_team;
std::unordered_map<uint32_t, std::string> g_uniform_text;
SteadyClock::time_point g_last_carousel_speak{};
int32_t g_p1_ctrl_side = 0;  // 1=Away, -1=Center/CPU, 0=Home (matches live initial Home side)
bool g_ts_away_human = false;
bool g_ts_home_human = true;
SteadyClock::time_point g_teamselect_enter_time{};

std::string FormatZoneLocation(float x, float y) {
    const char* horiz = (x < -0.30f) ? "left" : (x > 0.30f ? "right" : "");
    const char* vert = (y > 0.30f) ? "high" : (y < -0.30f ? "low" : "");
    if (!horiz[0] && !vert[0]) return "center";
    if (horiz[0] && vert[0]) return std::string(vert) + " " + horiz;
    return vert[0] ? std::string(vert) : std::string(horiz);
}

std::string RecommendThrowHint(bool r1, bool r2, bool r3, int outs, float dist) {
    if (r1 && r2 && r3) {
        if (outs < 2) return "Throw home, press A!";
        if (dist < 165.0f) return "Throw first, press B!";
        return "Throw home, press A!";
    }
    if (r3 && outs < 2 && dist >= 150.0f) {
        return "Throw home, press A!";
    }
    if (r1 && outs < 2 && dist < 155.0f) {
        return "Throw second, press Y!";
    }
    if (r2 && !r1 && outs < 2 && dist >= 150.0f) {
        return (dist >= 220.0f) ? "Throw home, press A!" : "Throw third, press X!";
    }
    if (r1 && dist >= 150.0f) {
        return (dist >= 220.0f) ? "Throw third, press X!" : "Throw second, press Y!";
    }
    return (dist < 165.0f) ? "Throw first, press B!" : "Throw second, press Y!";
}

bool IsGuestReadable(uint32_t va, uint32_t bytes);

float ReadGuestFloat(uint32_t va) {
    if (!IsGuestReadable(va, 4)) return 0.0f;
    uint32_t raw = kernel::R32(va);
    float f = 0.0f;
    std::memcpy(&f, &raw, 4);
    if (!std::isfinite(f)) return 0.0f;
    return f;
}

bool IsKnownPitchName(const std::string& s) {
    static const char* kPitches[] = {
        "4-Seam Fastball", "2-Seam Fastball", "Curveball", "Slider",
        "Changeup", "Splitter", "Sinker", "Cutter", "Knuckleball",
        "Slurve", "Forkball", "Screwball", "Circle Change", "Knuckle-Curve",
        "Fastball", "Palmball", "12-6 Curve"
    };
    for (const char* p : kPitches) {
        if (s == p) return true;
    }
    return false;
}

void CapturePitchNameIfKnown(const std::string& s, uint32_t widget) {
    if (!IsKnownPitchName(s)) return;
    std::lock_guard lock(g_state_lock);
    if (!g_snap.in_game) return;
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - g_last_menu_frame).count();
    if (ms < 400) return;  // ignore pitch lists inside Starting Pitcher menu
    if (g_snap.pitch_repertoire.find(s) == std::string::npos) {
        if (!g_snap.pitch_repertoire.empty()) g_snap.pitch_repertoire += ", ";
        g_snap.pitch_repertoire += s;
    }
    if (IsGuestReadable(widget, 0x2C) && (kernel::G<uint8_t>(widget + 0x28) & 0x08) != 0) {
        g_snap.pitch_selected = s;
    } else if (g_snap.pitch_selected.empty()) {
        g_snap.pitch_selected = s;
    }
}

bool IsGuestReadable(uint32_t va, uint32_t bytes) {
    if (va >= 0x00010000u && va < 0x00700000u && bytes <= 0x00700000u - va) return true;
    if (va >= 0x80000000u) {
        uint32_t off = va - 0x80000000u;
        if (off < mem::kPhysicalSize && bytes <= mem::kPhysicalSize - off) return true;
    }
    if (va >= mem::kStackBase && va < mem::kStackBase + mem::kStackSize &&
        bytes <= (mem::kStackBase + mem::kStackSize) - va && mem::IsCommitted(va)) {
        return true;
    }
    return false;
}

std::string ReadGuestUtf16(uint32_t va, size_t max_chars = 256) {
    if (!va || !IsGuestReadable(va, 2)) return {};
    std::string out;
    out.reserve(64);
    for (size_t i = 0; i < max_chars; i++) {
        uint32_t cur = va + uint32_t(i * 2);
        if (!IsGuestReadable(cur, 2)) break;
        uint16_t ch = kernel::R16(cur);
        if (ch == 0) break;
        if (ch < 0x80) {
            out.push_back(static_cast<char>(ch));
        } else if (ch == 0x00A0) {
            out.push_back(' ');
        } else if (ch < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (ch >> 6)));
            out.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
        } else if (ch == 0x2122) {
            continue;
        } else {
            out.push_back(static_cast<char>(0xE0 | (ch >> 12)));
            out.push_back(static_cast<char>(0x80 | ((ch >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
        }
    }
    return access::SanitizeText(out);
}

std::string ReadGuestAscii(uint32_t va, size_t max_chars = 64) {
    if (!va || !IsGuestReadable(va, 1)) return {};
    std::string out;
    for (size_t i = 0; i < max_chars; i++) {
        if (!IsGuestReadable(va + uint32_t(i), 1)) break;
        uint8_t c = kernel::G<uint8_t>(va + uint32_t(i));
        if (c == 0) break;
        if (c >= 0x20 && c < 0x7F) out.push_back(static_cast<char>(c));
        else break;
    }
    return access::SanitizeText(out);
}

bool LooksLikeJunkLabel(const std::string& s) {
    if (s.empty() || s.size() > 220) return true;
    if (s == "<some text>" || s == "Hello, world!" || s == "HELLO, WORLD!" ||
        s == "Undefined String" || s == "This is an English sentence" ||
        s == "999" || s == "999.9" || s == "999.99" || s == "W-L") return true;
    if (s.find("ERROR") == 0 || s.find("MISSING") == 0) return true;
    if (s.find("pitchlist") != std::string::npos || s.find("PITCHLIST") != std::string::npos ||
        s.find("WWWWW") != std::string::npos ||
        s.find("HELLO, WORLD!") != std::string::npos || s.find("DUALSHOCK") != std::string::npos ||
        s.find("Network Error: Your game is out of sync") != std::string::npos) return true;
    // Skip raw unformatted printf/LOC template strings until filled in by UI
    if (s.find("%d") != std::string::npos || s.find("%s") != std::string::npos ||
        s.find("%1") != std::string::npos) return true;
    // Skip raw internal filenames like foo.fel or foo.big
    if (s.find(".fel") != std::string::npos || s.find(".big") != std::string::npos) return true;
    bool has_alnum = false;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            has_alnum = true;
            break;
        }
    }
    return !has_alnum;
}

static bool IsLooksLikeTemplateRow(const std::string& s) {
    return s == "9, W" || s.find("9, W,") == 0 || s.find("99, Angels") == 0 ||
           s.find("9, 99,") == 0 || s.find("99, 99,") == 0 ||
           s.rfind("WW, ", 0) == 0 ||
           s == "99.9" ||
           s.find(", 99.9,") != std::string::npos ||
           s == "T. Spooneybarger" ||
           s == "T. Spooneybarger, Ok" ||
           s == "Great" ||
           s.rfind("99, Automatic", 0) == 0 ||
           s.find("Win, at, ANA, 99") == 0 ||
           s.find("Anaheim Angels, W-L") == 0 ||
           s.find("Pitching, ERA, Overall") == 0 ||
           s.find("Due Up:, AVG, Overall") == 0 ||
           s.find("WWWW") != std::string::npos ||
           s.find(", WWW,") != std::string::npos;
}

static std::string StripTrailingDigits(const std::string& s) {
    size_t end = s.size();
    while (end > 0 && s[end - 1] >= '0' && s[end - 1] <= '9') end--;
    return s.substr(0, end);
}

bool IsIgnoredScreenName(const std::string& raw_upper) {
    if (raw_upper.empty()) return true;
    std::string base = StripTrailingDigits(raw_upper);
    static const char* kSkip[] = {
        "SHARED", "BKGND", "BKGNDS", "BG", "BACKGROUND", "BACKIMAGE", "BACKIMG",
        "OVERLAY", "HUD", "HUDLEFT", "HUDRIGHT", "INGAMEOVERLAY", "FES_INGAMEOVERLAY",
        "FES_HUDLEFT", "FES_HUDRIGHT", "TRANSITION", "WIPE", "FADE", "SHADOW", "GLOBAL",
        "LOADINGBAR", "TICKER", "HELPBAR", "LEGEND", "SCOREBOARD", "PITCHERMETER",
        "PITCHTYPES", "SWINGMETER", "METER", "POPUPBG", "BKGNDIMAGE", "FADEBAR",
        "STARTBG", "DIALOGBG", "BLANK", "DUMMY", "NONE", "POPUP", "USERPROFPOPUP",
        "NAVBAR", "SPORTSTRAX", "TEXTLIB", "ANIMSLIDEIN", "ANIMSLIDEOUT",
        "ANIMFADEIN", "ANIMFADEOUT", "SCORETICKER", "MAINMENUBG", "MENUBG",
        "CNTRLSELECT", "NETWORKSTATUS", "UNPLUGGEDCTRL", "FTOPBAR", "FRIGHTBAR", "FTICKER",
        "PLAYERINFOBAR", "SIMPROGRESS", "BATTINGLINEUP", "PITCHERINFO", "JUMBOBIO",
        "PLAYERGRP", "REPLAYENTER", "REPLAYEXIT", "DEFENSIVEPOS", "IGPAUSEINFO",
        "TEAMSMATCHUP"
    };
    for (const char* s : kSkip) {
        if (raw_upper == s || base == s) return true;
    }
    if (base.rfind("ANIM", 0) == 0 ||
        base.find("BACKIMAGE") != std::string::npos ||
        base.find("BKGND") != std::string::npos ||
        base.find("HUDLEFT") != std::string::npos ||
        base.find("HUDRIGHT") != std::string::npos ||
        base.find("SHADOW") != std::string::npos ||
        base.find("TRANSITION") != std::string::npos) {
        return true;
    }
    return false;
}

std::string FriendlyScreenName(const std::string& raw) {
    std::string up = raw;
    for (char& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

    if (up == "START" || up == "TITLE" || up == "TITLESCREEN" || up == "FE_TITLE") return "Title Screen";
    if (up == "MAINMENU" || up == "MAIN_MENU") return "Main Menu";
    if (up == "PAUSEMENU" || up == "PAUSE_MENU") return "Pause Menu";
    if (up == "TEAMSELECT" || up == "PSTEAMSELECT") return "Team Select";
    if (up == "TEAMSMATCHUP") return "Team Matchup";
    if (up == "CNTRLSELECT" || up == "CONTROLLERSELECT" || up == "INGAMECTRLRMENU") return "Controller Select";
    if (up == "FSELECTSTADIUM" || up == "STADIUMSELECT" || up == "STADIUM") return "Stadium Select";
    if (up == "UNIFORMSELECT" || up == "UNIFORMS") return "Uniform Select";
    if (up == "TKEYBOARD" || up == "IGKEYBOARD") return "On-Screen Keyboard";
    if (up == "SAVESYS") return "Save System";
    if (up == "SAVELEAGUE") return "Save League";
    if (up == "SMARTOPTIONS") return "Gameplay Options";
    if (up == "VIDEOOPTIONS") return "Video Options";
    if (up == "JUKEBOX") return "EA Sports Trax";
    if (up == "MINIGAMES") return "Mini-Games";
    if (up == "MINIPLAYSEL") return "Mini-Game Select";
    if (up == "TROPHYROOM") return "Trophy Room";
    if (up == "USERPROFILES") return "User Profiles";
    if (up == "USERPROFEDIT") return "Edit User Profile";
    if (up == "USERPROFSTATS") return "User Profile Stats";
    if (up == "UNLOCKABLES") return "Unlockables";
    if (up == "POINTSSUMMARY") return "Points Summary";
    if (up == "CREATEAPLAYER") return "Create a Player";
    if (up == "EDITPLAYER") return "Edit Player";
    if (up == "EDITDELETEPLAYE") return "Edit or Delete Player";
    if (up == "RMSTATSMENU") return "Roster Stats Menu";
    if (up == "TRADEPLAYERS") return "Trade Players";
    if (up == "DEPTHCHART") return "Depth Chart";
    if (up == "POSRANKING") return "Position Rankings";
    if (up == "GAMECALENDAR") return "Game Calendar";
    if (up == "PROMOCALENDAR") return "Promotion Calendar";
    if (up == "BOXSCORES") return "Box Scores";
    if (up == "DAYSGAMES") return "Today's Games";
    if (up == "PLAYOFFTREE") return "Playoff Tree";
    if (up == "SERIESSUMMARY") return "Series Summary";
    if (up == "CAREERSTATS") return "Career Stats";
    if (up == "INDCAREERSTATS") return "Individual Career Stats";
    if (up == "AWARDS") return "Awards";
    if (up == "CHAMPIONS") return "Champions";
    if (up == "QUICKMENULEFT" || up == "QUICKMENURIGHT") return "Quick Menu";
    if (up == "INGAMEROSTER") return "In-Game Roster";
    if (up == "IGROSTEROPT") return "Roster Options";
    if (up == "IGROSTERBOPT") return "Batting Roster Options";
    if (up == "IGROSTERPOPT") return "Pitching Roster Options";
    if (up == "INGAMESETTINGS" || up == "IGMINISETTINGS") return "Game Settings";
    if (up == "INGAMEGMOPTMENU" || up == "IGMINIOPTIONS") return "Game Options";
    if (up == "INGAMETUNING" || up == "INGAMETUNINGSEL") return "Gameplay Tuning";
    if (up == "INGAMEENDOFGAME") return "End of Game";
    if (up == "TUTORIALS" || up == "IGTUTORIAL") return "Tutorials";
    if (up == "CSSETUP") return "Stadium Setup";
    if (up == "CSUPGRADE") return "Stadium Upgrade";
    if (up == "CSUPGRADEMENU") return "Stadium Upgrades Menu";
    if (up == "CSATTRACTIONS") return "Stadium Attractions";
    if (up == "CSVENDORS") return "Stadium Vendors";
    if (up == "CSITEMPRICE") return "Item Price";
    if (up == "SETPRICING") return "Set Pricing";
    if (up == "CSASSETS") return "Team Assets";
    if (up == "BUYTEAMASSETS") return "Buy Team Assets";
    if (up == "CSPROMOTIONS") return "Promotions";
    if (up == "GAMEREVENUE") return "Game Revenue";
    if (up == "DAILYFINANCE") return "Daily Finances";
    if (up == "INCSTATE") return "Income Statement";
    if (up == "STAFFING") return "Staffing";
    if (up == "PITCHERSELECT" || up == "PITCHERS") return "Pitcher Select";
    if (up == "LINEUPSELECT" || up == "BATTINGORDER") return "Batting Order";
    if (up == "BULLPEN") return "Bullpen";
    if (up == "SUBSTITUTION" || up == "SUBSTITUTIONS" || up == "SUBS") return "Substitutions";
    if (up == "DEFENSE" || up == "DEFALIGNMENT" || up == "DEFENSEALIGN") return "Defensive Alignment";
    if (up == "REPLAY" || up == "INSTANTREPLAY") return "Instant Replay";
    if (up == "GAMELOG") return "Game Log";
    if (up == "PLAYBYPLAY") return "Play by Play";
    if (up == "GAMEOPTIONS" || up == "INGAMEOPTIONS") return "Game Options";
    if (up == "ROSTEROPTIONS" || up == "INGAMEROSTERS") return "Roster Options";
    if (up == "INGAMEBOXSCORE") return "Box Score";
    if (up == "INGAMEPAUSE") return "Pause Menu";
    if (up == "INGAMESTATS") return "Statistics";
    if (up == "INGAMEREPLAY") return "Instant Replay";
    if (up == "PITCHSWINGANALYSIS" || up == "PITCHANALYSIS" || up == "INGAMEPITCHANALYSIS") return "Pitch and Swing Analysis";
    if (up == "MANAGETEAM" || up == "MANAGEGAME") return "Manage Team";
    if (up == "POSTGAME" || up == "GAMERESULTS") return "Post Game";
    if (up == "TEAMSTATS") return "Team Stats";
    if (up == "PLAYERSTATS") return "Player Stats";
    if (up == "EXITGAME" || up == "QUITGAME") return "Quit Game";
    if (up == "USERPROFSELECT" || up == "PROFILESELECT") return "User Profile Select";
    if (up == "HRDPLAYSELECT") return "Home Run Showdown Select";
    if (up == "FSIMPERINNING") return "Sim Inning";
    if (up == "OPTIONS" || up == "OPTIONSMENU") return "Options";
    if (up == "GAMEMODES" || up == "MODES") return "Game Modes";
    if (up == "MYMVP") return "My MVP";
    if (up == "DYNASTY" || up == "DYNASTYMENU" || up == "DYNASTYMODE" || up == "DYNASTYTOP") return "Dynasty Mode";
    if (up == "FRANCHISE" || up == "FRANCHISEMODE") return "Franchise Mode";
    if (up == "FRANCHISEGOALS" || up == "FTEAMGOALS") return "Team Goals";
    if (up == "FNEWLOAD") return "New or Load";
    if (up == "FSPLASH" || up == "FSPLASHB" || up == "FSPLASHCS") return "Franchise Intro";
    if (up == "FOPTIONS" || up == "FGENOPTIONS") return "Franchise Options";
    if (up == "FANTASYDRAFT") return "Fantasy Draft";
    if (up == "FDRAFTPLAYER") return "Draft Player";
    if (up == "FCONTSIGNMENU") return "Contract Signing";
    if (up == "FPLAYERCONTRACT") return "Player Contract";
    if (up == "FSTAFFCONTRACT") return "Staff Contract";
    if (up == "FDISABLEDLIST") return "Disabled List";
    if (up == "FSUSPENDEDLIST") return "Suspended List";
    if (up == "FEMAIL" || up == "FEMAILITEM" || up == "FEMAILREQUEST") return "Team Email";
    if (up == "FFARMTEAM") return "Minor Leagues";
    if (up == "FFREEAGENTSIGN") return "Free Agents";
    if (up == "FHIRESTAFF" || up == "FVIEWSTAFF") return "Team Staff";
    if (up == "FLEAGUENEWS") return "League News";
    if (up == "FOFFERSTATUS") return "Offer Status";
    if (up == "FOFFSEASONMENU") return "Offseason Menu";
    if (up == "FOWNERBOX" || up == "OWNERBOX") return "Owner's Box";
    if (up == "FOWNERRETIRE") return "Owner Retirement";
    if (up == "FBANKRUPT") return "Bankruptcy Notice";
    if (up == "FTERMINATION") return "Contract Terminated";
    if (up == "FPLAYERPROGRESS") return "Player Progression";
    if (up == "FPLAYORSIM" || up == "FPLAYORSIMMULTI") return "Play or Sim Game";
    if (up == "FPROMOTEDEMOTE") return "Promote or Demote";
    if (up == "FRETIREMENT") return "Player Retirements";
    if (up == "FROSTEROFF") return "Roster Moves";
    if (up == "FSIMPERATBAT") return "Manage At Bat";
    if (up == "FTEAMBUDGET" || up == "BUDGET") return "Team Budget";
    if (up == "FTEAMMANAGE") return "Team Management";
    if (up == "FTODAYSGAME") return "Today's Game";
    if (up == "FRESULTS") return "Game Results";
    if (up == "FGAMEOVER") return "Season Over";
    if (up == "STARTINGPITCHER") return "Starting Pitcher";
    if (up == "STARTINGLINEUP") return "Starting Lineup";
    if (up == "FMGRDECISION") return "Franchise Hub";
    if (up == "NOTIFIEDSIMPROG") return "Play or Sim Game";
    if (up == "TRADECONFIRM") return "Trade Confirmation";
    if (up == "OWNER" || up == "OWNERMODE" || up == "OWNERTOP") return "Owner Mode";
    if (up == "OWNEROPTIONS") return "Owner Mode Options";
    if (up == "OWNERSBOX_CONCESSIONS") return "Concessions";
    if (up == "OWNERSBOX_STORE_ITEMS") return "Souvenir Store";
    if (up == "OWNERSBOX_TICKETS") return "Ticket Prices";
    if (up == "FINANCE" || up == "FINANCES") return "Finances";
    if (up == "FINANCETRENDS") return "Financial Trends";
    if (up == "BUDGET") return "Team Budget";
    if (up == "CALENDAR" || up == "SCHEDULE") return "Schedule Calendar";
    if (up == "DRAFT") return "Fantasy Draft";
    if (up == "DRAFTORDER") return "Draft Order";
    if (up == "DRAFTPLAYER") return "Draft Player";
    if (up == "FREEAGENT" || up == "FREEAGENTSIGN") return "Free Agents";
    if (up == "TRADE" || up == "TRADES" || up == "PROPOSETRADE") return "Trades";
    if (up == "ROSTERMAIN" || up == "ROSTERMANAGE" || up == "ROSTEROPT" || up == "ROSTERBOPT" || up == "ROSTERPOPT") return "Manage Rosters";
    if (up == "LEADERS" || up == "LEADERBOARD") return "League Leaders";
    if (up == "GMOPTMENU") return "Dynasty Options";
    if (up == "INJURY" || up == "INJURIES") return "Injury Report";
    if (up == "LINEUP" || up == "LINEUPS") return "Lineup";
    if (up == "ROSTER" || up == "ROSTERS" || up == "ROSTERMGMT") return "Roster Management";
    if (up == "LOADSAVE" || up == "SAVELOAD") return "Load and Save";
    if (up == "MANAGEDEF" || up == "MANAGE" || up == "SIMATBAT") return "Manage At Bat";
    if (up == "BOXSCORE") return "Box Score";
    if (up == "STANDINGS") return "Standings";
    if (up == "STATS" || up == "STATISTICS") return "Statistics";
    if (up == "CREDITS") return "Credits";
    if (up == "EXTRAS" || up == "EASPORTSEXTRAS") return "EA Sports Extras";
    if (up == "CONTROLLER" || up == "CONTROLS") return "Controller Setup";
    if (up == "AUDIO") return "Audio Settings";
    if (up == "VIDEO" || up == "DISPLAY") return "Display Settings";
    if (up == "GAMEPLAY") return "Gameplay Settings";
    if (up == "TUNING") return "Gameplay Tuning";

    // Title-case fallback for any other readable screen name
    std::string out;
    bool cap = true;
    for (unsigned char c : raw) {
        if (c == '_' || c == '/' || c == '-') {
            if (!out.empty() && out.back() != ' ') out.push_back(' ');
            cap = true;
        } else if (std::isalnum(c)) {
            out.push_back(static_cast<char>(cap ? std::toupper(c) : std::tolower(c)));
            cap = false;
        }
    }
    return access::SanitizeText(out);
}

access::GamePhase PhaseForScreen(const std::string& raw_upper, bool currently_in_game) {
    if (raw_upper == "START" || raw_upper.find("TITLE") != std::string::npos) return access::GamePhase::Title;
    if (raw_upper.find("TEAM") != std::string::npos) return access::GamePhase::TeamSelect;
    if (raw_upper.find("CNTRL") != std::string::npos || raw_upper.find("CONTROL") != std::string::npos)
        return access::GamePhase::ControllerSetup;
    if (raw_upper.find("OPTION") != std::string::npos || raw_upper.find("AUDIO") != std::string::npos ||
        raw_upper.find("TUNING") != std::string::npos)
        return access::GamePhase::Options;
    if (raw_upper.find("PAUSE") != std::string::npos) return access::GamePhase::Pause;
    if (currently_in_game) return access::GamePhase::Menu;
    return access::GamePhase::Menu;
}

void RebuildFullScreenTextLocked() {
    std::string combined;
    for (size_t i = 0; i < g_screen_lines.size(); i++) {
        if (i > 0) combined += ". ";
        combined += g_screen_lines[i];
    }
    g_snap.full_screen_text = std::move(combined);
}

void RebuildLegendLocked() {
    std::string out;
    for (const auto& [idx, txt] : g_button_legends) {
        if (txt.empty()) continue;
        if (!out.empty()) out += ", ";
        out += txt;
    }
    g_snap.button_legend = std::move(out);
}

void RecordScreenLine(const std::string& raw, bool is_dialog_prompt = false) {
    std::string clean = access::SanitizeText(raw);
    if (LooksLikeJunkLabel(clean)) return;

    if (is_dialog_prompt) {
        access::SpeakNotification(clean, true);
    }

    std::lock_guard lock(g_state_lock);
    if (g_screen_seen.count(clean)) return;
    g_screen_seen.insert(clean);
    g_screen_lines.push_back(clean);
    while (g_screen_lines.size() > kMaxScreenLines) {
        g_screen_seen.erase(g_screen_lines.front());
        g_screen_lines.pop_front();
    }
    RebuildFullScreenTextLocked();
}

void AnnounceScreenTransition(const std::string& raw_name, const std::string& friendly, access::GamePhase phase, bool in_game) {
    bool changed = false;
    auto now = SteadyClock::now();
    {
        std::lock_guard lock(g_state_lock);
        if (raw_name == g_last_screen_raw && g_snap.in_game == in_game) return;
        // Avoid rapid duplicate switches on the exact same friendly name within 1000ms
        auto since_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_screen_change).count();
        if (g_snap.screen_name == friendly && since_ms < 1000) return;
        // Also ignore per-frame ping-pong between two sibling screens (must be stable 400ms before re-announcing)
        if (since_ms < 400 && !g_snap.screen_name.empty()) return;

        g_last_screen_raw = raw_name;
        g_last_screen_change = now;
        g_last_menu_frame = now;
        g_active_screen_grid = 0;
        g_screen_lines.clear();
        g_screen_seen.clear();
        g_button_legends.clear();
        g_snap.button_legend.clear();
        g_snap.screen_name = friendly;
        g_snap.phase = phase;
        g_snap.in_game = in_game;
        g_snap.menu_open = true;
        if (!in_game) g_have_live_state = false;
        g_snap.focused_item.clear();
        g_snap.full_screen_text.clear();
        g_last_focus_text.clear();
        g_queued_initial_focus = false;
        if (raw_name == "START") g_intro_announced = true;
        changed = true;
    }
    if (changed) {
        LOGR("access: screen -> %s (raw=%s, in_game=%d)", friendly.c_str(), raw_name.c_str(), in_game ? 1 : 0);
        access::PlayUiTick();
        if (raw_name == "START") {
            access::Speak("Title Screen. Loading, please wait.", true, "screen");
        } else if (raw_name == "TEAMSELECT" || raw_name == "BULLPEN" || raw_name == "INGAMEROSTER" || raw_name == "SMARTOPTIONS") {
            // TEAMSELECT::OnEnter (sub_004F0610), BULLPEN::OnEnter (sub_0022ADD0),
            // INGAMEROSTER::OnEnter (sub_00248D50), and SmartOptions::SetTitle (sub_004B70E0)
            // speak full contextual titles and hints.
        } else if (raw_name == "STARTINGPITCHER") {
            access::Speak("Starting Pitcher. Use Up and Down to pick your starter, then press A to continue.", true, "screen");
        } else if (raw_name == "STARTINGLINEUP") {
            access::Speak("Starting Lineup. Press A on Done to start the game, or Down to edit the batting order.", true, "screen");
        } else if (raw_name == "STADIUM" || raw_name == "FSELECTSTADIUM") {
            access::Speak("Stadium Select. Use Left and Right or Up and Down to choose stadium and settings, then press A or Start to continue.", true, "screen");
        } else if (raw_name == "INGAMEBOXSCORE") {
            access::Speak("Box Score. Use Left and Right to switch tabs, Up and Down to scroll, or B to go back.", true, "screen");
        } else if (raw_name == "INGAMESETTINGS") {
            access::Speak("Game Settings. Use Up and Down to pick a setting, Left and Right to change, Start to accept, or B to cancel.", true, "screen");
        } else if (raw_name == "INGAMETUNING") {
            access::Speak("Gameplay Tuning. Use Up and Down to pick a slider, Left and Right to adjust, Start to accept, or B to cancel.", true, "screen");
        } else if (raw_name == "INGAMEENDOFGAME") {
            access::Speak("End of Game. Press A or Start to continue.", true, "screen");
        } else {
            access::Speak(friendly, true, "screen");
        }
    }
}

std::string ReadGridInlineCell(uint32_t grid, uint32_t row, uint32_t col) {
    if (!IsGuestReadable(grid, 0x98)) return {};
    uint8_t flags = kernel::G<uint8_t>(grid + 0x80);
    if ((flags & 0x04) == 0) return {};
    uint32_t stride = kernel::R32(grid + 0x44);
    uint32_t cols = kernel::R32(grid + 0x54);
    uint32_t buf = kernel::R32(grid + 0x90);
    if (stride == 0 || stride > 256 || cols == 0 || cols > 64 || !buf) return {};
    uint32_t idx = (row * cols + col) * stride;
    uint32_t addr = buf + idx * 2;
    return ReadGuestUtf16(addr, std::min<uint32_t>(stride, 128));
}

bool IsFETextWidget(uint32_t w) {
    if (!IsGuestReadable(w, 0x6C)) return false;
    uint32_t vt = kernel::R32(w);
    if (!IsGuestReadable(vt, 0x80)) return false;
    return kernel::R32(vt + 0x78) == kFETextGetTextAddr;
}

bool IsFEGroupWidget(uint32_t w) {
    if (!IsGuestReadable(w, 0x44)) return false;
    uint32_t vt = kernel::R32(w);
    if (!IsGuestReadable(vt, 0x60)) return false;
    uint32_t fn34 = kernel::R32(vt + 0x34);
    uint32_t fn5c = kernel::R32(vt + 0x5C);
    return fn34 == kFEGroupSetHighlightAddr || fn5c == kFEGroupSetDimmedAddr;
}

bool IsFEGridWidget(uint32_t w) {
    if (!IsGuestReadable(w, 0x98)) return false;
    uint32_t vt = kernel::R32(w);
    if (!IsGuestReadable(vt, 0x38)) return false;
    return kernel::R32(vt + 0x34) == 0x001D7E80u;
}

std::string ReadFETextDirect(uint32_t w) {
    if (!w || !IsGuestReadable(w, 0x04)) return {};
    // Only ever read or look up cached text for verified live FEText widgets.
    // Non-FEText nodes (e.g. an FEGroup allocated at a recycled address) must never
    // inherit stale g_widget_text entries from previous screens.
    if (!IsFETextWidget(w)) return {};

    uint8_t flags = kernel::G<uint8_t>(w + 0x68);
    uint32_t loc_id = kernel::R32(w + 0x44);
    if ((flags & 0x05) == 0 && loc_id != 0xFFFFFFFFu) {
        std::lock_guard lock(g_state_lock);
        auto it = g_loc_cache.find(loc_id);
        if (it != g_loc_cache.end() && !LooksLikeJunkLabel(it->second)) return it->second;
    }
    uint32_t ptr = kernel::R32(w + 0x40);
    if (ptr && IsGuestReadable(ptr, 2)) {
        std::string s = ReadGuestUtf16(ptr, 160);
        if (!LooksLikeJunkLabel(s)) return s;
    }
    std::lock_guard lock(g_state_lock);
    auto it = g_widget_text.find(w);
    if (it != g_widget_text.end() && !LooksLikeJunkLabel(it->second)) return it->second;
    return {};
}

void CollectWidgetSubtreeText(uint32_t node, std::vector<std::string>& out, std::unordered_set<uint32_t>& visited, int depth, bool check_visible = true);

std::string ReadGridCellWidgetText(uint32_t grid, uint32_t row, uint32_t col) {
    if (!IsGuestReadable(grid, 0x98)) return {};
    uint32_t cell_widgets = kernel::R32(grid + 0x94);
    if (!cell_widgets || !IsGuestReadable(cell_widgets, 4)) return {};
    // Exact formula verified from sub_001D8E30 (+0x1BC) and sub_001D8FA0 (+0x124):
    //   +0x48 = vis_rows, +0x4C = vis_cols, +0x60 = header_rows, +0x64 = header_cols
    //   +0x70 = scroll_row, +0x74 = scroll_col, +0x80 bit 0x04 = scrollable
    //   slot = vis_row * vis_cols + vis_col
    uint32_t vis_rows = kernel::R32(grid + 0x48);
    uint32_t vis_cols = kernel::R32(grid + 0x4C);
    if (vis_rows == 0 || vis_rows > 128 || vis_cols == 0 || vis_cols > 64) return {};
    uint8_t flags = kernel::G<uint8_t>(grid + 0x80);
    int32_t vr = int32_t(row);
    int32_t vc = int32_t(col);
    if ((flags & 0x04) != 0) {
        int32_t hdr_r = int32_t(kernel::R32(grid + 0x60));
        int32_t hdr_c = int32_t(kernel::R32(grid + 0x64));
        if (vr >= hdr_r) {
            vr -= int32_t(kernel::R32(grid + 0x70));
            if (vr < hdr_r) return {};
        }
        if (vc >= hdr_c) {
            vc -= int32_t(kernel::R32(grid + 0x74));
            if (vc < hdr_c) return {};
        }
    }
    if (vr < 0 || uint32_t(vr) >= vis_rows || vc < 0 || uint32_t(vc) >= vis_cols) return {};
    uint32_t slot = uint32_t(vr) * vis_cols + uint32_t(vc);
    uint32_t addr = cell_widgets + slot * 4;
    if (!IsGuestReadable(addr, 4)) return {};
    uint32_t w = kernel::R32(addr);
    if (!w || !IsGuestReadable(w, 0x44)) return {};
    // Skip hidden cell widgets (e.g. online-only "Chat" sharing Pause Menu row 6 with "Select Controller")
    if ((kernel::G<uint8_t>(w + 0x28) & 0x01) == 0) return {};
    std::vector<std::string> texts;
    std::unordered_set<uint32_t> visited;
    CollectWidgetSubtreeText(w, texts, visited, 0);
    std::string combined;
    for (size_t i = 0; i < texts.size(); i++) {
        if (i > 0) combined += ", ";
        combined += texts[i];
    }
    return combined;
}

static bool IsGridCellWidgetHidden(uint32_t grid, uint32_t row, uint32_t col) {
    if (!IsGuestReadable(grid, 0x98)) return false;
    uint32_t cell_widgets = kernel::R32(grid + 0x94);
    if (!cell_widgets || !IsGuestReadable(cell_widgets, 4)) return false;
    uint32_t vis_rows = kernel::R32(grid + 0x48);
    uint32_t vis_cols = kernel::R32(grid + 0x4C);
    if (vis_rows == 0 || vis_rows > 128 || vis_cols == 0 || vis_cols > 64) return false;
    uint8_t flags = kernel::G<uint8_t>(grid + 0x80);
    int32_t vr = int32_t(row);
    int32_t vc = int32_t(col);
    if ((flags & 0x04) != 0) {
        int32_t hdr_r = int32_t(kernel::R32(grid + 0x60));
        int32_t hdr_c = int32_t(kernel::R32(grid + 0x64));
        if (vr >= hdr_r) { vr -= int32_t(kernel::R32(grid + 0x70)); if (vr < hdr_r) return false; }
        if (vc >= hdr_c) { vc -= int32_t(kernel::R32(grid + 0x74)); if (vc < hdr_c) return false; }
    }
    if (vr < 0 || uint32_t(vr) >= vis_rows || vc < 0 || uint32_t(vc) >= vis_cols) return false;
    uint32_t addr = cell_widgets + (uint32_t(vr) * vis_cols + uint32_t(vc)) * 4;
    if (!IsGuestReadable(addr, 4)) return false;
    uint32_t w = kernel::R32(addr);
    if (!w || !IsGuestReadable(w, 0x2C)) return false;
    return (kernel::G<uint8_t>(w + 0x28) & 0x01) == 0;
}

static std::string FormatReadableCellValue(const std::string& raw) {
    // Convert raw normalized floats like "0.930304" (pitcher stamina) into "93%"
    if (raw.size() >= 6 && raw.size() <= 10 && raw[0] == '0' && raw[1] == '.') {
        bool all_digits = true;
        for (size_t i = 2; i < raw.size(); i++) {
            if (raw[i] < '0' || raw[i] > '9') { all_digits = false; break; }
        }
        if (all_digits) {
            try {
                float v = std::stof(raw);
                if (v >= 0.0f && v <= 1.0f) {
                    return std::to_string(int(std::lround(v * 100.0f))) + " percent";
                }
            } catch (...) {}
        }
    }
    return raw;
}

std::string GetGridCellText(uint32_t grid, uint32_t row, uint32_t col) {
    if (IsGridCellWidgetHidden(grid, row, col)) return {};
    // Read live grid memory FIRST to avoid stale recycled grid addresses leaking text
    // from previous screens (e.g. "Contact, Pitching/Defense" or "My MVP, Mini Games").
    std::string live = ReadGridInlineCell(grid, row, col);
    if (live.empty() || LooksLikeJunkLabel(live)) {
        live = ReadGridCellWidgetText(grid, row, col);
    }
    if (!live.empty() && !LooksLikeJunkLabel(live)) {
        if (live == "Chat" && col == 0 && g_snap.in_game) {
            std::string sibling = ReadGridCellWidgetText(grid, row, 1);
            if (sibling.find("Select Controller") != std::string::npos) return {};
        }
        return FormatReadableCellValue(live);
    }
    std::string cached;
    {
        std::lock_guard lock(g_state_lock);
        auto it = g_grid_cells.find({grid, row, col});
        if (it != g_grid_cells.end() && !it->second.empty()) cached = it->second;
    }
    if (!cached.empty()) {
        // Offline Pause Menu shares row 6 between hidden "Chat" and visible "Select Controller"
        if (cached == "Chat" && !g_snap.in_game) return cached;
        if (cached == "Chat" && col == 0) {
            std::string sibling = ReadGridCellWidgetText(grid, row, 1);
            if (sibling.find("Select Controller") != std::string::npos) return {};
        }
        return FormatReadableCellValue(cached);
    }
    return {};
}

std::string GetGridRowText(uint32_t grid, uint32_t row, uint32_t cols) {
    cols = std::clamp<uint32_t>(cols, 1, 16);
    std::string combined;
    for (uint32_t c = 0; c < cols; c++) {
        std::string cell = GetGridCellText(grid, row, c);
        if (LooksLikeJunkLabel(cell)) continue;
        if (!combined.empty()) combined += ", ";
        combined += cell;
    }
    // Offline Pause Menu row 6 shares a cell string with hidden online "Chat"
    if (combined == "Chat, Select Controller") combined = "Select Controller";
    // Strip hidden stat label leaking onto Pause Menu "Roster Options" row
    if (combined == "Reached On Error, Roster Options") combined = "Roster Options";
    // Strip hidden template "99, " score placeholder on Play or Sim rows
    if (combined.rfind("99, ", 0) == 0 &&
        (combined.find("Quick Sim") != std::string::npos || combined.find("Play/Manage") != std::string::npos)) {
        combined = combined.substr(4);
    }
    return combined;
}

void SpeakFocus(const std::string& text, bool from_grid) {
    std::string clean = access::SanitizeText(text);
    if (LooksLikeJunkLabel(clean)) return;

    auto to_lower_ascii = [](const std::string& s) {
        std::string r = s;
        for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return r;
    };

    bool interrupt = true;
    auto now = SteadyClock::now();
    {
        std::lock_guard lock(g_state_lock);
        // Suppress leaked hidden "Stop Sim" button except on SIMPROGRESS
        if (clean == "Stop Sim" && g_last_screen_raw != "SIMPROGRESS") return;

        auto since_screen_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_screen_change).count();
        // Queue ONLY the first focus item right after a screen announcement so the screen title
        // isn't cut off; rapid restore sweeps (e.g. Pause Menu rows 2->3->4->5) interrupt/coalesce.
        if (since_screen_ms < 600 && !g_queued_initial_focus) {
            interrupt = false;
        }
        g_queued_initial_focus = true;

        // If grid just spoke within 180ms, suppress secondary widget highlight echo
        if (!from_grid) {
            auto since_grid_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_grid_speak).count();
            if (since_grid_ms < 180) return;
        }

        auto since_focus_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_focus_time).count();
        if (clean == g_last_focus_text) {
            auto since_same = std::chrono::duration_cast<std::chrono::milliseconds>(now - (from_grid ? g_last_grid_speak : g_last_highlight_speak)).count();
            if (since_same < 250) return;
        } else if (since_focus_ms < 300 && !g_last_focus_text.empty() &&
                   to_lower_ascii(clean) == to_lower_ascii(g_last_focus_text)) {
            // Suppress case-only duplicates like "Yes" then "YES" on SMARTOPTIONS Left/Right
            return;
        }
        g_last_focus_text = clean;
        g_last_focus_time = now;
        g_snap.focused_item = clean;
        if (from_grid) g_last_grid_speak = now;
        else g_last_highlight_speak = now;
    }

    LOGR("access: focus[%s] = \"%s\" (interrupt=%d)", from_grid ? "grid" : "widget", clean.c_str(), interrupt ? 1 : 0);
    access::PlayUiTick();
    access::Speak(clean, interrupt, "focus");
}

void SpeakGridSelection(uint32_t grid, uint32_t new_row, uint32_t new_col, bool horizontal, bool force_speak) {
    if (!IsGuestReadable(grid, 0x98)) return;
    uint32_t total_rows = kernel::R32(grid + 0x50);
    uint32_t total_cols = kernel::R32(grid + 0x54);
    uint32_t header_rows = kernel::R32(grid + 0x60);

    if (!force_speak) {
        std::lock_guard lock(g_state_lock);
        if (grid == g_last_grid && new_row == g_last_grid_row && new_col == g_last_grid_col) return;
    }
    {
        std::lock_guard lock(g_state_lock);
        g_last_grid = grid;
        g_last_grid_row = new_row;
        g_last_grid_col = new_col;
    }

    std::string spoken;
    bool on_keyboard = false;
    {
        std::lock_guard lock(g_state_lock);
        on_keyboard = (g_last_screen_raw == "TKEYBOARD" || g_last_screen_raw == "IGKEYBOARD");
    }
    bool calendar_or_cell_mode = on_keyboard || (total_cols == 7 && total_rows >= 4) || (total_cols >= 6 && new_col > 0);
    if (horizontal || calendar_or_cell_mode) {
        std::string cell = GetGridCellText(grid, new_row, new_col);
        if (!cell.empty()) {
            if (header_rows > 0 && new_row >= header_rows) {
                std::string hdr = GetGridCellText(grid, 0, new_col);
                if (!hdr.empty() && !LooksLikeJunkLabel(hdr) && hdr != cell) {
                    spoken = hdr + ", " + cell;
                } else {
                    spoken = cell;
                }
            } else {
                spoken = cell;
            }
        }
    } else {
        spoken = GetGridRowText(grid, new_row, total_cols);
    }
    if (spoken.empty()) {
        spoken = GetGridCellText(grid, new_row, new_col);
    }
    if (!spoken.empty()) {
        if (IsLooksLikeTemplateRow(spoken)) return;
        if (!horizontal && !calendar_or_cell_mode && total_rows > header_rows + 1 && new_row >= header_rows && new_row < total_rows) {
            spoken += ", " + std::to_string(new_row - header_rows + 1) + " of " + std::to_string(total_rows - header_rows);
        }
        SpeakFocus(spoken, true);
    } else {
        LOGR("access: GridMove(0x%X) empty text at row=%u col=%u (rows=%u cols=%u hdr=%u)",
             grid, new_row, new_col, total_rows, total_cols, header_rows);
    }
}

void HandleGridMove(uint32_t grid, uint32_t old_row, uint32_t old_col, bool horizontal) {
    if (!IsGuestReadable(grid, 0x98)) return;
    uint32_t new_row = kernel::R32(grid + 0x68);
    uint32_t new_col = kernel::R32(grid + 0x6C);

    if (new_row == old_row && new_col == old_col) return;
    SpeakGridSelection(grid, new_row, new_col, horizontal && (new_row == old_row), true);
}

void CollectWidgetSubtreeText(uint32_t node, std::vector<std::string>& out, std::unordered_set<uint32_t>& visited, int depth, bool check_visible) {
    if (!node || depth > 5 || out.size() >= 8 || visited.count(node) || !IsGuestReadable(node, 0x48)) return;
    if (check_visible && (kernel::G<uint8_t>(node + 0x28) & 0x01) == 0) return;
    visited.insert(node);

    std::string direct = ReadFETextDirect(node);
    if (!direct.empty() && !LooksLikeJunkLabel(direct)) {
        if (std::find(out.begin(), out.end(), direct) == out.end()) {
            out.push_back(direct);
        }
    }

    // CRITICAL: On FEText widgets, +0x40 is a UTF-16 string pointer, NOT a child widget pointer.
    if (IsFETextWidget(node)) return;

    uint32_t vt = kernel::R32(node);
    if (IsGuestReadable(vt, 0x60) && kernel::R32(vt + 0x34) == kFEWrapperSetHighlightAddr) {
        if (IsGuestReadable(node, 0x4C)) {
            uint32_t wrapped = kernel::R32(node + 0x48);
            if (wrapped) CollectWidgetSubtreeText(wrapped, out, visited, depth + 1, false);
        }
        return;
    }

    if (!IsFEGroupWidget(node)) return;

    uint32_t child = kernel::R32(node + 0x40);
    int siblings = 0;
    while (child && siblings < 24 && IsGuestReadable(child, 0x48)) {
        CollectWidgetSubtreeText(child, out, visited, depth + 1, check_visible);
        uint32_t next = kernel::R32(child + 0x0C);
        if (next == child) break;
        child = next;
        siblings++;
    }
}

int SumTeamRuns(uint32_t match, uint32_t offset) {
    if (!IsGuestReadable(match + offset, 128)) return 0;
    int total = 0;
    for (uint32_t i = 0; i < 128; i++) {
        total += int(kernel::G<uint8_t>(match + offset + i));
    }
    return total;
}

std::string Ordinal(int n) {
    if (n % 100 >= 11 && n % 100 <= 13) return std::to_string(n) + "th";
    switch (n % 10) {
        case 1: return std::to_string(n) + "st";
        case 2: return std::to_string(n) + "nd";
        case 3: return std::to_string(n) + "rd";
        default: return std::to_string(n) + "th";
    }
}

bool ReadCurrentPitcherStamina(uint32_t session, int& out_pct, uint32_t& out_pitcher) {
    out_pct = -1;
    out_pitcher = 0;
    if (!IsGuestReadable(session, 0x65C)) return false;
    uint32_t pitcher = kernel::R32(session + 0x658u);
    if (!pitcher || !IsGuestReadable(pitcher, 0x458)) return false;
    uint32_t comp = pitcher + 0x400u;
    if (kernel::R32(comp + 0x50u) == 0xFFu) {
        out_pct = 0;
        out_pitcher = pitcher;
        return true;
    }

    float stam = ReadGuestFloat(comp + 0x2Cu) + ReadGuestFloat(comp + 0x30u);
    if (!std::isfinite(stam) || stam < -1.0f || stam > 2.0f) return false;

    // Warmup penalty mirrors sub_00086E80 -> sub_00086DD0 exactly.
    uint32_t player_obj = kernel::R32(comp + 0x08u);
    bool warmed = (IsGuestReadable(player_obj, 0x44C) && (kernel::G<uint8_t>(player_obj + 0x448u) & 0x01u) != 0) ||
                  ((kernel::G<uint8_t>(comp + 0x48u) & 0x04u) != 0);
    if (!warmed) {
        int32_t role = int32_t(kernel::R32(comp + 0x4Cu));
        int32_t idx = (role >= 0x0F && role <= 0x13) ? (role - 0x0F) : 0;
        uint32_t req_addr = 0x00591DB0u + uint32_t(idx) * 4u;
        int32_t req = IsGuestReadable(req_addr, 4) ? int32_t(kernel::R32(req_addr)) : 0;
        int32_t cur = int32_t(kernel::R32(comp + 0x3Cu)) * 5 + int32_t(kernel::R32(comp + 0x34u));
        if (cur < 0) cur = 0;
        if (req > 0 && cur < req) {
            float warmup = std::clamp(float(cur) / float(req), 0.0f, 1.0f);
            float scale = IsGuestReadable(0x0058EB9Cu, 4) ? ReadGuestFloat(0x0058EB9Cu) : 0.0f;
            if (std::isfinite(scale) && scale >= 0.0f && scale <= 2.0f) {
                stam -= (1.0f - warmup) * scale;
            }
        }
    }

    stam = std::clamp(stam, 0.0f, 1.0f);
    out_pct = std::clamp(int(stam * 100.0f + 0.5f), 0, 100);
    out_pitcher = pitcher;
    return true;
}

std::string FormatGuestPlayerName(X86Context& ctx, uint8_t* base, uint32_t player_obj, uint32_t flag) {
    if (!base || !player_obj || !IsGuestReadable(player_obj, 0x650)) return {};
    uint32_t self_ptr = kernel::R32(player_obj + 0x56Cu);
    if (!self_ptr || !IsGuestReadable(self_ptr, 0x650)) return {};
    uint32_t sess_ptr = kernel::R32(self_ptr + 0x3E4u);
    if (!sess_ptr || !IsGuestReadable(sess_ptr, 0x6F8)) return {};
    if (ctx.esp < 0x2000u || !IsGuestReadable(ctx.esp - 0x1000u, 0x1000u)) return {};

    X86Context sub = ctx;
    uint32_t out_buf = (sub.esp - 0x100u) & ~0xFu;
    std::memset(base + out_buf, 0, 0x100u);

    sub.esp = out_buf - 0x10u;
    uint32_t args[4] = { 0xDEAD0001u, out_buf, player_obj, flag };
    std::memcpy(base + sub.esp, args, sizeof(args));

    __imp__sub_00211A90(sub, base);

    std::string name = ReadGuestUtf16(out_buf, 64);
    if (name.empty() || LooksLikeJunkLabel(name)) return {};
    return name;
}

void UpdateLiveMatchState(X86Context& ctx, uint8_t* base) {
    uint32_t app = kernel::R32(0x00659E24);
    if (!app) app = kernel::R32(0x0065A690);
    if (!IsGuestReadable(app, 0x10)) return;
    uint32_t session = kernel::R32(app + 0x08);
    if (!IsGuestReadable(session, 0x704)) return;
    uint32_t bb_state = kernel::R32(session + 0x6F4);
    if (!IsGuestReadable(bb_state, 0x18)) return;
    uint32_t match = kernel::R32(bb_state + 0x14);
    if (!IsGuestReadable(match, 0x1CA4)) return;

    int inning = int(kernel::G<uint8_t>(match + 0x1C98)) + 1;
    int outs = int(kernel::G<uint8_t>(match + 0x1C99));
    int strikes = int(kernel::G<uint8_t>(match + 0x1C9A));
    int balls = int(kernel::G<uint8_t>(match + 0x1C9B));
    // EA team index 0 = Home (SCORE2 at +0x1A4, ctrl at setup+0x70),
    // team index 1 = Away (SCORE1 at +0xFF0, ctrl at setup+0x74).
    // match+0x1C9E is the batting team index (1 = Away / Top, 0 = Home / Bottom).
    bool top = (kernel::G<uint8_t>(match + 0x1C9E) != 0);
    int home_score = SumTeamRuns(match, 0x1A4);
    int away_score = SumTeamRuns(match, 0xFF0);

    // Determine human batting / pitching sides from bb_state + 0x10 (setup)
    uint32_t setup = kernel::R32(bb_state + 0x10);
    bool human_batting = false;
    bool human_pitching = false;
    if (IsGuestReadable(setup, 0x78)) {
        uint32_t home_ctrl = kernel::R32(setup + 0x70);
        uint32_t away_ctrl = kernel::R32(setup + 0x74);
        human_batting = top ? (away_ctrl != 0xFFFFFFFFu) : (home_ctrl != 0xFFFFFFFFu);
        human_pitching = top ? (home_ctrl != 0xFFFFFFFFu) : (away_ctrl != 0xFFFFFFFFu);
    }

    // Sanity bounds so we never announce garbage memory during load
    if (inning < 1 || inning > 40 || outs < 0 || outs > 3 || strikes < 0 || strikes > 3 || balls < 0 || balls > 4) return;
    if (away_score < 0 || away_score > 99 || home_score < 0 || home_score > 99) return;

    int stam_pct = -1;
    uint32_t pitcher_ptr = 0;
    bool have_stamina = ReadCurrentPitcherStamina(session, stam_pct, pitcher_ptr);
    if (!pitcher_ptr && IsGuestReadable(session, 0x65C)) {
        pitcher_ptr = kernel::R32(session + 0x658u);
    }
    uint32_t batter_ptr = IsGuestReadable(session, 0x680) ? kernel::R32(session + 0x67Cu) : 0u;

    bool need_pitcher = false;
    bool need_batter = false;
    {
        std::lock_guard lock(g_state_lock);
        need_pitcher = (pitcher_ptr != 0 && (pitcher_ptr != g_last_named_pitcher || g_snap.pitcher_name.empty()));
        need_batter = (batter_ptr != 0 && (batter_ptr != g_last_named_batter || g_snap.batter_name.empty()));
    }
    std::string resolved_pitcher = need_pitcher ? FormatGuestPlayerName(ctx, base, pitcher_ptr, 0u) : std::string{};
    std::string resolved_batter = need_batter ? FormatGuestPlayerName(ctx, base, batter_ptr, 0u) : std::string{};
    bool log_stamina = false;
    bool log_pitcher_name = false;
    bool log_batter_name = false;

    std::vector<std::string> announcements;
    std::string phase_hint;
    {
        std::lock_guard lock(g_state_lock);
        g_snap.in_game = true;
        g_snap.inning = inning;
        g_snap.top_inning = top;
        g_snap.outs = outs;
        g_snap.strikes = strikes;
        g_snap.balls = balls;
        g_snap.away_score = away_score;
        g_snap.home_score = home_score;
        if (!resolved_pitcher.empty()) {
            if (g_snap.pitcher_name != resolved_pitcher || g_last_named_pitcher != pitcher_ptr) {
                log_pitcher_name = true;
            }
            g_snap.pitcher_name = resolved_pitcher;
            g_last_named_pitcher = pitcher_ptr;
        }
        if (!resolved_batter.empty()) {
            if (g_snap.batter_name != resolved_batter || g_last_named_batter != batter_ptr) {
                log_batter_name = true;
            }
            g_snap.batter_name = resolved_batter;
            g_last_named_batter = batter_ptr;
        }
        if (have_stamina) {
            g_snap.pitcher_stamina_pct = stam_pct;
            g_snap.pitcher_stamina = std::to_string(stam_pct) + " percent";
            bool half_changed = (g_have_live_state && (inning != g_prev_inning || top != g_prev_top));
            if (pitcher_ptr != g_last_stamina_pitcher || half_changed) {
                g_last_stamina_pitcher = pitcher_ptr;
                g_stamina_alert_tier = 100;
                g_last_logged_stamina = stam_pct;
                log_stamina = true;
            } else if (g_last_logged_stamina < 0 || std::abs(stam_pct - g_last_logged_stamina) >= 5) {
                g_last_logged_stamina = stam_pct;
                log_stamina = true;
            }
            if (g_have_live_state && human_pitching && access::g_auto_announce_events) {
                if (stam_pct <= 15 && g_stamina_alert_tier > 15) {
                    g_stamina_alert_tier = 15;
                    announcements.push_back("Pitcher exhausted, stamina " + std::to_string(stam_pct) + " percent. Consider going to the bullpen.");
                } else if (stam_pct <= 25 && g_stamina_alert_tier > 25) {
                    g_stamina_alert_tier = 25;
                    announcements.push_back("Pitcher low energy, stamina " + std::to_string(stam_pct) + " percent.");
                } else if (stam_pct <= 35 && g_stamina_alert_tier > 35) {
                    g_stamina_alert_tier = 35;
                    announcements.push_back("Pitcher getting tired, stamina " + std::to_string(stam_pct) + " percent.");
                } else if (stam_pct <= 50 && g_stamina_alert_tier > 50) {
                    g_stamina_alert_tier = 50;
                    announcements.push_back("Pitcher stamina at " + std::to_string(stam_pct) + " percent.");
                }
            }
        }
        g_human_batting = human_batting;
        g_human_pitching = human_pitching;

        auto menu_ms = std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - g_last_menu_frame).count();
        if (menu_ms >= 400) {
            if (g_ball_in_play) {
                g_snap.phase = human_pitching ? access::GamePhase::GameplayFielding : access::GamePhase::GameplayBaserunning;
            } else if (human_pitching) {
                g_snap.phase = access::GamePhase::GameplayPitching;
            } else if (human_batting) {
                g_snap.phase = access::GamePhase::GameplayBatting;
            }

            int half_key = inning * 2 + (top ? 0 : 1);
            if (half_key != g_last_phase_hint_half && (human_batting || human_pitching)) {
                g_last_phase_hint_half = half_key;
                g_prev_zone_hint_key.clear();
                g_bat_aim_initialized = false;
                if (access::g_hints_mode && !access::InAccessibilityMode()) {
                    if (human_batting) {
                        phase_hint = "You are batting. Listen for one, two, bell, then press A on the bell.";
                    } else if (human_pitching) {
                        phase_hint = "You are pitching. Pick a pitch with A, B, X, Y, or R B, then aim with the Left Stick.";
                    }
                }
            }
        }

        if (g_have_live_state && access::g_auto_announce_events) {
            if (inning != g_prev_inning || top != g_prev_top) {
                g_snap.runner_1st = g_snap.runner_2nd = g_snap.runner_3rd = false;
                g_ball_in_play = false;
                std::ostringstream oss;
                oss << (top ? "Top of the " : "Bottom of the ") << Ordinal(inning)
                    << ". Away " << away_score << ", Home " << home_score << ".";
                announcements.push_back(oss.str());
            } else {
                if (away_score != g_prev_away || home_score != g_prev_home) {
                    std::ostringstream oss;
                    oss << "Score update. Away " << away_score << ", Home " << home_score << ".";
                    announcements.push_back(oss.str());
                }
                if (outs != g_prev_outs && outs > 0 && outs <= 3) {
                    announcements.push_back(outs == 3 ? "Three outs." : (std::to_string(outs) + (outs == 1 ? " out." : " outs.")));
                } else if (balls != g_prev_balls || strikes != g_prev_strikes) {
                    if (balls > g_prev_balls) {
                        announcements.push_back("Ball " + std::to_string(balls) + ", " + std::to_string(balls) + " and " + std::to_string(strikes) + ".");
                    } else if (strikes > g_prev_strikes) {
                        announcements.push_back("Strike " + std::to_string(strikes) + ", " + std::to_string(balls) + " and " + std::to_string(strikes) + ".");
                    }
                }
            }
        }

        g_have_live_state = true;
        g_prev_inning = inning;
        g_prev_top = top;
        g_prev_outs = outs;
        g_prev_strikes = strikes;
        g_prev_balls = balls;
        g_prev_away = away_score;
        g_prev_home = home_score;
    }

    if (log_pitcher_name) {
        LOGR("access: pitcher = \"%s\" (ptr=0x%08X)", resolved_pitcher.c_str(), pitcher_ptr);
    }
    if (log_batter_name) {
        LOGR("access: batter = \"%s\" (ptr=0x%08X)", resolved_batter.c_str(), batter_ptr);
    }
    if (log_stamina) {
        LOGR("access: pitcher_stamina %d%% (pitcher=0x%X)", stam_pct, pitcher_ptr);
    }
    for (const auto& msg : announcements) {
        access::SpeakNotification(msg, true);
    }
    if (!phase_hint.empty()) {
        access::Speak(phase_hint, false, "hint");
    }

    // Track play state for diagnostics only (real cues driven by BASEBALLEVENT & Ball::GetPosition)
    uint32_t p6fc = kernel::R32(session + 0x6FC);
    if (IsGuestReadable(p6fc, 0x08)) {
        uint32_t p04 = kernel::R32(p6fc + 0x04);
        if (IsGuestReadable(p04, 0x570)) {
            uint32_t p568 = kernel::R32(p04 + 0x568);
            if (IsGuestReadable(p568, 0x18)) {
                int play_state = int(kernel::R32(p568 + 0x14));
                if (play_state != g_prev_play_state) {
                    if (play_state >= 0 && play_state <= 20) {
                        LOGI("access: play_state %d -> %d", g_prev_play_state, play_state);
                    }
                    g_prev_play_state = play_state;
                }
            }
        }
    }
}

void SampleStrikeZoneAim() {
    auto now = SteadyClock::now();
    if (std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_aim_sample).count() < 45) return;
    g_last_aim_sample = now;

    if (!access::g_access_enabled || access::InAccessibilityMode()) return;

    bool batting_pre_pitch = false;
    {
        std::lock_guard lock(g_state_lock);
        auto menu_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_menu_frame).count();
        batting_pre_pitch = g_snap.in_game && menu_ms >= 400 &&
                            g_snap.phase == access::GamePhase::GameplayBatting &&
                            !g_ball_in_play && !g_batting_pitch_in_flight;
    }
    if (!batting_pre_pitch) return;

    input::Pad raw = input::PollRaw(0);
    float lx = 0.0f, ly = 0.0f;
    if (raw.connected) {
        lx = std::clamp(raw.lx / 32767.0f, -1.0f, 1.0f);
        ly = std::clamp(raw.ly / 32767.0f, -1.0f, 1.0f);
    } else {
        access::GetPlayerLeftStick(lx, ly);
    }
    int sx = (lx < -0.30f) ? -1 : (lx > 0.30f ? 1 : 0);
    int sy = (ly < -0.30f) ? -1 : (ly > 0.30f ? 1 : 0);

    bool play_cue = false;
    std::string hint;
    {
        std::lock_guard lock(g_state_lock);
        if (!g_bat_aim_initialized) {
            g_prev_bat_aim_sx = sx;
            g_prev_bat_aim_sy = sy;
            g_bat_aim_initialized = true;
            return;
        }
        if (sx != g_prev_bat_aim_sx || sy != g_prev_bat_aim_sy) {
            g_prev_bat_aim_sx = sx;
            g_prev_bat_aim_sy = sy;
            play_cue = true;
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_bat_aim_hint).count();
            if (access::g_hints_mode && ms >= 220) {
                g_last_bat_aim_hint = now;
                hint = "Aim " + FormatZoneLocation(sx * 0.6f, sy * 0.6f) + ".";
            }
        }
    }
    if (play_cue) {
        access::PlayBattingAimCue(sx * 0.85f, sy * 0.85f, false);
    }
    if (!hint.empty()) {
        access::Speak(hint, true, "hint");
    }
}

}  // namespace

namespace access {

GameSnapshot GetGameSnapshot() {
    std::lock_guard lock(g_state_lock);
    GameSnapshot s = g_snap;
    if (!s.in_game) {
        s.menu_open = true;
    } else {
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - g_last_menu_frame).count();
        s.menu_open = (ms < 400);
    }
    return s;
}

}  // namespace access

// ============================================================================
// Localization & Dialog Hooks
// ============================================================================

X86_FUNC(sub_001A3D20) {
    uint32_t lang = kernel::R32(ctx.esp + 4);
    uint8_t is_fe = kernel::G<uint8_t>(ctx.esp + 8);
    __imp__sub_001A3D20(ctx, base);
    LOGR("access: LocManager::Load(lang=%u, frontend=%u)", lang, uint32_t(is_fe));
    if (is_fe != 0) {
        bool announce_intro = false;
        {
            std::lock_guard lock(g_state_lock);
            if (!g_intro_announced && g_last_screen_raw.empty()) {
                g_intro_announced = true;
                announce_intro = true;
            }
        }
        if (announce_intro) {
            access::Speak("Intro video. Press Start or A to skip.", false, "screen");
        }
    }
}

X86_FUNC(sub_001A3DB0) {
    uint32_t loc_id = kernel::R32(ctx.esp + 4);
    __imp__sub_001A3DB0(ctx, base);
    DepthGuard guard;
    if (!guard.entered || !ctx.eax) return;
    std::string s = ReadGuestUtf16(ctx.eax);
    if (!s.empty() && !LooksLikeJunkLabel(s)) {
        {
            std::lock_guard lock(g_state_lock);
            g_loc_cache[loc_id] = s;
        }
        RecordScreenLine(s, false);
        static std::unordered_set<uint32_t> s_logged_ids;
        if (s_logged_ids.size() < 40 && s_logged_ids.insert(loc_id).second) {
            LOGR("access: LOC[0x%X] = \"%s\"", loc_id, s.c_str());
        }
    }
}

static bool LooksLikeVersionString(const std::string& s) {
    if (s.size() < 5 || s.size() > 16) return false;
    int dots = 0;
    for (unsigned char c : s) {
        if (c == '.') dots++;
        else if (c < '0' || c > '9') return false;
    }
    return dots >= 2;
}

X86_FUNC(sub_0028B670) {
    uint32_t mc_id = kernel::R32(ctx.esp + 4);
    __imp__sub_0028B670(ctx, base);
    DepthGuard guard;
    if (!guard.entered || !ctx.eax || mc_id <= 2) return;
    std::string s = ReadGuestUtf16(ctx.eax);
    if (!s.empty() && !LooksLikeJunkLabel(s) && !LooksLikeVersionString(s)) {
        LOGR("access: MC_ENG[0x%X] = \"%s\"", mc_id, s.c_str());
        RecordScreenLine(s, true);
    }
}

X86_FUNC(sub_001FF150) {
    // FEPopup::SetMessageAndButtons(...) — called by every modal popup in MVP 2005
    // (injuries, ejections, mandatory substitutions, substitution complete, bullpen calls, quit confirms).
    uint32_t popup = ctx.ecx;
    __imp__sub_001FF150(ctx, base);
    DepthGuard guard;
    if (!guard.entered || !IsGuestReadable(popup, 0x518)) return;

    uint32_t msg_ptr = kernel::R32(popup + 0x30C);
    std::string msg = ReadGuestUtf16(msg_ptr, 320);
    if (msg.empty() || LooksLikeJunkLabel(msg)) return;

    int32_t btn_count = int32_t(kernel::R32(popup + 0x2F0));
    if (btn_count < 0) btn_count = 0;
    if (btn_count > 4) btn_count = 4;

    constexpr uint32_t kBtnOffsets[4] = {0x310u, 0x392u, 0x414u, 0x496u};
    std::vector<std::string> btns;
    for (int32_t i = 0; i < btn_count; i++) {
        std::string b = ReadGuestUtf16(popup + kBtnOffsets[i], 64);
        if (!b.empty() && !LooksLikeJunkLabel(b)) {
            btns.push_back(std::move(b));
        }
    }

    std::string spoken = msg;
    char last_ch = spoken.back();
    if (last_ch != '.' && last_ch != '!' && last_ch != '?') {
        spoken.push_back('.');
    }
    if (btns.size() == 1) {
        spoken += " Press A for " + btns[0] + ".";
    } else if (btns.size() >= 2) {
        spoken += " Options: ";
        for (size_t i = 0; i < btns.size(); i++) {
            if (i > 0) spoken += ", ";
            spoken += btns[i];
        }
        spoken += ". Use Up and Down, then press A.";
    }

    {
        std::lock_guard lock(g_state_lock);
        auto now = SteadyClock::now();
        g_last_popup_speak = now;
        g_last_menu_frame = now;
        g_snap.menu_open = true;
        g_snap.focused_item = spoken;
        g_last_focus_text = spoken;
    }
    RecordScreenLine(msg, false);
    LOGR("access: Popup[0x%X] btns=%zu \"%s\"", popup, btns.size(), spoken.c_str());
    access::PlayUiTick();
    access::Speak(spoken, true, "dialog");
}

// ============================================================================
// FE Text, Grid, Highlight, Screen Activation & Legend Hooks
// ============================================================================

static bool IsLooksLikeVirtualKeyboardRow(const std::string& s);

X86_FUNC(sub_00210170) {
    // thiscall: FEText::SetTextUtf16(const uint16_t* text), ret 0x04
    uint32_t widget = ctx.ecx;
    uint32_t text_ptr = kernel::R32(ctx.esp + 4);
    std::string txt = ReadGuestUtf16(text_ptr, 160);
    __imp__sub_00210170(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;
    if (txt.empty()) {
        std::lock_guard lock(g_state_lock);
        g_widget_text.erase(widget);
        return;
    }
    if (LooksLikeJunkLabel(txt)) return;

    static uint32_t s_txt_count = 0;
    if (s_txt_count < 30) {
        s_txt_count++;
        LOGR("access: SetText[0x%X] = \"%s\"", widget, txt.c_str());
    }
    std::string old_txt;
    bool should_speak_change = false;
    {
        std::lock_guard lock(g_state_lock);
        auto it = g_widget_text.find(widget);
        if (it != g_widget_text.end()) old_txt = it->second;
        g_widget_text[widget] = txt;
        auto since_screen_ms = std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - g_last_screen_change).count();
        auto since_menu_ms = std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - g_last_menu_frame).count();
        bool menu_open_now = !g_snap.in_game || since_menu_ms < 400;
        if (txt != old_txt && !old_txt.empty() && g_in_grid_move == 0 && since_screen_ms >= 400 && menu_open_now) {
            should_speak_change = true;
        }
    }
    bool is_dialog = false;
    {
        std::lock_guard lock(g_state_lock);
        auto since_popup_ms = std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - g_last_popup_speak).count();
        if (since_popup_ms >= 500) {
            is_dialog = (txt.size() >= 28 && txt.find(' ') != std::string::npos &&
                         (txt.find('?') != std::string::npos || txt.find("Xbox") != std::string::npos ||
                          txt.find("save") != std::string::npos || txt.find("Profile") != std::string::npos ||
                          txt.find("Error") != std::string::npos || txt.find("corrupt") != std::string::npos));
        }
    }
    RecordScreenLine(txt, is_dialog);
    if (should_speak_change && !is_dialog && IsGuestReadable(widget, 0x2C) &&
        (kernel::G<uint8_t>(widget + 0x28) & 0x0B) == 0x0B && !IsLooksLikeVirtualKeyboardRow(txt)) {
        SpeakFocus(txt, false);
    }
}

X86_FUNC(sub_001DAE80) {
    // thiscall: FEText::SetTextAscii(const char* text), ret 0x04
    uint32_t widget = ctx.ecx;
    uint32_t text_ptr = kernel::R32(ctx.esp + 4);
    std::string txt = ReadGuestAscii(text_ptr, 160);
    __imp__sub_001DAE80(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;
    if (txt.empty()) {
        std::lock_guard lock(g_state_lock);
        g_widget_text.erase(widget);
        return;
    }
    if (LooksLikeJunkLabel(txt)) return;

    std::string old_txt;
    bool should_speak_change = false;
    {
        std::lock_guard lock(g_state_lock);
        auto it = g_widget_text.find(widget);
        if (it != g_widget_text.end()) old_txt = it->second;
        g_widget_text[widget] = txt;
        auto since_screen_ms = std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - g_last_screen_change).count();
        auto since_menu_ms = std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - g_last_menu_frame).count();
        bool menu_open_now = !g_snap.in_game || since_menu_ms < 400;
        if (txt != old_txt && !old_txt.empty() && g_in_grid_move == 0 && since_screen_ms >= 400 && menu_open_now) {
            should_speak_change = true;
        }
    }
    bool is_dialog = false;
    {
        std::lock_guard lock(g_state_lock);
        auto since_popup_ms = std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - g_last_popup_speak).count();
        if (since_popup_ms >= 500) {
            is_dialog = (txt.size() >= 28 && txt.find(' ') != std::string::npos &&
                         (txt.find('?') != std::string::npos || txt.find("Xbox") != std::string::npos ||
                          txt.find("save") != std::string::npos || txt.find("Profile") != std::string::npos ||
                          txt.find("Error") != std::string::npos || txt.find("corrupt") != std::string::npos));
        }
    }
    RecordScreenLine(txt, is_dialog);
    if (should_speak_change && !is_dialog && IsGuestReadable(widget, 0x2C) &&
        (kernel::G<uint8_t>(widget + 0x28) & 0x0B) == 0x0B && !IsLooksLikeVirtualKeyboardRow(txt)) {
        SpeakFocus(txt, false);
    }
    CapturePitchNameIfKnown(txt, widget);
}

X86_FUNC(sub_001F60A0) {
    // thiscall: FEText::SetLocID(uint32_t loc_id), ret 0x04
    uint32_t widget = ctx.ecx;
    uint32_t loc_id = kernel::R32(ctx.esp + 4);
    std::string old_txt;
    {
        std::lock_guard lock(g_state_lock);
        auto it = g_widget_text.find(widget);
        if (it != g_widget_text.end()) old_txt = it->second;
    }
    __imp__sub_001F60A0(ctx, base);
    DepthGuard guard;
    if (!guard.entered || loc_id == 0xFFFFFFFFu) return;

    std::string txt;
    {
        std::lock_guard lock(g_state_lock);
        auto it = g_loc_cache.find(loc_id);
        if (it != g_loc_cache.end()) txt = it->second;
    }
    if (txt.empty() && IsGuestReadable(widget, 0x04)) {
        txt = ReadFETextDirect(widget);
    }
    if (txt.empty() || LooksLikeJunkLabel(txt)) return;

    bool should_speak_change = false;
    {
        std::lock_guard lock(g_state_lock);
        auto it = g_widget_text.find(widget);
        bool already_updated = (it != g_widget_text.end() && it->second == txt);
        g_widget_text[widget] = txt;
        auto now = SteadyClock::now();
        auto since_screen_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_screen_change).count();
        auto since_menu_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_menu_frame).count();
        auto since_carousel_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_carousel_speak).count();
        bool menu_open_now = !g_snap.in_game || since_menu_ms < 400;
        if (!already_updated && txt != old_txt && !old_txt.empty() &&
            g_in_grid_move == 0 && since_screen_ms >= 400 && since_carousel_ms >= 150 && menu_open_now) {
            should_speak_change = true;
        }
    }
    RecordScreenLine(txt, false);
    if (should_speak_change && IsGuestReadable(widget, 0x2C) &&
        (kernel::G<uint8_t>(widget + 0x28) & 0x0B) == 0x0B && !IsLooksLikeVirtualKeyboardRow(txt)) {
        SpeakFocus(txt, false);
    }
}

static void RecordGridSetCell(uint32_t grid, uint32_t row, uint32_t col, uint32_t text_ptr) {
    if (row > 200 || col > 32) return;
    std::string txt = ReadGuestUtf16(text_ptr, 128);
    if (txt.empty() || LooksLikeJunkLabel(txt)) return;
    static uint32_t s_gc = 0;
    if (s_gc < 25) { s_gc++; LOGR("access: GridCell[0x%X](%u,%u) = \"%s\"", grid, row, col, txt.c_str()); }
    std::string old_cell;
    bool speak_updated_row = false;
    uint32_t total_cols = 1;
    {
        std::lock_guard lock(g_state_lock);
        auto it = g_grid_cells.find({grid, row, col});
        if (it != g_grid_cells.end()) old_cell = it->second;
        g_grid_cells[{grid, row, col}] = txt;
        auto since_screen_ms = std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - g_last_screen_change).count();
        if (g_in_grid_move == 0 && since_screen_ms >= 400 && txt != old_cell && !old_cell.empty() &&
            grid == g_last_grid && IsGuestReadable(grid, 0x74) && row == kernel::R32(grid + 0x68)) {
            total_cols = kernel::R32(grid + 0x54);
            speak_updated_row = true;
        }
    }
    bool is_dialog = false;
    {
        std::lock_guard lock(g_state_lock);
        auto since_popup_ms = std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - g_last_popup_speak).count();
        if (since_popup_ms >= 500) {
            is_dialog = (txt.size() >= 28 && txt.find(' ') != std::string::npos &&
                         (txt.find('?') != std::string::npos || txt.find("Xbox") != std::string::npos ||
                          txt.find("save") != std::string::npos || txt.find("Profile") != std::string::npos ||
                          txt.find("Error") != std::string::npos || txt.find("corrupt") != std::string::npos));
        }
    }
    RecordScreenLine(txt, is_dialog);
    if (speak_updated_row && !is_dialog) {
        std::string row_txt = GetGridRowText(grid, row, total_cols);
        if (!row_txt.empty() && !IsLooksLikeVirtualKeyboardRow(row_txt)) {
            SpeakFocus(row_txt, true);
        }
    }
}

X86_FUNC(sub_001D8890) {
    // thiscall: (row, col, utf16_text, flags), ret 0x10
    uint32_t grid = ctx.ecx;
    uint32_t row = kernel::R32(ctx.esp + 4);
    uint32_t col = kernel::R32(ctx.esp + 8);
    uint32_t txt_ptr = kernel::R32(ctx.esp + 12);
    __imp__sub_001D8890(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;
    RecordGridSetCell(grid, row, col, txt_ptr);
}

X86_FUNC(sub_001D8930) {
    // thiscall: (row, col, utf16_text, flags), ret 0x10
    uint32_t grid = ctx.ecx;
    uint32_t row = kernel::R32(ctx.esp + 4);
    uint32_t col = kernel::R32(ctx.esp + 8);
    uint32_t txt_ptr = kernel::R32(ctx.esp + 12);
    __imp__sub_001D8930(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;
    RecordGridSetCell(grid, row, col, txt_ptr);
}

X86_FUNC(sub_001D85A0) {
    // thiscall: (row, col, utf16_text, flags), ret 0x10
    uint32_t grid = ctx.ecx;
    uint32_t row = kernel::R32(ctx.esp + 4);
    uint32_t col = kernel::R32(ctx.esp + 8);
    uint32_t txt_ptr = kernel::R32(ctx.esp + 12);
    __imp__sub_001D85A0(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;
    RecordGridSetCell(grid, row, col, txt_ptr);
}

static bool IsWidgetVisibleEnabled(uint32_t w) {
    if (!IsGuestReadable(w, 0x2C)) return false;
    uint8_t flags = kernel::G<uint8_t>(w + 0x28);
    // Bit 0x01 = visible, Bit 0x02 = enabled/focusable
    return (flags & 0x03) == 0x03;
}

static bool IsLooksLikeVirtualKeyboardRow(const std::string& s) {
    if (s.find("Q, A, Z, Clear") == 0 || s.find("W, A, C, Space") == 0 ||
        s.find("2, E, D, C") == 0 || s.find("1, Q, A, Z") == 0 ||
        s.find("1, 2, 3, 4, 5") == 0 || s.find("A, S, D, F, G") == 0) {
        return true;
    }
    // General heuristic: >= 5 comma-separated 1-char tokens (e.g. keyboard row on hidden panel)
    int tokens = 0, single_char = 0;
    size_t pos = 0;
    while (pos < s.size()) {
        size_t comma = s.find(", ", pos);
        std::string tok = (comma == std::string::npos) ? s.substr(pos) : s.substr(pos, comma - pos);
        if (!tok.empty()) {
            tokens++;
            if (tok.size() == 1) single_char++;
        }
        if (comma == std::string::npos) break;
        pos = comma + 2;
    }
    return tokens >= 5 && single_char >= 4;
}

static void WrapGridMove(uint32_t grid, bool horizontal, void (*orig)(X86Context&, uint8_t*), X86Context& ctx, uint8_t* base, const char* tag) {
    uint32_t old_r = IsGuestReadable(grid, 0x74) ? kernel::R32(grid + 0x68) : 0;
    uint32_t old_c = IsGuestReadable(grid, 0x74) ? kernel::R32(grid + 0x6C) : 0;
    uint32_t total_cols = IsGuestReadable(grid, 0x74) ? kernel::R32(grid + 0x54) : 1;
    std::string before_row;
    if (horizontal && IsGuestReadable(grid, 0x98)) {
        before_row = GetGridRowText(grid, old_r, total_cols);
    }
    {
        GridMoveGuard mg;
        orig(ctx, base);
    }
    DepthGuard guard;
    if (!guard.entered) return;
    if (IsGuestReadable(grid, 0x74)) {
        uint32_t new_r = kernel::R32(grid + 0x68);
        uint32_t new_c = kernel::R32(grid + 0x6C);
        if (new_r != old_r || new_c != old_c) {
            if (tag) LOGR("access: %s(0x%X) r:%u->%u c:%u->%u", tag, grid, old_r, new_r, old_c, new_c);
            HandleGridMove(grid, old_r, old_c, horizontal);
            return;
        }
        // In-place option/slider value change on Left/Right when row/col didn't change
        if (horizontal && IsGuestReadable(grid, 0x98)) {
            std::string after_row = GetGridRowText(grid, new_r, kernel::R32(grid + 0x54));
            if (!after_row.empty() && after_row != before_row && !IsLooksLikeVirtualKeyboardRow(after_row)) {
                SpeakFocus(after_row, true);
            }
        }
    }
}

X86_FUNC(sub_001D83E0) { WrapGridMove(ctx.ecx, false, __imp__sub_001D83E0, ctx, base, "GridMoveRow"); }
X86_FUNC(sub_001D84C0) { WrapGridMove(ctx.ecx, true, __imp__sub_001D84C0, ctx, base, "GridMoveCol"); }
X86_FUNC(sub_001F3A80) { WrapGridMove(ctx.ecx, false, __imp__sub_001F3A80, ctx, base, "GridUp"); }
X86_FUNC(sub_001F3B80) { WrapGridMove(ctx.ecx, true, __imp__sub_001F3B80, ctx, base, "GridLeft"); }
X86_FUNC(sub_001F3BD0) { WrapGridMove(ctx.ecx, false, __imp__sub_001F3BD0, ctx, base, "GridDown"); }
X86_FUNC(sub_001F3CD0) { WrapGridMove(ctx.ecx, true, __imp__sub_001F3CD0, ctx, base, "GridRight"); }
X86_FUNC(sub_001F3D20) { WrapGridMove(ctx.ecx, true, __imp__sub_001F3D20, ctx, base, "GridRightAlt"); }
X86_FUNC(sub_001F3EF0) { WrapGridMove(ctx.ecx, true, __imp__sub_001F3EF0, ctx, base, "GridLeftAlt"); }

static std::string ReadScrollGroupText(uint32_t sg) {
    if (!sg || !IsGuestReadable(sg, 0x28)) return {};
    uint32_t sg_depth = kernel::R32(sg + 0x24);
    uint32_t node = kernel::R32(sg + 0x08);
    std::vector<std::string> parts;
    std::unordered_set<uint32_t> visited;
    int steps = 0;
    while (node && steps < 64 && !visited.count(node) && IsGuestReadable(node, 0x2C)) {
        visited.insert(node);
        uint32_t depth = kernel::R32(node + 0x24);
        if (depth <= sg_depth) break;
        uint32_t ntype = kernel::R32(node + 0x20);
        if (ntype == 0x0A || ntype == 0x09) {
            std::string txt = ReadFETextDirect(node);
            if (txt.empty() && ntype == 0x09) {
                std::vector<std::string> sub;
                std::unordered_set<uint32_t> sub_vis;
                CollectWidgetSubtreeText(node, sub, sub_vis, 0);
                for (const auto& s : sub) {
                    if (!s.empty() && !LooksLikeJunkLabel(s)) { txt = s; break; }
                }
            }
            if (!txt.empty() && !LooksLikeJunkLabel(txt) &&
                std::find(parts.begin(), parts.end(), txt) == parts.end()) {
                parts.push_back(txt);
                if (parts.size() >= 3) break;
            }
        }
        uint32_t next = kernel::R32(node + 0x08);
        if (next == node) break;
        node = next;
        steps++;
    }
    if (parts.empty()) return {};
    std::string out;
    for (size_t i = 0; i < parts.size(); i++) {
        if (i > 0) out += ", ";
        out += parts[i];
    }
    return out;
}

static void WrapScrollGroupStep(uint32_t sg, void (*orig)(X86Context&, uint8_t*),
                                X86Context& ctx, uint8_t* base, const char* tag) {
    std::string before = ReadScrollGroupText(sg);
    orig(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;
    std::string after = ReadScrollGroupText(sg);
    if (after.empty() || LooksLikeJunkLabel(after)) return;

    bool should_speak = false;
    {
        std::lock_guard lock(g_state_lock);
        auto now = SteadyClock::now();
        auto since_carousel = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_carousel_speak).count();
        auto since_screen = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_screen_change).count();
        if (since_screen >= 300 && since_carousel >= 120 && (after != before || before.empty())) {
            should_speak = true;
            g_last_carousel_speak = now;
        }
    }
    if (should_speak) {
        LOGR("access: %s(0x%X) \"%s\" -> \"%s\"", tag, sg, before.c_str(), after.c_str());
        SpeakFocus(after, true);
    }
}

X86_FUNC(sub_001F5F30) { WrapScrollGroupStep(ctx.ecx, __imp__sub_001F5F30, ctx, base, "ScrollGroupNext"); }
X86_FUNC(sub_001F5FD0) { WrapScrollGroupStep(ctx.ecx, __imp__sub_001F5FD0, ctx, base, "ScrollGroupPrev"); }

static void WrapSliderStep(uint32_t slider, void (*orig)(X86Context&, uint8_t*),
                           X86Context& ctx, uint8_t* base, const char* tag) {
    int32_t old_val = IsGuestReadable(slider, 0x48) ? int32_t(kernel::R32(slider + 0x44)) : -1;
    orig(ctx, base);
    DepthGuard guard;
    if (!guard.entered || g_in_grid_move > 0 || !IsGuestReadable(slider, 0x48)) return;
    {
        std::lock_guard lock(g_state_lock);
        auto since_grid_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            SteadyClock::now() - g_last_grid_speak).count();
        if (since_grid_ms < 100) return;  // Suppress scrollbar sync echo during grid row moves
    }
    uint8_t enabled = IsGuestReadable(slider, 0x2C) ? (kernel::G<uint8_t>(slider + 0x28) & 0x02) : 0;
    if (!enabled) return;
    int32_t max_val = int32_t(kernel::R32(slider + 0x40));
    int32_t cur_val = int32_t(kernel::R32(slider + 0x44));
    if (max_val <= 1 || cur_val < 0 || cur_val >= max_val) return;

    std::string spoken;
    if (max_val == 101) {
        spoken = std::to_string(cur_val) + " percent";
    } else if (max_val == 100) {
        spoken = std::to_string(cur_val + 1) + " of " + std::to_string(max_val);
    } else {
        spoken = std::to_string(cur_val) + " of " + std::to_string(max_val - 1);
    }
    if (cur_val == old_val) {
        spoken += (cur_val == 0) ? ", minimum" : ", maximum";
    }
    LOGR("access: %s(0x%X) %d->%d/%d (\"%s\")", tag, slider, old_val, cur_val, max_val, spoken.c_str());
    SpeakFocus(spoken, true);
}

X86_FUNC(sub_001DA280) { WrapSliderStep(ctx.ecx, __imp__sub_001DA280, ctx, base, "SliderDec"); }
X86_FUNC(sub_001DA2D0) { WrapSliderStep(ctx.ecx, __imp__sub_001DA2D0, ctx, base, "SliderInc"); }

X86_FUNC(sub_001EBB40) {
    // TKeyboard/IGKeyboard::MoveVertical(int dir), ret 0x04
    uint32_t kb = ctx.ecx;
    uint32_t grid = IsGuestReadable(kb, 0x3A0) ? kernel::R32(kb + 0x39C) : 0;
    uint32_t old_r = (grid && IsGuestReadable(grid, 0x74)) ? kernel::R32(grid + 0x68) : 0;
    uint32_t old_c = (grid && IsGuestReadable(grid, 0x74)) ? kernel::R32(grid + 0x6C) : 0;
    {
        GridMoveGuard mg;
        __imp__sub_001EBB40(ctx, base);
    }
    DepthGuard guard;
    if (!guard.entered || !grid) return;
    HandleGridMove(grid, old_r, old_c, false);
}

X86_FUNC(sub_001D7E80) {
    // FEGrid::SetHighlight(bool on), ret 0x04
    uint32_t grid = ctx.ecx;
    uint8_t on = kernel::G<uint8_t>(ctx.esp + 4);
    bool was_on = IsGuestReadable(grid, 0x2C) && ((kernel::G<uint8_t>(grid + 0x28) >> 3) & 1) != 0;
    uint32_t old_r = IsGuestReadable(grid, 0x74) ? kernel::R32(grid + 0x68) : 0;
    uint32_t old_c = IsGuestReadable(grid, 0x74) ? kernel::R32(grid + 0x6C) : 0;
    {
        GridMoveGuard mg;
        __imp__sub_001D7E80(ctx, base);
    }
    DepthGuard guard;
    if (!guard.entered || !on || g_in_grid_move > 0 || !IsGuestReadable(grid, 0x98)) return;
    if (!IsWidgetVisibleEnabled(grid)) return;
    uint32_t total_rows = kernel::R32(grid + 0x50);
    uint32_t total_cols = kernel::R32(grid + 0x54);
    if (total_rows == 0 || total_cols == 0) return;
    uint32_t new_r = kernel::R32(grid + 0x68);
    uint32_t new_c = kernel::R32(grid + 0x6C);
    bool changed = !was_on || new_r != old_r || new_c != old_c;
    if (!changed) {
        std::lock_guard lock(g_state_lock);
        if (grid != g_last_grid || new_r != g_last_grid_row || new_c != g_last_grid_col) changed = true;
    }
    if (changed) {
        // Filter out hidden virtual-keyboard and template/placeholder display grids during screen setup
        bool on_keyboard = false;
        bool on_quick_menu = false;
        bool on_ingame_roster = false;
        int64_t since_popup_ms = 9999;
        int64_t since_grid_ms = 9999;
        int64_t since_screen_ms = 9999;
        {
            auto now = SteadyClock::now();
            std::lock_guard lock(g_state_lock);
            on_keyboard = (g_last_screen_raw == "TKEYBOARD" || g_last_screen_raw == "IGKEYBOARD");
            on_quick_menu = (g_last_screen_raw == "QUICKMENULEFT" || g_last_screen_raw == "QUICKMENURIGHT");
            on_ingame_roster = (g_last_screen_raw == "INGAMEROSTER");
            since_popup_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_popup_speak).count();
            since_grid_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_grid_speak).count();
            since_screen_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_screen_change).count();
        }
        // Prevent popup button SetHighlight from cutting off the popup message spoken by sub_001FF150
        if (since_popup_ms < 350) return;
        // Stop QUICKMENULEFT/RIGHT 5-grid 1ms highlight burst
        if (on_quick_menu && since_grid_ms < 100) return;
        // Let INGAMEROSTER::OnEnter (sub_00248D50) speak the contextual summary instead of premature setup highlights
        if (on_ingame_roster && since_screen_ms < 250) return;
        std::string preview = GetGridRowText(grid, new_r, total_cols);
        if ((!on_keyboard && IsLooksLikeVirtualKeyboardRow(preview)) || IsLooksLikeTemplateRow(preview)) return;
        // Skip invisible default 1x1 "Ok" or "Stop Sim" button grids during screen load
        if (total_rows == 1 && total_cols == 1 && (preview == "Ok" || preview == "Stop Sim")) return;
        bool horizontal_change = (new_c != old_c && new_r == old_r);
        SpeakGridSelection(grid, new_r, new_c, horizontal_change, false);
    }
}

static void WrapScreenForwarder(uint32_t screen, bool horizontal, void (*orig)(X86Context&, uint8_t*), X86Context& ctx, uint8_t* base) {
    uint32_t grid = IsGuestReadable(screen, 0x138) ? kernel::R32(screen + 0x134) : 0;
    uint32_t old_r = (grid && IsGuestReadable(grid, 0x74)) ? kernel::R32(grid + 0x68) : 0;
    uint32_t old_c = (grid && IsGuestReadable(grid, 0x74)) ? kernel::R32(grid + 0x6C) : 0;
    orig(ctx, base);
    DepthGuard guard;
    if (!guard.entered || !grid) return;
    HandleGridMove(grid, old_r, old_c, horizontal);
}

X86_FUNC(sub_001E63F0) { WrapScreenForwarder(ctx.ecx, false, __imp__sub_001E63F0, ctx, base); }
X86_FUNC(sub_001E6410) { WrapScreenForwarder(ctx.ecx, false, __imp__sub_001E6410, ctx, base); }
X86_FUNC(sub_001E6430) { WrapScreenForwarder(ctx.ecx, true, __imp__sub_001E6430, ctx, base); }
X86_FUNC(sub_001E6450) { WrapScreenForwarder(ctx.ecx, true, __imp__sub_001E6450, ctx, base); }

static void AnnounceWidgetSubtree(uint32_t widget) {
    std::vector<std::string> texts;
    std::unordered_set<uint32_t> visited;
    CollectWidgetSubtreeText(widget, texts, visited, 0);
    if (!texts.empty()) {
        std::string combined;
        for (size_t i = 0; i < texts.size(); i++) {
            if (i > 0) combined += ", ";
            combined += texts[i];
        }
        if (!IsLooksLikeVirtualKeyboardRow(combined)) {
            SpeakFocus(combined, false);
        }
    }
}

static bool IsMenuActiveNow() {
    std::lock_guard lock(g_state_lock);
    auto since_menu_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        SteadyClock::now() - g_last_menu_frame).count();
    return !g_snap.in_game || since_menu_ms < 400;
}

X86_FUNC(sub_001D9770) {
    // thiscall: FEGroup::SetHighlight(bool on), ret 0x04 (vtable +0x34)
    uint32_t widget = ctx.ecx;
    uint8_t on = kernel::G<uint8_t>(ctx.esp + 4);
    bool was_on = IsGuestReadable(widget, 0x2C) && ((kernel::G<uint8_t>(widget + 0x28) >> 3) & 1) != 0;
    __imp__sub_001D9770(ctx, base);
    DepthGuard guard;
    if (!guard.entered || g_in_grid_move > 0 || !on || was_on || !IsWidgetVisibleEnabled(widget) || !IsMenuActiveNow()) return;
    AnnounceWidgetSubtree(widget);
}

X86_FUNC(sub_001D7950) {
    // thiscall: FEText/FEWidget::SetHighlight(bool on), ret 0x04 (vtable +0x34)
    uint32_t widget = ctx.ecx;
    uint8_t on = kernel::G<uint8_t>(ctx.esp + 4);
    bool was_on = IsGuestReadable(widget, 0x2C) && ((kernel::G<uint8_t>(widget + 0x28) >> 3) & 1) != 0;
    __imp__sub_001D7950(ctx, base);
    DepthGuard guard;
    if (!guard.entered || g_in_grid_move > 0 || !on || was_on || !IsWidgetVisibleEnabled(widget) || !IsMenuActiveNow()) return;
    std::string txt = ReadFETextDirect(widget);
    if (!txt.empty() && !IsLooksLikeVirtualKeyboardRow(txt)) SpeakFocus(txt, false);
}

X86_FUNC(sub_001DB250) {
    // thiscall: FEText2::SetHighlight(bool on), ret 0x04 (vtable +0x34)
    uint32_t widget = ctx.ecx;
    uint8_t on = kernel::G<uint8_t>(ctx.esp + 4);
    bool was_on = IsGuestReadable(widget, 0x2C) && ((kernel::G<uint8_t>(widget + 0x28) >> 3) & 1) != 0;
    __imp__sub_001DB250(ctx, base);
    DepthGuard guard;
    if (!guard.entered || g_in_grid_move > 0 || !on || was_on || !IsWidgetVisibleEnabled(widget) || !IsMenuActiveNow()) return;
    std::string txt = ReadFETextDirect(widget);
    if (!txt.empty() && !IsLooksLikeVirtualKeyboardRow(txt)) SpeakFocus(txt, false);
}

X86_FUNC(sub_001DA740) {
    // thiscall: FEWidget3::SetHighlight(bool on), ret 0x04 (vtable +0x34, last 3 FE widget vtables)
    uint32_t widget = ctx.ecx;
    uint8_t on = kernel::G<uint8_t>(ctx.esp + 4);
    bool was_on = IsGuestReadable(widget, 0x2C) && ((kernel::G<uint8_t>(widget + 0x28) >> 3) & 1) != 0;
    __imp__sub_001DA740(ctx, base);
    DepthGuard guard;
    if (!guard.entered || g_in_grid_move > 0 || !on || was_on || !IsWidgetVisibleEnabled(widget) || !IsMenuActiveNow()) return;
    std::string txt = ReadFETextDirect(widget);
    if (!txt.empty() && !IsLooksLikeVirtualKeyboardRow(txt)) SpeakFocus(txt, false);
    else AnnounceWidgetSubtree(widget);
}

X86_FUNC(sub_001F2530) {
    // thiscall: FEWrapper::SetHighlight(bool on), ret 0x04 (vtable +0x34)
    uint32_t widget = ctx.ecx;
    uint8_t on = kernel::G<uint8_t>(ctx.esp + 4);
    bool was_on = IsGuestReadable(widget, 0x2C) && ((kernel::G<uint8_t>(widget + 0x28) >> 3) & 1) != 0;
    __imp__sub_001F2530(ctx, base);
    DepthGuard guard;
    if (!guard.entered || g_in_grid_move > 0 || !on || was_on || !IsWidgetVisibleEnabled(widget) || !IsMenuActiveNow()) return;
    AnnounceWidgetSubtree(widget);
}

static void HandleScreenEnter(uint32_t screen, const char* source) {
    if (!IsGuestReadable(screen, 0x80)) return;
    std::string raw = ReadGuestAscii(screen + 0x54, 48);
    if (raw.empty()) raw = ReadGuestAscii(screen + 0x10, 48);
    if (raw.empty()) return;

    std::string up = raw;
    for (char& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    // Ignore child sub-panels created with numeric suffixes (e.g. MAINMENU1..35, PAUSEMENU1..32, POPUP1..5)
    if (!up.empty() && up.back() >= '0' && up.back() <= '9') return;
    // Ignore raw TITLE resource preloader before START appears
    if (up == "TITLE") return;
    if (IsIgnoredScreenName(up)) return;
    access::SetPitchAimActive(false);

    static std::unordered_set<std::string> s_enter_screens;
    if (s_enter_screens.insert(std::string(source) + ":" + up).second) {
        LOGR("access: enter[%s] = %s", source, up.c_str());
    }

    bool leaves_game = (up == "MAINMENU" || up == "MAIN_MENU" || up == "START" ||
                        up == "TITLESCREEN" || up == "GAMEMODES" ||
                        up == "TEAMSELECT" || up == "PSTEAMSELECT");
    bool currently_in_game = false;
    {
        std::lock_guard lock(g_state_lock);
        g_last_menu_frame = SteadyClock::now();
        g_active_screen = screen;
        if (up == "START") g_title_ready_announced = false;
        currently_in_game = g_snap.in_game && !leaves_game;
    }
    AnnounceScreenTransition(up, FriendlyScreenName(raw), PhaseForScreen(up, currently_in_game), currently_in_game);
}

X86_FUNC(sub_001F8760) {
    // FEScreen::OnEnter (called once when a screen opens)
    uint32_t screen = ctx.ecx;
    {
        GridMoveGuard mg;
        __imp__sub_001F8760(ctx, base);
    }
    DepthGuard guard;
    if (!guard.entered) return;
    HandleScreenEnter(screen, "screen");
}

X86_FUNC(sub_001E0DF0) {
    // FEOverlay::OnEnter (called once when an in-game overlay/menu opens)
    uint32_t screen = ctx.ecx;
    {
        GridMoveGuard mg;
        __imp__sub_001E0DF0(ctx, base);
    }
    DepthGuard guard;
    if (!guard.entered) return;
    HandleScreenEnter(screen, "overlay");
}

static std::string ReadGridRowWithPosition(uint32_t grid);

X86_FUNC(sub_00216700) {
    // FEScreen::Update (runs every frame on ALL visible layers — only use as menu_open heartbeat!)
    uint32_t screen = ctx.ecx;
    __imp__sub_00216700(ctx, base);
    DepthGuard guard;
    if (!guard.entered || !IsGuestReadable(screen, 0x80)) return;

    std::string raw = ReadGuestAscii(screen + 0x54, 48);
    if (raw.empty()) raw = ReadGuestAscii(screen + 0x10, 48);
    if (raw.empty()) return;

    std::string up = raw;
    for (char& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    static std::unordered_set<std::string> s_seen_screens;
    if (up != "BACKIMAGE" && s_seen_screens.insert(up).second) {
        LOGR("access: seen_screen = %s", up.c_str());
    }
    if (IsIgnoredScreenName(up)) return;
    access::SetPitchAimActive(false);

    if (up == "START" && IsGuestReadable(screen, 0x1E0)) {
        uint32_t title_state = kernel::R32(screen + 0x1D8);
        if (title_state == 3) {
            bool announce = false;
            {
                std::lock_guard lock(g_state_lock);
                if (!g_title_ready_announced) {
                    g_title_ready_announced = true;
                    announce = true;
                }
            }
            if (announce) {
                LOGR("access: title screen ready (state=3, screen=0x%X)", screen);
                access::PlayUiTick();
                access::Speak("Title Screen ready. Press Start or A to continue.", true, "screen");
            }
        } else {
            static bool s_logged_not_ready = false;
            if (!s_logged_not_ready) {
                s_logged_not_ready = true;
                LOGR("access: title screen state=%u (screen=0x%X vtable=0x%X)",
                     title_state, screen, kernel::R32(screen));
            }
        }
    }

    // Universal initial row-1 focus fallback for screens whose OnEnter leaves row 0 highlighted
    // without calling FEGrid::MoveRow (e.g. My MVP, Options, Game Modes, Mini-Games,
    // Pitching Roster Options, Starting Pitcher, SMARTOPTIONS).
    uint32_t init_grid = 0;
    {
        auto now = SteadyClock::now();
        std::lock_guard lock(g_state_lock);
        g_last_menu_frame = now;
        if (screen == g_active_screen && !g_queued_initial_focus &&
            g_last_screen_raw != "START" && g_last_screen_raw != "TEAMSELECT" &&
            g_last_screen_raw != "BULLPEN" && g_last_screen_raw != "INGAMEROSTER" &&
            g_last_screen_raw != "STARTINGLINEUP") {
            auto since_screen_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_screen_change).count();
            auto since_popup_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_popup_speak).count();
            if (since_screen_ms >= 140 && since_screen_ms <= 1200 && since_popup_ms >= 400) {
                init_grid = g_active_screen_grid ? g_active_screen_grid
                                                 : (IsGuestReadable(screen, 0x138) ? kernel::R32(screen + 0x134) : 0);
            }
        }
    }
    if (init_grid && IsFEGridWidget(init_grid) && IsWidgetVisibleEnabled(init_grid)) {
        std::string row_txt = ReadGridRowWithPosition(init_grid);
        if (!row_txt.empty()) {
            {
                std::lock_guard lock(g_state_lock);
                g_last_grid = init_grid;
                g_last_grid_row = kernel::R32(init_grid + 0x68);
                g_last_grid_col = kernel::R32(init_grid + 0x6C);
            }
            SpeakFocus(row_txt, true);
        }
    }
}

X86_FUNC(sub_001E6760) {
    // thiscall: FEScreen::SetButtonLegend(int idx, int icon, const uint16_t* text), ret 0x0C
    uint32_t idx = kernel::R32(ctx.esp + 4);
    uint32_t txt_ptr = kernel::R32(ctx.esp + 12);
    __imp__sub_001E6760(ctx, base);
    DepthGuard guard;
    if (!guard.entered || idx > 8) return;
    std::string txt = ReadGuestUtf16(txt_ptr, 64);
    if (txt.empty() || LooksLikeJunkLabel(txt)) return;
    std::lock_guard lock(g_state_lock);
    g_button_legends[idx] = txt;
    RebuildLegendLocked();
}

X86_FUNC(sub_00217320) {
    LOGR("access: MainMenu setup (sub_00217320)");
    __imp__sub_00217320(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;
    AnnounceScreenTransition("MAINMENU", "Main Menu", access::GamePhase::Menu, false);
}

X86_FUNC(sub_00216D30) {
    __imp__sub_00216D30(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;
    AnnounceScreenTransition("PAUSEMENU", "Pause Menu", access::GamePhase::Pause, true);
}

X86_FUNC(sub_0020EB50) {
    __imp__sub_0020EB50(ctx, base);
    LOGI("access: HUD overlay templates loaded");
}

X86_FUNC(sub_004D8B00) {
    __imp__sub_004D8B00(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;
    AnnounceScreenTransition("SIMATBAT", "Manage At Bat", access::GamePhase::Menu, true);
}

X86_FUNC(sub_0050BD50) {
    uint32_t title_state = IsGuestReadable(ctx.ecx, 0x1E0) ? kernel::R32(ctx.ecx + 0x1D8) : 0;
    bool log_press = false;
    bool speak_wait = false;
    auto now = SteadyClock::now();
    {
        std::lock_guard lock(g_state_lock);
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_title_wait_speak).count();
        if (ms >= 1500) {
            log_press = true;
            if (title_state < 3) {
                speak_wait = true;
                g_last_title_wait_speak = now;
            }
        }
    }
    if (log_press) {
        LOGR("access: TitleScreen Start/A pressed (state=%u)", title_state);
    }
    if (speak_wait) {
        access::Speak("Still loading, wait a moment then press Start or A.", true, "screen");
    }
    __imp__sub_0050BD50(ctx, base);
}

// ============================================================================
// Team Select & Controller Select Hooks
// ============================================================================

static std::string ReadCarouselWidgetText(uint32_t widget) {
    if (!widget || !IsGuestReadable(widget, 4)) return {};
    std::string txt = ReadFETextDirect(widget);
    if (!txt.empty() && !LooksLikeJunkLabel(txt)) return txt;
    std::vector<std::string> parts;
    std::unordered_set<uint32_t> visited;
    CollectWidgetSubtreeText(widget, parts, visited, 0, false);
    for (const auto& p : parts) {
        if (!p.empty() && !LooksLikeJunkLabel(p)) return p;
    }
    return {};
}

static std::string ReadCarouselTeamName(uint32_t carousel) {
    if (!carousel || !IsGuestReadable(carousel, 0x1A8)) return {};
    constexpr uint32_t kOffsets[] = {0x194, 0x190, 0x198, 0x1A0};
    for (uint32_t off : kOffsets) {
        uint32_t w = kernel::R32(carousel + off);
        std::string txt = ReadCarouselWidgetText(w);
        if (!txt.empty()) return txt;
    }
    return {};
}

static int32_t ReadTeamSelectSideStep(bool is_away) {
    uint32_t obj = 0;
    {
        std::lock_guard lock(g_state_lock);
        obj = g_teamselect_obj;
    }
    if (!obj) return 0;
    uint32_t off = is_away ? 0x178u : 0x1BCu;
    if (!IsGuestReadable(obj + off, 4)) return 0;
    return int32_t(kernel::R32(obj + off));
}

static std::string BuildTeamSelectSummaryLocked() {
    std::ostringstream oss;
    if (!g_snap.away_team.empty()) oss << "Away: " << g_snap.away_team << ". ";
    if (!g_snap.home_team.empty()) oss << "Home: " << g_snap.home_team << ". ";
    if (g_p1_ctrl_side == 1 || g_p1_ctrl_side == 0) {
        bool is_away = (g_p1_ctrl_side == 1);
        int32_t step = (g_teamselect_obj && IsGuestReadable(g_teamselect_obj + (is_away ? 0x178u : 0x1BCu), 4))
            ? int32_t(kernel::R32(g_teamselect_obj + (is_away ? 0x178u : 0x1BCu)))
            : 0;
        const char* mode = (g_ts_away_human && g_ts_home_human) ? "Player versus Player" : "Player versus CPU";
        const char* step_str = (step == 1) ? "Uniform Select" : "Team Select";
        oss << mode << ", you control " << (is_away ? "Away" : "Home") << " (" << step_str << ")";
    } else if (!g_ts_away_human && !g_ts_home_human) {
        oss << "Center, CPU versus CPU";
    } else {
        oss << "Center";
    }
    return oss.str();
}

X86_FUNC(sub_004F0610) {
    // TEAMSELECT::OnEnter()
    uint32_t obj = ctx.ecx;
    {
        std::lock_guard lock(g_state_lock);
        g_teamselect_obj = obj;
        g_teamselect_enter_time = SteadyClock::now();
        g_p1_ctrl_side = 0;  // P1 starts on Home side (verified live: Left moves 0 -> -1)
        g_ts_away_human = false;
        g_ts_home_human = true;
        g_carousel_team.clear();
        g_uniform_text.clear();
        g_snap.away_team.clear();
        g_snap.home_team.clear();
    }
    __imp__sub_004F0610(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;

    std::string away = ReadCarouselTeamName(obj + 0x494u);
    std::string home = ReadCarouselTeamName(obj + 0x638u);
    std::string prompt;
    {
        std::lock_guard lock(g_state_lock);
        if (!away.empty()) {
            g_snap.away_team = away;
            g_carousel_team[obj + 0x494u] = away;
        }
        if (!home.empty()) {
            g_snap.home_team = home;
            g_carousel_team[obj + 0x638u] = home;
        }
        g_snap.focused_item = BuildTeamSelectSummaryLocked();
        if (!away.empty() && !home.empty()) {
            prompt = "Team Select. Away: " + away + ". Home: " + home +
                     ". Player versus CPU, you control Home. Press Left for Center or Away, Up and Down to change team, A for uniforms, or Start to play.";
        } else {
            prompt = "Team Select. Player versus CPU, you control Home. Press Left for Center or Away, Up and Down to change team, A for uniforms, or Start to play.";
        }
    }
    LOGR("access: TeamSelect OnEnter obj=0x%X away=\"%s\" home=\"%s\"",
         obj, away.c_str(), home.c_str());
    access::PlayUiTick();
    access::Speak(prompt, true, "screen");
}

X86_FUNC(sub_004E84A0) {
    // TeamCarousel::SetTeam(uint32_t team_id), ret 0x04
    uint32_t carousel = ctx.ecx;
    uint32_t team_id = kernel::R32(ctx.esp + 4);
    __imp__sub_004E84A0(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;

    std::string name = ReadCarouselTeamName(carousel);
    static uint32_t s_tc_logs = 0;
    if (s_tc_logs < 30) {
        s_tc_logs++;
        LOGR("access: TeamCarousel[0x%X] team_id=%u name=\"%s\"", carousel, team_id, name.c_str());
    }
    if (name.empty()) return;

    std::string spoken;
    {
        std::lock_guard lock(g_state_lock);
        std::string side;
        if (g_teamselect_obj && carousel == g_teamselect_obj + 0x494u) {
            side = "Away";
            g_snap.away_team = name;
        } else if (g_teamselect_obj && carousel == g_teamselect_obj + 0x638u) {
            side = "Home";
            g_snap.home_team = name;
        }
        auto it = g_carousel_team.find(carousel);
        bool changed = (it == g_carousel_team.end() || it->second != name);
        g_carousel_team[carousel] = name;
        auto since_enter_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            SteadyClock::now() - g_teamselect_enter_time).count();
        if (changed && since_enter_ms >= 250) {
            spoken = side.empty() ? name : (side + ", " + name);
            g_snap.focused_item = BuildTeamSelectSummaryLocked();
            g_last_carousel_speak = SteadyClock::now();
        }
    }
    if (!spoken.empty()) {
        access::PlayUiTick();
        access::Speak(spoken, true, "focus");
    }
}

X86_FUNC(sub_004B7EA0) {
    // TeamCarousel::SetLeague(uint32_t league_idx), ret 0x04
    uint32_t league_idx = kernel::R32(ctx.esp + 4);
    __imp__sub_004B7EA0(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;

    auto since_enter_ms = 0LL;
    {
        std::lock_guard lock(g_state_lock);
        since_enter_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            SteadyClock::now() - g_teamselect_enter_time).count();
    }
    if (since_enter_ms < 300) return;

    static const char* kLeagues[] = {"MLB", "Triple A", "Double A", "Single A", "Classic", "All-Star"};
    LOGR("access: TeamCarousel league=%u", league_idx);
    if (league_idx < 6) {
        access::Speak(kLeagues[league_idx], false, "focus");
    }
}

static void WrapCntrlSelectMove(uint32_t screen, uint32_t player,
                                void (*orig)(X86Context&, uint8_t*),
                                X86Context& ctx, uint8_t* base) {
    uint32_t slot = screen + player * 24u + 0x140u;
    int32_t old_side = (player < 4 && IsGuestReadable(slot, 8)) ? int32_t(kernel::R32(slot + 4)) : -2;
    orig(ctx, base);
    DepthGuard guard;
    if (!guard.entered || player >= 4 || !IsGuestReadable(slot, 8)) return;
    int32_t new_side = int32_t(kernel::R32(slot + 4));
    if (new_side == old_side) return;

    bool away_human = false;
    bool home_human = false;
    for (uint32_t p = 0; p < 4; p++) {
        uint32_t sp = screen + p * 24u + 0x140u;
        if (!IsGuestReadable(sp, 8)) continue;
        if (kernel::G<uint8_t>(sp) != 0) {
            int32_t ps = int32_t(kernel::R32(sp + 4));
            if (ps == 1) away_human = true;
            else if (ps == 0) home_human = true;
        }
    }
    const char* mode = (away_human && home_human) ? "Player versus Player" : "Player versus CPU";

    int32_t side_step = (new_side == 1 || new_side == 0) ? ReadTeamSelectSideStep(new_side == 1) : 0;
    std::string msg;
    {
        std::lock_guard lock(g_state_lock);
        if (player == 0) g_p1_ctrl_side = new_side;
        g_ts_away_human = away_human;
        g_ts_home_human = home_human;
        std::string prefix = (player > 0) ? ("Player " + std::to_string(player + 1) + ": ") : "";
        if (new_side == 1) {
            msg = prefix + mode + (player == 0 ? ", you control Away" : ", Away");
            if (!g_snap.away_team.empty()) msg += ", " + g_snap.away_team;
            if (side_step == 1) {
                msg += ", Uniform Select. Up and Down to change uniform, A to confirm, B for teams.";
            } else {
                msg += ". Up and Down to change team, A for uniform, or Start to play.";
            }
        } else if (new_side == 0) {
            msg = prefix + mode + (player == 0 ? ", you control Home" : ", Home");
            if (!g_snap.home_team.empty()) msg += ", " + g_snap.home_team;
            if (side_step == 1) {
                msg += ", Uniform Select. Up and Down to change uniform, A to confirm, B for teams.";
            } else {
                msg += ". Up and Down to change team, A for uniform, or Start to play.";
            }
        } else if (new_side == -1) {
            if (!away_human && !home_human) {
                msg = prefix + "Center, CPU versus CPU. Press Left to control Away, or Right to control Home.";
            } else {
                msg = prefix + "Center. Press Left to control Away, or Right to control Home.";
            }
        }
        g_snap.focused_item = BuildTeamSelectSummaryLocked();
    }
    if (!msg.empty()) {
        LOGR("access: CntrlSelect p%u side %d->%d (%s)", player + 1, old_side, new_side, msg.c_str());
        access::PlayUiTick();
        access::Speak(msg, true, "focus");
    }
}

X86_FUNC(sub_001EB180) {
    // CNTRLSELECT::MoveLeft(uint32_t player), ret 0x04
    WrapCntrlSelectMove(ctx.ecx, kernel::R32(ctx.esp + 4), __imp__sub_001EB180, ctx, base);
}

X86_FUNC(sub_001EB300) {
    // CNTRLSELECT::MoveRight(uint32_t player), ret 0x04
    WrapCntrlSelectMove(ctx.ecx, kernel::R32(ctx.esp + 4), __imp__sub_001EB300, ctx, base);
}

X86_FUNC(sub_004B6DC0) {
    // TeamSelect SidePanel::AdvanceStep() (Team -> Uniform)
    uint32_t panel = ctx.ecx;
    int32_t old_step = IsGuestReadable(panel, 0x38) ? int32_t(kernel::R32(panel + 0x34)) : 0;
    __imp__sub_004B6DC0(ctx, base);
    DepthGuard guard;
    if (!guard.entered || !IsGuestReadable(panel, 0x38)) return;
    int32_t new_step = int32_t(kernel::R32(panel + 0x34));
    if (new_step == old_step) return;

    uint32_t ts = 0;
    {
        std::lock_guard lock(g_state_lock);
        ts = g_teamselect_obj;
    }
    if (!ts) return;
    bool is_away = (panel == ts + 0x144u);
    bool is_home = (panel == ts + 0x188u);
    if (!is_away && !is_home) return;

    if (new_step == 1) {
        uint32_t uni_obj = ts + (is_away ? 0x7DCu : 0x960u);
        std::string uni = IsGuestReadable(uni_obj, 0x184) ? ReadCarouselWidgetText(kernel::R32(uni_obj + 0x180)) : "";
        std::string msg = std::string(is_away ? "Away" : "Home") + " Uniform Select";
        if (!uni.empty() && !LooksLikeJunkLabel(uni)) msg += ", " + uni;
        msg += ". Up and Down to change uniform, A to confirm, B for teams.";
        {
            std::lock_guard lock(g_state_lock);
            if (!uni.empty()) g_uniform_text[uni_obj] = uni;
            g_last_carousel_speak = SteadyClock::now();
            g_snap.focused_item = BuildTeamSelectSummaryLocked();
        }
        LOGR("access: TeamSelect AdvanceStep %s %d->%d (%s)", is_away ? "Away" : "Home", old_step, new_step, msg.c_str());
        access::PlayUiTick();
        access::Speak(msg, true, "focus");
    }
}

X86_FUNC(sub_004B6E00) {
    // TeamSelect SidePanel::PrevStep() (Uniform -> Team)
    uint32_t panel = ctx.ecx;
    int32_t old_step = IsGuestReadable(panel, 0x38) ? int32_t(kernel::R32(panel + 0x34)) : 0;
    __imp__sub_004B6E00(ctx, base);
    DepthGuard guard;
    if (!guard.entered || !IsGuestReadable(panel, 0x38)) return;
    int32_t new_step = int32_t(kernel::R32(panel + 0x34));
    if (new_step == old_step || new_step != 0) return;

    uint32_t ts = 0;
    std::string team;
    {
        std::lock_guard lock(g_state_lock);
        ts = g_teamselect_obj;
        if (ts && panel == ts + 0x144u) team = g_snap.away_team;
        else if (ts && panel == ts + 0x188u) team = g_snap.home_team;
    }
    if (!ts) return;
    bool is_away = (panel == ts + 0x144u);
    bool is_home = (panel == ts + 0x188u);
    if (!is_away && !is_home) return;

    std::string msg = std::string("Back to ") + (is_away ? "Away" : "Home") + " Team Select";
    if (!team.empty()) msg += ", " + team;
    msg += ". Up and Down to change team.";
    {
        std::lock_guard lock(g_state_lock);
        g_last_carousel_speak = SteadyClock::now();
        g_snap.focused_item = BuildTeamSelectSummaryLocked();
    }
    LOGR("access: TeamSelect PrevStep %s %d->%d (%s)", is_away ? "Away" : "Home", old_step, new_step, msg.c_str());
    access::PlayUiTick();
    access::Speak(msg, true, "focus");
}

X86_FUNC(sub_0050AD30) {
    // TeamSelect::SetReady(uint32_t side), ret 0x04 (1=Away, 0=Home)
    uint32_t side = kernel::R32(ctx.esp + 4);
    __imp__sub_0050AD30(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;
    if (side == 1 || side == 0) {
        const char* msg = (side == 1) ? "Away ready." : "Home ready.";
        LOGR("access: TeamSelect SetReady side=%u (%s)", side, msg);
        access::PlayUiTick();
        access::Speak(msg, true, "focus");
    }
}

X86_FUNC(sub_004B89B0) {
    // UniformSelect::Update()
    uint32_t obj = ctx.ecx;
    __imp__sub_004B89B0(ctx, base);
    DepthGuard guard;
    if (!guard.entered || !IsGuestReadable(obj, 0x184)) return;
    uint32_t label_w = kernel::R32(obj + 0x180);
    std::string txt = ReadCarouselWidgetText(label_w);
    if (txt.empty() || LooksLikeJunkLabel(txt)) return;

    std::string spoken;
    {
        std::lock_guard lock(g_state_lock);
        auto it = g_uniform_text.find(obj);
        bool changed = (it == g_uniform_text.end() || it->second != txt);
        g_uniform_text[obj] = txt;
        auto now = SteadyClock::now();
        auto since_enter = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_teamselect_enter_time).count();
        auto since_screen = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_screen_change).count();
        if (changed && since_enter >= 250 && since_screen >= 200) {
            if (g_teamselect_obj && obj == g_teamselect_obj + 0x7DCu) {
                spoken = "Away uniform, " + txt;
            } else if (g_teamselect_obj && obj == g_teamselect_obj + 0x960u) {
                spoken = "Home uniform, " + txt;
            } else {
                spoken = txt;
            }
            g_last_carousel_speak = now;
        }
    }
    if (!spoken.empty()) {
        LOGR("access: UniformSelect[0x%X] = \"%s\"", obj, spoken.c_str());
        access::PlayUiTick();
        access::Speak(spoken, true, "focus");
    }
}

static bool ReadInGameCtrlAssign(int32_t& away_ctrl, int32_t& home_ctrl) {
    if (!IsGuestReadable(0x65A690u, 4)) return false;
    uint32_t p0 = kernel::R32(0x65A690u);
    if (!p0 || !IsGuestReadable(p0 + 0x08u, 4)) return false;
    uint32_t p1 = kernel::R32(p0 + 0x08u);
    if (!p1 || !IsGuestReadable(p1 + 0x6F4u, 4)) return false;
    uint32_t p2 = kernel::R32(p1 + 0x6F4u);
    if (!p2 || !IsGuestReadable(p2 + 0x10u, 4)) return false;
    uint32_t p3 = kernel::R32(p2 + 0x10u);
    if (!p3 || !IsGuestReadable(p3 + 0x78u, 8)) return false;
    home_ctrl = int32_t(kernel::R32(p3 + 0x70u));
    away_ctrl = int32_t(kernel::R32(p3 + 0x74u));
    return true;
}

static void WrapInGameCtrlrMove(uint32_t player, void (*orig)(X86Context&, uint8_t*),
                                X86Context& ctx, uint8_t* base, const char* tag) {
    int32_t old_a = -2, old_h = -2;
    ReadInGameCtrlAssign(old_a, old_h);
    orig(ctx, base);
    DepthGuard guard;
    if (!guard.entered || player >= 4) return;
    int32_t new_a = -2, new_h = -2;
    if (!ReadInGameCtrlAssign(new_a, new_h)) return;
    if (new_a == old_a && new_h == old_h) return;

    bool away_h = (new_a >= 0);
    bool home_h = (new_h >= 0);
    const char* mode = (away_h && home_h) ? "Player versus Player" : "Player versus CPU";

    std::string prefix = (player > 0) ? ("Player " + std::to_string(player + 1) + ": ") : "";
    std::string msg;
    if (new_a == int32_t(player)) msg = prefix + mode + ", you control Away team.";
    else if (new_h == int32_t(player)) msg = prefix + mode + ", you control Home team.";
    else if (!away_h && !home_h) msg = prefix + "Center, CPU versus CPU. Press Left for Away or Right for Home.";
    else msg = prefix + "Center. Press Left for Away or Right for Home.";

    LOGR("access: %s p%u away:%d->%d home:%d->%d (%s)", tag, player + 1, old_a, new_a, old_h, new_h, msg.c_str());
    access::PlayUiTick();
    access::Speak(msg, true, "focus");
}

X86_FUNC(sub_00204FE0) {
    WrapInGameCtrlrMove(kernel::R32(ctx.esp + 4), __imp__sub_00204FE0, ctx, base, "InGameCtrlrLeft");
}

X86_FUNC(sub_00204D80) {
    WrapInGameCtrlrMove(kernel::R32(ctx.esp + 4), __imp__sub_00204D80, ctx, base, "InGameCtrlrRight");
}

X86_FUNC(sub_0022ADD0) {
    // BULLPEN::OnEnter() — live camera/status viewer showing up to 2 warming-up relievers.
    uint32_t screen = ctx.ecx;
    {
        GridMoveGuard mg;
        __imp__sub_0022ADD0(ctx, base);
    }
    DepthGuard guard;
    if (!guard.entered) return;

    std::vector<std::string> warming;
    for (uint32_t i = 0; i < 2; i++) {
        uint32_t slot = screen + 0x134u + i * 0x5Cu;
        if (!IsGuestReadable(slot, 0x58u)) continue;
        uint32_t container = kernel::R32(slot + 0x40u);
        if (!container || !IsGuestReadable(container, 0x2Cu)) continue;
        if ((kernel::G<uint8_t>(container + 0x28u) & 0x01u) == 0) continue;

        std::string name = ReadCarouselWidgetText(kernel::R32(slot + 0x48u));
        if (name.empty() || LooksLikeJunkLabel(name)) continue;

        std::string status = ReadCarouselWidgetText(kernel::R32(slot + 0x54u));
        if (status.empty() || LooksLikeJunkLabel(status)) {
            status = ReadCarouselWidgetText(kernel::R32(slot + 0x4Cu));
        }
        if (status.empty() || LooksLikeJunkLabel(status)) {
            status = ReadCarouselWidgetText(kernel::R32(slot + 0x50u));
        }
        if (!status.empty() && !LooksLikeJunkLabel(status) && status != name) {
            warming.push_back(name + ", " + status);
        } else {
            warming.push_back(name);
        }
    }

    std::string msg;
    if (warming.empty()) {
        msg = "Bullpen view. No pitchers currently warming up. Press B to go back, then choose Pitching and Defense in Roster Options to warm up or bring in a reliever.";
    } else {
        std::string list;
        for (size_t i = 0; i < warming.size(); i++) {
            if (i > 0) list += "; ";
            list += warming[i];
        }
        msg = "Bullpen view. Warming up: " + list + ". Press B to go back or Start to resume.";
    }

    {
        std::lock_guard lock(g_state_lock);
        g_snap.focused_item = msg;
    }
    LOGR("access: Bullpen OnEnter screen=0x%X count=%zu (%s)", screen, warming.size(), msg.c_str());
    access::PlayUiTick();
    access::Speak(msg, true, "screen");
}

static std::string ReadGridRowWithPosition(uint32_t grid) {
    if (!grid || !IsGuestReadable(grid, 0x98)) return {};
    uint32_t total_rows = kernel::R32(grid + 0x50);
    uint32_t total_cols = kernel::R32(grid + 0x54);
    uint32_t header_rows = kernel::R32(grid + 0x60);
    uint32_t cur_row = kernel::R32(grid + 0x68);
    if (total_rows == 0 || total_cols == 0) return {};
    std::string row_txt = GetGridRowText(grid, cur_row, total_cols);
    if (row_txt.empty() || IsLooksLikeTemplateRow(row_txt) || LooksLikeJunkLabel(row_txt)) return {};
    if (total_rows > header_rows + 1 && cur_row >= header_rows && cur_row < total_rows) {
        row_txt += ", " + std::to_string(cur_row - header_rows + 1) + " of " + std::to_string(total_rows - header_rows);
    }
    return row_txt;
}

X86_FUNC(sub_00248D50) {
    // INGAMEROSTER::OnEnter() — Pitcher Sub, Warm Up Pitchers, Defensive Sub, Double Switch, etc.
    uint32_t screen = ctx.ecx;
    {
        GridMoveGuard mg;
        __imp__sub_00248D50(ctx, base);
    }
    DepthGuard guard;
    if (!guard.entered || !IsGuestReadable(screen, 0x154)) return;

    uint32_t mode = kernel::R32(screen + 0x144);
    uint32_t step = kernel::R32(screen + 0x140);
    uint32_t left_grid = kernel::R32(screen + 0x148);
    uint32_t right_grid = kernel::R32(screen + 0x14C);
    uint32_t active_grid = (step == 1) ? right_grid : left_grid;

    const char* title = "In-Game Roster";
    const char* hint = "Up and Down to pick a player and press A, then pick a replacement and press A. Press B to go back.";
    if (mode == 0) {
        title = "Offensive Substitution";
        hint = "Up and Down to pick a batter and press A, then pick a replacement and press A. Press B to go back.";
    } else if (mode == 1) {
        title = "Pinch Hitter";
        hint = "Press A on the current batter, then Up and Down to pick a pinch hitter and press A. Press B to go back.";
    } else if (mode == 2) {
        title = "Warm Up Pitchers";
        hint = "Up and Down to pick a reliever, A to warm up or sit down, B to go back.";
    } else if (mode == 3) {
        title = "Pitcher Substitution";
        hint = "Press A on the current pitcher, then Up and Down to pick a reliever and A to bring him in.";
    } else if (mode == 4) {
        title = "Change Defensive Alignment";
        hint = "Up and Down to pick a fielder and press A, then pick another fielder or position and press A. Press B to go back.";
    } else if (mode == 5) {
        title = "Defensive Substitution";
        hint = "Up and Down to pick a fielder and press A, then pick a replacement and press A. Press B to go back.";
    } else if (mode == 6 || mode == 7) {
        title = "Double Switch";
        hint = "Pick a player with Up and Down and press A, then pick a replacement and press A.";
    }

    std::string first_row = ReadGridRowWithPosition(active_grid);
    std::string full_msg;
    if (mode == 2 && step == 0) {
        if (first_row.empty()) {
            full_msg = "Warm Up Pitchers. Bullpen slot 1, empty. Press A to pick a reliever to warm up, or B to go back.";
        } else {
            full_msg = "Warm Up Pitchers. Bullpen slot: " + first_row + ". Press A to pick a reliever to warm up, or B to go back.";
        }
    } else {
        full_msg = title;
        if (!first_row.empty()) {
            full_msg += ". " + first_row;
        }
        full_msg += std::string(". ") + hint;
    }

    {
        std::lock_guard lock(g_state_lock);
        g_ingame_roster_screen = screen;
        g_ingame_roster_step = int32_t(step);
        g_last_grid = active_grid;
        if (active_grid && IsGuestReadable(active_grid, 0x74)) {
            g_last_grid_row = kernel::R32(active_grid + 0x68);
            g_last_grid_col = kernel::R32(active_grid + 0x6C);
        }
        auto now = SteadyClock::now();
        g_last_screen_change = now;
        g_last_menu_frame = now;
        g_last_grid_speak = now;
        g_last_screen_raw = "INGAMEROSTER";
        g_snap.screen_name = title;
        g_snap.focused_item = full_msg;
        g_last_focus_text = full_msg;
        g_queued_initial_focus = true;
    }
    LOGR("access: InGameRoster OnEnter screen=0x%X mode=%u step=%u (%s)", screen, mode, step, full_msg.c_str());
    access::PlayUiTick();
    access::Speak(full_msg, true, "screen");
}

X86_FUNC(sub_0022DD70) {
    // INGAMEROSTER::UpdateNavBar(bool), ret 0x04 — tracks step transitions between In-Game and Bullpen/Bench grids.
    uint32_t screen = ctx.ecx;
    int32_t old_step = -1;
    uint32_t tracked = 0;
    {
        std::lock_guard lock(g_state_lock);
        tracked = g_ingame_roster_screen;
        old_step = g_ingame_roster_step;
    }
    __imp__sub_0022DD70(ctx, base);
    DepthGuard guard;
    if (!guard.entered || screen != tracked || !IsGuestReadable(screen, 0x154)) return;

    int32_t new_step = int32_t(kernel::R32(screen + 0x140));
    if (new_step == old_step) return;

    int64_t since_screen_ms = 0;
    int64_t since_popup_ms = 0;
    {
        auto now = SteadyClock::now();
        std::lock_guard lock(g_state_lock);
        g_ingame_roster_step = new_step;
        since_screen_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_screen_change).count();
        since_popup_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_popup_speak).count();
    }
    if (since_screen_ms < 250 || since_popup_ms < 400) return;

    uint32_t mode = kernel::R32(screen + 0x144);
    uint32_t grid = (new_step == 1) ? kernel::R32(screen + 0x14C) : kernel::R32(screen + 0x148);
    std::string row_txt = ReadGridRowWithPosition(grid);
    uint32_t total_rows = (grid && IsGuestReadable(grid, 0x64)) ? kernel::R32(grid + 0x50) : 0;
    uint32_t header_rows = (grid && IsGuestReadable(grid, 0x64)) ? kernel::R32(grid + 0x60) : 0;
    uint32_t count = (total_rows > header_rows) ? (total_rows - header_rows) : 0;
    std::string spoken;
    if (new_step == 0 && mode == 2) {
        spoken = row_txt.empty() ? "Bullpen slot, empty" : ("Bullpen slot: " + row_txt);
    } else {
        const char* prefix = (new_step == 1) ? ((mode == 2 || mode == 3) ? "Bullpen: " : "Bench: ") : "In game: ";
        if (!row_txt.empty()) {
            spoken = std::string(prefix) + row_txt;
        } else if (new_step == 1 && (mode == 2 || mode == 3) && count > 0) {
            spoken = "Bullpen, " + std::to_string(count) + " pitchers. Use Up and Down to pick a reliever, then press A.";
        } else if (new_step == 1 && count > 0) {
            spoken = "Bench, " + std::to_string(count) + " players. Use Up and Down to pick a player, then press A.";
        } else {
            spoken = (new_step == 1) ? ((mode == 2 || mode == 3) ? "Bullpen." : "Bench.") : "In game.";
        }
    }
    {
        std::lock_guard lock(g_state_lock);
        g_last_grid = grid;
        if (grid && IsGuestReadable(grid, 0x74)) {
            g_last_grid_row = kernel::R32(grid + 0x68);
            g_last_grid_col = kernel::R32(grid + 0x6C);
        }
    }
    LOGR("access: InGameRoster step %d->%d mode=%u (%s)", old_step, new_step, mode, spoken.c_str());
    SpeakFocus(spoken, true);
}

X86_FUNC(sub_004B70E0) {
    // SmartOptions::SetTitle(uint32_t loc_id), ret 0x04
    // Covers Audio Options, Gameplay Options, Gameplay Tuning, Dynasty Options, Owner Options, etc.
    uint32_t screen = ctx.ecx;
    uint32_t loc_id = kernel::R32(ctx.esp + 4);
    __imp__sub_004B70E0(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;

    std::string title = "Options";
    uint32_t grid = IsGuestReadable(screen, 0x144) ? kernel::R32(screen + 0x140) : 0;
    {
        auto now = SteadyClock::now();
        std::lock_guard lock(g_state_lock);
        auto it = g_loc_cache.find(loc_id);
        if (it != g_loc_cache.end() && !LooksLikeJunkLabel(it->second)) {
            title = it->second;
        }
        g_last_screen_raw = "SMARTOPTIONS";
        g_last_screen_change = now;
        g_last_menu_frame = now;
        g_active_screen = screen;
        g_active_screen_grid = grid;
        g_screen_lines.clear();
        g_screen_seen.clear();
        g_snap.screen_name = title;
        g_snap.phase = access::GamePhase::Options;
        g_snap.menu_open = true;
        g_snap.focused_item.clear();
        g_snap.full_screen_text.clear();
        g_last_focus_text.clear();
        g_queued_initial_focus = false;
    }
    std::string msg = title + ". Use Up and Down to pick an option, Left and Right to change, Start to accept, or B to cancel.";
    LOGR("access: SmartOptions SetTitle screen=0x%X loc=0x%X grid=0x%X title=\"%s\"",
         screen, loc_id, grid, title.c_str());
    access::PlayUiTick();
    access::Speak(msg, true, "screen");
}

X86_FUNC(sub_0023CD90) {
    // INGAMESETTINGS::OnEnter() — does not call FEScreen::OnEnter / FEOverlay::OnEnter
    uint32_t screen = ctx.ecx;
    {
        GridMoveGuard mg;
        __imp__sub_0023CD90(ctx, base);
    }
    DepthGuard guard;
    if (!guard.entered) return;
    {
        std::lock_guard lock(g_state_lock);
        g_active_screen = screen;
        g_last_menu_frame = SteadyClock::now();
    }
    AnnounceScreenTransition("INGAMESETTINGS", "Game Settings", access::GamePhase::Options, true);
}

X86_FUNC(sub_0023C320) {
    // INGAMETUNING::OnEnter() — does not call FEScreen::OnEnter / FEOverlay::OnEnter
    uint32_t screen = ctx.ecx;
    {
        GridMoveGuard mg;
        __imp__sub_0023C320(ctx, base);
    }
    DepthGuard guard;
    if (!guard.entered) return;
    {
        std::lock_guard lock(g_state_lock);
        g_active_screen = screen;
        g_last_menu_frame = SteadyClock::now();
    }
    AnnounceScreenTransition("INGAMETUNING", "Gameplay Tuning", access::GamePhase::Options, true);
}

// ============================================================================
// Live Baseball State & Audio Cue Hooks
// ============================================================================

X86_FUNC(sub_001FCC90) {
    __imp__sub_001FCC90(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;
    UpdateLiveMatchState(ctx, base);
}

static void SampleArgumentMeter() {
    uint32_t app = kernel::R32(0x00659E24);
    if (!app) app = kernel::R32(0x0065A690);
    if (!IsGuestReadable(app, 0x10)) return;
    uint32_t session = kernel::R32(app + 0x08);
    if (!IsGuestReadable(session, 0x704)) return;
    uint32_t mgr_arg = kernel::R32(session + 0x6FC);
    if (!IsGuestReadable(mgr_arg, 0x3D4)) return;
    uint32_t bb_state = kernel::R32(session + 0x6F4);
    if (!IsGuestReadable(bb_state, 0x18)) return;
    uint32_t teams = kernel::R32(bb_state + 0x10);

    uint32_t arg_team = kernel::R32(mgr_arg + 0x3CC);
    float arg_level = ReadGuestFloat(mgr_arg + 0x3D0);
    bool human_arguing = (arg_team < 2u) &&
                         IsGuestReadable(teams, 0x78) &&
                         (kernel::R32(teams + arg_team * 4u + 0x70u) != 0xFFFFFFFFu) &&
                         std::isfinite(arg_level);

    auto now = SteadyClock::now();
    if (!human_arguing) {
        std::lock_guard lock(g_state_lock);
        if (g_arg_active) {
            g_arg_active = false;
            g_arg_last_pct = -1;
            g_arg_last_spoken_pct = -1;
            g_arg_last_zone = -1;
        }
        return;
    }

    float norm = std::clamp(arg_level, 0.0f, 1.0f);
    int pct = std::clamp(int(std::lround(norm * 100.0f)), 0, 100);
    int zone = (norm >= 0.66f) ? 2 : ((norm >= 0.33f) ? 1 : 0);
    auto zone_desc = [](int z) -> const char* {
        if (z == 2) return "red, ejection risk";
        if (z == 1) return "yellow, heated";
        return "green";
    };

    bool play_tone = false;
    bool log_start = false;
    std::string spoken;
    {
        std::lock_guard lock(g_state_lock);
        auto ms_since = [&](SteadyClock::time_point t) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(now - t).count();
        };
        if (!g_arg_active) {
            g_arg_active = true;
            g_arg_last_pct = pct;
            g_arg_last_spoken_pct = pct;
            g_arg_last_zone = zone;
            g_arg_last_change = now;
            g_arg_last_speak = now;
            g_snap.focused_item = "Argument meter: " + std::to_string(pct) + " percent, " + zone_desc(zone);
            play_tone = true;
            log_start = true;
            spoken = "Argument meter active! Tap to raise intensity. Green is safe, yellow is heated, red risks ejection.";
        } else if (pct != g_arg_last_pct) {
            g_arg_last_pct = pct;
            g_arg_last_change = now;
            g_snap.focused_item = "Argument meter: " + std::to_string(pct) + " percent, " + zone_desc(zone);
            play_tone = true;
            if (zone != g_arg_last_zone) {
                g_arg_last_zone = zone;
                g_arg_last_spoken_pct = pct;
                g_arg_last_speak = now;
                spoken = std::to_string(pct) + " percent, " + zone_desc(zone) + "!";
            } else if (pct >= 100 && g_arg_last_spoken_pct < 100) {
                g_arg_last_spoken_pct = 100;
                g_arg_last_speak = now;
                spoken = "100 percent, max, high ejection risk!";
            } else if (std::abs(pct - g_arg_last_spoken_pct) >= 14 && ms_since(g_arg_last_speak) >= 180) {
                g_arg_last_spoken_pct = pct;
                g_arg_last_speak = now;
                spoken = std::to_string(pct) + " percent.";
            }
        } else if (pct != g_arg_last_spoken_pct && pct > 0 &&
                   ms_since(g_arg_last_change) >= 260 && ms_since(g_arg_last_speak) >= 260) {
            g_arg_last_spoken_pct = pct;
            g_arg_last_zone = zone;
            g_arg_last_speak = now;
            spoken = std::to_string(pct) + " percent, " + zone_desc(zone) + ".";
        }
    }

    if (log_start) {
        LOGR("access: argument_meter START team=%u level=%.2f (%d%%)", arg_team, norm, pct);
    }
    if (play_tone) {
        access::PlayArgumentMeterTone(norm);
    }
    if (!spoken.empty()) {
        LOGR("access: argument_meter -> \"%s\"", spoken.c_str());
        access::Speak(spoken, true, "event");
    }
}

static bool ReadLivePitchTarget(float& out_x, float& out_y, float* out_flight_sec = nullptr) {
    uint32_t app = kernel::R32(0x00659E24);
    if (!app) app = kernel::R32(0x0065A690);
    if (!IsGuestReadable(app, 0x10)) return false;
    uint32_t session = kernel::R32(app + 0x08);
    if (!IsGuestReadable(session, 0x704)) return false;
    uint32_t mgr = kernel::R32(session + 0x6FC);
    if (!IsGuestReadable(mgr, 0x3A4)) return false;
    uint32_t pitch_mgr = kernel::R32(mgr + 0x39C);
    if (!IsGuestReadable(pitch_mgr, 0x08)) return false;
    uint32_t pitch_info = kernel::R32(pitch_mgr + 0x04);
    if (!IsGuestReadable(pitch_info, 0x34)) return false;

    if (out_flight_sec) {
        float fs = ReadGuestFloat(pitch_info + 0x10);
        if (std::isfinite(fs) && fs >= 0.25f && fs <= 1.20f) {
            *out_flight_sec = fs;
        }
    }

    // sub_000757D0 returns actual plate-crossing coordinates at +0x24/+0x28;
    // +0x2C/+0x30 (sub_000757F0) is the pre-break aim target (fallback only).
    float tx = ReadGuestFloat(pitch_info + 0x24);
    float ty = ReadGuestFloat(pitch_info + 0x28);
    float cx = ReadGuestFloat(pitch_info + 0x2C);
    float cy = ReadGuestFloat(pitch_info + 0x30);

    if (std::isfinite(tx) && std::isfinite(ty) && std::fabs(tx) <= 4.0f && std::fabs(ty) <= 4.0f &&
        (std::fabs(tx) > 0.0001f || std::fabs(ty) > 0.0001f)) {
        out_x = tx;
        out_y = ty;
        return true;
    }
    if (std::isfinite(cx) && std::isfinite(cy) && std::fabs(cx) <= 4.0f && std::fabs(cy) <= 4.0f &&
        (std::fabs(cx) > 0.0001f || std::fabs(cy) > 0.0001f)) {
        out_x = cx;
        out_y = cy;
        return true;
    }
    return false;
}

static void ProcessBattingFlightStick(float rx, float ry) {
    int sx = (rx < -0.26f) ? -1 : (rx > 0.26f ? 1 : 0);
    int sy = (ry < -0.26f) ? -1 : (ry > 0.26f ? 1 : 0);
    bool moved_now = (std::hypot(rx, ry) >= 0.18f);

    bool play_cue = false;
    bool locked_cue = false;
    int tgt_hx = 0;
    int tgt_vy = 0;
    auto now = SteadyClock::now();
    {
        std::lock_guard lock(g_state_lock);
        if (!g_batting_pitch_in_flight || !g_human_batting || access::InAccessibilityMode()) return;
        if (moved_now) {
            g_batting_flight_aim_x = rx;
            g_batting_flight_aim_y = ry;
            g_batting_flight_aim_valid = true;
            g_batting_flight_moved = true;
        }
        tgt_hx = g_batting_target_hx;
        tgt_vy = g_batting_target_vy;
        bool on_target = g_batting_is_strike && (sx == tgt_hx && sy == tgt_vy);
        if (sx != g_batting_flight_sx || sy != g_batting_flight_sy) {
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_bat_flight_aim_cue).count();
            if (ms >= 70) {
                g_batting_flight_sx = sx;
                g_batting_flight_sy = sy;
                g_last_bat_flight_aim_cue = now;
                play_cue = true;
                locked_cue = on_target && (g_batting_flight_moved || (sx == 0 && sy == 0));
                if (locked_cue) g_batting_aim_locked_cued = true;
            }
        } else if (on_target && g_batting_flight_moved && !g_batting_aim_locked_cued) {
            g_batting_aim_locked_cued = true;
            g_last_bat_flight_aim_cue = now;
            play_cue = true;
            locked_cue = true;
        }
    }
    if (play_cue) {
        access::PlayBattingAimCue(sx * 0.85f, sy * 0.85f, locked_cue);
        LOGR("access: batting_aim_move (%d,%d) target=(%d,%d) locked=%d stick=(%.2f,%.2f)",
             sx, sy, tgt_hx, tgt_vy, locked_cue ? 1 : 0, rx, ry);
    }
}

static void EndBattingPitchFlight(const char* reason) {
    int64_t elapsed_ms = 0;
    float bt = 0.0f;
    float fsec = 0.0f;
    bool ended = false;
    bool was_swung = false;
    bool wrong_b = false;
    bool was_strike = false;
    float swing_rem = 0.0f;
    bool have_grade = false;
    float grade_err = 0.0f;
    float grade_norm = 0.0f;
    {
        std::lock_guard lock(g_state_lock);
        if (g_batting_pitch_in_flight) {
            elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                SteadyClock::now() - g_batting_pitch_start).count();
            bt = g_batting_ball_t;
            fsec = g_batting_flight_sec;
            was_swung = g_batting_swung_this_pitch;
            wrong_b = g_batting_wrong_btn_b;
            was_strike = g_batting_is_strike;
            swing_rem = g_batting_swing_rem;
            have_grade = g_batting_have_grade;
            grade_err = g_batting_grade_timing_err;
            grade_norm = g_batting_grade_timing_norm;
            g_batting_pitch_in_flight = false;
            g_batting_swing_hint_pending = false;
            g_batting_slow_active = false;
            g_batting_ball_released = false;
            g_batting_ball_t = 0.0f;
            g_batting_sim_frames = 0;
            g_batting_cue_rel = false;
            g_batting_cue_mid = false;
            g_batting_cue_swing_speech = false;
            g_batting_cue_bell = false;
            g_batting_swung_this_pitch = false;
            g_batting_wrong_btn_b = false;
            g_batting_swing_rem = 0.0f;
            g_batting_have_grade = false;
            g_batting_grade_timing_q = 0.0f;
            g_batting_grade_timing_err = 0.0f;
            g_batting_grade_timing_norm = 0.0f;
            g_batting_flight_aim_x = 0.0f;
            g_batting_flight_aim_y = 0.0f;
            g_batting_flight_aim_valid = false;
            g_batting_slice_swing_x = 0.0f;
            g_batting_slice_swing_y = 0.0f;
            g_batting_slice_swing_valid = false;
            g_batting_target_hx = 0;
            g_batting_target_vy = 0;
            g_batting_flight_sx = 0;
            g_batting_flight_sy = 0;
            g_batting_flight_moved = false;
            g_batting_aim_locked_cued = false;
            ended = true;
        }
    }
    if (ended) {
        access::SetBattingFlightActive(false);
        access::ResetBattingSwingStick();
        access::ClearAnalogButtonLatches();
        LOGR("access: batting_pitch END (%s, bt=%.3f/%.3f elapsed=%lldms swung=%d swing_rem=%.3f wrong_b=%d)",
             reason, bt, fsec, elapsed_ms, was_swung ? 1 : 0, swing_rem, wrong_b ? 1 : 0);
        if (access::g_hints_mode && !access::InAccessibilityMode()) {
            if (was_swung && (std::strcmp(reason, "swing_miss") == 0 || std::strcmp(reason, "catch") == 0 ||
                              std::strcmp(reason, "foul") == 0)) {
                if (have_grade) {
                    if (grade_norm >= 0.50f) {
                        LOGR("access: hint swing_timing -> Early swing. (err=%+.3fs norm=%+.2f)", grade_err, grade_norm);
                        access::Speak("Early swing.", false, "hint");
                    } else if (grade_norm <= -0.50f) {
                        LOGR("access: hint swing_timing -> Late swing. (err=%+.3fs norm=%+.2f)", grade_err, grade_norm);
                        access::Speak("Late swing.", false, "hint");
                    }
                } else if (std::strcmp(reason, "foul") != 0) {
                    if (swing_rem > 0.235f) {
                        access::Speak("Early swing.", false, "hint");
                    } else if (swing_rem < 0.145f) {
                        access::Speak("Late swing.", false, "hint");
                    }
                }
            } else if (!was_swung && wrong_b && was_strike && std::strcmp(reason, "catch") == 0) {
                access::Speak("Use bottom button A to swing.", false, "hint");
            }
        }
    }
}

static void UpdateBattingPitchAssist() {
    bool slow_active = false;
    bool swung_now = false;
    bool fire_mid = false;
    bool fire_swing_speech = false;
    bool fire_bell = false;
    bool fire_bell_notify = false;
    float pan_x = 0.0f, height_y = 0.0f;
    float fsec = 0.55f, cur_t = 0.0f, rem = 0.0f;
    bool is_strike = true;
    int64_t elapsed = 0;
    int64_t since_tick = 0;
    bool timed_out = false;
    {
        std::lock_guard lock(g_state_lock);
        if (!g_batting_pitch_in_flight) return;
        auto now = SteadyClock::now();
        elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_batting_pitch_start).count();
        if (elapsed >= 4500 || !g_human_batting || access::InAccessibilityMode()) {
            g_batting_pitch_in_flight = false;
            g_batting_swing_hint_pending = false;
            g_batting_slow_active = false;
            g_batting_ball_released = false;
            g_batting_ball_t = 0.0f;
            g_batting_sim_frames = 0;
            g_batting_cue_rel = false;
            g_batting_cue_mid = false;
            g_batting_cue_swing_speech = false;
            g_batting_cue_bell = false;
            g_batting_swung_this_pitch = false;
            g_batting_wrong_btn_b = false;
            g_batting_swing_rem = 0.0f;
            g_batting_have_grade = false;
            g_batting_grade_timing_q = 0.0f;
            g_batting_grade_timing_err = 0.0f;
            g_batting_grade_timing_norm = 0.0f;
            g_batting_flight_aim_x = 0.0f;
            g_batting_flight_aim_y = 0.0f;
            g_batting_flight_aim_valid = false;
            g_batting_slice_swing_x = 0.0f;
            g_batting_slice_swing_y = 0.0f;
            g_batting_slice_swing_valid = false;
            g_batting_target_hx = 0;
            g_batting_target_vy = 0;
            g_batting_flight_sx = 0;
            g_batting_flight_sy = 0;
            g_batting_flight_moved = false;
            g_batting_aim_locked_cued = false;
            timed_out = true;
        } else {
            g_batting_sim_frames++;
            fsec = g_batting_flight_sec;
            cur_t = g_batting_ball_released ? g_batting_ball_t : (float(g_batting_sim_frames) / 60.0f);
            rem = fsec - cur_t;
            float bell_rem = g_batting_slow_active ? 0.235f : 0.255f;
            float swing_speech_rem = 0.285f;
            float swing_t = std::max(0.18f, fsec - bell_rem);
            pan_x = g_batting_pan_x;
            height_y = g_batting_height_y;
            is_strike = g_batting_is_strike;
            if (!g_batting_cue_mid && cur_t >= swing_t * 0.50f) {
                g_batting_cue_mid = true;
                fire_mid = true;
            }
            if (!g_batting_cue_swing_speech && is_strike &&
                access::g_hints_mode && !access::InAccessibilityMode() &&
                g_batting_slow_active && rem <= swing_speech_rem) {
                g_batting_cue_swing_speech = true;
                fire_swing_speech = true;
            }
            if (!g_batting_cue_bell && rem <= bell_rem) {
                g_batting_cue_bell = true;
                fire_bell = true;
                fire_bell_notify = is_strike;
            }
            slow_active = g_batting_slow_active;
            swung_now = g_batting_swung_this_pitch;
            since_tick = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_slow_tick).count();
        }
    }
    if (timed_out) {
        access::SetBattingFlightActive(false);
        access::ResetBattingSwingStick();
        access::ClearAnalogButtonLatches();
        LOGR("access: batting_pitch END (timeout, elapsed=%lldms)", elapsed);
        return;
    }

    {
        input::Pad fraw = input::PollRaw(0);
        float frx = 0.0f, fry = 0.0f;
        if (fraw.connected) {
            frx = std::clamp(fraw.lx / 32767.0f, -1.0f, 1.0f);
            fry = std::clamp(fraw.ly / 32767.0f, -1.0f, 1.0f);
        } else {
            access::GetPlayerLeftStick(frx, fry);
        }
        ProcessBattingFlightStick(frx, fry);
    }

    uint32_t poll_btns = access::ConsumeBattingButtonEvents();
    if (poll_btns) {
        static const char* kFaceNames[4] = {"A", "B", "X", "Y"};
        for (int i = 0; i < 4; i++) {
            if (poll_btns & (1u << i)) {
                LOGR("access: batting_input btn=%s (poll) bt=%.3f/%.3f rem=%.3f elapsed=%lldms strike=%d",
                     kFaceNames[i], cur_t, fsec, rem, elapsed, is_strike ? 1 : 0);
            }
        }
        std::lock_guard lock(g_state_lock);
        if (poll_btns & (1u << 0)) {
            if (!g_batting_swung_this_pitch) {
                g_batting_swung_this_pitch = true;
                g_batting_swing_rem = rem;
            }
            swung_now = true;
        }
        if ((poll_btns & (1u << 1)) && !g_batting_swung_this_pitch) {
            g_batting_wrong_btn_b = true;
        }
    }

    if (fire_mid) {
        LOGR("access: batting_beat 2 (bt=%.3f/%.3f rem=%.3f elapsed=%lldms strike=%d)",
             cur_t, fsec, rem, elapsed, is_strike ? 1 : 0);
        access::PlayBattingBeat(pan_x, height_y, 2, is_strike);
    }
    if (fire_swing_speech) {
        LOGR("access: hint batting -> Swing! (bt=%.3f/%.3f rem=%.3f elapsed=%lldms)",
             cur_t, fsec, rem, elapsed);
        access::Speak("Swing!", true, "hint");
    }
    if (fire_bell) {
        LOGR("access: batting_beat 3 (bt=%.3f/%.3f rem=%.3f elapsed=%lldms strike=%d)",
             cur_t, fsec, rem, elapsed, is_strike ? 1 : 0);
        access::PlayBattingBeat(pan_x, height_y, 3, is_strike);
    }
    if (fire_bell_notify) {
        access::NotifyBattingSwingBell();
    }
    if (slow_active && !swung_now) {
        int64_t wait_rem = 75 - since_tick;
        if (wait_rem > 0) {
            auto deadline = SteadyClock::now() + std::chrono::milliseconds(wait_rem);
            while (true) {
                auto now_s = SteadyClock::now();
                auto rem_ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now_s).count();
                if (rem_ms <= 0) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(std::min<int64_t>(4, rem_ms)));

                input::Pad raw = input::PollRaw(0);
                float rx = std::clamp(raw.lx / 32767.0f, -1.0f, 1.0f);
                float ry = std::clamp(raw.ly / 32767.0f, -1.0f, 1.0f);
                ProcessBattingFlightStick(rx, ry);
                uint8_t cur_mask = 0;
                for (int i = 0; i < 4; i++) {
                    if (raw.analog[i] >= 128) cur_mask |= uint8_t(1u << i);
                }
                uint8_t rising = uint8_t(cur_mask & ~g_batting_prev_raw_face);
                g_batting_prev_raw_face = cur_mask;
                if (rising) {
                    int64_t elapsed_now = std::chrono::duration_cast<std::chrono::milliseconds>(
                        SteadyClock::now() - g_batting_pitch_start).count();
                    if (rising & (1u << 0)) {
                        access::LatchAnalogButton(0, 16, 650);
                        {
                            std::lock_guard lock(g_state_lock);
                            if (!g_batting_swung_this_pitch) {
                                g_batting_swung_this_pitch = true;
                                g_batting_swing_rem = rem;
                            }
                            if (std::hypot(rx, ry) >= 0.18f) {
                                g_batting_slice_swing_x = rx;
                                g_batting_slice_swing_y = ry;
                                g_batting_slice_swing_valid = true;
                            }
                        }
                        LOGR("access: batting_input btn=A (slice) bt=%.3f/%.3f rem=%.3f elapsed=%lldms strike=%d",
                             cur_t, fsec, rem, elapsed_now, is_strike ? 1 : 0);
                        break;
                    }
                    if (rising & (1u << 1)) {
                        {
                            std::lock_guard lock(g_state_lock);
                            if (!g_batting_swung_this_pitch) g_batting_wrong_btn_b = true;
                        }
                        LOGR("access: batting_input btn=B (slice) bt=%.3f/%.3f rem=%.3f elapsed=%lldms strike=%d",
                             cur_t, fsec, rem, elapsed_now, is_strike ? 1 : 0);
                    }
                    if (rising & (1u << 2)) {
                        LOGR("access: batting_input btn=X (slice) bt=%.3f/%.3f rem=%.3f elapsed=%lldms strike=%d",
                             cur_t, fsec, rem, elapsed_now, is_strike ? 1 : 0);
                    }
                    if (rising & (1u << 3)) {
                        LOGR("access: batting_input btn=Y (slice) bt=%.3f/%.3f rem=%.3f elapsed=%lldms strike=%d",
                             cur_t, fsec, rem, elapsed_now, is_strike ? 1 : 0);
                    }
                }
            }
        }
        std::lock_guard lock(g_state_lock);
        g_last_slow_tick = SteadyClock::now();
    }
}

static void NormalizeSquareAim(float lx, float ly, float& ox, float& oy) {
    float r = std::min(1.0f, std::hypot(lx, ly));
    if (r < 0.18f) {
        ox = 0.0f;
        oy = 0.0f;
        return;
    }
    float m = std::clamp((r - 0.18f) / 0.82f, 0.0f, 1.0f);
    float angle = std::atan2(ly, lx);
    float scale = 1.0f + (std::sqrt(2.0f) - 1.0f) * std::fabs(std::sin(2.0f * angle));
    ox = std::clamp(std::cos(angle) * scale * m, -1.0f, 1.0f);
    oy = std::clamp(std::sin(angle) * scale * m, -1.0f, 1.0f);
}

X86_FUNC(sub_00017920) {
    // BatterAI::GetStickAim(float* out_x, float* out_y), ret 0x08
    // Called inside sub_0001B350 right before camera-perspective and batter-handedness flips.
    uint32_t out_x_ptr = kernel::R32(ctx.esp + 4);
    uint32_t out_y_ptr = kernel::R32(ctx.esp + 8);
    __imp__sub_00017920(ctx, base);
    DepthGuard guard;
    if (!guard.entered || !out_x_ptr || !out_y_ptr) return;
    if (!IsGuestReadable(out_x_ptr, 4) || !IsGuestReadable(out_y_ptr, 4)) return;

    bool human_bat = false;
    bool slice_valid = false, flight_valid = false;
    float slice_x = 0.0f, slice_y = 0.0f;
    float flight_x = 0.0f, flight_y = 0.0f;
    {
        std::lock_guard lock(g_state_lock);
        human_bat = g_human_batting;
        slice_valid = g_batting_slice_swing_valid;
        slice_x = g_batting_slice_swing_x;
        slice_y = g_batting_slice_swing_y;
        flight_valid = g_batting_flight_aim_valid;
        flight_x = g_batting_flight_aim_x;
        flight_y = g_batting_flight_aim_y;
    }
    if (!human_bat || !access::g_access_enabled || access::InAccessibilityMode()) return;

    float ea_x = ReadGuestFloat(out_x_ptr);
    float ea_y = ReadGuestFloat(out_y_ptr);
    input::Pad raw = input::PollRaw(0);
    float raw_x = raw.connected ? std::clamp(raw.lx / 32767.0f, -1.0f, 1.0f) : 0.0f;
    float raw_y = raw.connected ? std::clamp(raw.ly / 32767.0f, -1.0f, 1.0f) : 0.0f;
    float live_x = 0.0f, live_y = 0.0f;
    access::GetPlayerLeftStick(live_x, live_y);
    float poll_x = 0.0f, poll_y = 0.0f;
    bool poll_valid = false;
    access::GetBattingSwingStick(poll_x, poll_y, poll_valid);

    const char* src = "ea";
    float use_x = ea_x, use_y = ea_y;
    bool override_out = false;
    if (raw.connected && std::hypot(raw_x, raw_y) >= 0.18f) {
        src = "raw";
        use_x = raw_x;
        use_y = raw_y;
        override_out = true;
    } else if (std::hypot(live_x, live_y) >= 0.18f) {
        src = "live";
        use_x = live_x;
        use_y = live_y;
        override_out = true;
    } else if (slice_valid) {
        src = "swing";
        use_x = slice_x;
        use_y = slice_y;
        override_out = true;
    } else if (poll_valid) {
        src = "swing";
        use_x = poll_x;
        use_y = poll_y;
        override_out = true;
    } else if (flight_valid) {
        src = "flight";
        use_x = flight_x;
        use_y = flight_y;
        override_out = true;
    }

    float final_x = ea_x, final_y = ea_y;
    if (override_out) {
        NormalizeSquareAim(use_x, use_y, final_x, final_y);
        std::memcpy(base + out_x_ptr, &final_x, sizeof(final_x));
        std::memcpy(base + out_y_ptr, &final_y, sizeof(final_y));
    }
    LOGR("access: batter_aim src=%s ea=(%.2f,%.2f) raw=(%.2f,%.2f) live=(%.2f,%.2f) flight=%d(%.2f,%.2f) applied=(%.2f,%.2f)",
         src, ea_x, ea_y, raw_x, raw_y, live_x, live_y, flight_valid ? 1 : 0, flight_x, flight_y, final_x, final_y);
}

X86_FUNC(sub_0001CC80) {
    // BatterAI::CommitSwingAim() — writes final Batter LR ([0x0064F9D8]) and UD ([0x0064F9DC]).
    __imp__sub_0001CC80(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;
    bool human_bat = false;
    {
        std::lock_guard lock(g_state_lock);
        human_bat = g_human_batting;
    }
    if (!human_bat) return;
    float lr = ReadGuestFloat(0x0064F9D8u);
    float ud = ReadGuestFloat(0x0064F9DCu);
    LOGR("access: batter_aim_commit lr=%.2f ud=%.2f", lr, ud);
}

X86_FUNC(sub_000229B0) {
    // BatterAI::EvaluateSwingContact() — grades swing timing and contact quality.
    __imp__sub_000229B0(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;
    bool human_bat = false;
    {
        std::lock_guard lock(g_state_lock);
        human_bat = g_human_batting;
    }
    if (!human_bat) return;
    float timing_q = ReadGuestFloat(0x0064F960u);
    float zone_q = ReadGuestFloat(0x0064F964u);
    float aim_v1 = ReadGuestFloat(0x0064F970u);
    float aim_v2 = ReadGuestFloat(0x0064F974u);
    float err_sec = ReadGuestFloat(0x0064F9ECu);
    float norm = ReadGuestFloat(0x0064F9F0u);
    if (std::isfinite(timing_q) && std::isfinite(err_sec) && std::isfinite(norm)) {
        std::lock_guard lock(g_state_lock);
        g_batting_have_grade = true;
        g_batting_grade_timing_q = timing_q;
        g_batting_grade_timing_err = err_sec;
        g_batting_grade_timing_norm = norm;
    }
    LOGR("access: swing_grade timing_q=%.2f err=%+.3fs norm=%+.2f zone_q=%.2f aim_v1=%.2f aim_v2=%.2f",
         timing_q, err_sec, norm, zone_q, aim_v1, aim_v2);
}

X86_FUNC(sub_00219EB0) {
    __imp__sub_00219EB0(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;
    access::AdvanceAnalogLatchFrames();
    SampleStrikeZoneAim();
    SampleArgumentMeter();
    UpdateBattingPitchAssist();
}

X86_FUNC(sub_000B0A30) {
    // ManagerArgument::KickItUpANotch() — raises intensity by +0.07f
    uint32_t obj = ctx.ecx;
    __imp__sub_000B0A30(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;
    if (IsGuestReadable(obj, 0x3D4)) {
        float lv = ReadGuestFloat(obj + 0x3D0);
        if (std::isfinite(lv)) {
            LOGR("access: argument_meter KICK level=%.2f", lv);
        }
    }
    SampleArgumentMeter();
}

X86_FUNC(sub_000BEEF0) {
    // ManagerArgument::Finish(float final_level, bool* out_ejected, int* out_mood_boost), ret 0x0C
    float final_level = ReadGuestFloat(ctx.esp + 4);
    uint32_t ejected_ptr = kernel::R32(ctx.esp + 8);
    uint32_t boost_ptr = kernel::R32(ctx.esp + 12);
    __imp__sub_000BEEF0(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;

    bool ejected = (ejected_ptr && IsGuestReadable(ejected_ptr, 1)) ? (kernel::G<uint8_t>(ejected_ptr) != 0) : false;
    int boost = (boost_ptr && IsGuestReadable(boost_ptr, 4)) ? int(kernel::R32(boost_ptr)) : 0;
    float norm = std::isfinite(final_level) ? std::clamp(final_level, 0.0f, 1.0f) : 0.0f;
    int pct = std::clamp(int(std::lround(norm * 100.0f)), 0, 100);

    std::string msg;
    if (ejected) {
        msg = "Argument finished at " + std::to_string(pct) + " percent. Manager ejected from the game!";
    } else if (boost > 0) {
        msg = "Argument finished at " + std::to_string(pct) + " percent. Manager stays in the game, team fired up!";
    } else {
        msg = "Argument finished at " + std::to_string(pct) + " percent. Manager stays in the game.";
    }

    {
        std::lock_guard lock(g_state_lock);
        g_arg_active = false;
        g_arg_last_pct = -1;
        g_arg_last_spoken_pct = -1;
        g_arg_last_zone = -1;
        g_last_arg_finish_speak = SteadyClock::now();
        g_snap.focused_item = msg;
    }
    LOGR("access: argument_meter FINISH level=%.2f (%d%%) ejected=%d boost=%d -> \"%s\"",
         norm, pct, ejected ? 1 : 0, boost, msg.c_str());
    access::Speak(msg, true, "event");
}

static float g_aim_filt_x = 0.0f;
static float g_aim_filt_y = 0.0f;
static float g_aim_out_x = 0.0f;
static float g_aim_out_y = 0.0f;
static SteadyClock::time_point g_aim_filt_last{};
static bool g_aim_filt_reset = true;
static float g_aim_x_sign = 1.0f;

X86_FUNC(sub_0025DDE0) {
    // PitchTarget::Update (this = ecx; writes real strike-zone target x=[ecx+0x54], y=[ecx+0x58])
    uint32_t meter = ctx.ecx;
    uint32_t player_idx = kernel::R32(ctx.esp + 0x04u);
    uint32_t out_xy_ptr = kernel::R32(ctx.esp + 0x08u);
    __imp__sub_0025DDE0(ctx, base);
    DepthGuard guard;
    if (!guard.entered || !IsGuestReadable(meter, 0x70)) return;
    if (kernel::R32(meter + 0x64) != 1) return;

    float ea_x = ReadGuestFloat(meter + 0x54);
    float ea_y = ReadGuestFloat(meter + 0x58);
    if (std::fabs(ea_x) > 10.0f || std::fabs(ea_y) > 10.0f) return;

    auto IsReadableOrStack = [](uint32_t va, uint32_t bytes) -> bool {
        if (IsGuestReadable(va, bytes)) return true;
        if (va >= mem::kStackBase && va < mem::kStackBase + mem::kStackSize - bytes &&
            mem::IsCommitted(va)) {
            return true;
        }
        return false;
    };

    float px = ea_x;
    float py = ea_y;
    uint32_t hw_port = 0xFFFFFFFFu;
    if (player_idx < 4 && IsGuestReadable(0x00657084u + player_idx * 4u, 4)) {
        hw_port = kernel::R32(0x00657084u + player_idx * 4u);
    }
    bool is_port0 = (hw_port == 0);
    static bool s_logged_aim_port = false;
    if (!s_logged_aim_port) {
        s_logged_aim_port = true;
        LOGR("access: pitch aim hook (player_idx=%u hw_port=%u out_xy=0x%X is_port0=%d)",
             player_idx, hw_port, out_xy_ptr, is_port0 ? 1 : 0);
    }

    auto now = SteadyClock::now();
    bool aim_active = false;
    {
        std::lock_guard lock(g_state_lock);
        auto menu_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_menu_frame).count();
        aim_active = (menu_ms >= 400 && !access::InAccessibilityMode());
    }

    if (aim_active && is_port0 && access::g_access_enabled) {
        float w_in = std::fabs(ReadGuestFloat(meter + 0x34));
        float w_out = std::fabs(ReadGuestFloat(meter + 0x3C));
        float h_in = std::fabs(ReadGuestFloat(meter + 0x38));
        float h_out = std::fabs(ReadGuestFloat(meter + 0x40));
        float outer_x = (w_in > 1e-4f) ? std::clamp(w_out / w_in, 1.25f, 2.20f) : 1.64f;
        float outer_y = (h_in > 1e-4f) ? std::clamp(h_out / h_in, 1.25f, 2.20f) : 1.40f;

        float raw_x = 0.0f, raw_y = 0.0f;
        access::GetPlayerLeftStick(raw_x, raw_y);
        if (std::fabs(ea_x) > 0.15f && std::fabs(raw_x) > 0.30f) {
            g_aim_x_sign = ((ea_x * raw_x) >= 0.0f) ? 1.0f : -1.0f;
        }

        auto dt_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_aim_filt_last).count();
        if (g_aim_filt_reset || g_aim_filt_last == SteadyClock::time_point{} || dt_ms > 250) {
            g_aim_filt_x = 0.0f;
            g_aim_filt_y = 0.0f;
            g_aim_out_x = 0.0f;
            g_aim_out_y = 0.0f;
            g_aim_filt_reset = false;
            g_aim_filt_last = now;
            dt_ms = 0;
        } else {
            g_aim_filt_last = now;
        }
        float dt = std::clamp(float(dt_ms) * 0.001f, 0.0f, 0.1f);
        if (dt > 0.0f) {
            constexpr float kTauSec = 0.135f;
            float alpha = 1.0f - std::exp(-dt / kTauSec);
            g_aim_filt_x += (raw_x - g_aim_filt_x) * alpha;
            g_aim_filt_y += (raw_y - g_aim_filt_y) * alpha;
        }

        float r = std::min(1.0f, std::hypot(g_aim_filt_x, g_aim_filt_y));
        float target_x = 0.0f, target_y = 0.0f;
        if (r > 0.15f) {
            float ux = (g_aim_filt_x / r) * g_aim_x_sign;
            float uy = (g_aim_filt_y / r);
            if (r <= 0.95f) {
                float t = (r - 0.15f) / (0.95f - 0.15f);
                float s = 0.45f * t + 0.55f * (t * t);
                target_x = ux * (s * 0.94f);
                target_y = uy * (s * 0.94f);
            } else {
                float t = (r - 0.95f) / 0.05f;
                target_x = ux * (0.94f + t * (outer_x - 0.94f));
                target_y = uy * (0.94f + t * (outer_y - 0.94f));
            }
            target_x = std::clamp(target_x, -outer_x, outer_x);
            target_y = std::clamp(target_y, -outer_y, outer_y);
        }
        if (dt > 0.0f) {
            constexpr float kMaxSpeedX = 1.65f;
            constexpr float kMaxSpeedY = 1.85f;
            float max_dx = kMaxSpeedX * dt;
            float max_dy = kMaxSpeedY * dt;
            g_aim_out_x += std::clamp(target_x - g_aim_out_x, -max_dx, max_dx);
            g_aim_out_y += std::clamp(target_y - g_aim_out_y, -max_dy, max_dy);
        }
        px = std::clamp(g_aim_out_x, -outer_x, outer_x);
        py = std::clamp(g_aim_out_y, -outer_y, outer_y);
        std::memcpy(base + meter + 0x54u, &px, sizeof(px));
        std::memcpy(base + meter + 0x58u, &py, sizeof(py));
        if (out_xy_ptr && IsReadableOrStack(out_xy_ptr, 8)) {
            std::memcpy(base + out_xy_ptr, &px, sizeof(px));
            std::memcpy(base + out_xy_ptr + 4u, &py, sizeof(py));
        }
    }

    bool in_zone = (std::fabs(px) <= 0.98f && std::fabs(py) <= 0.98f);
    bool should_cue = false;
    std::string zone_hint;
    {
        std::lock_guard lock(g_state_lock);
        float zone_lim = g_prev_aim_in_zone ? 1.02f : 0.96f;
        in_zone = (std::fabs(px) <= zone_lim && std::fabs(py) <= zone_lim);
        g_last_pitch_target_x = px;
        g_last_pitch_target_y = py;
        g_have_pitch_target = true;

        if (aim_active) {
            // Self-heal if g_ball_in_play was left stale after a foul/out/walk/strikeout
            g_ball_in_play = false;
            g_snap.phase = access::GamePhase::GameplayPitching;

            bool zone_flipped = (in_zone != g_prev_aim_in_zone);
            if (access::g_pitch_cues) {
                auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_strike_zone_cue).count();
                float moved = std::hypot(px - g_prev_aim_x, py - g_prev_aim_y);
                if ((zone_flipped && ms >= 60) || (ms >= 150 && moved >= 0.11f)) {
                    should_cue = true;
                    g_prev_aim_x = px;
                    g_prev_aim_y = py;
                    g_prev_aim_in_zone = in_zone;
                    g_last_strike_zone_cue = now;
                }
            }
            if (access::g_hints_mode) {
                std::string zname = FormatZoneLocation(px, py);
                std::string key = (in_zone ? "IN:" : "OUT:") + zname;
                bool flip_kind = !g_prev_zone_hint_key.empty() &&
                                 ((g_prev_zone_hint_key.rfind("IN:", 0) == 0) != in_zone);
                auto hms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_zone_hint).count();
                if (key != g_prev_zone_hint_key && (hms >= 550 || (flip_kind && hms >= 250))) {
                    g_prev_zone_hint_key = key;
                    g_last_zone_hint = now;
                    zone_hint = (in_zone ? "Strike zone, " : "Outside zone, ") + zname + ".";
                }
            }
        }
    }
    access::SetPitchAimActive(aim_active);
    if (should_cue) {
        static uint32_t s_aim_logs = 0;
        if (s_aim_logs < 40) {
            s_aim_logs++;
            LOGR("access: aim target x=%.2f y=%.2f in_zone=%d", px, py, in_zone ? 1 : 0);
        }
        access::PlayStrikeZoneCue(std::clamp(px / 1.15f, -1.0f, 1.0f),
                                  std::clamp(py / 1.15f, -1.0f, 1.0f), in_zone);
    }
    if (!zone_hint.empty()) {
        static uint32_t s_zone_hint_logs = 0;
        if (s_zone_hint_logs < 40) {
            s_zone_hint_logs++;
            LOGR("access: hint zone -> %s", zone_hint.c_str());
        }
        access::Speak(zone_hint, true, "hint");
    }
}

X86_FUNC(sub_00265110) {
    // PitchMeter HUD updater (this = ecx):
    //   +0x54/+0x58 = target (x,y), +0x64 = meter_state (1=pre-pitch aim, 2=active pitch delivery)
    //   +0x9C = real pitch meter phase (0=idle, 1=charging up, 2=power locked rising, 3=returning down, 4=locked/released)
    //   (Note: +0x68/+0x6C are only the strike-zone cursor fade animation timer, NOT the pitch needle!)
    uint32_t meter = ctx.ecx;
    __imp__sub_00265110(ctx, base);
    DepthGuard guard;
    if (!guard.entered || !IsGuestReadable(meter, 0xC0)) return;

    uint32_t meter_state = kernel::R32(meter + 0x64);
    uint32_t pm_phase = kernel::R32(meter + 0x9C);

    if (meter_state == 1) {
        bool active = false;
        float px = ReadGuestFloat(meter + 0x54);
        float py = ReadGuestFloat(meter + 0x58);
        {
            std::lock_guard lock(g_state_lock);
            if (std::fabs(px) <= 10.0f && std::fabs(py) <= 10.0f) {
                g_last_pitch_target_x = px;
                g_last_pitch_target_y = py;
                g_have_pitch_target = true;
            }
            auto menu_ms = std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - g_last_menu_frame).count();
            active = (menu_ms >= 400 && !access::InAccessibilityMode());
        }
        access::SetPitchAimActive(active);
    } else {
        access::SetPitchAimActive(false);
        g_aim_filt_reset = true;
        std::lock_guard lock(g_state_lock);
        g_prev_aim_x = 99.0f;
        g_prev_aim_y = 99.0f;
        g_prev_zone_hint_key.clear();
    }

    if (meter_state != 2 || pm_phase == 0) {
        if (g_prev_meter_active || g_prev_needle_phase != 0) {
            access::ClearAnalogButtonLatches();
        }
        g_prev_meter_active = false;
        g_prev_needle_phase = 0;
        g_pm_peak_cued = false;
        g_pm_peak_hinted = false;
        g_pm_return_beat = 0;
        g_pm_tap_hinted = false;
        g_pm_result_cued = false;
    }
    g_prev_meter_phase = meter_state;
}

X86_FUNC(sub_00265810) {
    // PitchMeter human delivery state machine (thiscall, ret 0x08):
    //   ecx = meter, [esp+4] = pad, [esp+8] = pitch_ctx (pitch_ctx+0x1C = signed accuracy error)
    //   [meter+0x64] == 2 during active delivery
    //   [meter+0x9C] = phase (0=idle, 1=charging power UP, 2=power locked rising to peak, 3=returning DOWN, 4=locked/released)
    //   [meter+0xA8] = live needle (0.0..1.0), [meter+0xAC] = locked power, [meter+0xB0] = locked accuracy needle
    //   0x0063A3D8 = dead-center green sweet spot (0.20f)
    uint32_t meter = ctx.ecx;
    uint32_t pitch_ctx = IsGuestReadable(ctx.esp + 8, 4) ? kernel::R32(ctx.esp + 8) : 0;
    __imp__sub_00265810(ctx, base);
    DepthGuard guard;
    if (!guard.entered || !IsGuestReadable(meter, 0xC0)) return;

    uint32_t meter_state = kernel::R32(meter + 0x64);
    uint32_t pm_phase = kernel::R32(meter + 0x9C);
    float needle = ReadGuestFloat(meter + 0xA8);
    float power_locked = ReadGuestFloat(meter + 0xAC);
    float acc_locked = ReadGuestFloat(meter + 0xB0);
    auto now = SteadyClock::now();

    if (meter_state != 2 || access::InAccessibilityMode()) {
        g_prev_needle_phase = pm_phase;
        return;
    }

    if (pm_phase == 1) {
        if (g_prev_needle_phase != 1) {
            g_pm_peak_cued = false;
            g_pm_peak_hinted = false;
            g_pm_return_beat = 0;
            g_pm_tap_hinted = false;
            g_pm_result_cued = false;
            LOGR("access: pitch_meter start (phase %u -> 1, needle=%.2f)", g_prev_needle_phase, needle);
            if (access::g_pitch_cues) {
                access::PlayPitchMeterTick(0.08f, false, false);
                g_last_meter_cue = now;
            }
        } else {
            if (needle >= 0.80f && !g_pm_peak_hinted) {
                g_pm_peak_hinted = true;
                if (access::g_hints_mode) {
                    access::Speak("Release!", true, "hint");
                }
            }
            if (needle >= 0.85f && !g_pm_peak_cued) {
                g_pm_peak_cued = true;
                LOGR("access: pitch_meter peak (needle=%.2f)", needle);
                if (access::g_pitch_cues) {
                    access::PlayPitchMeterTick(1.0f, false, true);
                    g_last_meter_cue = now;
                }
            } else if (access::g_pitch_cues) {
                auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_meter_cue).count();
                if (ms >= 70) {
                    access::PlayPitchMeterTick(std::clamp(needle, 0.08f, 0.95f), false, false);
                    g_last_meter_cue = now;
                }
            }
        }
    } else if (pm_phase == 2) {
        if (g_prev_needle_phase != 2) {
            LOGR("access: pitch_meter power_locked %.0f%% (phase %u -> 2)", power_locked * 100.0f, g_prev_needle_phase);
            if (access::g_pitch_cues) {
                access::PlayPitchMeterLock(power_locked);
            }
        }
    } else if (pm_phase == 3) {
        bool slow = access::g_slow_pitch;
        float target = ReadGuestFloat(0x0063A3D8u);
        if (target <= 0.01f || target >= 0.9f) target = 0.20f;
        if (g_pm_return_beat == 0) {
            g_pm_return_beat = 1;
            g_pm_return_start = now;
            g_pm_last_slow_tick = now;
            input::Pad raw = input::PollRaw(0);
            uint8_t mask = 0;
            for (int i = 0; i < 5; i++) {
                if (raw.analog[i] >= 128) mask |= uint8_t(1u << i);
            }
            g_pm_prev_raw_face = mask;
            LOGR("access: pitch_meter return (phase %u -> 3, needle=%.2f power=%.0f%% slow=%d)",
                 g_prev_needle_phase, needle, power_locked * 100.0f, slow ? 1 : 0);
            if (access::g_pitch_cues) {
                access::PlayPitchMeterReturnBeat(1);
            }
        }
        int64_t ret_elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_pm_return_start).count();
        if (needle <= 0.67f && g_pm_return_beat < 2) {
            g_pm_return_beat = 2;
            if (access::g_pitch_cues) {
                access::PlayPitchMeterReturnBeat(2);
            }
        }
        float tap_thresh = slow ? 0.58f : 0.68f;
        if (needle <= tap_thresh && !g_pm_tap_hinted) {
            g_pm_tap_hinted = true;
            LOGR("access: pitch_meter tap_hint (needle=%.2f elapsed=%lldms)", needle, ret_elapsed);
            if (access::g_hints_mode) {
                access::Speak("Tap!", true, "hint");
            }
        }
        float chime_thresh = slow ? (target + 0.12f) : (target + 0.22f);
        if (needle <= chime_thresh && g_pm_return_beat < 3) {
            g_pm_return_beat = 3;
            LOGR("access: pitch_meter sweet_spot (needle=%.2f target=%.2f elapsed=%lldms)", needle, target, ret_elapsed);
            if (access::g_pitch_cues) {
                access::PlayPitchMeterTick(0.5f, true, false);
            }
        }
        if (slow && ret_elapsed < 2200) {
            auto since_tick = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_pm_last_slow_tick).count();
            int64_t wait_rem = 45 - since_tick;
            if (wait_rem > 0) {
                auto deadline = SteadyClock::now() + std::chrono::milliseconds(wait_rem);
                while (true) {
                    auto now_s = SteadyClock::now();
                    auto rem_ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now_s).count();
                    if (rem_ms <= 0) break;
                    std::this_thread::sleep_for(std::chrono::milliseconds(std::min<int64_t>(4, rem_ms)));

                    input::Pad raw = input::PollRaw(0);
                    uint8_t cur_mask = 0;
                    for (int i = 0; i < 5; i++) {
                        if (raw.analog[i] >= 128) cur_mask |= uint8_t(1u << i);
                    }
                    uint8_t rising = uint8_t(cur_mask & ~g_pm_prev_raw_face);
                    g_pm_prev_raw_face = cur_mask;
                    if (rising) {
                        for (int i = 0; i < 5; i++) {
                            if (rising & (1u << i)) {
                                access::LatchAnalogButton(i, 3, 220);
                            }
                        }
                        break;
                    }
                }
            }
            g_pm_last_slow_tick = SteadyClock::now();
        }
    } else if (pm_phase == 4) {
        if (!g_pm_result_cued) {
            g_pm_result_cued = true;
            access::ClearAnalogButtonLatches();
            int64_t ret_elapsed = (g_pm_return_beat > 0)
                ? std::chrono::duration_cast<std::chrono::milliseconds>(now - g_pm_return_start).count()
                : 0;
            float target = ReadGuestFloat(0x0063A3D8u);
            if (target <= 0.01f || target >= 0.9f) target = 0.20f;
            float err = (pitch_ctx && IsGuestReadable(pitch_ctx, 0x24)) ? ReadGuestFloat(pitch_ctx + 0x1C) : (target - acc_locked);
            float abs_diff = std::fabs(target - acc_locked);
            bool perfect = (std::fabs(err) < 0.001f) || (abs_diff <= 0.03f);
            bool green = perfect || (abs_diff <= 0.10f);
            bool early = (acc_locked > target);
            int pct = std::clamp(int(std::lround(power_locked * 100.0f)), 0, 100);
            LOGR("access: pitch_meter locked (power=%d%% acc=%.3f target=%.2f err=%.3f ret=%lldms %s)",
                 pct, acc_locked, target, err, ret_elapsed, perfect ? "PERFECT" : (green ? "GREEN" : (early ? "EARLY" : "LATE")));
            if (access::g_pitch_cues) {
                access::PlayPitchMeterResult(green, perfect);
            }
            if (access::g_hints_mode) {
                if (perfect) {
                    access::Speak("Perfect! " + std::to_string(pct) + " percent.", true, "hint");
                } else if (green) {
                    access::Speak("Green! " + std::to_string(pct) + " percent.", true, "hint");
                } else {
                    access::Speak(early ? "Early." : "Late.", true, "hint");
                }
            }
        }
    }

    g_prev_meter_active = (pm_phase >= 1 && pm_phase <= 3);
    g_prev_needle_phase = pm_phase;
}

static void AnnounceBaseballEvent(const char* text, uint32_t event_id) {
    if (!access::g_auto_announce_events || !text || !text[0]) return;
    auto now = SteadyClock::now();
    {
        std::lock_guard lock(g_state_lock);
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_event_announce).count();
        if (event_id == g_last_event_id && ms < 600) return;
        g_last_event_id = event_id;
        g_last_event_announce = now;
    }
    access::SpeakNotification(text, true);
}

X86_FUNC(sub_00289520) {
    // EventQueue::Schedule(event_id, fire_time, p2, p3, f4, p5), ret 0x18
    uint32_t event_id = kernel::R32(ctx.esp + 4);
    float fire_time = ReadGuestFloat(ctx.esp + 8);
    uint32_t p2 = kernel::R32(ctx.esp + 12);
    uint32_t p3 = kernel::R32(ctx.esp + 16);
    float f4 = ReadGuestFloat(ctx.esp + 20);
    uint32_t p5 = kernel::R32(ctx.esp + 24);
    __imp__sub_00289520(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;

    if (g_event_log_count < 40) {
        g_event_log_count++;
        LOGI("access: event id=%u t=%.3f p2=0x%X p3=0x%X f4=%.2f p5=0x%X",
             event_id, fire_time, p2, p3, f4, p5);
    }

    switch (event_id) {
        case 45:  // BASEBALLEVENT_START_OF_HALF_INNING
            EndBattingPitchFlight("half_inning");
            {
                std::lock_guard lock(g_state_lock);
                g_snap.runner_1st = g_snap.runner_2nd = g_snap.runner_3rd = false;
                g_ball_in_play = false;
                g_batting_timing_played = false;
                g_max_ball_height = 0.0f;
                g_max_ball_dist = 0.0f;
                g_ball_flight_hint_spoken = false;
            }
            break;
        case 49:  // BASEBALLEVENT_START_OF_PLAY
            EndBattingPitchFlight("start_of_play");
            {
                std::lock_guard lock(g_state_lock);
                g_ball_in_play = false;
                g_batting_timing_played = false;
                g_max_ball_height = 0.0f;
                g_max_ball_dist = 0.0f;
                g_ball_flight_hint_spoken = false;
            }
            break;
        case 50:  // BASEBALLEVENT_END_OF_PLAY
            EndBattingPitchFlight("end_of_play");
            {
                std::lock_guard lock(g_state_lock);
                g_ball_in_play = false;
                g_max_ball_height = 0.0f;
                g_max_ball_dist = 0.0f;
                g_ball_flight_hint_spoken = false;
            }
            break;
        case 54:  // BASEBALLEVENT_END_OF_GAME
            AnnounceBaseballEvent("Ballgame!", event_id);
            break;
        case 57:  // UMPIREEVENT_RUNNEROUT
            { std::lock_guard lock(g_state_lock); g_ball_in_play = false; }
            AnnounceBaseballEvent("Out!", event_id);
            break;
        case 58:  // UMPIREEVENT_WALK
            { std::lock_guard lock(g_state_lock); g_ball_in_play = false; }
            AnnounceBaseballEvent("Walk.", event_id);
            break;
        case 60:  // UMPIREEVENT_TEAMS_WARNED_ABOUT_HITTING_BATTERS
            AnnounceBaseballEvent("Umpire warns both teams!", event_id);
            break;
        case 61:  // BALLEVENT_PITCH_RELEASED
            {
                std::lock_guard lock(g_state_lock);
                g_pitch_release_time = fire_time;
                g_batting_timing_played = false;
            }
            break;
        case 62:  // BALLEVENT_PITCH_RADAR
            {
                int mph = 0;
                if (f4 >= 40.0f && f4 <= 115.0f) mph = int(std::lround(f4));
                else if (p2 >= 40 && p2 <= 115) mph = int(p2);
                else if (p3 >= 40 && p3 <= 115) mph = int(p3);
                if (mph > 0) {
                    std::string msg = std::to_string(mph) + " miles per hour.";
                    {
                        std::lock_guard lock(g_state_lock);
                        g_snap.last_pitch_result = msg;
                    }
                    LOGR("access: pitch_radar %d mph", mph);
                    AnnounceBaseballEvent(msg.c_str(), event_id);
                }
            }
            break;
        case 64:  // BALLEVENT_STRIKEOUT
            { std::lock_guard lock(g_state_lock); g_ball_in_play = false; }
            AnnounceBaseballEvent("Strikeout!", event_id);
            break;
        case 66:  // BALLEVENT_HIT
            EndBattingPitchFlight("hit");
            {
                bool human_pitching = false;
                bool human_batting = false;
                {
                    std::lock_guard lock(g_state_lock);
                    g_ball_in_play = true;
                    g_max_ball_height = 0.0f;
                    g_max_ball_dist = 0.0f;
                    g_ball_flight_hint_spoken = false;
                    human_pitching = g_human_pitching;
                    human_batting = g_human_batting;
                    g_snap.phase = human_pitching ? access::GamePhase::GameplayFielding : access::GamePhase::GameplayBaserunning;
                }
                if (human_batting) LOGR("access: batting_result hit");
                AnnounceBaseballEvent("Contact!", event_id);
            }
            break;
        case 69:  // BALLEVENT_FOUL
            EndBattingPitchFlight("foul");
            {
                bool human_batting = false;
                {
                    std::lock_guard lock(g_state_lock);
                    g_ball_in_play = false;
                    human_batting = g_human_batting;
                }
                if (human_batting) LOGR("access: batting_result foul");
            }
            AnnounceBaseballEvent("Foul ball.", event_id);
            break;
        case 71:  // BALLEVENT_FAIR
            {
                std::lock_guard lock(g_state_lock);
                g_ball_in_play = true;
                g_snap.phase = g_human_pitching ? access::GamePhase::GameplayFielding : access::GamePhase::GameplayBaserunning;
            }
            AnnounceBaseballEvent("Fair ball!", event_id);
            break;
        case 74:  // BALLEVENT_INFIELDFLY
            {
                bool hint_bat = false;
                {
                    std::lock_guard lock(g_state_lock);
                    hint_bat = g_human_batting && access::g_hints_mode && !access::InAccessibilityMode();
                }
                if (hint_bat) access::Speak("Infield fly. Hold runners, Right Trigger.", true, "hint");
                else AnnounceBaseballEvent("Infield fly.", event_id);
            }
            break;
        case 75:  // BALLEVENT_PITCH_WILD
            EndBattingPitchFlight("wild");
            {
                bool hint_run = false;
                {
                    std::lock_guard lock(g_state_lock);
                    hint_run = g_human_batting && access::g_hints_mode && !access::InAccessibilityMode() &&
                               (g_snap.runner_1st || g_snap.runner_2nd || g_snap.runner_3rd);
                }
                if (hint_run) access::Speak("Wild pitch! Advance runners, Left Trigger!", true, "hint");
                else AnnounceBaseballEvent("Wild pitch!", event_id);
            }
            break;
        case 76:  // BALLEVENT_PITCH_PASSEDBALL
            EndBattingPitchFlight("passed_ball");
            {
                bool hint_run = false;
                {
                    std::lock_guard lock(g_state_lock);
                    hint_run = g_human_batting && access::g_hints_mode && !access::InAccessibilityMode() &&
                               (g_snap.runner_1st || g_snap.runner_2nd || g_snap.runner_3rd);
                }
                if (hint_run) access::Speak("Passed ball! Advance runners, Left Trigger!", true, "hint");
                else AnnounceBaseballEvent("Passed ball!", event_id);
            }
            break;
        case 78:  // BALLEVENT_PITCH_INDIRT
            EndBattingPitchFlight("in_dirt");
            AnnounceBaseballEvent("Pitch in the dirt.", event_id);
            break;
        case 89:  // PLAYEREVENT_PITCH_SELECTED
            {
                static const char* kPitchIdx[] = {
                    "4-Seam Fastball", "2-Seam Fastball", "Curveball", "Slider",
                    "Changeup", "Splitter", "Sinker", "Cutter", "Knuckleball"
                };
                if (p2 < 9) {
                    std::lock_guard lock(g_state_lock);
                    if (g_snap.pitch_selected.empty()) g_snap.pitch_selected = kPitchIdx[p2];
                }
            }
            break;
        case 96:  // PLAYEREVENT_CAUGHTSTEALING
            AnnounceBaseballEvent("Caught stealing!", event_id);
            break;
        case 97:  // PLAYEREVENT_RUNNER_SCORES
            AnnounceBaseballEvent("Runner scores!", event_id);
            break;
        case 101:  // PLAYEREVENT_BATTER_SWING_MISS
            EndBattingPitchFlight("swing_miss");
            {
                bool human_batting = false;
                { std::lock_guard lock(g_state_lock); human_batting = g_human_batting; }
                if (human_batting) LOGR("access: batting_result swing_miss");
            }
            AnnounceBaseballEvent("Swing and a miss.", event_id);
            break;
        case 105:  // PLAYEREVENT_STEAL_PLAY_STARTED
            AnnounceBaseballEvent("Runner going!", event_id);
            break;
        case 107:  // PLAYEREVENT_PICKEDOFFRUNNER
            AnnounceBaseballEvent("Picked off!", event_id);
            break;
        case 115:  // PLAYEREVENT_DROPPED_BALL
            {
                bool hint_bat = false;
                {
                    std::lock_guard lock(g_state_lock);
                    hint_bat = g_human_batting && access::g_hints_mode && !access::InAccessibilityMode();
                }
                if (hint_bat) access::Speak("Dropped ball! Advance runners, Left Trigger!", true, "hint");
                else AnnounceBaseballEvent("Dropped ball!", event_id);
            }
            break;
        case 121:  // PLAYEREVENT_EJECTION
            {
                int64_t since_finish = 99999;
                {
                    std::lock_guard lock(g_state_lock);
                    since_finish = std::chrono::duration_cast<std::chrono::milliseconds>(
                        SteadyClock::now() - g_last_arg_finish_speak).count();
                }
                if (since_finish >= 3000) {
                    AnnounceBaseballEvent("Ejected from the game!", event_id);
                }
            }
            break;
        case 123:  // PLAYEREVENT_BATTER_CHARGES_MOUND
            AnnounceBaseballEvent("Batter charges the mound!", event_id);
            break;
        case 132:  // PLAYEREVENT_STATISTIC_ERROR
            {
                bool hint_bat = false;
                {
                    std::lock_guard lock(g_state_lock);
                    hint_bat = g_human_batting && access::g_hints_mode && !access::InAccessibilityMode();
                }
                if (hint_bat) access::Speak("Error! Advance runners, Left Trigger!", true, "hint");
                else AnnounceBaseballEvent("Error!", event_id);
            }
            break;
        case 135:  // PLAYEREVENT_HIT_BY_PITCH
            EndBattingPitchFlight("hbp");
            { std::lock_guard lock(g_state_lock); g_ball_in_play = false; }
            AnnounceBaseballEvent("Hit by pitch!", event_id);
            break;
        case 153:  // TEAMEVENT_MANAGER_APPROACHES_UMP
            AnnounceBaseballEvent("Manager coming out to argue the call!", event_id);
            break;
        case 172:  // BALLEVENT_PITCH_CROSSES_PLATE
            {
                bool should_hint = false;
                bool slow = false;
                bool is_strike = true;
                bool start_assist = false;
                float px = 0.0f, py = 0.0f;
                float flight_sec = 0.0f;
                float evt_dt = 0.0f;
                {
                    std::lock_guard lock(g_state_lock);
                    if (!g_batting_timing_played && g_human_batting &&
                        (access::g_batting_cues || access::g_hints_mode || access::g_slow_pitch)) {
                        g_batting_timing_played = true;
                        start_assist = true;
                        should_hint = access::g_hints_mode && !access::InAccessibilityMode();
                        slow = access::g_slow_pitch && !access::InAccessibilityMode();

                        evt_dt = fire_time - g_pitch_release_time;
                        float info_flight_sec = 0.0f;
                        if (!ReadLivePitchTarget(px, py, &info_flight_sec) && g_have_pitch_target) {
                            px = g_last_pitch_target_x;
                            py = g_last_pitch_target_y;
                        }
                        // evt_dt matches actual plate crossing bt within milliseconds; info_flight_sec is full pitch cycle.
                        if (evt_dt > 0.25f && evt_dt < 1.20f) {
                            flight_sec = evt_dt;
                        } else if (info_flight_sec > 0.0f) {
                            flight_sec = info_flight_sec;
                        } else {
                            flight_sec = 0.55f;
                        }
                        is_strike = (std::fabs(px) <= 1.02f && std::fabs(py) <= 1.02f);

                        auto now = SteadyClock::now();
                        g_batting_pitch_in_flight = true;
                        g_batting_ball_released = false;
                        g_batting_flight_sec = flight_sec;
                        g_batting_ball_t = 0.0f;
                        g_batting_sim_frames = 0;
                        g_batting_pan_x = std::clamp(px / 1.15f, -1.0f, 1.0f);
                        g_batting_height_y = std::clamp(py / 1.15f, -1.0f, 1.0f);
                        g_batting_is_strike = is_strike;
                        g_batting_cue_rel = true;
                        g_batting_cue_mid = false;
                        g_batting_cue_swing_speech = false;
                        g_batting_cue_bell = false;
                        g_batting_swung_this_pitch = false;
                        g_batting_wrong_btn_b = false;
                        g_batting_swing_rem = 0.0f;
                        g_batting_have_grade = false;
                        g_batting_grade_timing_q = 0.0f;
                        g_batting_grade_timing_err = 0.0f;
                        g_batting_grade_timing_norm = 0.0f;
                        g_batting_flight_aim_x = 0.0f;
                        g_batting_flight_aim_y = 0.0f;
                        g_batting_flight_aim_valid = false;
                        g_batting_slice_swing_x = 0.0f;
                        g_batting_slice_swing_y = 0.0f;
                        g_batting_slice_swing_valid = false;
                        int target_vy = (py >= 0.38f) ? 1 : ((py <= -0.38f) ? -1 : 0);
                        int target_hx = (px <= -0.38f) ? -1 : ((px >= 0.38f) ? 1 : 0);
                        g_batting_target_hx = target_hx;
                        g_batting_target_vy = target_vy;
                        g_batting_flight_sx = 0;
                        g_batting_flight_sy = 0;
                        g_batting_flight_moved = false;
                        g_batting_aim_locked_cued = false;
                        g_batting_slow_active = slow;
                        g_batting_pitch_start = now;
                        g_last_slow_tick = now;
                        g_batting_pitch_real_flight_ms = int(std::lround(flight_sec * 1000.0f));
                        g_batting_swing_hint_delay_ms = 0;
                        g_batting_swing_hint_pending = false;
                    }
                }
                if (start_assist) {
                    input::Pad raw = input::PollRaw(0);
                    float rx = std::clamp(raw.lx / 32767.0f, -1.0f, 1.0f);
                    float ry = std::clamp(raw.ly / 32767.0f, -1.0f, 1.0f);
                    ProcessBattingFlightStick(rx, ry);
                    uint8_t mask = 0;
                    for (int i = 0; i < 4; i++) {
                        if (raw.analog[i] >= 128) mask |= uint8_t(1u << i);
                    }
                    g_batting_prev_raw_face = mask;
                    access::ResetBattingSwingStick();
                    access::ClearAnalogButtonLatches();
                    access::SetBattingFlightActive(true);
                    LOGR("access: batting_timing flight=%.3fs evt_dt=%.3fs rel_t=%.3f cross_t=%.3f px=%.2f py=%.2f strike=%d slow=%d",
                         flight_sec, evt_dt, g_pitch_release_time, fire_time, px, py, is_strike ? 1 : 0, slow ? 1 : 0);
                    LOGR("access: batting_beat 1 (bt=0.000/%.3f rem=%.3f elapsed=0ms strike=%d)",
                         flight_sec, flight_sec, is_strike ? 1 : 0);
                    access::PlayBattingBeat(std::clamp(px / 1.15f, -1.0f, 1.0f),
                                            std::clamp(py / 1.15f, -1.0f, 1.0f), 1, is_strike);
                    if (should_hint) {
                        if (!is_strike) {
                            LOGR("access: hint batting -> Ball, take!");
                            access::Speak("Ball, take!", true, "hint");
                        } else {
                            int v = (py >= 0.38f) ? 1 : ((py <= -0.38f) ? -1 : 0);
                            int h = (px <= -0.38f) ? -1 : ((px >= 0.38f) ? 1 : 0);
                            const char* callout = "Middle strike.";
                            if (v == 1 && h == -1) callout = "High left strike.";
                            else if (v == 1 && h == 0) callout = "High strike.";
                            else if (v == 1 && h == 1) callout = "High right strike.";
                            else if (v == 0 && h == -1) callout = "Left strike.";
                            else if (v == 0 && h == 1) callout = "Right strike.";
                            else if (v == -1 && h == -1) callout = "Low left strike.";
                            else if (v == -1 && h == 0) callout = "Low strike.";
                            else if (v == -1 && h == 1) callout = "Low right strike.";
                            LOGR("access: hint batting -> %s", callout);
                            access::Speak(callout, true, "hint");
                        }
                    }
                }
            }
            break;
        case 173:  // PLAYEREVENT_SUCCESSFUL_CATCH
            EndBattingPitchFlight("catch");
            {
                bool was_in_play = false;
                bool human_batting = false;
                bool r1 = false, r2 = false, r3 = false;
                int outs = 0;
                float max_dist = 0.0f;
                {
                    std::lock_guard lock(g_state_lock);
                    was_in_play = g_ball_in_play;
                    g_ball_in_play = false;
                    human_batting = g_human_batting;
                    r1 = g_snap.runner_1st;
                    r2 = g_snap.runner_2nd;
                    r3 = g_snap.runner_3rd;
                    outs = g_snap.outs;
                    max_dist = g_max_ball_dist;
                }
                // Only announce "Caught!" on batted balls in play, not the catcher receiving a pitch
                if (was_in_play) {
                    if (human_batting && access::g_hints_mode && !access::InAccessibilityMode() &&
                        outs < 2 && (r1 || r2 || r3)) {
                        const char* msg = (r3 && max_dist >= 175.0f)
                            ? "Caught deep! Tag up with Left Trigger!"
                            : "Caught! Retreat runners, Right Trigger!";
                        access::Speak(msg, true, "hint");
                    } else {
                        AnnounceBaseballEvent("Caught!", event_id);
                    }
                }
            }
            break;
        case 177:  // BALLEVENT_HOMERUN
            {
                std::lock_guard lock(g_state_lock);
                g_ball_in_play = false;
            }
            AnnounceBaseballEvent("Home run!", event_id);
            break;
        case 178:  // BALLEVENT_GROUND_RULE_DOUBLE
            {
                std::lock_guard lock(g_state_lock);
                g_ball_in_play = false;
            }
            AnnounceBaseballEvent("Ground rule double!", event_id);
            break;
        case 181:  // PLAYEREVENT_HIT_BALL_FIELDED
            {
                bool human_fielding = false;
                bool human_batting = false;
                bool r1 = false, r2 = false, r3 = false;
                int outs = 0;
                float field_dist = 0.0f;
                {
                    std::lock_guard lock(g_state_lock);
                    g_ball_in_play = false;
                    human_fielding = g_human_pitching;
                    human_batting = g_human_batting;
                    r1 = g_snap.runner_1st;
                    r2 = g_snap.runner_2nd;
                    r3 = g_snap.runner_3rd;
                    outs = g_snap.outs;
                    field_dist = std::max(g_max_ball_dist, std::hypot(g_last_ball_x, g_last_ball_z));
                }
                if (human_fielding) {
                    access::PlayBallFieldedCue();
                    if (access::g_hints_mode && !access::InAccessibilityMode()) {
                        std::string throw_hint = RecommendThrowHint(r1, r2, r3, outs, field_dist);
                        std::string msg = "Ball fielded. " + throw_hint;
                        LOGR("access: hint throw -> %s (r=%d%d%d outs=%d dist=%.1f)",
                             throw_hint.c_str(), r1 ? 1 : 0, r2 ? 1 : 0, r3 ? 1 : 0, outs, field_dist);
                        AnnounceBaseballEvent(msg.c_str(), event_id);
                    } else {
                        AnnounceBaseballEvent("Ball fielded.", event_id);
                    }
                } else if (human_batting && access::g_hints_mode && !access::InAccessibilityMode() &&
                           (r1 || r2 || r3)) {
                    access::Speak("Ball fielded, hold or retreat with Right Trigger.", true, "hint");
                }
            }
            break;
        case 187:  // PLAYEREVENT_SPECTACULAR_CATCH
            {
                std::lock_guard lock(g_state_lock);
                g_ball_in_play = false;
            }
            AnnounceBaseballEvent("Spectacular catch!", event_id);
            break;
        case 189: { std::lock_guard lock(g_state_lock); g_snap.runner_1st = false; } break;
        case 190: { std::lock_guard lock(g_state_lock); g_snap.runner_2nd = false; } break;
        case 191: { std::lock_guard lock(g_state_lock); g_snap.runner_3rd = false; } break;
        case 192: { std::lock_guard lock(g_state_lock); g_snap.runner_1st = true; } break;
        case 193: { std::lock_guard lock(g_state_lock); g_snap.runner_2nd = true; } break;
        case 194: { std::lock_guard lock(g_state_lock); g_snap.runner_3rd = true; } break;
        case 195: { std::lock_guard lock(g_state_lock); g_snap.runner_3rd = false; } break;
        default: break;
    }
}

X86_FUNC(sub_000B46A0) {
    // Ball::GetPosition(vec3* out, float dt), ret 0x08
    uint32_t ball = ctx.ecx;
    uint32_t out_ptr = kernel::R32(ctx.esp + 4);
    float dt = ReadGuestFloat(ctx.esp + 8);
    __imp__sub_000B46A0(ctx, base);
    DepthGuard guard;
    // Also allow Ball::GetPosition calls with small dt during active ball-in-play for fielding radar
    if (!guard.entered || std::fabs(dt) > 0.25f || !out_ptr || !IsGuestReadable(out_ptr, 12)) return;

    float bx = ReadGuestFloat(out_ptr);
    float by = ReadGuestFloat(out_ptr + 4);
    float bz = ReadGuestFloat(out_ptr + 8);
    if (std::fabs(bx) > 1000.0f || std::fabs(by) > 1000.0f || std::fabs(bz) > 1000.0f) return;

    // Physics-locked batting pitch timing triggers driven directly by real ball release & flight time
    if (IsGuestReadable(ball, 0x400)) {
        uint32_t held = kernel::R32(ball + 0x34Cu);
        float bt = ReadGuestFloat(ball + 0x3D4u);
        float plate_t = ReadGuestFloat(ball + 0x3FCu);
        if (held == 0 && std::isfinite(bt) && bt >= 0.0f && bt < 2.0f) {
            int fire_beat = 0;
            bool fire_swing_speech = false;
            bool fire_bell_notify = false;
            float pan_x = 0.0f, height_y = 0.0f;
            float fsec = 0.48f, rem = 0.0f;
            bool is_strike = true;
            int64_t elapsed_ms = 0;
            auto bnow = SteadyClock::now();
            {
                std::lock_guard lock(g_state_lock);
                if (g_batting_pitch_in_flight) {
                    if (!g_batting_ball_released) {
                        g_batting_ball_released = true;
                    }
                    g_batting_ball_t = bt;
                    if (std::isfinite(plate_t) && plate_t >= 0.25f && plate_t <= 1.50f) {
                        g_batting_flight_sec = plate_t;
                    }
                    fsec = g_batting_flight_sec;
                    rem = fsec - bt;
                    float bell_rem = g_batting_slow_active ? 0.235f : 0.255f;
                    float swing_speech_rem = 0.285f;
                    float swing_t = std::max(0.18f, fsec - bell_rem);
                    pan_x = g_batting_pan_x;
                    height_y = g_batting_height_y;
                    is_strike = g_batting_is_strike;
                    elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(bnow - g_batting_pitch_start).count();

                    if (!g_batting_cue_mid && bt >= swing_t * 0.50f) {
                        g_batting_cue_mid = true;
                        fire_beat = 2;
                    } else if (!g_batting_cue_bell && rem <= bell_rem) {
                        g_batting_cue_bell = true;
                        fire_beat = 3;
                        fire_bell_notify = is_strike;
                    }
                    if (!g_batting_cue_swing_speech && is_strike &&
                        access::g_hints_mode && !access::InAccessibilityMode() &&
                        g_batting_slow_active && rem <= swing_speech_rem) {
                        g_batting_cue_swing_speech = true;
                        fire_swing_speech = true;
                    }
                }
            }
            if (fire_beat) {
                LOGR("access: batting_beat %d (bt=%.3f/%.3f rem=%.3f elapsed=%lldms strike=%d)",
                     fire_beat, bt, fsec, rem, elapsed_ms, is_strike ? 1 : 0);
                access::PlayBattingBeat(pan_x, height_y, fire_beat, is_strike);
            }
            if (fire_swing_speech) {
                LOGR("access: hint batting -> Swing! (bt=%.3f/%.3f rem=%.3f elapsed=%lldms)",
                     bt, fsec, rem, elapsed_ms);
                access::Speak("Swing!", true, "hint");
            }
            if (fire_bell_notify) {
                access::NotifyBattingSwingBell();
            }
        }
    }

    bool should_ping = false;
    std::string flight_hint;
    float dist = std::hypot(bx, bz);
    auto now = SteadyClock::now();
    {
        std::lock_guard lock(g_state_lock);
        g_last_ball_x = bx;
        g_last_ball_y = by;
        g_last_ball_z = bz;
        if (g_ball_in_play) {
            if (by > g_max_ball_height) g_max_ball_height = by;
            if (dist > g_max_ball_dist) g_max_ball_dist = dist;

            if (dist >= 35.0f && !g_ball_flight_hint_spoken &&
                access::g_hints_mode && !access::InAccessibilityMode()) {
                g_ball_flight_hint_spoken = true;
                bool any_runner = g_snap.runner_1st || g_snap.runner_2nd || g_snap.runner_3rd;
                if (g_snap.phase == access::GamePhase::GameplayFielding) {
                    const char* kind = (by > 28.0f) ? "Fly ball" : (by > 7.0f ? "Line drive" : "Grounder");
                    const char* dir = (bx < -35.0f) ? " left" : (bx > 35.0f ? " right" : " center");
                    const char* depth = (dist > 175.0f) ? " deep outfield." : (dist > 105.0f ? " outfield." : " infield.");
                    flight_hint = std::string(kind) + dir + depth;
                } else if (g_snap.phase == access::GamePhase::GameplayBaserunning) {
                    if (by > 28.0f && g_snap.outs < 2 && any_runner) {
                        flight_hint = "Fly ball, hold runners, Right Trigger!";
                    } else if (by > 28.0f && g_snap.outs == 2) {
                        flight_hint = "Two outs, advance with Left Trigger!";
                    } else if (dist >= 150.0f) {
                        flight_hint = "Deep hit! Advance runners, Left Trigger!";
                    } else if (by <= 14.0f && dist >= 95.0f) {
                        flight_hint = "Base hit! Advance with Left Trigger!";
                    }
                }
            }
        }
        if (g_ball_in_play && access::g_fielding_cues && !access::InAccessibilityMode() &&
            g_snap.phase == access::GamePhase::GameplayFielding) {
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_last_radar_ping).count();
            if (ms >= 220) {
                should_ping = true;
                g_last_radar_ping = now;
            }
        }
    }
    if (!flight_hint.empty()) {
        LOGR("access: hint flight -> %s (x=%.1f y=%.1f z=%.1f dist=%.1f)",
             flight_hint.c_str(), bx, by, bz, dist);
        access::Speak(flight_hint, true, "hint");
    }
    if (should_ping) {
        float pan_x = std::clamp(bx / 120.0f, -1.0f, 1.0f);
        float dist_norm = std::clamp(dist / 350.0f, 0.0f, 1.0f);
        static uint32_t s_radar_logs = 0;
        if (s_radar_logs < 12) {
            s_radar_logs++;
            LOGR("access: fielding_radar x=%.1f y=%.1f z=%.1f pan=%.2f dist=%.2f",
                 bx, by, bz, pan_x, dist_norm);
        }
        access::PlayFieldingRadarPing(pan_x, by, dist_norm);
    }
}

X86_FUNC(sub_0022B2C0) {
    __imp__sub_0022B2C0(ctx, base);
    DepthGuard guard;
    if (!guard.entered) return;
    std::lock_guard lock(g_state_lock);
    g_snap.in_game = true;
}

X86_FUNC(sub_00211A90) {
    // Player name formatter: (out_utf16_buf, player_obj, flag)
    // flag & 1 == 0: full name; flag & 1 == 1: first initial + last name.
    uint32_t out_buf = kernel::R32(ctx.esp + 4);
    uint32_t player_obj = kernel::R32(ctx.esp + 8);
    uint32_t flag = kernel::R32(ctx.esp + 12);
    __imp__sub_00211A90(ctx, base);
    DepthGuard guard;
    if (!guard.entered || !out_buf || !player_obj) return;
    std::string name = ReadGuestUtf16(out_buf, 64);
    if (name.empty() || LooksLikeJunkLabel(name)) return;

    uint32_t app = kernel::R32(0x00659E24);
    if (!app) app = kernel::R32(0x0065A690);
    if (!IsGuestReadable(app, 0x10)) return;
    uint32_t session = kernel::R32(app + 0x08);
    if (!IsGuestReadable(session, 0x680)) return;
    uint32_t pitcher_ptr = kernel::R32(session + 0x658u);
    uint32_t batter_ptr = kernel::R32(session + 0x67Cu);

    bool log_batter = false;
    bool log_pitcher = false;
    {
        std::lock_guard lock(g_state_lock);
        if (g_snap.in_game) {
            if (batter_ptr && player_obj == batter_ptr &&
                (g_snap.batter_name.empty() || (flag & 1u) == 0u) &&
                g_snap.batter_name != name) {
                g_snap.batter_name = name;
                g_last_named_batter = batter_ptr;
                log_batter = true;
            } else if (pitcher_ptr && player_obj == pitcher_ptr &&
                       (g_snap.pitcher_name.empty() || (flag & 1u) == 0u) &&
                       g_snap.pitcher_name != name) {
                g_snap.pitcher_name = name;
                g_last_named_pitcher = pitcher_ptr;
                log_pitcher = true;
            }
        }
    }
    if (log_batter) {
        LOGR("access: batter = \"%s\" (ptr=0x%08X flag=%u)", name.c_str(), player_obj, flag);
    }
    if (log_pitcher) {
        LOGR("access: pitcher = \"%s\" (ptr=0x%08X flag=%u)", name.c_str(), player_obj, flag);
    }
}
