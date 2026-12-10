// ThunderMan - SDL3 application state shared by the main loop and the menu UI
#pragma once
#include "core/rewind.h"
#include "core/saturn.h"
#include "frontend/config.h"
#include "frontend/frontend.h"
#include "frontend/gpu_filters.h"
#include "frontend/mapper.h"
#include "frontend/touch.h"
#include "frontend/touch_menu.h"
#include <SDL3/SDL.h>
#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <vector>

struct ImFont;

namespace thunder {

enum Page : int { PAGE_HOME, PAGE_STATES, PAGE_MAP, PAGE_CHEATS, PAGE_SAVES, PAGE_CONTROLS, PAGE_SETTINGS, PAGE_ABOUT, PAGE_COUNT };

struct App {
    App(Saturn& s, Options& opt) : s(s), opt(opt) {}

    Saturn& s;
    Options& opt;
    Config cfg;
    std::string base_dir;   // folder of ThunderMan.exe (UTF-8, ends with a separator)
    std::string cfg_path;

    // SDL objects
    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
    SDL_Texture* tex_src = nullptr;      // emulator frame, 704x512 max
    SDL_Texture* tex_up = nullptr;       // Scale2x/3x/4x output
    SDL_Texture* tex_sharp = nullptr;    // sharp-bilinear integer prescale target
    SDL_Texture* tex_fsr = nullptr;      // FSR: EASU output, sharpened by RCAS on the way out
    int up_w = 0, up_h = 0, sharp_w = 0, sharp_h = 0, fsr_w = 0, fsr_h = 0;
    GpuFilters gpu;                      // xBR / FSR / CRT shaders (GPU renderer only)
    std::string gpu_why;                 // why they are unavailable
    bool gpu_warned = false;
    SDL_AudioStream* audio = nullptr;
    // Sound kept queued ahead of the sound card, in frames of audio. Starts at 4;
    // each time the queue runs dry (the PC was late with a frame) it grows by one,
    // up to 6, so a PC that hitches now and then stops stuttering.
    int audio_target_frames = 4;
    int audio_underruns = 0;
    bool audio_fed = false;            // something was queued since the last clear
    float audio_drift = 0.0f;          // steady playback rate correction (integral part)
    SDL_Gamepad* pad = nullptr;
    std::vector<u32> up_buf, up_buf2;

    // State
    bool running = true;
    bool booted = false;        // a game session is in progress
    bool menu_open = true;      // launcher (before boot) or in-game menu
    bool fast = false;
    int page = PAGE_HOME;
    std::string active_renderer;
    float ui_scale = 1.0f;
    float ui_scale_applied = 0.0f;

    // Requests raised by the UI, handled by the main loop between frames
    bool req_boot = false;
    bool req_quit_game = false;
    bool req_renderer = false;
    bool req_window_size = false;

    // Disc picker (the dialog callback may run on another thread)
    std::mutex dialog_mtx;
    std::string dialog_result;
    bool dialog_open = false;
    bool dialog_done = false;
    bool browser_open = false;  // Android: the built-in disc browser
    std::string browse_dir;

    // Touch (Android, or TM_TOUCH_SIM=1 on the desktop, where the mouse plays a finger)
    bool touch_ui = false;      // fingers drive the menu and the on-screen controls
    bool touch_sim = false;
    TouchHud touch;             // on-screen controls while playing
    TouchMenu touch_menu;       // finger -> menu (tap, swipe to scroll, drag)
    bool touch_edit = false;    // the layout editor is open
    bool touch_visible() const {
        return touch_ui && cfg.touch_controls && (touch_edit || !cfg.touch_autohide || touch.used || !pad);
    }
    SDL_FRect safe{};           // window area clear of cutouts and rounded corners
    void layout_touch();        // places the controls and the picture for this frame

    // Rebinding: action being captured, and for which device
    int capture_action = -1;
    bool capture_pad = false;
    Uint64 capture_deadline = 0;

    // Rewind and run-ahead
    Rewind rewind;
    int rewind_tick = 0;
    bool rewinding = false;     // going back right now
    std::vector<u8> scratch_state;
    std::vector<u32> scratch_frame;
    int rewind_left_frames() const;  // seconds of rewind kept, in frames

    // Game events for vibration (Rayman's hit points and lives, -1 = unknown)
    int last_hp = -1, last_lives = -1;
    void rumble(int strength);  // 1 = hit, 2 = life lost

    // Session statistics
    Uint64 session_start = 0;
    u64 session_frames = 0;
    double play_seconds = 0.0;  // wall time spent running (not paused)
    double fps = 0.0;

    // Messages
    std::string toast;
    Uint64 toast_until = 0;
    std::string boot_error;

    // Save states (slot 0 = automatic resume point)
    struct SlotInfo {
        bool exists = false;
        std::string when, level;
        SDL_Texture* thumb = nullptr;
        int thumb_w = 0, thumb_h = 0;
    };
    SlotInfo slots[kStateSlots + 1];
    bool slots_dirty = true;
    int load_after_boot = -1;   // slot to load as soon as the game has booted

    // Map starts: a state kept on entering each map (saves/states/maps/<ID>.tms)
    struct MapStart {
        std::string when;
        u64 bytes = 0;
        SDL_Texture* thumb = nullptr;  // its picture (made by refresh_map_starts)
        int thumb_w = 0, thumb_h = 0;
    };
    std::map<std::string, MapStart> map_starts;  // map id -> when it was saved
    u64 map_start_seen = 0;     // mapper.entries already saved (or skipped)
    std::string load_map_after_boot;  // map start to load as soon as the game has booted
    std::string map_start_ask;  // the map whose "go to its start?" question is open

    // Time and deaths in each map (progress.cpp)
    struct MapStats {
        u32 best = 0, last = 0;  // frames; 0 = none
        int deaths = 0, visits = 0, finishes = 0;
    };
    std::map<std::string, MapStats> stats;
    bool stats_loaded = false, stats_dirty = false;
    std::string run_map;        // the map being timed ("" = none)
    u64 run_start = 0;          // frame it started on
    bool run_clean = true;      // no rewind or state load since
    int run_deaths = 0;
    u64 run_entries = 0;        // mapper.entries already seen
    int run_last_x = 0, run_last_y = 0;  // where Rayman was last seen in it
    void ensure_stats();
    void save_stats();
    void start_run(const std::string& id, u64 frame);
    void end_run(bool finished, u64 frame);
    bool run_near_exit() const;
    void track_run();
    void count_death();
    bool restart_map();         // back to the start of the map being played

    // Cages: read from the game at most twice a second while playing
    u64 cage_frame = 0;
    std::vector<int> cage_prev; // each level's count last time (to say when one is done)
    void refresh_cages(bool force = false);

    // Power saver (Android): run-ahead off and a cheaper filter while it is on
    bool saver_on = false;
    bool saver_half = false;    // ... and drawing every other frame
    bool very_hot = false;
    int battery_temp = -1000;   // tenths of a degree Celsius, -1000 = unknown
    int thermal = -1;           // the system's thermal status (0 none .. 6 shutdown), -1 = unknown
    Uint64 saver_check = 0;     // next time to read the temperature
    void update_power_saver();

    // Frame skip (auto): on a device that cannot emulate and draw 60 frames a
    // second, the game keeps its full speed (and its sound) and only 1 picture
    // in skip_period is drawn. See App::update_frame_skip.
    int skip_period = 1;        // 1: every picture, 2: 1 in 2, 3: 1 in 3
    int skip_want = 1;          // the period frame skip wants
    int skip_next = 1;          // the period of the next 6 frames (see Saturn::set_picture_skip)
    int skip_frames = 0, skip_drawn = 0, skip_slow = 0, skip_fast = 0;
    double skip_cost_all = 0, skip_cost_drawn = 0, skip_cost_skipped = 0;
    bool skip_told = false;
    void update_frame_skip(double cost, bool drawn);
    void reset_frame_skip() { skip_want = 1; skip_frames = skip_drawn = skip_slow = skip_fast = 0;
                              skip_cost_all = skip_cost_drawn = skip_cost_skipped = 0; }

    // Level maps
    Mapper mapper;
    LevelMap viewed;            // a map opened from the world map
    std::string view_id;        // "" = the level being played
    SDL_Texture* map_tex = nullptr;
    int map_tex_w = 0, map_tex_h = 0;
    u64 map_tex_version = ~0ull;
    std::string map_tex_id;
    std::map<std::string, SDL_Texture*> map_thumbs;
    bool map_thumbs_dirty = true;
    float map_zoom = 0.0f;      // 0 = fit
    float map_pan_x = 0, map_pan_y = 0;
    bool map_focus = false;     // centre the level map on (map_focus_x, map_focus_y) next time
    int map_focus_x = 0, map_focus_y = 0;

    // Live minimap while playing
    SDL_FRect game_rect{0, 0, 0, 0};  // where the picture was drawn, in window coordinates
    SDL_Texture* mini_tex = nullptr;
    int mini_tex_w = 0, mini_tex_h = 0;
    u64 mini_version = ~0ull;
    std::string mini_id;
    u64 mini_cage_frame = 0;    // last frame the cages were read from the game
    bool mini_tap = false;      // the minimap was tapped: open the map page
    SDL_FRect mini_rect{0, 0, 0, 0};  // where it is on screen (empty when hidden)

    // Fonts
    ImFont* font_body = nullptr;
    ImFont* font_bold = nullptr;
    ImFont* font_title = nullptr;

    // Main loop pieces (sdl_frontend.cpp)
    bool create_renderer();
    void destroy_renderer();
    void apply_window_size();
    void apply_audio_settings();
    void apply_cheats();
    bool boot_game();
    void end_session();
    void open_disc_dialog();
    void show_toast(const std::string& msg, double seconds = 3.0);
    void draw_game();
    void take_screenshot();     // the game picture as a PNG (Android: also in the gallery)
    std::string saves_dir() const;

    // Save states (states.cpp)
    std::string slot_path(int slot) const;
    bool save_state_slot(int slot, bool quiet = false);
    bool load_state_slot(int slot);
    void delete_state_slot(int slot);
    void refresh_slots();
    std::string map_start_path(const std::string& id) const;
    void save_map_start();      // in the background: the picture keeps going
    bool load_map_start(const std::string& id);
    void delete_map_starts();
    void refresh_map_starts();
    void free_textures();       // thumbnails and map textures (renderer change / exit)

    // UI (ui.cpp)
    void ui_init();
    void ui_shutdown();
    void ui_frame();        // builds the ImGui frame (menu if open, FPS overlay)
    bool ui_capture_event(const SDL_Event& e);  // control rebinding
};

std::string pad_button_label(int b);     // Xbox-style label of a gamepad binding
std::string key_label(int scancode);

}  // namespace thunder
