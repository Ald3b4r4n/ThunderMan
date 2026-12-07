// ThunderMan - user settings
#include "frontend/config.h"
#include "core/path_util.h"
#include "core/smpc.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <map>

namespace thunder {

namespace {

struct ActionInfo { const char* name; const char* key; u16 bit; };
const ActionInfo kActions[ACT_COUNT] = {
    {"Up", "up", PAD_UP}, {"Down", "down", PAD_DOWN}, {"Left", "left", PAD_LEFT}, {"Right", "right", PAD_RIGHT},
    {"Start", "start", PAD_START},
    {"A", "a", PAD_A}, {"B", "b", PAD_B}, {"C", "c", PAD_C},
    {"X", "x", PAD_X}, {"Y", "y", PAD_Y}, {"Z", "z", PAD_Z},
    {"L", "l", PAD_L}, {"R", "r", PAD_R},
    {"Menu", "menu", 0}, {"Fast forward", "fast_forward", 0},
};

std::string pad_to_string(int b) {
    if (b == kPadNone) return "none";
    if (b == kPadLeftTrigger) return "lefttrigger";
    if (b == kPadRightTrigger) return "righttrigger";
    const char* s = SDL_GetGamepadStringForButton(SDL_GamepadButton(b));
    return s ? s : "none";
}

int pad_from_string(const std::string& s) {
    if (s == "lefttrigger") return kPadLeftTrigger;
    if (s == "righttrigger") return kPadRightTrigger;
    const SDL_GamepadButton b = SDL_GetGamepadButtonFromString(s.c_str());
    return b == SDL_GAMEPAD_BUTTON_INVALID ? kPadNone : int(b);
}

}  // namespace

const char* action_name(int a) { return kActions[a].name; }
const char* action_key(int a) { return kActions[a].key; }
u16 action_pad_bit(int a) { return kActions[a].bit; }

Config::Config() {
    default_keys();
    default_pad();
}

void Config::default_keys() {
    const int k[ACT_COUNT] = {
        SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN,
        SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_C,      // A punch, B, C jump
        SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D,
        SDL_SCANCODE_Q, SDL_SCANCODE_W,
        SDL_SCANCODE_ESCAPE, SDL_SCANCODE_TAB,
    };
    std::copy(k, k + ACT_COUNT, keys);
}

void Config::default_pad() {
    // Xbox layout. In Rayman, Saturn C jumps and A punches: put jump on the
    // bottom face button and punch on the left one, as in most platformers.
    const int p[ACT_COUNT] = {
        SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
        SDL_GAMEPAD_BUTTON_START,
        SDL_GAMEPAD_BUTTON_WEST,           // Saturn A  <- Xbox X
        SDL_GAMEPAD_BUTTON_EAST,           // Saturn B  <- Xbox B
        SDL_GAMEPAD_BUTTON_SOUTH,          // Saturn C  <- Xbox A
        kPadLeftTrigger,                   // Saturn X  <- LT
        SDL_GAMEPAD_BUTTON_NORTH,          // Saturn Y  <- Xbox Y
        kPadRightTrigger,                  // Saturn Z  <- RT
        SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,  // Saturn L  <- LB
        SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, // Saturn R  <- RB
        SDL_GAMEPAD_BUTTON_BACK,           // Menu      <- View
        SDL_GAMEPAD_BUTTON_RIGHT_STICK,    // Fast forward <- right stick click
    };
    std::copy(p, p + ACT_COUNT, pad);
}

void Config::load(const std::string& path) {
    std::ifstream f(u8_to_path(path));
    std::map<std::string, std::string> kv;
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t eq = line.find('=');
        if (eq == std::string::npos || line[0] == '#' || line[0] == ';') continue;
        kv[line.substr(0, eq)] = line.substr(eq + 1);
    }
    auto get_s = [&](const char* k, std::string& v) { auto it = kv.find(k); if (it != kv.end()) v = it->second; };
    auto get_i = [&](const char* k, int& v, int lo, int hi) {
        auto it = kv.find(k);
        if (it != kv.end()) v = std::clamp(std::atoi(it->second.c_str()), lo, hi);
    };
    auto get_b = [&](const char* k, bool& v) { auto it = kv.find(k); if (it != kv.end()) v = it->second == "1" || it->second == "true"; };
    auto get_d = [&](const char* k, double& v) { auto it = kv.find(k); if (it != kv.end()) v = std::atof(it->second.c_str()); };

    get_s("disc", disc);
    get_d("cd_speed", cd_speed);
    cd_speed = std::clamp(cd_speed, 1.0, 8.0);
    get_i("scale", scale, 1, 8);
    get_b("fullscreen", fullscreen);
    get_b("vsync", vsync);
    get_s("renderer", renderer);
    get_b("show_fps", show_fps);
    get_i("filter", filter, 0, FILTER_COUNT - 1);
    get_i("aspect", aspect, 0, ASPECT_COUNT - 1);
    get_b("integer_scale", integer_scale);
    get_i("scanlines", scanlines, 0, 100);
    get_i("volume", volume, 0, 100);
    get_i("music_volume", music_volume, 0, 100);
    get_b("stick_as_dpad", stick_as_dpad);
    get_i("deadzone", deadzone, 5, 90);
    get_b("cheat_lives", cheat_lives);
    get_b("cheat_health", cheat_health);
    get_b("cheat_jump", cheat_jump);
    get_i("jump_boost", jump_boost, 2, 3);
    get_s("last_played", last_played);
    get_i("last_seconds", last_seconds, 0, 1 << 30);
    { auto it = kv.find("last_frames"); if (it != kv.end()) last_frames = std::atoll(it->second.c_str()); }
    get_d("last_fps", last_fps);

    for (int a = 0; a < ACT_COUNT; a++) {
        auto k = kv.find(std::string("key_") + action_key(a));
        if (k != kv.end()) {
            const SDL_Scancode sc = SDL_GetScancodeFromName(k->second.c_str());
            keys[a] = k->second == "none" ? SDL_SCANCODE_UNKNOWN : sc;
        }
        auto p = kv.find(std::string("pad_") + action_key(a));
        if (p != kv.end()) pad[a] = pad_from_string(p->second);
    }
}

void Config::save(const std::string& path) const {
    std::ofstream f(u8_to_path(path), std::ios::trunc);
    if (!f) return;
    f << "# ThunderMan settings\n";
    f << "disc=" << disc << "\n";
    f << "cd_speed=" << cd_speed << "\n";
    f << "scale=" << scale << "\nfullscreen=" << fullscreen << "\nvsync=" << vsync << "\n";
    f << "renderer=" << renderer << "\nshow_fps=" << show_fps << "\n";
    f << "filter=" << filter << "\naspect=" << aspect << "\ninteger_scale=" << integer_scale << "\n";
    f << "scanlines=" << scanlines << "\n";
    f << "volume=" << volume << "\nmusic_volume=" << music_volume << "\n";
    f << "stick_as_dpad=" << stick_as_dpad << "\ndeadzone=" << deadzone << "\n";
    f << "cheat_lives=" << cheat_lives << "\ncheat_health=" << cheat_health << "\n";
    f << "cheat_jump=" << cheat_jump << "\njump_boost=" << jump_boost << "\n";
    f << "last_played=" << last_played << "\nlast_seconds=" << last_seconds << "\n";
    f << "last_frames=" << last_frames << "\nlast_fps=" << last_fps << "\n";
    for (int a = 0; a < ACT_COUNT; a++) {
        const char* kn = keys[a] == SDL_SCANCODE_UNKNOWN ? "" : SDL_GetScancodeName(SDL_Scancode(keys[a]));
        f << "key_" << action_key(a) << "=" << (kn && *kn ? kn : "none") << "\n";
        f << "pad_" << action_key(a) << "=" << pad_to_string(pad[a]) << "\n";
    }
}

}  // namespace thunder
