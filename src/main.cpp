// ThunderMan - entry point
//
// ThunderMan runs the Sega Saturn release of Rayman natively on Windows. It contains
// no game code or data: everything is loaded at run time from the user's own disc
// image (CUE/BIN).
#include "core/path_util.h"
#include "core/saturn.h"
#include "frontend/frontend.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>

using namespace thunder;

static void usage() {
    std::fprintf(stderr,
        "ThunderMan %s\n"
        "usage: ThunderMan [disc.cue] [options]\n"
        "  --headless N        run N frames without a window and print statistics\n"
        "  --dump-frame F.ppm  (headless) write the final frame to a PPM image\n"
        "  --log a,b,...       enable logs: core,sh2,bus,scu,smpc,cd,vdp1,vdp2,scsp,hle\n"
        "  --cd-speed X        CD read speed multiplier (default 1 = real 2x drive)\n"
        "  --scale N           window scale (default 3)\n"
        "  --fullscreen        start in fullscreen\n"
        "  --saves DIR         directory for backup memory (default: saves)\n",
        TM_VERSION);
}

static std::string config_path() { return "thunderman.ini"; }

static std::string load_last_disc() {
    std::ifstream f(config_path());
    std::string line;
    while (std::getline(f, line))
        if (line.rfind("disc=", 0) == 0) return line.substr(5);
    return {};
}

static void save_last_disc(const std::string& cue) {
    std::ofstream f(config_path(), std::ios::trunc);
    f << "disc=" << cue << "\n";
}

static void write_ppm(const Saturn& s, const std::string& path) {
    std::ofstream f(u8_to_path(path), std::ios::binary);
    const int w = s.vdp2.frame_w, h = s.vdp2.frame_h;
    f << "P6\n" << w << " " << h << "\n255\n";
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            u32 p = s.vdp2.frame[size_t(y) * Vdp2::kMaxW + x];
            char rgb[3] = {char(p & 0xFF), char((p >> 8) & 0xFF), char((p >> 16) & 0xFF)};
            f.write(rgb, 3);
        }
}

static const struct { const char* name; LogCat cat; } kLogs[] = {
    {"core", LogCat::Core}, {"sh2", LogCat::Sh2}, {"bus", LogCat::Bus}, {"scu", LogCat::Scu},
    {"smpc", LogCat::Smpc}, {"cd", LogCat::Cd}, {"vdp1", LogCat::Vdp1}, {"vdp2", LogCat::Vdp2},
    {"scsp", LogCat::Scsp}, {"hle", LogCat::Hle},
};

int main(int argc, char** argv) {
    Options opt;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--headless") opt.headless_frames = std::atoi(next().c_str());
        else if (a == "--dump-regs") opt.dump_regs = true;
        else if (a == "--dump-frame") opt.dump_frame = next();
        else if (a == "--cd-speed") opt.cd_speed = std::atof(next().c_str());
        else if (a == "--scale") opt.scale = std::max(1, std::atoi(next().c_str()));
        else if (a == "--fullscreen") opt.fullscreen = true;
        else if (a == "--saves") opt.save_dir = next();
        else if (a == "--log") {
            std::string list = next();
            for (auto& l : kLogs)
                if (list.find(l.name) != std::string::npos) log_set_enabled(l.cat, true);
        } else if (a == "-h" || a == "--help") { usage(); return 0; }
        else if (!a.empty() && a[0] != '-') opt.cue = a;
        else { usage(); return 2; }
    }

    if (opt.cue.empty()) opt.cue = load_last_disc();
#if defined(TM_WITH_SDL)
    if (opt.cue.empty() && opt.headless_frames < 0 && !pick_disc_dialog(opt.cue)) {
        std::fprintf(stderr, "No disc selected.\n");
        return 1;
    }
#endif
    if (opt.cue.empty()) { usage(); return 2; }

    auto sat = std::make_unique<Saturn>();
    sat->cd.speed_multiplier = opt.cd_speed;
    sat->backup_lib.set_path(path_to_u8(u8_to_path(opt.save_dir) / "backup_internal.tmbk"));
    std::string err;
    if (!sat->boot(opt.cue, err)) {
        std::fprintf(stderr, "Boot failed: %s\n", err.c_str());
        return 1;
    }
    if (sat->game_id != "T-17701G") {
        std::fprintf(stderr, "Warning: disc '%s' is not Rayman (USA) T-17701G; it may not run.\n", sat->game_id.c_str());
    }
    save_last_disc(opt.cue);

    if (opt.headless_frames >= 0) {
        auto t0 = std::chrono::steady_clock::now();
        for (int f = 0; f < opt.headless_frames; f++) {
            sat->run_frame();
            if (!sat->msh2.enabled) { std::fprintf(stderr, "master CPU halted at frame %d\n", f); break; }
        }
        double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::fprintf(stderr,
            "frames=%llu time=%.2fs (%.1f fps) msh2 pc=%08X pr=%08X sr=%08X  ssh2 %s pc=%08X\n"
            "cd: commands=%llu sectors=%llu  vdp1 cmds=%llu  vdp2 display=%d %dx%d  unmapped=%llu\n",
            (unsigned long long)sat->frame_count, secs, sat->frame_count / std::max(secs, 1e-9),
            sat->msh2.pc, sat->msh2.pr, sat->msh2.sr, sat->ssh2.enabled ? "on" : "off", sat->ssh2.pc,
            (unsigned long long)sat->cd.commands, (unsigned long long)sat->cd.sectors_read,
            (unsigned long long)sat->vdp1.commands_drawn, sat->vdp2.display_on(), sat->vdp2.frame_w,
            sat->vdp2.frame_h, (unsigned long long)sat->bus.unmapped_accesses);
        if (opt.dump_regs) {
            const u16* r = sat->vdp2.raw_regs();
            for (int i = 0; i < 0x90; i++)
                std::fprintf(stderr, "%s%03X:%04X", (i % 8) ? " " : (i ? "\nvdp2 " : "vdp2 "), i * 2, r[i]);
            size_t nz = 0;
            const u8* fb = sat->vdp1.display_fb();
            for (size_t i = 0; i < 0x40000; i++) nz += fb[i] != 0;
            size_t cz = 0;
            for (size_t i = 0; i < 0x1000; i++) cz += sat->vdp2.cram()[i] != 0;
            size_t dz = 0;
            const u8* dfb = sat->vdp1.fb_raw(0) == fb ? sat->vdp1.fb_raw(1) : sat->vdp1.fb_raw(0);
            for (size_t i = 0; i < 0x40000; i++) dz += dfb[i] != 0;
            std::fprintf(stderr, "\nvdp1 display fb nonzero=%zu draw fb nonzero=%zu  cram nonzero=%zu  plotted=%llu clipped=%llu\nvdp1 cmds:",
                         nz, dz, cz, (unsigned long long)sat->vdp1.pixels_plotted, (unsigned long long)sat->vdp1.pixels_clipped);
            for (int i = 0; i < 16; i++) std::fprintf(stderr, " %X=%llu", i, (unsigned long long)sat->vdp1.cmd_counts[i]);
            std::fprintf(stderr, "\n");
        }
        if (!opt.dump_frame.empty()) write_ppm(*sat, opt.dump_frame);
        return 0;
    }
#if defined(TM_WITH_SDL)
    return run_sdl(*sat, opt);
#else
    std::fprintf(stderr, "Built without SDL; use --headless.\n");
    return 1;
#endif
}
