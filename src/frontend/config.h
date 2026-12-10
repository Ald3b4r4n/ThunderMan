// ThunderMan - user settings (thunderman.ini next to the executable)
#pragma once
#include "core/common.h"
#include <string>

namespace thunder {

// Things a key or controller button can be bound to: the 13 Saturn pad inputs,
// then the frontend's own hotkeys.
enum Action : int {
    ACT_UP, ACT_DOWN, ACT_LEFT, ACT_RIGHT, ACT_START,
    ACT_A, ACT_B, ACT_C, ACT_X, ACT_Y, ACT_Z, ACT_L, ACT_R,
    ACT_MENU, ACT_FAST_FORWARD, ACT_SAVE_STATE, ACT_LOAD_STATE, ACT_MAP, ACT_REWIND, ACT_SCREENSHOT, ACT_MINIMAP,
    ACT_RESTART_MAP,
    ACT_COUNT
};
constexpr int kSaturnActions = ACT_MENU;

const char* action_name(int a);     // "Up", "A", "Menu", ...
const char* action_key(int a);      // ini key suffix: "up", "a", "menu", ...
u16 action_pad_bit(int a);          // Saturn pad bit, 0 for hotkeys

// Gamepad bindings: SDL_GamepadButton values, or one of these for the triggers.
constexpr int kPadNone = -1;
constexpr int kPadLeftTrigger = 100;
constexpr int kPadRightTrigger = 101;

enum Filter : int {
    FILTER_NEAREST, FILTER_BILINEAR, FILTER_SHARP_BILINEAR, FILTER_SCALE2X, FILTER_SCALE3X, FILTER_SCALE4X,
    FILTER_XBR, FILTER_FSR, FILTER_CRT,  // GPU shaders: need the "gpu" renderer
    FILTER_COUNT
};
inline bool filter_needs_gpu(int f) { return f >= FILTER_XBR; }
constexpr int kStateSlots = 8;  // numbered 1..8; 0 is the automatic "resume" state
enum Aspect : int { ASPECT_4_3, ASPECT_PIXEL, ASPECT_STRETCH, ASPECT_COUNT };

// On-screen controls that the layout editor can move (touch.h draws them).
enum TouchElement : int { TE_DPAD, TE_ACTIONS, TE_L, TE_R, TE_START, TE_MENU, TE_DISPLAY, TE_FAST, TE_SAVE, TE_LOAD, TE_REWIND, TE_MAP, TE_COUNT };
const char* touch_element_key(int e);  // ini key suffix: "dpad", "actions", ...
// Picture placement while the touch controls are shown
enum TouchMode : int { TOUCH_SPLIT, TOUCH_OVERLAY, TOUCH_MODE_COUNT };

struct Config {
    // Game
    std::string disc;
    double cd_speed = 1.0;

    // Display
    int scale = 3;              // window size = 320x224 * scale
    bool fullscreen = false;
    bool vsync = false;         // off: the emulator paces itself at 59.94 Hz
    std::string renderer = "gpu";  // SDL render driver name, "" = automatic. "gpu" = SDL GPU on Vulkan
    bool show_fps = false;
    bool minimap = true;        // the live level map in a corner of the picture
    int minimap_size = 1;       // 0 small, 1 medium, 2 large
    bool marks_lives = true;    // 1-ups on the maps
    bool marks_power = true;    // power-ups (small and big "P")
    bool marks_fist = true;     // golden fists
    bool cage_arrow = true;     // an arrow at the edge of the picture to the nearest closed cage
    bool map_timer = false;     // the time spent in the current map, while playing

    // Graphics
    int filter = FILTER_SHARP_BILINEAR;
    int aspect = ASPECT_4_3;
    bool integer_scale = false;
    int scanlines = 0;          // 0..100 %
    int fsr_sharpness = 80;     // FSR RCAS, 0..100 %
    int crt_mask = 60;          // CRT aperture mask, 0..100 %

    // Audio
    int volume = 100;           // 0..100 %
    int music_volume = 100;     // 0..100 %

    // Controls
    int keys[ACT_COUNT];        // SDL_Scancode
    int pad[ACT_COUNT];         // SDL_GamepadButton or kPad*
    bool stick_as_dpad = true;
    int deadzone = 35;          // %
    // Touch controls (Android)
    bool touch_controls = true; // shown at all (off = hidden by hand)
    bool touch_autohide = true; // hidden while a controller is in use, back on a touch
    int touch_size = 100;       // 60..140 %
    int touch_size_dpad = 100;     // each group on top of touch_size, 60..160 %
    int touch_size_actions = 100;
    int touch_size_small = 100;    // L, R, START and the round corner buttons
    int touch_opacity = 90;     // 20..100 %
    int touch_glow = 60;        // rim lighting, 0..100 %
    int touch_vpos = 0;         // clusters up (-) or down (+), % of the screen height
    bool touch_haptics = true;  // a short vibration on each press
    bool touch_float_dpad = false;  // the D-pad goes where the thumb lands (left part of the screen)
    bool touch_quick_states = true;  // quick save / load buttons next to Menu
    bool touch_rewind = true;        // a rewind button (hold) next to the display button
    bool touch_map = true;           // a button that opens the level map, after quick load
    int touch_mode = TOUCH_SPLIT;
    float touch_off[TE_COUNT][2] = {};  // layout editor offsets, fractions of the screen height
    void reset_touch_layout();

    // Cheats
    bool cheat_lives = false;
    bool cheat_health = false;
    bool cheat_jump = false;
    int jump_pct = 200;         // super jump take-off speed, % (120, 150, 200, 300)
    bool cheat_powers = false;
    bool cheat_double_jump = false;
    bool cheat_heli = false;    // infinite helicopter
    int heli_pct = 150;         // infinite helicopter flying speed, % (100, 150, 200, 300)
    bool cheat_gold_fist = false;
    bool cheat_follow = false;  // the screen keeps Rayman in view
    bool cheat_spikes = false;  // spikes are harmless
    bool cheat_walls = false;   // walk through walls
    bool cheat_god = false;     // nothing hurts Rayman

    // Play
    bool rewind = true;         // keep the last seconds to go back to (hold the rewind key)
    int rewind_seconds = 20;    // 10, 20, 40, 60
    int run_ahead = 0;          // frames run ahead and rolled back, for less input lag (0 or 1)
    bool rumble = true;         // phone / controller vibration when Rayman is hit or loses a life
    int power_saver = 1;        // Android: 0 off, 1 when the phone is hot, 2 always
    int half_rate = 1;          // while saving power, draw 30 frames a second: 0 never, 1 when very hot, 2 always
    int frame_skip = 1;         // 0 off, 1 auto: a device too slow for 60 pictures a second draws 1 in 2 or 1 in 3

    // Save states
    int state_slot = 1;         // 1..kStateSlots, used by the quick save/load keys
    bool auto_state = true;     // keep a "resume" state when leaving a game
    bool map_starts = true;     // keep a state of the start of each map

    // Last session (shown on Home)
    std::string last_played;
    int last_seconds = 0;
    long long last_frames = 0;
    double last_fps = 0.0;

    Config();
    void default_keys();
    void default_pad();
    void load(const std::string& path);
    void save(const std::string& path) const;
};

}  // namespace thunder
