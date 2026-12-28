#include <filesystem>

#include "app/app.h"
#include "kernel/memory.h"
#include "../game/gc_controls.h"
#include "save_backup.h"
#include "day_parks.h"
#include "dynasty_data.h"
#include "mods.h"
#include "music.h"

#include "season_length.h"
#include "tuning.h"
#include "tools_overlay.h"
#include "access/controls.h"
#include "access/speech.h"

// what the runtime asks of the game; strings must be set, hooks may stay null
const app::GameInfo app::kGame = {
    .title = L"MVP Baseball 2005 Access",        // window and splash
    .short_title = L"MVP05 Access",              // message boxes
    .name = L"MVP05",                            // window classes, crash dumps, handover event
    .log = "mvp05",                              // log file prefix
    .settings = "mvp05-settings.toml",           // settings file beside the exe
    .splash = L"splash",                         // optional splash.png or splash.bmp beside the exe
    .missing = L"MVP Baseball 2005 Access isn't installed yet.\n\nRun MVP.2005.Access.Setup.exe and select your own USA Xbox ISO "
                L"for MVP Baseball 2005. Then start the game with Play MVP 2005.exe.\n\n(Or put your extracted Xbox files in "
                L"the assets folder by hand, with default.xbe directly inside it.)",
    .images = {{"default.xbe", "MVP05"}},  // each recompiled xbe and its exe, for title launches
    .options = {{"gamecube_layout", &gc::g_enabled, nullptr}, {"gamecube_icons", &gc::g_icons, nullptr},  // GameCube controllers play as on GameCube
                {"playstation_layout", &gc::g_ps_enabled, nullptr}, {"playstation_icons", &gc::g_ps_icons, nullptr},  // and PlayStation pads as on PS2
                {"save_backups", nullptr, &saves::g_keep},  // the newest saves backups kept in "save backups" (0: off)
                {"unlock_all", &tools::g_unlock_all, nullptr},  // Unlock everything for whoever signs in
                {"season_games", nullptr, &tools::g_season_games},  // the schedule's length, used if schedule.big can't be counted
                {"pitcher_recovery", nullptr, &tools::g_pitcher_recovery},  // % of the game's daily stamina recovery
                {"injury_length", nullptr, &tools::g_injury_length},  // % of the game's injury lengths
                {"playing_time_hitters", nullptr, &tools::g_playing_time_hitters},  // the plate appearances a role asks: 100 the game's, 1-3 the Launcher's sets, 0 custom
                {"playing_time_pitchers", nullptr, &tools::g_playing_time_pitchers},  // % of the starts and innings a role asks (0 custom)
                {"playing_time_custom_1", nullptr, &tools::g_pt_custom[0]},  // custom playing time (Dynasty Adjustments)
                {"playing_time_custom_2", nullptr, &tools::g_pt_custom[1]},
                {"playing_time_custom_3", nullptr, &tools::g_pt_custom[2]},
                {"playing_time_custom_4", nullptr, &tools::g_pt_custom[3]},
                {"playing_time_custom_ace", nullptr, &tools::g_pt_custom[4]},
                {"playing_time_custom_starter", nullptr, &tools::g_pt_custom[5]},
                {"playing_time_custom_spot", nullptr, &tools::g_pt_custom[6]},
                {"playing_time_custom_relief", nullptr, &tools::g_pt_custom[7]},
                {"chemistry_effect", nullptr, &tools::g_chemistry_effect},  // % of team chemistry's effect in games
                {"happiness_debug", &tools::g_happiness_debug, nullptr},  // the game's happiness numbers and chemistry log
                {"playing_time_closers", nullptr, &tools::g_playing_time_closers},  // save chances a game, hundredths (experimental)
                {"memory_mb", nullptr, &tools::g_memory_mb},  // the Xbox's RAM: 64 or 128 MB
                {"player_full_detail", &tools::g_player_full_detail, nullptr},  // every player's most detailed model
                {"daylight_parks", &tools::g_daylight_parks, nullptr},  // day lighting and sky at the dusk-lit parks
                {"gamecube_camera", &tools::g_gamecube_camera, nullptr},  // the GameCube version's closer view
                {"console_lighting", nullptr, &tools::g_console_lighting},  // 0 Xbox, 1 GameCube, 2 PS2 lighting
                {"gamecube_bars", &tools::g_gamecube_bars, nullptr},  // the GameCube's black bars above and below
                {"sharp_pixels", &tools::g_sharp_pixels, nullptr},  // drawn at 480, its pixels shown crisp
                {"gamecube_loudness", &tools::g_gamecube_loudness, nullptr},  // the GameCube version's loudness
                {"gamecube_stereo", &tools::g_gamecube_stereo, nullptr},  // and its narrower stereo
                {"rain", nullptr, &tools::g_rain},  // 1: the game's rain at every outdoor park, 2: in every game  // EA's depth of field, off on the Xbox
                {"dev_speed", nullptr, &tools::g_dev_speed},  // dynasty data tweaks (dynasty_data.cpp)
                {"aging", nullptr, &tools::g_aging},
                {"retirement", nullptr, &tools::g_retirement},
                {"contract_prices", nullptr, &tools::g_contract_prices},
                {"resign_chance", nullptr, &tools::g_resign_chance},
                {"rookie_quality", nullptr, &tools::g_rookie_quality},
                {"access_enabled", &access::g_access_enabled, nullptr},
                {"access_log", &access::g_access_log, nullptr},
                {"access_pitch_cues", &access::g_pitch_cues, nullptr},
                {"access_batting_cues", &access::g_batting_cues, nullptr},
                {"access_slow_pitch", &access::g_slow_pitch, nullptr},
                {"access_fielding_cues", &access::g_fielding_cues, nullptr},
                {"access_hints_mode", &access::g_hints_mode, nullptr},
                {"access_auto_announce", &access::g_auto_announce_events, nullptr},
                {"access_cue_volume", nullptr, &access::g_cue_volume}},
    .load = nullptr,                      // reads more from the settings file's toml::table
    .save = nullptr,                      // writes more into it
    .init = [] {                           // after the settings load, before the window and boot
        mem::SetPhysicalSize(tools::g_memory_mb);  // the Xbox's RAM, before boot maps it
        tools::ApplyDisplaySound();       // GameCube bars, sharp pixels, GameCube loudness and stereo (tools_overlay.cpp)
        saves::Backup();                   // the saves as they were, before this session touches them
        season::FromSchedule();            // the season's length: the games in the installed schedule
        mods::Load();                      // the mods that are on (mods/mods.txt), for the tweaks to start from
        dayparks::Apply();                 // day games in daylight at the dusk-lit parks, if asked (clears its last copies)
        tuning::Apply();                   // the game's tuning (datafile.big) as the Game Tweaks ask
        dynastydata::Apply();              // the dynasty's data tables (development, contracts, ...) as they ask
        mods::Mount();                     // then the mods' folders, after the tweaks' (which win)
        music::Load();                     // songs of your own in the music slots (music/music.txt), ahead of all
        gc::Init();
        access::ControlsInit();            // Prism speech, XAudio2 cues, NFL 2K5 Access controls
    },
    .loaded = dynastydata::PlayingTime,   // image in memory, before its entry point runs: the playing time players expect
    .window = gc::Window,                  // the game window is up: the button art for the controllers connected
    .message = [](void* hwnd, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result) -> bool {
        if (access::ControlsMessage(hwnd, msg, wp, lp, result)) return true;
        return tools::Message(hwnd, msg, wp, lp, result);
    },
    .ui = tools::Ui,                       // the Tools menu, when open
    .pad = [](int port, input::Pad& p) {   // Accessibility Mode first (suppresses game input when active)
        access::ControlsPad(port, p);
        gc::Pad(port, p);
        tools::Pad(port, p);
    },
    .rumble = gc::Rumble,                  // PlayStation pads: the PS2's motor
};
