// ThunderMan - SDL3 frontend: window, input, audio, pacing
#include <algorithm>
#include "core/saturn.h"
#include "frontend/frontend.h"
#include <SDL3/SDL.h>
#include <atomic>
#include <string>

namespace thunder {

namespace {

struct KeyMap { SDL_Scancode key; u16 button; };
const KeyMap kKeys[] = {
    {SDL_SCANCODE_UP, PAD_UP},       {SDL_SCANCODE_DOWN, PAD_DOWN},
    {SDL_SCANCODE_LEFT, PAD_LEFT},   {SDL_SCANCODE_RIGHT, PAD_RIGHT},
    {SDL_SCANCODE_RETURN, PAD_START},
    {SDL_SCANCODE_Z, PAD_A},         {SDL_SCANCODE_X, PAD_B},  {SDL_SCANCODE_C, PAD_C},
    {SDL_SCANCODE_A, PAD_X},         {SDL_SCANCODE_S, PAD_Y},  {SDL_SCANCODE_D, PAD_Z},
    {SDL_SCANCODE_Q, PAD_L},         {SDL_SCANCODE_W, PAD_R},
};

struct PadMap { SDL_GamepadButton b; u16 button; };
const PadMap kPad[] = {
    {SDL_GAMEPAD_BUTTON_DPAD_UP, PAD_UP},     {SDL_GAMEPAD_BUTTON_DPAD_DOWN, PAD_DOWN},
    {SDL_GAMEPAD_BUTTON_DPAD_LEFT, PAD_LEFT}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PAD_RIGHT},
    {SDL_GAMEPAD_BUTTON_START, PAD_START},
    {SDL_GAMEPAD_BUTTON_SOUTH, PAD_A},        {SDL_GAMEPAD_BUTTON_EAST, PAD_B},
    {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_C},
    {SDL_GAMEPAD_BUTTON_WEST, PAD_X},         {SDL_GAMEPAD_BUTTON_NORTH, PAD_Y},
    {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PAD_Z},
};

u16 read_input(SDL_Gamepad* pad) {
    u16 b = 0;
    const bool* ks = SDL_GetKeyboardState(nullptr);
    for (auto& k : kKeys)
        if (ks[k.key]) b |= k.button;
    if (pad) {
        for (auto& p : kPad)
            if (SDL_GetGamepadButton(pad, p.b)) b |= p.button;
        const Sint16 lx = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
        const Sint16 ly = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
        if (lx < -12000) b |= PAD_LEFT;
        if (lx > 12000) b |= PAD_RIGHT;
        if (ly < -12000) b |= PAD_UP;
        if (ly > 12000) b |= PAD_DOWN;
        if (SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 8000) b |= PAD_L;
        if (SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 8000) b |= PAD_R;
    }
    // A Saturn pad cannot press opposite directions at once
    if ((b & (PAD_LEFT | PAD_RIGHT)) == (PAD_LEFT | PAD_RIGHT)) b &= ~(PAD_LEFT | PAD_RIGHT);
    if ((b & (PAD_UP | PAD_DOWN)) == (PAD_UP | PAD_DOWN)) b &= ~(PAD_UP | PAD_DOWN);
    return b;
}

}  // namespace

bool pick_disc_dialog(std::string& out) {
    if (!SDL_Init(SDL_INIT_VIDEO)) return false;
    struct State { std::atomic<int> done{0}; std::string path; } st;
    static const SDL_DialogFileFilter filters[] = {{"Saturn disc image (CUE)", "cue"}};
    SDL_ShowOpenFileDialog(
        [](void* ud, const char* const* list, int) {
            auto* s = static_cast<State*>(ud);
            if (list && list[0]) s->path = list[0];
            s->done = 1;
        },
        &st, nullptr, filters, 1, nullptr, false);
    while (!st.done) {
        SDL_Event e;
        SDL_WaitEventTimeout(&e, 50);
    }
    out = st.path;
    return !out.empty();
}

int run_sdl(Saturn& s, Options& opt) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    std::string title = std::string("ThunderMan ") + TM_VERSION;
    SDL_Window* win = SDL_CreateWindow(title.c_str(), 320 * opt.scale, 224 * opt.scale,
                                       SDL_WINDOW_RESIZABLE | (opt.fullscreen ? SDL_WINDOW_FULLSCREEN : 0));
    if (!win) { std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError()); return 1; }
    SDL_Renderer* ren = SDL_CreateRenderer(win, nullptr);
    if (!ren) { std::fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError()); return 1; }
    SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, Vdp2::kMaxW, Vdp2::kMaxH);
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);

    SDL_AudioSpec spec{SDL_AUDIO_S16, 2, 44100};
    SDL_AudioStream* audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (audio) SDL_ResumeAudioStreamDevice(audio);

    SDL_Gamepad* pad = nullptr;
    bool running = true, fast = false;
    const Uint64 frame_ns = 16683333;  // 59.94 Hz
    Uint64 next = SDL_GetTicksNS();
    Uint64 fps_t0 = next;
    int fps_frames = 0;
    static s16 abuf[2048 * 2];

    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
            case SDL_EVENT_QUIT: running = false; break;
            case SDL_EVENT_GAMEPAD_ADDED:
                if (!pad) pad = SDL_OpenGamepad(e.gdevice.which);
                break;
            case SDL_EVENT_GAMEPAD_REMOVED:
                if (pad && SDL_GetGamepadID(pad) == e.gdevice.which) { SDL_CloseGamepad(pad); pad = nullptr; }
                break;
            case SDL_EVENT_KEY_DOWN:
                if (e.key.scancode == SDL_SCANCODE_ESCAPE) running = false;
                if (e.key.scancode == SDL_SCANCODE_F11 ||
                    (e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT)))
                    SDL_SetWindowFullscreen(win, !(SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN));
                if (e.key.scancode == SDL_SCANCODE_TAB) fast = true;
                break;
            case SDL_EVENT_KEY_UP:
                if (e.key.scancode == SDL_SCANCODE_TAB) fast = false;
                break;
            }
        }

        s.smpc.pad[0] = read_input(pad);
        s.run_frame();
        if (!s.msh2.enabled) {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "ThunderMan",
                                     "The emulated CPU stopped (see the console log for details).", win);
            break;
        }

        // SCSP output (sound CPU + CD-DA mix). The emulator and the sound card
        // run on different clocks, so nudge the playback rate (+-0.5%) to keep
        // about four frames of audio queued: no drops, no underruns.
        if (audio) {
            constexpr int kTarget = 4 * 736 * 4;  // bytes
            size_t n;
            while ((n = s.scsp.pull_audio(abuf, 2048)) != 0) {
                if (!fast || SDL_GetAudioStreamQueued(audio) < kTarget * 2)
                    SDL_PutAudioStreamData(audio, abuf, int(n * 4));
            }
            const int q = SDL_GetAudioStreamQueued(audio);
            const float err = float(q - kTarget) / float(kTarget);
            SDL_SetAudioStreamFrequencyRatio(audio, 1.0f + std::clamp(err, -1.0f, 1.0f) * 0.005f);
        } else {
            while (s.scsp.pull_audio(abuf, 2048)) {}
        }

        // Video
        const int w = s.vdp2.frame_w, h = s.vdp2.frame_h;
        SDL_UpdateTexture(tex, nullptr, s.vdp2.frame.data(), Vdp2::kMaxW * 4);
        SDL_SetRenderLogicalPresentation(ren, w, h, SDL_LOGICAL_PRESENTATION_LETTERBOX);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        SDL_FRect src{0, 0, float(w), float(h)};
        SDL_RenderTexture(ren, tex, &src, nullptr);
        SDL_RenderPresent(ren);

        // Pacing
        fps_frames++;
        Uint64 now = SDL_GetTicksNS();
        if (now - fps_t0 >= 1000000000ull) {
            std::string t = title + "  -  " + std::to_string(int(fps_frames * 1e9 / double(now - fps_t0))) + " fps";
            SDL_SetWindowTitle(win, t.c_str());
            fps_t0 = now;
            fps_frames = 0;
        }
        if (!fast) {
            next += frame_ns;
            if (now < next) SDL_DelayPrecise(next - now);
            else if (now - next > frame_ns * 4) next = now;
        } else {
            next = SDL_GetTicksNS();
        }
    }
    if (pad) SDL_CloseGamepad(pad);
    if (audio) SDL_DestroyAudioStream(audio);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}

}  // namespace thunder
