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
    {"Save state", "save_state", 0}, {"Load state", "load_state", 0}, {"Map", "map", 0},
    {"Rewind", "rewind", 0}, {"Screenshot", "screenshot", 0}, {"Minimap", "minimap", 0},
    {"Restart map", "restart_map", 0},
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

const char* touch_element_key(int e) {
    static const char* const k[TE_COUNT] = {"dpad", "actions", "l", "r", "start", "menu", "display", "fast", "save", "load", "rewind", "map"};
    return e >= 0 && e < TE_COUNT ? k[e] : "?";
}

void Config::reset_touch_layout() {
    for (auto& o : touch_off) o[0] = o[1] = 0.0f;
    touch_size = touch_size_dpad = touch_size_actions = touch_size_small = 100;
    touch_vpos = 0;
}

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
        SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_C,      // A action, B punch, C jump
        SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D,
        SDL_SCANCODE_Q, SDL_SCANCODE_W,
        SDL_SCANCODE_ESCAPE, SDL_SCANCODE_TAB,
        SDL_SCANCODE_F5, SDL_SCANCODE_F9, SDL_SCANCODE_M,
        SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_F12, SDL_SCANCODE_N,
        SDL_SCANCODE_F6,
    };
    std::copy(k, k + ACT_COUNT, keys);
}

void Config::default_pad() {
    // Xbox layout. In Rayman, Saturn C jumps and B punches: put jump on the
    // bottom face button and punch on the left one, as in most platformers.
    const int p[ACT_COUNT] = {
        SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
        SDL_GAMEPAD_BUTTON_START,
        SDL_GAMEPAD_BUTTON_EAST,           // Saturn A  <- Xbox B
        SDL_GAMEPAD_BUTTON_WEST,           // Saturn B  <- Xbox X
        SDL_GAMEPAD_BUTTON_SOUTH,          // Saturn C  <- Xbox A
        kPadLeftTrigger,                   // Saturn X  <- LT
        SDL_GAMEPAD_BUTTON_NORTH,          // Saturn Y  <- Xbox Y
        kPadRightTrigger,                  // Saturn Z  <- RT
        SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,  // Saturn L  <- LB
        SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, // Saturn R  <- RB
        SDL_GAMEPAD_BUTTON_BACK,           // Menu      <- View
        SDL_GAMEPAD_BUTTON_RIGHT_STICK,    // Fast forward <- right stick click
        kPadNone, kPadNone,                // save / load state: menu, or bind them
        kPadNone,                          // map: menu, or bind it
        SDL_GAMEPAD_BUTTON_LEFT_STICK,     // Rewind <- left stick click
        kPadNone,                          // screenshot: menu, or bind it
        kPadNone,                          // minimap on / off: bind it
        kPadNone,                          // restart the map: bind it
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
    int version = 1;
    get_i("config_version", version, 1, 100);
    if (version < 2 && renderer == "vulkan") renderer = "gpu";  // 0.4 default; "gpu" adds the shaders
    get_b("show_fps", show_fps);
    get_b("minimap", minimap);
    get_i("minimap_size", minimap_size, 0, 2);
    get_b("marks_lives", marks_lives);
    get_b("marks_power", marks_power);
    get_b("marks_fist", marks_fist);
    get_b("cage_arrow", cage_arrow);
    get_b("map_timer", map_timer);
    get_i("filter", filter, 0, FILTER_COUNT - 1);
    get_i("aspect", aspect, 0, ASPECT_COUNT - 1);
    get_b("integer_scale", integer_scale);
    get_i("scanlines", scanlines, 0, 100);
    get_i("volume", volume, 0, 100);
    get_i("music_volume", music_volume, 0, 100);
    get_b("stick_as_dpad", stick_as_dpad);
    get_i("deadzone", deadzone, 5, 90);
    get_b("touch_controls", touch_controls);
    get_b("touch_autohide", touch_autohide);
    get_i("touch_size", touch_size, 60, 140);
    get_i("touch_size_dpad", touch_size_dpad, 60, 160);
    get_i("touch_size_actions", touch_size_actions, 60, 160);
    get_i("touch_size_small", touch_size_small, 60, 160);
    get_b("touch_rewind", touch_rewind);
    get_b("touch_map", touch_map);
    get_b("rewind", rewind);
    get_i("rewind_seconds", rewind_seconds, 5, 120);
    get_i("run_ahead", run_ahead, 0, 1);
    get_b("rumble", rumble);
    get_i("touch_opacity", touch_opacity, 20, 100);
    get_i("touch_glow", touch_glow, 0, 100);
    get_i("touch_vpos", touch_vpos, -20, 20);
    get_b("touch_haptics", touch_haptics);
    get_b("touch_dpad_float", touch_float_dpad);  // 1.5.7 saved it on as "touch_float_dpad": back to fixed
    get_b("touch_quick_states", touch_quick_states);
    get_i("touch_mode", touch_mode, 0, TOUCH_MODE_COUNT - 1);
    for (int e = 0; e < TE_COUNT; e++) {
        auto it = kv.find(std::string("touch_off_") + touch_element_key(e));
        float x = 0, y = 0;
        if (it != kv.end() && std::sscanf(it->second.c_str(), "%f,%f", &x, &y) == 2) {
            touch_off[e][0] = std::clamp(x, -3.0f, 3.0f);
            touch_off[e][1] = std::clamp(y, -1.0f, 1.0f);
        }
    }
    get_b("cheat_lives", cheat_lives);
    get_b("cheat_health", cheat_health);
    get_b("cheat_jump", cheat_jump);
    { int jb = 0; get_i("jump_boost", jb, 2, 3); if (jb) jump_pct = jb * 100; }  // 0.4 setting
    get_i("jump_pct", jump_pct, 120, 300);
    get_b("cheat_powers", cheat_powers);
    get_b("cheat_double_jump", cheat_double_jump);
    get_b("cheat_heli", cheat_heli);
    get_i("heli_pct", heli_pct, 100, 300);
    get_b("cheat_gold_fist", cheat_gold_fist);
    get_b("cheat_follow", cheat_follow);
    get_b("cheat_spikes", cheat_spikes);
    get_b("cheat_walls", cheat_walls);
    get_b("cheat_god", cheat_god);
    get_i("fsr_sharpness", fsr_sharpness, 0, 100);
    get_i("crt_mask", crt_mask, 0, 100);
    get_i("state_slot", state_slot, 1, kStateSlots);
    get_b("auto_state", auto_state);
    get_b("map_starts", map_starts);
    get_i("power_saver", power_saver, 0, 2);
    get_i("half_rate", half_rate, 0, 2);
    get_i("frame_skip", frame_skip, 0, 1);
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
    // 0.4 put punch on Saturn A by mistake (Rayman punches with B). Swap the two
    // when they are still the 0.4 defaults, so Xbox X punches.
    if (version < 2 && pad[ACT_A] == SDL_GAMEPAD_BUTTON_WEST && pad[ACT_B] == SDL_GAMEPAD_BUTTON_EAST)
        std::swap(pad[ACT_A], pad[ACT_B]);
}

void Config::save(const std::string& path) const {
    std::ofstream f(u8_to_path(path), std::ios::trunc);
    if (!f) return;
    f << "# ThunderMan settings\nconfig_version=2\n";
    f << "disc=" << disc << "\n";
    f << "cd_speed=" << cd_speed << "\n";
    f << "scale=" << scale << "\nfullscreen=" << fullscreen << "\nvsync=" << vsync << "\n";
    f << "renderer=" << renderer << "\nshow_fps=" << show_fps << "\n";
    f << "minimap=" << minimap << "\nminimap_size=" << minimap_size << "\n";
    f << "marks_lives=" << marks_lives << "\nmarks_power=" << marks_power << "\nmarks_fist=" << marks_fist << "\n";
    f << "cage_arrow=" << cage_arrow << "\nmap_timer=" << map_timer << "\n";
    f << "filter=" << filter << "\naspect=" << aspect << "\ninteger_scale=" << integer_scale << "\n";
    f << "scanlines=" << scanlines << "\nfsr_sharpness=" << fsr_sharpness << "\ncrt_mask=" << crt_mask << "\n";
    f << "volume=" << volume << "\nmusic_volume=" << music_volume << "\n";
    f << "stick_as_dpad=" << stick_as_dpad << "\ndeadzone=" << deadzone << "\n";
    f << "touch_controls=" << touch_controls << "\ntouch_autohide=" << touch_autohide << "\ntouch_size=" << touch_size
      << "\ntouch_opacity=" << touch_opacity << "\ntouch_glow=" << touch_glow << "\ntouch_vpos=" << touch_vpos
      << "\ntouch_haptics=" << touch_haptics << "\ntouch_dpad_float=" << touch_float_dpad << "\ntouch_mode=" << touch_mode
      << "\ntouch_quick_states=" << touch_quick_states << "\ntouch_rewind=" << touch_rewind << "\ntouch_map=" << touch_map
      << "\ntouch_size_dpad=" << touch_size_dpad << "\ntouch_size_actions=" << touch_size_actions
      << "\ntouch_size_small=" << touch_size_small << "\n";
    f << "rewind=" << rewind << "\nrewind_seconds=" << rewind_seconds << "\nrun_ahead=" << run_ahead
      << "\nrumble=" << rumble << "\npower_saver=" << power_saver << "\nhalf_rate=" << half_rate
      << "\nframe_skip=" << frame_skip << "\n";
    for (int e = 0; e < TE_COUNT; e++)
        f << "touch_off_" << touch_element_key(e) << "=" << touch_off[e][0] << "," << touch_off[e][1] << "\n";
    f << "cheat_lives=" << cheat_lives << "\ncheat_health=" << cheat_health << "\n";
    f << "cheat_jump=" << cheat_jump << "\njump_pct=" << jump_pct << "\ncheat_powers=" << cheat_powers << "\n";
    f << "cheat_double_jump=" << cheat_double_jump << "\ncheat_heli=" << cheat_heli << "\nheli_pct=" << heli_pct << "\ncheat_gold_fist=" << cheat_gold_fist
      << "\n";
    f << "cheat_follow=" << cheat_follow << "\ncheat_spikes=" << cheat_spikes << "\ncheat_walls=" << cheat_walls
      << "\ncheat_god=" << cheat_god << "\n";
    f << "state_slot=" << state_slot << "\nauto_state=" << auto_state << "\nmap_starts=" << map_starts << "\n";
    f << "last_played=" << last_played << "\nlast_seconds=" << last_seconds << "\n";
    f << "last_frames=" << last_frames << "\nlast_fps=" << last_fps << "\n";
    for (int a = 0; a < ACT_COUNT; a++) {
        const char* kn = keys[a] == SDL_SCANCODE_UNKNOWN ? "" : SDL_GetScancodeName(SDL_Scancode(keys[a]));
        f << "key_" << action_key(a) << "=" << (kn && *kn ? kn : "none") << "\n";
        f << "pad_" << action_key(a) << "=" << pad_to_string(pad[a]) << "\n";
    }
}

}  // namespace thunder
