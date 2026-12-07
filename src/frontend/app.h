// ThunderMan - SDL3 application state shared by the main loop and the menu UI
#pragma once
#include "core/saturn.h"
#include "frontend/config.h"
#include "frontend/frontend.h"
#include <SDL3/SDL.h>
#include <mutex>
#include <string>
#include <vector>

struct ImFont;

namespace thunder {

enum Page : int { PAGE_HOME, PAGE_SETTINGS, PAGE_CONTROLS, PAGE_SAVES, PAGE_CHEATS, PAGE_COUNT };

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
    int up_w = 0, up_h = 0, sharp_w = 0, sharp_h = 0;
    SDL_AudioStream* audio = nullptr;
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

    // Rebinding: action being captured, and for which device
    int capture_action = -1;
    bool capture_pad = false;
    Uint64 capture_deadline = 0;

    // Session statistics
    Uint64 session_start = 0;
    u64 session_frames = 0;
    double play_seconds = 0.0;  // wall time spent running (not paused)
    double fps = 0.0;

    // Messages
    std::string toast;
    Uint64 toast_until = 0;
    std::string boot_error;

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
    std::string saves_dir() const;

    // UI (ui.cpp)
    void ui_init();
    void ui_shutdown();
    void ui_frame();        // builds the ImGui frame (menu if open, FPS overlay)
    bool ui_capture_event(const SDL_Event& e);  // control rebinding
};

std::string pad_button_label(int b);     // Xbox-style label of a gamepad binding
std::string key_label(int scancode);

}  // namespace thunder
