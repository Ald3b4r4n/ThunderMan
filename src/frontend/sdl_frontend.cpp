// ThunderMan - SDL3 frontend: window, renderer, input, audio, pacing
#include "frontend/app.h"
#include "core/path_util.h"
#include "frontend/upscale.h"
#if defined(__ANDROID__)
#include "frontend/android.h"
#endif
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>

namespace thunder {

namespace {

constexpr Uint64 kFrameNs = 16683333;  // 59.94 Hz
constexpr int kRewindEvery = 2;         // frames between rewind steps; going back pops one per frame
constexpr u64 kAutosaveFrames = 60 * 60 * 5;  // resume point refreshed every 5 minutes of play

// TM_UI_EVENTS: scripted finger input for desktop tests, counted in loop
// iterations. Events are separated by ';', fields by ':' (x, y: 0..1):
//   loop:d:x:y:id   finger down     loop:m:x:y:id   move     loop:u:x:y:id   up
//   loop:s:x0:y0:x1:y1:id:loops     a swipe (down, moves, up)
struct ScriptedFinger {
    int loop;
    Uint32 type;
    float x, y;
    int id;
};

std::vector<ScriptedFinger> parse_ui_events(const char* spec) {
    std::vector<ScriptedFinger> out;
    if (!spec) return out;
    std::stringstream all(spec);
    std::string ev;
    while (std::getline(all, ev, ';')) {
        std::vector<std::string> f;
        std::stringstream one(ev);
        std::string part;
        while (std::getline(one, part, ':')) f.push_back(part);
        if (f.size() < 5) continue;
        const int loop = std::atoi(f[0].c_str());
        const char kind = f[1].empty() ? '?' : f[1][0];
        auto num = [&](size_t i) { return i < f.size() ? float(std::atof(f[i].c_str())) : 0.0f; };
        if (kind == 's' && f.size() >= 8) {
            const float x0 = num(2), y0 = num(3), x1 = num(4), y1 = num(5);
            const int id = std::atoi(f[6].c_str()), n = std::max(1, std::atoi(f[7].c_str()));
            out.push_back({loop, SDL_EVENT_FINGER_DOWN, x0, y0, id});
            for (int i = 1; i <= n; i++) {
                const float t = float(i) / n;
                out.push_back({loop + i, SDL_EVENT_FINGER_MOTION, x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, id});
            }
            out.push_back({loop + n, SDL_EVENT_FINGER_UP, x1, y1, id});
            continue;
        }
        if (kind == 'w') {  // mouse wheel: loop:w:x:y:notches (x, y as for fingers)
            out.push_back({loop, SDL_EVENT_MOUSE_WHEEL, num(2), num(3), int(std::lround(num(4) * 100))});
            continue;
        }
        const Uint32 type = kind == 'd' ? SDL_EVENT_FINGER_DOWN : kind == 'm' ? SDL_EVENT_FINGER_MOTION
                          : kind == 'u' ? SDL_EVENT_FINGER_UP : kind == 'c' ? SDL_EVENT_FINGER_CANCELED : 0;
        if (type) out.push_back({loop, type, num(2), num(3), std::atoi(f[4].c_str())});
    }
    return out;
}

}  // namespace

std::string App::saves_dir() const {
    std::filesystem::path p = u8_to_path(opt.save_dir);
    if (p.is_relative()) p = u8_to_path(base_dir) / p;
    return path_to_u8(p);
}

void App::show_toast(const std::string& msg, double seconds) {
    toast = msg;
    toast_until = SDL_GetTicksNS() + Uint64(seconds * 1e9);
}

// ---------------------------------------------------------------- renderer

bool App::create_renderer() {
    const char* want = cfg.renderer.empty() ? nullptr : cfg.renderer.c_str();
    if (want && cfg.renderer == "gpu") {
        // SDL's GPU renderer on Vulkan: the picture shaders are SPIR-V.
        SDL_PropertiesID p = SDL_CreateProperties();
        SDL_SetStringProperty(p, SDL_PROP_RENDERER_CREATE_NAME_STRING, "gpu");
        SDL_SetPointerProperty(p, SDL_PROP_RENDERER_CREATE_WINDOW_POINTER, win);
        SDL_SetStringProperty(p, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, "vulkan");
        ren = SDL_CreateRendererWithProperties(p);
        SDL_DestroyProperties(p);
        if (!ren) {
            std::fprintf(stderr, "GPU renderer on Vulkan unavailable (%s); trying another GPU driver.\n", SDL_GetError());
            ren = SDL_CreateRenderer(win, "gpu");
        }
    } else {
        ren = SDL_CreateRenderer(win, want);
    }
    if (!ren && want) {
        std::fprintf(stderr, "Renderer '%s' unavailable (%s); using automatic.\n", want, SDL_GetError());
        show_toast(std::string("Renderer \"") + want + "\" is not available here; using automatic.", 5.0);
        ren = SDL_CreateRenderer(win, nullptr);
    }
    if (!ren) {
        std::fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        return false;
    }
    SDL_SetRenderVSync(ren, cfg.vsync ? 1 : SDL_RENDERER_VSYNC_DISABLED);
    const char* name = SDL_GetRendererName(ren);
    active_renderer = name ? name : "?";
    tex_src = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, Vdp2::kMaxW, Vdp2::kMaxH);
    up_w = up_h = sharp_w = sharp_h = fsr_w = fsr_h = 0;
    gpu_why.clear();
    if (active_renderer == "gpu") {
        if (!gpu.init(ren, gpu_why)) std::fprintf(stderr, "GPU shaders unavailable: %s\n", gpu_why.c_str());
        else if (SDL_GPUDevice* d = gpu.dev) active_renderer = std::string("gpu (") + SDL_GetGPUDeviceDriver(d) + ")";
    } else {
        gpu_why = "they need the GPU renderer (Settings > Renderer > gpu)";
    }
    gpu_warned = false;
    ImGui_ImplSDL3_InitForSDLRenderer(win, ren);
    ImGui_ImplSDLRenderer3_Init(ren);
    return tex_src != nullptr;
}

void App::destroy_renderer() {
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    free_textures();
    gpu.shutdown();
    if (tex_src) SDL_DestroyTexture(tex_src);
    if (tex_up) SDL_DestroyTexture(tex_up);
    if (tex_sharp) SDL_DestroyTexture(tex_sharp);
    if (tex_fsr) SDL_DestroyTexture(tex_fsr);
    tex_src = tex_up = tex_sharp = tex_fsr = nullptr;
    if (ren) SDL_DestroyRenderer(ren);
    ren = nullptr;
}

void App::apply_window_size() {
    if (cfg.fullscreen) {
        SDL_SetWindowFullscreen(win, true);
        return;
    }
    SDL_SetWindowFullscreen(win, false);
    SDL_SetWindowSize(win, 320 * cfg.scale, 224 * cfg.scale);
    SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}

void App::apply_audio_settings() {
    if (audio) SDL_SetAudioStreamGain(audio, cfg.volume / 100.0f);
    s.scsp.music_volume = cfg.music_volume * 256 / 100;
    s.cd.speed_multiplier = cfg.cd_speed;
}

void App::apply_cheats() {
    s.cheats.infinite_lives = cfg.cheat_lives;
    s.cheats.infinite_health = cfg.cheat_health;
    s.cheats.super_jump = cfg.cheat_jump;
    s.cheats.jump_pct = cfg.jump_pct;
    s.cheats.all_powers = cfg.cheat_powers;
    s.cheats.double_jump = cfg.cheat_double_jump;
    s.cheats.infinite_heli = cfg.cheat_heli;
    s.cheats.heli_pct = cfg.heli_pct;
    s.cheats.golden_fist = cfg.cheat_gold_fist;
    s.cheats.follow_camera = cfg.cheat_follow;
    s.cheats.safe_spikes = cfg.cheat_spikes;
    s.cheats.walk_through = cfg.cheat_walls;
    s.cheats.god_mode = cfg.cheat_god;
}

// ---------------------------------------------------------------- session

bool App::boot_game() {
    if (cfg.disc.empty()) {
        boot_error = "Choose your Rayman disc image (.cue) first.";
        return false;
    }
    std::string err;
    if (!s.boot(cfg.disc, err)) {
        boot_error = "Could not start the disc: " + err;
        booted = false;
        return false;
    }
    boot_error.clear();
    if (s.game_id != "T-17701G")
        show_toast("This disc is " + s.game_id + ", not Rayman (USA) T-17701G: it may not run, and cheats stay off.", 6.0);
    apply_audio_settings();
    apply_cheats();
    mapper.reset();
    mapper.set_level("");
    if (audio) {
        SDL_ClearAudioStream(audio);
        SDL_ResumeAudioStreamDevice(audio);
    }
    audio_target_frames = 4;
    audio_underruns = 0;
    audio_fed = false;
    audio_drift = 0.0f;
    booted = true;
    menu_open = false;
    rewind.clear();
    rewind_tick = 0;
    rewinding = false;
    last_hp = last_lives = -1;
    session_start = SDL_GetTicksNS();
    session_frames = 0;
    reset_frame_skip();
    skip_told = false;
    cfg.save(cfg_path);
    return true;
}

void App::end_session() {
    // Resume point: where the player was when leaving (not after a crash).
    if (booted && cfg.auto_state && session_frames > 120 && s.msh2.enabled) save_state_slot(0, true);
    mapper.flush();
    run_map.clear();  // a map left half way: no time for it
    save_stats();
    if (booted && session_frames > 0) {
        const double secs = double(SDL_GetTicksNS() - session_start) / 1e9;
        std::time_t t = std::time(nullptr);
        char buf[64];
        std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", std::localtime(&t));
        cfg.last_played = buf;
        cfg.last_seconds = int(secs);
        cfg.last_frames = (long long)session_frames;
        cfg.last_fps = play_seconds > 0 ? double(session_frames) / play_seconds : 0.0;
        cfg.save(cfg_path);
    }
    booted = false;
    play_seconds = 0;
    rewind.clear();
    rewinding = false;
    if (audio) {
        SDL_PauseAudioStreamDevice(audio);
        SDL_ClearAudioStream(audio);
    }
}

void App::open_disc_dialog() {
#if defined(__ANDROID__)
    // No desktop file dialog: the menu shows its own disc browser.
    browser_open = true;
    if (browse_dir.empty()) {
        std::error_code ec;
        const auto parent = u8_to_path(cfg.disc).parent_path();
        browse_dir = !cfg.disc.empty() && std::filesystem::is_directory(parent, ec) ? path_to_u8(parent) : android::storage_root();
    }
    return;
#endif
    if (dialog_open) return;
    dialog_open = true;
    static const SDL_DialogFileFilter filters[] = {{"Saturn disc image (CUE)", "cue"}};
    static std::string start_dir;
    start_dir.clear();
    if (!cfg.disc.empty()) start_dir = path_to_u8(u8_to_path(cfg.disc).parent_path());
    SDL_ShowOpenFileDialog(
        [](void* ud, const char* const* list, int) {
            auto* a = static_cast<App*>(ud);
            std::lock_guard<std::mutex> lk(a->dialog_mtx);
            a->dialog_result = (list && list[0]) ? list[0] : "";
            a->dialog_done = true;
        },
        this, win, filters, 1, start_dir.empty() ? nullptr : start_dir.c_str(), false);
}

int App::rewind_left_frames() const { return int(rewind.steps()) * kRewindEvery; }

void App::rumble(int strength) {
    if (std::getenv("TM_FRAME_LOG")) std::fprintf(stderr, "rumble: %d frame %llu\n", strength, (unsigned long long)s.frame_count);
    if (!cfg.rumble) return;
    if (pad && !touch.used) {
        if (strength >= 2) SDL_RumbleGamepad(pad, 0xFFFF, 0xFFFF, 450);
        else SDL_RumbleGamepad(pad, 0x5000, 0xB000, 140);
        return;
    }
#if defined(__ANDROID__)
    if (strength >= 2) android::haptic_event(380, 255);
    else android::haptic_event(70, 170);
#endif
}

// Power saver: Off, When hot (the battery at 43 C or more, or the system saying it
// is getting hot; off again at 40 C), or Always. Checked every five seconds.
// TM_BATTERY_TEMP (tenths of a degree) and TM_THERMAL stand in for the phone in tests.
void App::update_power_saver() {
    const Uint64 now = SDL_GetTicks();
    if (now < saver_check) return;
    saver_check = now + 5000;
    int temp = -1000, th = -1;
#if defined(__ANDROID__)
    temp = android::battery_temp();
    th = android::thermal_status();
#endif
    if (const char* e = std::getenv("TM_BATTERY_TEMP")) temp = std::atoi(e);
    if (const char* e = std::getenv("TM_THERMAL")) th = std::atoi(e);
    battery_temp = temp;
    thermal = th;
    // Very hot: 46 C or more, or Android saying it is severe; until back under 43 C
    if (!very_hot) very_hot = th >= 3 || (temp > -1000 && temp >= 460);
    else very_hot = !(th <= 2 && (temp <= -1000 || temp <= 430));
    bool want = saver_on;
    if (cfg.power_saver <= 0) want = false;
    else if (cfg.power_saver >= 2) want = true;
    else if (!saver_on) want = th >= 2 || (temp > -1000 && temp >= 430);
    else want = !(th <= 1 && (temp <= -1000 || temp <= 400));
    const bool half = want && (cfg.half_rate >= 2 || (cfg.half_rate == 1 && very_hot));
    if (half != saver_half) {
        saver_half = half;
        if (booted && want == saver_on && cfg.half_rate == 1)
            show_toast(half ? "The phone is very hot: drawing 30 frames a second (the game keeps its speed)"
                            : "Back to 60 frames a second",
                       4.0);
    }
    if (want == saver_on) return;
    saver_on = want;
    if (cfg.power_saver != 1 || !booted) return;
    char buf[160];
    if (saver_on && temp > -1000)
        std::snprintf(buf, sizeof(buf), "The phone is hot (%.0fÂ°" "C): power saver on, run-ahead off and a lighter filter", temp / 10.0);
    else if (saver_on)
        std::snprintf(buf, sizeof(buf), "The phone is getting hot: power saver on, run-ahead off and a lighter filter");
    else
        std::snprintf(buf, sizeof(buf), "The phone has cooled down: power saver off");
    show_toast(buf, 4.0);
}

// Frame skip, once a second (60 emulated frames): `cost` is the time this loop
// took to emulate and draw (before presenting), `drawn` whether it drew.
// Slow for 2 seconds running (93% of a frame or more on average): draw fewer
// pictures. The pictures it skips cost about half (no VDP1/VDP2 drawing, no
// frontend drawing). Back to more pictures when, from the drawn and skipped
// frames measured, that would take under 78% of a frame, 4 seconds running.
void App::update_frame_skip(double cost, bool drawn) {
    if (cfg.frame_skip <= 0 || (cfg.run_ahead > 0 && !saver_on)) {  // run-ahead turns itself off first when too slow
        reset_frame_skip();
        return;
    }
    skip_frames++;
    skip_cost_all += cost;
    if (drawn) { skip_drawn++; skip_cost_drawn += cost; }
    else skip_cost_skipped += cost;
    if (skip_frames < 60) return;
    const double budget = double(kFrameNs);
    const double avg = skip_cost_all / skip_frames;
    skip_slow = avg > budget * 0.93 ? skip_slow + 1 : 0;
    if (skip_want > 1 && skip_drawn > 0 && skip_drawn < skip_frames) {
        const double d = skip_cost_drawn / skip_drawn, k = skip_cost_skipped / (skip_frames - skip_drawn);
        const double fewer = (d + (skip_want - 2) * k) / (skip_want - 1);  // one more picture in each period
        skip_fast = fewer < budget * 0.78 ? skip_fast + 1 : 0;
    } else {
        skip_fast = 0;
    }
    if (std::getenv("TM_SKIP_LOG"))
        std::fprintf(stderr, "skip: period %d want %d avg %.2f ms slow %d fast %d\n", skip_period, skip_want, avg / 1e6,
                     skip_slow, skip_fast);
    if (skip_slow >= 2 && skip_want < 3) {
        skip_want++;
        skip_slow = skip_fast = 0;
        if (!skip_told) {
            skip_told = true;
            show_toast("This device is too slow for 60 pictures a second: drawing fewer (the game keeps its speed and "
                       "its sound)",
                       5.0);
        }
    } else if (skip_fast >= 4) {
        skip_want--;
        skip_slow = skip_fast = 0;
    }
    skip_frames = skip_drawn = 0;
    skip_cost_all = skip_cost_drawn = skip_cost_skipped = 0;
}

void App::take_screenshot() {
    if (!booted) return;
    const int w = s.vdp2.frame_w, h = s.vdp2.frame_h;
    std::time_t t = std::time(nullptr);
    char stamp[64];
    std::strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", std::localtime(&t));
    namespace fs = std::filesystem;
    const fs::path dir = u8_to_path(saves_dir()) / "screenshots";
    std::error_code ec;
    fs::create_directories(dir, ec);
    fs::path p = dir / (std::string("ThunderMan_") + stamp + ".png");
    for (int i = 2; fs::exists(p, ec) && i < 100; i++) p = dir / (std::string("ThunderMan_") + stamp + "_" + std::to_string(i) + ".png");
    SDL_Surface* sf = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_ABGR8888, s.vdp2.frame.data(), Vdp2::kMaxW * 4);
    const bool ok = sf && SDL_SavePNG(sf, path_to_u8(p).c_str());
    if (sf) SDL_DestroySurface(sf);
    if (!ok) { show_toast("Could not save the screenshot"); return; }
#if defined(__ANDROID__)
    if (android::publish_picture(path_to_u8(p), path_to_u8(p.filename()))) {
        show_toast("Screenshot saved to Pictures/ThunderMan", 2.5);
        return;
    }
#endif
    show_toast("Screenshot saved: " + path_to_u8(p.filename()), 2.5);
}

// ---------------------------------------------------------------- video

void App::draw_game() {
    const int w = s.vdp2.frame_w, h = s.vdp2.frame_h;
    if (w <= 0 || h <= 0) return;
    const SDL_Rect src_rect{0, 0, w, h};
    SDL_UpdateTexture(tex_src, &src_rect, s.vdp2.frame.data(), Vdp2::kMaxW * 4);

    int ow = 0, oh = 0;
    SDL_GetCurrentRenderOutputSize(ren, &ow, &oh);
    // The area for the picture: the whole output, or the middle band between the
    // touch controls (window coordinates scaled to output pixels).
    float ax = 0, ay = 0, aw = float(ow), ah = float(oh);
    if (touch_visible() && touch.split()) {
        int ww = 0, wh = 0;
        SDL_GetWindowSize(win, &ww, &wh);
        const float kx = float(ow) / float(std::max(ww, 1)), ky = float(oh) / float(std::max(wh, 1));
        const SDL_FRect a = touch.picture_area();
        ax = a.x * kx; ay = a.y * ky;
        aw = std::max(a.w * kx, 1.0f); ah = std::max(a.h * ky, 1.0f);
    }
    float ar = cfg.aspect == ASPECT_4_3 ? 4.0f / 3.0f : cfg.aspect == ASPECT_PIXEL ? float(w) / float(h) : aw / ah;
    float dw = aw, dh = ah;
    if (cfg.aspect != ASPECT_STRETCH) {
        dh = ah;
        dw = dh * ar;
        if (dw > aw) { dw = aw; dh = dw / ar; }
        if (cfg.integer_scale) {
            const int k = std::max(1, int(dh / h));
            dh = float(k * h);
            dw = dh * ar;
            if (dw > aw) { dw = aw; }
        }
    }
    const SDL_FRect dst{std::floor(ax + (aw - dw) / 2), std::floor(ay + (ah - dh) / 2), std::floor(dw), std::floor(dh)};
    {
        // The same rectangle in window coordinates, for the overlays drawn over the picture
        int ww = 0, wh = 0;
        SDL_GetWindowSize(win, &ww, &wh);
        const float kx = float(std::max(ww, 1)) / float(std::max(ow, 1)), ky = float(std::max(wh, 1)) / float(std::max(oh, 1));
        game_rect = {dst.x * kx, dst.y * ky, dst.w * kx, dst.h * ky};
    }
    const SDL_FRect src{0, 0, float(w), float(h)};

    int filter = cfg.filter;
    if (filter_needs_gpu(filter) && !gpu.ok()) {
        if (!gpu_warned) {
            gpu_warned = true;
            show_toast("xBR, FSR and CRT are off: " + gpu_why, 6.0);
        }
        filter = FILTER_SHARP_BILINEAR;
    }
    if (w > 352 && filter >= FILTER_SCALE2X && filter <= FILTER_SCALE4X) filter = FILTER_SHARP_BILINEAR;  // hi-res: skip CPU scalers
    if (saver_on && filter >= FILTER_SCALE2X) filter = FILTER_SHARP_BILINEAR;  // power saver: the light one

    auto ensure = [&](SDL_Texture*& t, int& tw, int& th, int nw, int nh, SDL_TextureAccess acc) {
        if (t && tw == nw && th == nh) return;
        if (t) SDL_DestroyTexture(t);
        t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, acc, nw, nh);
        tw = nw;
        th = nh;
    };

    switch (filter) {
    case FILTER_NEAREST:
    case FILTER_BILINEAR:
        SDL_SetTextureScaleMode(tex_src, filter == FILTER_NEAREST ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
        SDL_RenderTexture(ren, tex_src, &src, &dst);
        break;
    case FILTER_SHARP_BILINEAR: {
        // Integer nearest-neighbour prescale, then a linear stretch for the rest:
        // crisp pixels without uneven pixel widths.
        const int k = std::clamp(int(std::ceil(std::max(dw / w, dh / h))), 1, 8);
        ensure(tex_sharp, sharp_w, sharp_h, w * k, h * k, SDL_TEXTUREACCESS_TARGET);
        if (!tex_sharp) { SDL_RenderTexture(ren, tex_src, &src, &dst); break; }
        SDL_SetTextureScaleMode(tex_src, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureScaleMode(tex_sharp, SDL_SCALEMODE_LINEAR);
        SDL_SetRenderTarget(ren, tex_sharp);
        SDL_RenderTexture(ren, tex_src, &src, nullptr);
        SDL_SetRenderTarget(ren, nullptr);
        SDL_RenderTexture(ren, tex_sharp, nullptr, &dst);
        break;
    }
    case FILTER_XBR:
    case FILTER_CRT: {
        SDL_GPURenderState* st = filter == FILTER_XBR ? gpu.xbr : gpu.crt;
        const GpuFilters::Params p{{float(Vdp2::kMaxW), float(Vdp2::kMaxH), float(w), float(h)},
                                   {dst.w, dst.h, dst.h / float(h), filter == FILTER_CRT ? cfg.crt_mask / 100.0f : 0.0f}};
        gpu.set(st, p);
        SDL_SetTextureScaleMode(tex_src, SDL_SCALEMODE_NEAREST);
        SDL_SetGPURenderState(ren, st);
        SDL_RenderTexture(ren, tex_src, &src, &dst);
        SDL_SetGPURenderState(ren, nullptr);
        break;
    }
    case FILTER_FSR: {
        // EASU upscales into a texture the size of the output, RCAS sharpens it onto the screen.
        const int tw = std::max(1, int(dst.w)), th = std::max(1, int(dst.h));
        ensure(tex_fsr, fsr_w, fsr_h, tw, th, SDL_TEXTUREACCESS_TARGET);
        if (!tex_fsr) { SDL_RenderTexture(ren, tex_src, &src, &dst); break; }
        SDL_SetTextureScaleMode(tex_src, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureScaleMode(tex_fsr, SDL_SCALEMODE_NEAREST);
        const GpuFilters::Params pe{{float(Vdp2::kMaxW), float(Vdp2::kMaxH), float(w), float(h)},
                                    {float(tw), float(th), float(th) / float(h), 0.0f}};
        gpu.set(gpu.easu, pe);
        SDL_SetRenderTarget(ren, tex_fsr);
        SDL_SetGPURenderState(ren, gpu.easu);
        SDL_RenderTexture(ren, tex_src, &src, nullptr);
        SDL_SetGPURenderState(ren, nullptr);
        SDL_SetRenderTarget(ren, nullptr);
        const float stops = (100 - cfg.fsr_sharpness) / 50.0f;  // 100% -> 0 stops (strongest)
        const GpuFilters::Params pr{{float(tw), float(th), float(tw), float(th)}, {float(tw), float(th), 1.0f, stops}};
        gpu.set(gpu.rcas, pr);
        SDL_SetGPURenderState(ren, gpu.rcas);
        SDL_RenderTexture(ren, tex_fsr, nullptr, &dst);
        SDL_SetGPURenderState(ren, nullptr);
        break;
    }
    default: {
        const u32* frame = s.vdp2.frame.data();
        int uw = w, uh = h;
        if (filter == FILTER_SCALE3X) {
            scale3x(frame, w, h, Vdp2::kMaxW, up_buf);
            uw = w * 3; uh = h * 3;
        } else {
            scale2x(frame, w, h, Vdp2::kMaxW, up_buf);
            uw = w * 2; uh = h * 2;
            if (filter == FILTER_SCALE4X) {
                scale2x(up_buf.data(), uw, uh, uw, up_buf2);
                up_buf.swap(up_buf2);
                uw *= 2; uh *= 2;
            }
        }
        ensure(tex_up, up_w, up_h, uw, uh, SDL_TEXTUREACCESS_STREAMING);
        if (!tex_up) break;
        SDL_UpdateTexture(tex_up, nullptr, up_buf.data(), uw * 4);
        SDL_SetTextureScaleMode(tex_up, SDL_SCALEMODE_LINEAR);
        SDL_RenderTexture(ren, tex_up, nullptr, &dst);
        break;
    }
    }

    if (cfg.scanlines > 0) {
        static std::vector<SDL_FRect> lines;
        lines.clear();
        const float lh = dst.h / float(h);
        for (int y = 0; y < h; y++) lines.push_back({dst.x, dst.y + y * lh + lh * 0.5f, dst.w, lh * 0.5f});
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, Uint8(cfg.scanlines * 200 / 100));
        SDL_RenderFillRects(ren, lines.data(), int(lines.size()));
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    }
}

// Places the on-screen controls for this frame and, with them, the picture.
void App::layout_touch() {
    int ww = 0, wh = 0;
    SDL_GetWindowSize(win, &ww, &wh);
    SDL_Rect sr{0, 0, ww, wh};
    if (!SDL_GetWindowSafeArea(win, &sr) || sr.w <= 0 || sr.h <= 0) sr = {0, 0, ww, wh};
    safe = {float(sr.x), float(sr.y), float(sr.w), float(sr.h)};
    if (const char* sim = std::getenv("TM_SAFE_INSETS")) {  // desktop test: "left,top,right,bottom" in pixels
        int l = 0, t = 0, r = 0, b = 0;
        if (std::sscanf(sim, "%d,%d,%d,%d", &l, &t, &r, &b) == 4) safe = {float(l), float(t), float(ww - l - r), float(wh - t - b)};
    }
    const int fw = s.vdp2.frame_w, fh = s.vdp2.frame_h;
    float aspect = 0.0f;  // stretch: fill the area
    if (cfg.aspect == ASPECT_4_3) aspect = 4.0f / 3.0f;
    else if (cfg.aspect == ASPECT_PIXEL) aspect = (booted && fw > 0 && fh > 0) ? float(fw) / float(fh) : 320.0f / 224.0f;
    touch.layout({0, 0, float(ww), float(wh)}, safe, aspect, cfg);
}

// ---------------------------------------------------------------- input

namespace {

// A frontend hotkey held right now, on the keyboard or the controller
bool action_held(App& app, int a) {
    const Config& c = app.cfg;
    const bool* ks = SDL_GetKeyboardState(nullptr);
    if (c.keys[a] > 0 && c.keys[a] < SDL_SCANCODE_COUNT && ks[c.keys[a]]) return true;
    if (SDL_Gamepad* pad = app.pad) {
        const int p = c.pad[a];
        if (p == kPadLeftTrigger) return SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 8000;
        if (p == kPadRightTrigger) return SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 8000;
        if (p >= 0) return SDL_GetGamepadButton(pad, SDL_GamepadButton(p));
    }
    return false;
}

u16 read_input(App& app) {
    const Config& c = app.cfg;
    u16 b = 0;
    const bool* ks = SDL_GetKeyboardState(nullptr);
    for (int a = 0; a < kSaturnActions; a++)
        if (c.keys[a] > 0 && c.keys[a] < SDL_SCANCODE_COUNT && ks[c.keys[a]]) b |= action_pad_bit(a);
    if (SDL_Gamepad* pad = app.pad) {
        for (int a = 0; a < kSaturnActions; a++) {
            const int p = c.pad[a];
            bool down = false;
            if (p == kPadLeftTrigger) down = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 8000;
            else if (p == kPadRightTrigger) down = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 8000;
            else if (p >= 0) down = SDL_GetGamepadButton(pad, SDL_GamepadButton(p));
            if (down) b |= action_pad_bit(a);
        }
        if (c.stick_as_dpad) {
            const int dz = c.deadzone * 32767 / 100;
            const Sint16 lx = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
            const Sint16 ly = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
            if (lx < -dz) b |= PAD_LEFT;
            if (lx > dz) b |= PAD_RIGHT;
            if (ly < -dz) b |= PAD_UP;
            if (ly > dz) b |= PAD_DOWN;
        }
    }
    // A Saturn pad cannot press opposite directions at once
    if ((b & (PAD_LEFT | PAD_RIGHT)) == (PAD_LEFT | PAD_RIGHT)) b &= ~(PAD_LEFT | PAD_RIGHT);
    if ((b & (PAD_UP | PAD_DOWN)) == (PAD_UP | PAD_DOWN)) b &= ~(PAD_UP | PAD_DOWN);
    return b;
}

void set_menu(App& app, bool open);

// Save state / load state / map hotkeys (keyboard or controller)
void hotkey(App& app, int action) {
    switch (action) {
    case ACT_SAVE_STATE:
        if (app.booted) app.save_state_slot(app.cfg.state_slot);
        break;
    case ACT_LOAD_STATE:
        app.load_state_slot(app.cfg.state_slot);
        break;
    case ACT_SCREENSHOT:
        app.take_screenshot();
        break;
    case ACT_MINIMAP:
        app.cfg.minimap = !app.cfg.minimap;
        app.cfg.save(app.cfg_path);
        app.show_toast(app.cfg.minimap ? "Minimap on" : "Minimap off", 1.5);
        break;
    case ACT_RESTART_MAP:
        app.restart_map();
        break;
    case ACT_MAP:
        if (!app.booted) break;
        if (app.menu_open && app.page == PAGE_MAP) { set_menu(app, false); break; }
        set_menu(app, true);
        app.page = PAGE_MAP;
        app.view_id.clear();
        break;
    }
}

void set_menu(App& app, bool open) {
    if (!app.booted) { app.menu_open = true; return; }
    if (open == app.menu_open) return;
    app.menu_open = open;
    app.touch.clear();
    app.touch_menu.cancel();
    if (open) app.page = PAGE_HOME;
    if (app.audio) {
        if (open) SDL_PauseAudioStreamDevice(app.audio);
        else SDL_ResumeAudioStreamDevice(app.audio);
    }
}

#if defined(__ANDROID__)
// Android may stop the app at any time once it is in the background. SDL sends
// this from its event pump on the main thread, between two frames: pause the
// game and keep a resume point and the settings while we still can.
bool SDLCALL lifecycle_watch(void* ud, SDL_Event* e) {
    auto* app = static_cast<App*>(ud);
    if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND || e->type == SDL_EVENT_TERMINATING) {
        app->fast = false;
        app->touch.clear();       // fingers on the screen are gone when we come back
        app->touch_menu.cancel();
        if (app->booted) {
            set_menu(*app, true);
            if (app->cfg.auto_state && app->session_frames > 120 && app->s.msh2.enabled) app->save_state_slot(0, true);
        }
        app->mapper.flush();
        app->cfg.save(app->cfg_path);
    }
    return true;
}
#endif

}  // namespace

// ---------------------------------------------------------------- main loop

int run_sdl(Saturn& s, Options& opt) {
    SDL_SetAppMetadata("ThunderMan", TM_VERSION, "io.github.ald3b4r4n.thunderman");
#if defined(__ANDROID__)
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");  // Back opens the menu
    // Settings, saves and maps live in the app's folder of the shared storage
    // (Android/data/io.github.ald3b4r4n.thunderman/files).
    opt.base_dir = android::files_dir();
    const bool touch_ui = true;
#else
    const bool touch_sim = std::getenv("TM_TOUCH_SIM") != nullptr;
    const bool touch_ui = touch_sim;
    if (touch_sim) SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "1");  // the mouse plays a finger
#endif
    // Fingers reach the menu through TouchMenu (tap, swipe to scroll, drag), not
    // as SDL's single-finger mouse emulation.
    if (touch_ui) SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    App app(s, opt);
    app.touch_ui = touch_ui;
#if defined(__ANDROID__)
    SDL_AddEventWatch(lifecycle_watch, &app);
#else
    app.touch_sim = touch_sim;
#endif
    app.base_dir = opt.base_dir;
    app.cfg_path = path_to_u8(u8_to_path(app.base_dir) / "thunderman.ini");
    {
        std::error_code ec;
        if (std::filesystem::exists(u8_to_path(app.cfg_path), ec)) app.cfg.load(app.cfg_path);
        else app.cfg.load("thunderman.ini");  // 0.3.x kept it in the working folder
    }
    if (!opt.cue.empty()) app.cfg.disc = opt.cue;
    if (!app.cfg.disc.empty() && u8_to_path(app.cfg.disc).is_relative()) {
        std::error_code ec;
        app.cfg.disc = path_to_u8(std::filesystem::absolute(u8_to_path(app.cfg.disc), ec).lexically_normal());
    }
    if (opt.scale_set) app.cfg.scale = opt.scale;
    if (opt.fullscreen) app.cfg.fullscreen = true;
    s.backup_lib.set_path(path_to_u8(u8_to_path(app.saves_dir()) / "backup_internal.tmbk"));
    app.mapper.dir = path_to_u8(u8_to_path(app.saves_dir()) / "maps");
    app.mapper.open();

    const std::string title = std::string("ThunderMan ") + TM_VERSION;
    app.win = SDL_CreateWindow(title.c_str(), 320 * app.cfg.scale, 224 * app.cfg.scale, SDL_WINDOW_RESIZABLE);
    if (!app.win) { std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError()); return 1; }
#if defined(__ANDROID__)
    SDL_SetWindowFullscreen(app.win, true);  // no status or navigation bar
    android::update_check(false);            // a newer version on GitHub? (quiet when offline)
#else
    SDL_SetWindowMinimumSize(app.win, 640, 448);
    if (app.cfg.fullscreen) SDL_SetWindowFullscreen(app.win, true);
    if (const char* ws = std::getenv("TM_UI_WINDOW")) {  // dev hook: "WxH", e.g. a phone screen
        int w = 0, h = 0;
        if (std::sscanf(ws, "%dx%d", &w, &h) == 2 && w > 0 && h > 0) SDL_SetWindowSize(app.win, w, h);
    }
#endif

    app.ui_init();
    if (!app.create_renderer()) return 1;

    SDL_AudioSpec spec{SDL_AUDIO_S16, 2, 44100};
    app.audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    app.apply_audio_settings();

    if (opt.play && !app.cfg.disc.empty()) app.req_boot = true;

    // Development hooks for UI screenshots (TM_UI_SHOT=file%d.bmp TM_UI_SHOT_AT=n,n
    // TM_UI_PAGE=k TM_UI_MENU_AT=n TM_UI_EXIT_AT=n), counted in loop iterations.
    auto env_int = [](const char* n, int d) { const char* v = std::getenv(n); return v ? std::atoi(v) : d; };
    const char* shot_pattern = std::getenv("TM_UI_SHOT");
    const std::string shot_at = std::getenv("TM_UI_SHOT_AT") ? std::getenv("TM_UI_SHOT_AT") : "";
    const int menu_at = env_int("TM_UI_MENU_AT", -1), exit_at = env_int("TM_UI_EXIT_AT", -1);
    app.page = std::clamp(env_int("TM_UI_PAGE", 0), 0, PAGE_COUNT - 1);
    int loop_no = 0;
    const bool perf = std::getenv("TM_UI_PERF") != nullptr;
    const bool perf_audio = perf || std::getenv("TM_STALL") != nullptr;
    const int stall_every = env_int("TM_STALL", 0);  // dev: a 70 ms hitch every N frames
    // dev: a slower device, in microseconds added to every frame / to the drawn ones
    const Uint64 slow_ns = Uint64(env_int("TM_SLOW_US", 0)) * 1000, slow_draw_ns = Uint64(env_int("TM_SLOW_DRAW_US", 0)) * 1000;
    const std::vector<ScriptedFinger> scripted = parse_ui_events(std::getenv("TM_UI_EVENTS"));
    const bool scroll_log = std::getenv("TM_SCROLL_LOG") != nullptr;  // menu scroll position, each loop
    const bool touch_log = std::getenv("TM_TOUCH_LOG") != nullptr;
    const bool frame_log = std::getenv("TM_FRAME_LOG") != nullptr;
    u16 logged_bits = 0;
    if (const char* ed = std::getenv("TM_UI_EDIT_AT"); ed && std::atoi(ed) == 0) { app.touch_edit = true; app.touch.edit_begin(app.cfg); }

    Uint64 next = SDL_GetTicksNS();
    Uint64 fps_t0 = next;
    int fps_frames = 0;
    static s16 abuf[2048 * 2];

    while (app.running) {
        for (const ScriptedFinger& sf : scripted) {
            if (sf.loop != loop_no) continue;
            if (sf.type == SDL_EVENT_MOUSE_WHEEL) {
                int ww = 0, wh = 0;
                SDL_GetWindowSize(app.win, &ww, &wh);
                SDL_WarpMouseInWindow(app.win, sf.x * ww, sf.y * wh);
                SDL_Event we{};
                we.type = SDL_EVENT_MOUSE_WHEEL;
                we.wheel.windowID = SDL_GetWindowID(app.win);
                we.wheel.y = sf.id / 100.0f;
                we.wheel.mouse_x = sf.x * ww;
                we.wheel.mouse_y = sf.y * wh;
                SDL_PushEvent(&we);
                continue;
            }
            SDL_Event fe{};
            fe.type = sf.type;
            fe.tfinger.type = SDL_EventType(sf.type);
            fe.tfinger.timestamp = SDL_GetTicksNS();
            fe.tfinger.touchID = 1;
            fe.tfinger.fingerID = SDL_FingerID(sf.id);
            fe.tfinger.x = sf.x;
            fe.tfinger.y = sf.y;
            fe.tfinger.pressure = sf.type == SDL_EVENT_FINGER_UP ? 0.0f : 1.0f;
            SDL_PushEvent(&fe);
        }
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (app.ui_capture_event(e)) continue;
            // Mouse wheel over the menu: a fixed, glided step per notch instead of
            // ImGui's big jumps. The map keeps the wheel for its zoom.
            if (e.type == SDL_EVENT_MOUSE_WHEEL && e.wheel.y != 0.0f && (app.menu_open || !app.booted || app.touch_edit) &&
                app.page != PAGE_MAP && app.touch_menu.wheel(e.wheel.y, 48.0f * app.ui_scale))
                continue;
            // Touch simulation: the mouse arrives as a finger, so keep it away from ImGui as a mouse
            const bool sim_mouse = app.touch_sim && (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP ||
                                                     e.type == SDL_EVENT_MOUSE_MOTION);
            if (!sim_mouse) ImGui_ImplSDL3_ProcessEvent(&e);
            switch (e.type) {
            case SDL_EVENT_QUIT: app.running = false; break;
            case SDL_EVENT_FINGER_DOWN:
            case SDL_EVENT_FINGER_MOTION:
            case SDL_EVENT_FINGER_UP:
            case SDL_EVENT_FINGER_CANCELED: {
                if (!app.touch_ui) break;
                int ww = 0, wh = 0;
                SDL_GetWindowSize(app.win, &ww, &wh);
                const float density = SDL_GetWindowDisplayScale(app.win);
                if (app.touch_edit) {
                    // Layout editor: fingers on a control move it, the rest drive the editor's buttons
                    if (!app.touch.edit_finger(e.tfinger, e.type)) app.touch_menu.finger(e.tfinger, e.type, float(ww), float(wh), density);
                } else if (app.booted && !app.menu_open) {
                    // A touch brings the controls back after a controller was used
                    if (e.type == SDL_EVENT_FINGER_DOWN && app.cfg.touch_controls) app.touch.used = true;
                    // A tap on the minimap opens the map page
                    if (e.type == SDL_EVENT_FINGER_DOWN && app.mini_rect.w > 0) {
                        const SDL_FPoint fp{e.tfinger.x * ww, e.tfinger.y * wh};
                        if (SDL_PointInRectFloat(&fp, &app.mini_rect)) app.mini_tap = true;
                    }
                    app.touch.finger(e.tfinger, e.type, app.touch_visible());
                } else {
                    app.touch_menu.finger(e.tfinger, e.type, float(ww), float(wh), density);
                }
                break;
            }
            case SDL_EVENT_RENDER_DEVICE_RESET:
                app.req_renderer = true;  // the GPU device was lost: build the renderer again
                break;
            case SDL_EVENT_GAMEPAD_ADDED:
                if (!app.pad) {
                    app.pad = SDL_OpenGamepad(e.gdevice.which);
                    if (app.pad) {
                        const char* n = SDL_GetGamepadName(app.pad);
                        app.show_toast(std::string("Controller connected: ") + (n ? n : "gamepad"));
                    }
                }
                break;
            case SDL_EVENT_GAMEPAD_REMOVED:
                if (app.pad && SDL_GetGamepadID(app.pad) == e.gdevice.which) {
                    SDL_CloseGamepad(app.pad);
                    app.pad = nullptr;
                    app.show_toast("Controller disconnected");
                    if (app.booted) set_menu(app, true);
                }
                break;
            case SDL_EVENT_KEY_DOWN:
                if (e.key.repeat) break;
                if (e.key.scancode == SDL_SCANCODE_AC_BACK) {  // Android Back button / gesture
                    if (app.touch_edit) { app.touch_edit = false; app.touch.edit_end(); app.cfg.load(app.cfg_path); }
                    else if (app.browser_open) app.browser_open = false;
                    else if (app.booted) set_menu(app, !app.menu_open);
                    else if (app.page != PAGE_HOME) app.page = PAGE_HOME;
                } else if (e.key.scancode == SDL_SCANCODE_F11 ||
                    (e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT))) {
                    app.cfg.fullscreen = !app.cfg.fullscreen;
                    app.req_window_size = true;
                } else if (int(e.key.scancode) == app.cfg.keys[ACT_MENU]) {
                    set_menu(app, !app.menu_open);
                } else if (int(e.key.scancode) == app.cfg.keys[ACT_FAST_FORWARD]) {
                    app.fast = true;
                } else {
                    for (int a : {ACT_SAVE_STATE, ACT_LOAD_STATE, ACT_MAP, ACT_SCREENSHOT, ACT_MINIMAP, ACT_RESTART_MAP})
                        if (int(e.key.scancode) == app.cfg.keys[a]) hotkey(app, a);
                }
                break;
            case SDL_EVENT_KEY_UP:
                if (int(e.key.scancode) == app.cfg.keys[ACT_FAST_FORWARD]) app.fast = false;
                break;
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
                app.touch.used = false;  // playing with the controller: hide the touch controls
                if (int(e.gbutton.button) == app.cfg.pad[ACT_MENU]) set_menu(app, !app.menu_open);
                else if (int(e.gbutton.button) == app.cfg.pad[ACT_FAST_FORWARD]) app.fast = true;
                else
                    for (int a : {ACT_SAVE_STATE, ACT_LOAD_STATE, ACT_MAP, ACT_SCREENSHOT, ACT_MINIMAP, ACT_RESTART_MAP})
                        if (int(e.gbutton.button) == app.cfg.pad[a]) hotkey(app, a);
                break;
            case SDL_EVENT_GAMEPAD_BUTTON_UP:
                if (int(e.gbutton.button) == app.cfg.pad[ACT_FAST_FORWARD]) app.fast = false;
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST:
            case SDL_EVENT_WINDOW_MINIMIZED:
            case SDL_EVENT_DID_ENTER_FOREGROUND:
                app.fast = false;
                app.touch.clear();  // no finger survives a trip to the background
                app.touch_menu.cancel();
                break;
            }
        }

        // Touch controls: Menu, display mode and fast forward buttons, vibration
        if (app.touch.take_menu()) set_menu(app, true);
        if (app.touch.take_fast()) app.fast = !app.fast;
        if (app.touch.take_map() && app.booted) hotkey(app, ACT_MAP);
        if (app.touch.take_minimap() && app.booted) hotkey(app, ACT_MINIMAP);
        if (app.touch.take_restart() && app.booted) {  // LOAD held: back to the start of the map
            const bool ok = app.restart_map();
            app.touch.confirm(false, ok);
#if defined(__ANDROID__)
            if (app.cfg.touch_haptics) android::haptic_event(ok ? 55 : 220, ok ? 255 : 140);
#endif
        }
        // Quick save / load buttons: the button shows how it went, and the phone confirms it
        for (const bool save : {true, false}) {
            if (!(save ? app.touch.take_save() : app.touch.take_load()) || !app.booted) continue;
            const bool ok = save ? app.save_state_slot(app.cfg.state_slot) : app.load_state_slot(app.cfg.state_slot);
            app.touch.confirm(save, ok);
#if defined(__ANDROID__)
            if (app.cfg.touch_haptics) {
                if (ok) android::haptic_event(55, 255);
                else android::haptic_event(220, 140);
            }
#endif
        }
        app.touch.set_load_ready(app.slots[std::clamp(app.cfg.state_slot, 1, kStateSlots)].exists);
        if (app.touch.take_display()) {
            app.cfg.touch_mode = (app.cfg.touch_mode + 1) % TOUCH_MODE_COUNT;
            app.cfg.save(app.cfg_path);
            app.show_toast(app.cfg.touch_mode == TOUCH_SPLIT ? "Picture between the controls" : "Full-screen picture, controls on top", 2.0);
        }
        if (app.touch.take_haptic() && app.cfg.touch_haptics) {
#if defined(__ANDROID__)
            android::haptic_tick();
#endif
        }

        // Requests from the UI
        {
            std::lock_guard<std::mutex> lk(app.dialog_mtx);
            if (app.dialog_done) {
                app.dialog_done = app.dialog_open = false;
                if (!app.dialog_result.empty()) {
                    app.cfg.disc = app.dialog_result;
                    app.cfg.save(app.cfg_path);
                    app.boot_error.clear();
                    if (app.booted) app.show_toast("Disc changed. Use Reset to start it.");
                }
            }
        }
        if (app.req_renderer) {
            app.req_renderer = false;
            app.destroy_renderer();
            if (!app.create_renderer()) { app.running = false; break; }
            app.cfg.save(app.cfg_path);
        }
        if (app.req_window_size) {
            app.req_window_size = false;
            app.apply_window_size();
            app.cfg.save(app.cfg_path);
        }
        if (app.req_quit_game) {
            app.req_quit_game = false;
            app.end_session();
            app.menu_open = true;
            app.page = PAGE_HOME;
        }
        if (app.req_boot) {
            app.req_boot = false;
            if (app.booted) app.end_session();
            app.boot_game();
        }
        if (const char* raw = std::getenv("TM_UI_RAW_STATE"); raw && app.booted && app.session_frames == 0) {
            // Dev hook: start from a raw core state (as written by headless TM_SAVE_STATE)
            std::ifstream in(u8_to_path(raw), std::ios::binary);
            std::vector<u8> blob((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            std::string err;
            if (!s.load_state(blob, err)) std::fprintf(stderr, "TM_UI_RAW_STATE: %s\n", err.c_str());
            if (const char* ml = std::getenv("TM_MAP_LEVEL")) {  // the level the raw state is in
                app.mapper.reset();
                app.mapper.set_level(ml);
                app.mapper.in_level = true;
            }
        }
        if (app.load_after_boot >= 0) {
            const int slot = app.load_after_boot;
            app.load_after_boot = -1;
            if (app.booted) app.load_state_slot(slot);
        }
        if (!app.load_map_after_boot.empty()) {
            const std::string id = app.load_map_after_boot;
            app.load_map_after_boot.clear();
            if (app.booted) app.load_map_start(id);
        }
        app.update_power_saver();

        // Emulation
        const bool emulate = app.booted && !app.menu_open;
        bool skipped_pic = false;  // power saver: this frame is not drawn
        const Uint64 frame_t0 = SDL_GetTicksNS();
        const bool want_rewind = emulate && app.cfg.rewind && !app.rewind.empty() &&
                                 (action_held(app, ACT_REWIND) || (app.touch_visible() && app.touch.rewind_held()));
        if (want_rewind) {
            // Going back: one kept step per frame (kRewindEvery times real speed), no sound
            app.run_clean = false;  // the map timer: not a best time any more
            if (!app.rewinding) {
                app.rewinding = true;
                app.fast = false;
                if (app.audio) SDL_ClearAudioStream(app.audio);
                app.audio_fed = false;
            }
            std::string err;
            if (app.rewind.pop(app.scratch_state)) s.load_state(app.scratch_state, err, false);
            while (s.scsp.pull_audio(abuf, 2048)) {}
            app.last_hp = app.last_lives = -1;
            app.rewind_tick = 0;
        } else if (emulate) {
            if (app.rewinding) {
                app.rewinding = false;
                // Back before the level the map is following started: wait for the next level load
                if (s.frame_count < app.mapper.level_since) app.mapper.reset();
            }
            app.apply_cheats();
            u16 pad_bits = read_input(app);
            if (app.touch_visible()) {
                pad_bits |= app.touch.buttons();
                if ((pad_bits & (PAD_LEFT | PAD_RIGHT)) == (PAD_LEFT | PAD_RIGHT)) pad_bits &= ~(PAD_LEFT | PAD_RIGHT);
                if ((pad_bits & (PAD_UP | PAD_DOWN)) == (PAD_UP | PAD_DOWN)) pad_bits &= ~(PAD_UP | PAD_DOWN);
            }
            if (touch_log && pad_bits != logged_bits) {
                std::fprintf(stderr, "pad: loop %d bits %04x\n", loop_no, pad_bits);
                logged_bits = pad_bits;
            }
            static const std::vector<ScriptedPress> script = parse_input_script(app.opt.input_script);
            for (const ScriptedPress& sp : script)  // --input in a window: tests
                if (int(s.frame_count) >= sp.from && int(s.frame_count) <= sp.to) pad_bits |= sp.mask;
            s.smpc.pad[0] = pad_bits;
            // Pictures drawn: 1 in skip_period (power saver half rate, frame skip)
            if (s.frame_count % 6 == 4)  // the period of the next 6 frames, known 2 frames ahead
                app.skip_next = std::max(app.cfg.frame_skip > 0 ? app.skip_want : 1, app.saver_half ? 2 : 1);
            if (s.frame_count % 6 == 0) app.skip_period = app.skip_next;
            skipped_pic = !s.set_picture_skip(app.skip_period, app.skip_next);
            s.run_frame();
            if (stall_every > 0 && s.frame_count % u64(stall_every) == 0) SDL_Delay(70);
            if (slow_ns > 0 || slow_draw_ns > 0) SDL_DelayPrecise(slow_ns + (skipped_pic ? 0 : slow_draw_ns));
            s.set_picture_skip(1, 1);
            app.session_frames++;
            app.mapper.frame(s, s.frame_count);
            // A map was just entered: once it has finished loading (Mapper::level_loaded)
            // and its picture is up, keep a state of it for "start of this map".
            if (app.mapper.entries != app.map_start_seen && app.mapper.in_level && app.mapper.cam_valid &&
                s.frame_count >= app.mapper.entry_frame + 90 && app.mapper.level_loaded(s, s.frame_count) &&
                s.vdp2.display_on() && s.vdp2.layer_on(0) && s.msh2.enabled) {
                app.map_start_seen = app.mapper.entries;
                if (app.cfg.map_starts) app.save_map_start();
            }
            app.track_run();      // the map timer
            if (app.mapper.in_level) app.refresh_cages();
            if (!s.msh2.enabled) {
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "ThunderMan",
                                         "The emulated CPU stopped (see the console log for details).", app.win);
                app.end_session();
                app.menu_open = true;
            }
            // SCSP output (sound CPU + CD-DA mix). The emulator and the sound card
            // run on different clocks, and a PC rarely draws exactly 59.94 frames a
            // second, so the playback rate is nudged (up to +-1%) to keep
            // app.audio_target_frames of sound queued. The integral part takes up
            // a steady difference (0.4% was seen with vsync), which the
            // proportional part alone (+-0.5% up to 1.5.2) left as a queue near
            // empty: a late frame then ran it dry, a stutter. It only follows
            // small errors, so a slow stretch (the PC busy) does not wind it up.
            if (app.audio) {
                constexpr int kFrameBytes = 736 * 4;
                constexpr int kDry = 64;  // SDL keeps a few bytes for its resampler
                const int q0 = SDL_GetAudioStreamQueued(app.audio);
                // Ran dry since the last frame: the sound card played silence. Queue
                // more ahead from now on, up to 6 frames (100 ms).
                bool fill = !app.audio_fed;  // just started or cleared: fill up at once
                if (q0 <= kDry && app.audio_fed && !app.fast) {
                    fill = true;
                    app.audio_underruns++;
                    if (app.audio_target_frames < 6) app.audio_target_frames++;
                }
                const int target = app.audio_target_frames * kFrameBytes;
                size_t n;
                while ((n = s.scsp.pull_audio(abuf, 2048)) != 0) {
                    if (!app.fast || SDL_GetAudioStreamQueued(app.audio) < target * 2) {
                        SDL_PutAudioStreamData(app.audio, abuf, int(n * 4));
                        app.audio_fed = true;
                    }
                }
                int q = SDL_GetAudioStreamQueued(app.audio);
                if (fill && app.audio_fed && !app.fast && q < target) {
                    // The gap is there anyway: make it one, not a string of them.
                    static const std::vector<u8> silence(8 * kFrameBytes, 0);
                    SDL_PutAudioStreamData(app.audio, silence.data(), target - q);
                    q = SDL_GetAudioStreamQueued(app.audio);
                }
                const float err = std::clamp(float(q - target) / float(target), -1.0f, 1.0f);
                if (!app.fast && std::fabs(err) < 0.6f)
                    app.audio_drift = std::clamp(app.audio_drift + err * 0.00002f, -0.006f, 0.006f);
                SDL_SetAudioStreamFrequencyRatio(app.audio, 1.0f + std::clamp(err * 0.01f + app.audio_drift, -0.01f, 0.01f));
                if (perf_audio) {
                    static int qmin = 1 << 30, frames = 0;
                    qmin = std::min(qmin, q0);
                    if (++frames == 60) {
                        std::fprintf(stderr, "audio: before-push min %d B  target %d frames  drift %+.3f%%  dry %d\n", qmin,
                                     app.audio_target_frames, app.audio_drift * 100.0f, app.audio_underruns);
                        qmin = 1 << 30;
                        frames = 0;
                    }
                }
            } else {
                while (s.scsp.pull_audio(abuf, 2048)) {}
            }

            // Vibration on a hit or a lost life (Rayman's own counters)
            if (s.cheats.active && s.msh2.enabled) {
                const int hp = s8(s.bus.read8(Cheats::kHitPoints)), lives = s16(s.bus.read16(Cheats::kLives));
                if (app.last_lives >= 0 && lives == app.last_lives - 1) {
                    app.rumble(2);
                    app.count_death();
                }
                else if (app.last_hp > 0 && hp == app.last_hp - 1) app.rumble(1);
                app.last_hp = hp;
                app.last_lives = lives;
            }

            // Rewind steps and run-ahead both start from a state of this frame
            const bool rewind_step = app.cfg.rewind && ++app.rewind_tick >= kRewindEvery;
            const int ahead = (app.fast || app.saver_on) ? 0 : std::clamp(app.cfg.run_ahead, 0, 1);
            if ((rewind_step || ahead > 0) && s.msh2.enabled) {
                app.scratch_state = s.save_state();
                if (ahead > 0) {
                    // Run-ahead: show the picture of a frame or two later, made with the
                    // input of now, then go back. The game reacts that much sooner.
                    // The cheats go back too: a state load forgets how they were
                    // tracking Rayman (the helicopter speed measures his last move).
                    const Cheats cheats_now = s.cheats;
                    for (int i = 0; i < ahead; i++) {
                        s.run_frame();
                        while (s.scsp.pull_audio(abuf, 2048)) {}
                    }
                    const int fw = s.vdp2.frame_w, fh = s.vdp2.frame_h;
                    app.scratch_frame.assign(s.vdp2.frame.begin(), s.vdp2.frame.begin() + size_t(fh) * Vdp2::kMaxW);
                    std::string err;
                    s.load_state(app.scratch_state, err, false);
                    s.cheats = cheats_now;
                    std::copy(app.scratch_frame.begin(), app.scratch_frame.end(), s.vdp2.frame.begin());
                    s.vdp2.frame_w = fw;
                    s.vdp2.frame_h = fh;
                }
                if (rewind_step) {
                    app.rewind_tick = 0;
                    app.rewind.max_steps = size_t(std::max(app.cfg.rewind_seconds, 5) * 60 / kRewindEvery);
#if defined(__ANDROID__)
                    app.rewind.budget = size_t(256) << 20;
#else
                    app.rewind.budget = size_t(512) << 20;
#endif
                    app.rewind.push(app.scratch_state);
                }
            }

            // Resume point every few minutes, in case the app is killed or crashes
            if (app.cfg.auto_state && app.session_frames % kAutosaveFrames == 0 && s.msh2.enabled) app.save_state_slot(0, true);
        }

        if (frame_log && app.booted)  // TM_FRAME_LOG: emulated frame and Rayman's position, each loop
            std::fprintf(stderr, "frame: loop %d frame %llu x %d y %d rewind %zu steps %.1f MB%s\n", loop_no,
                         (unsigned long long)s.frame_count, int(s16(s.bus.read16(Cheats::kRayX))), int(s16(s.bus.read16(Cheats::kRayY))),
                         app.rewind.steps(), app.rewind.bytes() / 1048576.0, app.rewinding ? " rewinding" : "");
        const Uint64 emu_t1 = SDL_GetTicksNS();
        // Video: game frame (frozen while the menu is open), then the UI on top.
        // Skipped on the frames the power saver does not draw.
        const bool draw_now = !skipped_pic;
        if (draw_now) {
        SDL_SetRenderDrawColor(app.ren, 0, 0, 0, 255);
        SDL_RenderClear(app.ren);
        if (app.touch_ui) app.layout_touch();
        if (app.booted) app.draw_game();
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        app.touch_menu.frame(ImGui::GetIO().DeltaTime);  // finger and wheel scrolling
        if (scroll_log) TouchMenu::log_scroll(loop_no);
        app.ui_frame();
        if (app.mini_tap) {
            app.mini_tap = false;
            hotkey(app, ACT_MAP);
        }
        ImGui::Render();
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), app.ren);
        }
        loop_no++;
        if (shot_pattern && ("," + shot_at + ",").find("," + std::to_string(loop_no) + ",") != std::string::npos) {
            if (SDL_Surface* sf = SDL_RenderReadPixels(app.ren, nullptr)) {
                char path[1024];
                std::snprintf(path, sizeof(path), shot_pattern, loop_no);
                SDL_SaveBMP(sf, path);
                SDL_DestroySurface(sf);
            }
        }
        if (loop_no == menu_at) { set_menu(app, true); app.page = std::clamp(env_int("TM_UI_PAGE", 0), 0, PAGE_COUNT - 1); }
        if (loop_no == env_int("TM_UI_RESET_AT", -1)) app.req_boot = true;
        if (loop_no == env_int("TM_UI_EDIT_AT", -1)) { app.touch_edit = true; app.touch.edit_begin(app.cfg); }
        if (loop_no == exit_at) app.running = false;
        const Uint64 draw_t1 = SDL_GetTicksNS();
        if (draw_now) SDL_RenderPresent(app.ren);

        // Run-ahead runs each frame about two and a half times. On a device that cannot
        // do that in time the game would run slow: when most frames of the last four
        // seconds took longer than a frame to emulate and draw, turn it off and say so.
        {
            static int ra_loops = 0, ra_slow = 0;
            if (emulate && !app.fast && !app.rewinding && !app.saver_on && app.cfg.run_ahead > 0 && app.session_frames > 180) {
                ra_loops++;
                if (draw_t1 - frame_t0 > kFrameNs * 92 / 100) ra_slow++;
                if (ra_loops >= 240) {
                    if (ra_slow * 2 >= ra_loops || std::getenv("TM_RUNAHEAD_SLOW")) {
                        app.cfg.run_ahead = 0;
                        app.cfg.save(app.cfg_path);
                        app.show_toast("Run-ahead turned off: this device is too slow for it", 4.0);
                    }
                    ra_loops = ra_slow = 0;
                }
            } else {
                ra_loops = ra_slow = 0;
            }
        }
        // Frame skip: measured on plain play only (not fast forward, rewinding or menus)
        if (emulate && !app.fast && !app.rewinding && app.session_frames > 180)
            app.update_frame_skip(double(draw_t1 - frame_t0), !skipped_pic);

        // Pacing and statistics
        Uint64 now = SDL_GetTicksNS();
        if (perf) {  // TM_UI_PERF: per-second timing breakdown on stderr
            static double emu_sum = 0, draw_sum = 0, pres_sum = 0, emu_max = 0, loop_max = 0;
            static int n = 0, over = 0;
            static Uint64 last_loop = now, t0 = now;
            const double e = (emu_t1 - frame_t0) / 1e6, d = (draw_t1 - emu_t1) / 1e6, p = (now - draw_t1) / 1e6, l = (now - last_loop) / 1e6;
            emu_sum += e; draw_sum += d; pres_sum += p; emu_max = std::max(emu_max, e); loop_max = std::max(loop_max, l);
            if (l > 20.0) over++;
            last_loop = now;
            if (++n, now - t0 >= 1000000000ull) {
                std::fprintf(stderr, "perf: %d loops  emu %.2f (max %.2f)  draw %.2f  present %.2f ms  loop max %.1f ms  >20ms: %d\n", n,
                             emu_sum / n, emu_max, draw_sum / n, pres_sum / n, loop_max, over);
                emu_sum = draw_sum = pres_sum = emu_max = loop_max = 0;
                n = over = 0;
                t0 = now;
            }
        }
        if (emulate) {
            app.play_seconds += double(now - frame_t0) / 1e9;  // refined below with the sleep
            fps_frames++;
        }
        if (now - fps_t0 >= 1000000000ull) {
            app.fps = fps_frames * 1e9 / double(now - fps_t0);
            std::string t = title;
            if (app.booted) t += "  -  " + std::to_string(int(app.fps + 0.5)) + " fps";
            SDL_SetWindowTitle(app.win, t.c_str());
            fps_t0 = now;
            fps_frames = 0;
        }
        if (!(app.fast && emulate)) {
            next += kFrameNs;
            if (now < next) SDL_DelayPrecise(next - now);
            else if (now - next > kFrameNs * 4) next = now;
        } else {
            next = SDL_GetTicksNS();
        }
        if (emulate) app.play_seconds += double(SDL_GetTicksNS() - now) / 1e9;
    }

    app.end_session();
    app.cfg.save(app.cfg_path);
    if (app.pad) SDL_CloseGamepad(app.pad);
    if (app.audio) SDL_DestroyAudioStream(app.audio);
    app.destroy_renderer();
    app.ui_shutdown();
    SDL_DestroyWindow(app.win);
    SDL_Quit();
    return 0;
}

}  // namespace thunder
