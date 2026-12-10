// ThunderMan - machine wiring and scheduler
#include "core/saturn.h"
#include <algorithm>
#include <chrono>

namespace thunder {

// ---------------------------------------------------------------------------------
// Logging
static bool g_log[int(LogCat::Count)] = {};
static const char* kLogNames[] = {"core", "sh2", "bus", "scu", "smpc", "cd", "vdp1", "vdp2", "scsp", "hle"};

void log_set_enabled(LogCat c, bool on) { g_log[int(c)] = on; }
bool log_enabled(LogCat c) { return g_log[int(c)]; }
void log_msg(LogCat c, const char* fmt, ...) {
    std::fprintf(stderr, "[%s] ", kLogNames[int(c)]);
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
}

// ---------------------------------------------------------------------------------
Saturn::Saturn()
    : bios(0x80000), lwram(0x100000), hwram(0x100000), backup(0x8000),
      bus(*this), msh2(bus, "MSH2"), ssh2(bus, "SSH2"), scu(*this), smpc(*this), vdp1(*this),
      vdp2(*this), scsp(*this), cd(*this, disc), hle(*this) {
    bus.map_ram();
    auto trap = [this](Sh2& cpu, u16 op) { hle.trap(cpu, op); };
    msh2.hle_trap = trap;
    ssh2.hle_trap = trap;
    msh2.irl_ack = [this](int level) { scu.acknowledge(level); };
    ssh2.enabled = false;
}

bool Saturn::boot(const std::string& cue_path, std::string& err) {
    if (!disc.open_cue(cue_path, err)) return false;
    std::fill(lwram.begin(), lwram.end(), 0);
    std::fill(hwram.begin(), hwram.end(), 0);
    scu.reset();
    smpc.reset();
    vdp1.reset();
    vdp2.reset();
    scsp.reset();
    cd.reset();
    hle.install();
    if (!hle.boot(err)) return false;
    cheats.reset();
    cheats.active = game_id == "T-17701G";
    frame_count = 0;
    return true;
}

void Saturn::start_slave() {
    ssh2.reset(HleBios::stub_addr(0x0F0), 0x06001000);
    ssh2.vbr = 0x06000400;
    ssh2.enabled = true;
    TM_LOG(Core, "slave SH-2 started (entry %08X)", bus.read32(0x06000250));
}

void Saturn::run_frame() {
    using clk = std::chrono::steady_clock;
    const bool pf = profile;
    clk::time_point pt = pf ? clk::now() : clk::time_point{};
    auto lap = [&](int k) {
        if (!pf) return;
        const clk::time_point t = clk::now();
        prof_ns[k] += double(std::chrono::duration_cast<std::chrono::nanoseconds>(t - pt).count());
        pt = t;
    };
    const int vis_h = vdp2.height();
    const double line_seconds = 1.0 / (kFrameHz * kLinesPerFrame);
    for (int line = 0; line < kLinesPerFrame; line++) {
        vdp2.line = line;
        vdp2.hblank = false;
        if (line == 0) {
            vdp2.vblank = false;
            vdp2.odd = !vdp2.odd;
            vdp2.begin_frame();
            scu.on_vblank_out();
        }
        if (line == vis_h) {
            vdp2.vblank = true;
            lap(5);
            vdp1.frame_change();
            lap(4);
            scu.on_vblank_in();
        }

        // Active part of the line: interleave both CPUs in small slices
        constexpr int kSlice = 64;
        const int active = kCyclesPerLine - 300;
        lap(5);
        for (int c = 0; c < active; c += kSlice) {
            msh2.run(kSlice);
            lap(0);
            if (ssh2.enabled) ssh2.run(kSlice);
            lap(1);
        }
        if (line < vis_h && !vdp2.skip_render) vdp2.render_line(line);
        lap(2);

        vdp2.hblank = true;
        scu.on_hblank_in(line);
        lap(5);
        for (int c = 0; c < 300; c += kSlice) {
            msh2.run(kSlice);
            lap(0);
            if (ssh2.enabled) ssh2.run(kSlice);
            lap(1);
        }
        smpc.tick();
        cd.tick(line_seconds);
        audio_acc += Scsp::kSampleRate * line_seconds;
        const int samples = int(audio_acc);
        audio_acc -= samples;
        lap(5);
        scsp.run_samples(samples);
        lap(3);
    }
    cheats.apply(bus, smpc.pad[0]);
    frame_count++;
}

bool Saturn::set_picture_skip(int period, int next) {
    const u64 f = frame_count, p = u64(std::clamp(period, 1, 3)), n = u64(std::clamp(next, 1, 3));
    vdp2.skip_render = f % p != 0;
    vdp1.skip_manual = (f + 1) % p != 0;                       // shown next frame (a multiple of 6 draws anyway)
    vdp1.skip_at_change = (f + 2) % (f % 6 >= 4 ? n : p) != 0;  // shown two frames later
    return !vdp2.skip_render;
}

}  // namespace thunder
