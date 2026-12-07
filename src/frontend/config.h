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
    ACT_MENU, ACT_FAST_FORWARD,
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

enum Filter : int { FILTER_NEAREST, FILTER_BILINEAR, FILTER_SHARP_BILINEAR, FILTER_SCALE2X, FILTER_SCALE3X, FILTER_SCALE4X, FILTER_COUNT };
enum Aspect : int { ASPECT_4_3, ASPECT_PIXEL, ASPECT_STRETCH, ASPECT_COUNT };

struct Config {
    // Game
    std::string disc;
    double cd_speed = 1.0;

    // Display
    int scale = 3;              // window size = 320x224 * scale
    bool fullscreen = false;
    bool vsync = false;         // off: the emulator paces itself at 59.94 Hz
    std::string renderer = "vulkan";  // SDL render driver name, "" = automatic
    bool show_fps = false;

    // Graphics
    int filter = FILTER_SHARP_BILINEAR;
    int aspect = ASPECT_4_3;
    bool integer_scale = false;
    int scanlines = 0;          // 0..100 %

    // Audio
    int volume = 100;           // 0..100 %
    int music_volume = 100;     // 0..100 %

    // Controls
    int keys[ACT_COUNT];        // SDL_Scancode
    int pad[ACT_COUNT];         // SDL_GamepadButton or kPad*
    bool stick_as_dpad = true;
    int deadzone = 35;          // %

    // Cheats
    bool cheat_lives = false;
    bool cheat_health = false;
    bool cheat_jump = false;
    int jump_boost = 2;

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
