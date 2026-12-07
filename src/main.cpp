// ThunderMan - entry point
//
// ThunderMan runs the Sega Saturn release of Rayman natively on Windows. It contains
// no game code or data: everything is loaded at run time from the user's own disc
// image (CUE/BIN).
#include "core/path_util.h"
#include "core/saturn.h"
#include "core/smpc.h"
#include "frontend/frontend.h"
#include <algorithm>
#include <cstdlib>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <vector>

using namespace thunder;

static void usage() {
    std::fprintf(stderr,
        "ThunderMan %s\n"
        "usage: ThunderMan [disc.cue] [options]\n"
        "  --headless N        run N frames without a window and print statistics\n"
        "  --dump-frame F.ppm  (headless) write the final frame to a PPM image (may contain %%d)\n"
        "  --dump-at N,N,...   (headless) dump these frame numbers instead of the last one\n"
        "  --dump-regs         (headless) print VDP2 registers and VDP1 state at exit\n"
        "  --dump-audio F.wav  (headless) record the sound output\n"
        "  --input SPEC        (headless) scripted pad input, e.g. START@600-610,RIGHT@900-1200\n"
        "  --log a,b,...       enable logs: core,sh2,bus,scu,smpc,cd,vdp1,vdp2,scsp,hle\n"
        "  --cd-speed X        CD read speed multiplier (default 1 = real 2x drive)\n"
        "  --scale N           window scale (default 3)\n"
        "  --fullscreen        start in fullscreen\n"
        "  --play              skip the launcher and start the game at once\n"
        "  --saves DIR         directory for backup memory (default: saves)\n",
        TM_VERSION);
}

// Headless runs reuse the disc last chosen in the launcher (thunderman.ini).
static std::string load_last_disc(const std::string& base_dir) {
    for (auto p : {u8_to_path(base_dir) / "thunderman.ini", std::filesystem::path("thunderman.ini")}) {
        std::ifstream f(p);
        std::string line;
        while (std::getline(f, line))
            if (line.rfind("disc=", 0) == 0 && line.size() > 5) return line.substr(5);
    }
    return {};
}


struct ScriptedPress { u16 mask; int from, to; };

static std::vector<ScriptedPress> parse_input_script(const std::string& spec) {
    static const struct { const char* n; u16 m; } kNames[] = {
        {"START", PAD_START}, {"UP", PAD_UP}, {"DOWN", PAD_DOWN}, {"LEFT", PAD_LEFT}, {"RIGHT", PAD_RIGHT},
        {"A", PAD_A}, {"B", PAD_B}, {"C", PAD_C}, {"X", PAD_X}, {"Y", PAD_Y}, {"Z", PAD_Z}, {"L", PAD_L}, {"R", PAD_R}};
    std::vector<ScriptedPress> out;
    std::stringstream ss(spec);
    std::string item;
    while (std::getline(ss, item, ',')) {
        const size_t at = item.find('@');
        if (at == std::string::npos) continue;
        const std::string name = item.substr(0, at);
        u16 m = 0;
        for (auto& k : kNames) if (name == k.n) m = k.m;
        if (!m) { std::fprintf(stderr, "unknown button '%s' in --input\n", name.c_str()); continue; }
        const std::string range = item.substr(at + 1);
        const size_t dash = range.find('-');
        const int from = std::atoi(range.c_str());
        const int to = dash == std::string::npos ? from : std::atoi(range.c_str() + dash + 1);
        out.push_back({m, from, to});
    }
    return out;
}

static std::string frame_path(const std::string& pattern, int frame) {
    if (pattern.find("%d") == std::string::npos) return pattern;
    char buf[1024];
    std::snprintf(buf, sizeof(buf), pattern.c_str(), frame);
    return buf;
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
        else if (a == "--input") opt.input_script = next();
        else if (a == "--dump-at") opt.dump_at = next();
        else if (a == "--dump-audio") opt.dump_audio = next();
        else if (a == "--dump-frame") opt.dump_frame = next();
        else if (a == "--cd-speed") opt.cd_speed = std::atof(next().c_str());
        else if (a == "--scale") { opt.scale = std::max(1, std::atoi(next().c_str())); opt.scale_set = true; }
        else if (a == "--play") opt.play = true;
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

    {
        std::error_code ec;
        auto exe = std::filesystem::absolute(u8_to_path(argc > 0 ? argv[0] : "ThunderMan.exe"), ec);
        opt.base_dir = path_to_u8(exe.parent_path());
    }

    auto sat = std::make_unique<Saturn>();
#if defined(TM_WITH_SDL)
    // Windowed: the launcher picks the disc and boots it.
    if (opt.headless_frames < 0) return run_sdl(*sat, opt);
#endif

    if (opt.cue.empty()) opt.cue = load_last_disc(opt.base_dir);
    if (opt.cue.empty()) { usage(); return 2; }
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

    if (opt.headless_frames >= 0) {
        if (const char* c = std::getenv("TM_CHEATS")) {  // e.g. lives,health,jump
            const std::string cs = c;
            sat->cheats.infinite_lives = cs.find("lives") != std::string::npos;
            sat->cheats.infinite_health = cs.find("health") != std::string::npos;
            sat->cheats.super_jump = cs.find("jump") != std::string::npos;
        }
        auto t0 = std::chrono::steady_clock::now();
        const auto script = parse_input_script(opt.input_script);
        std::vector<s16> audio_rec;
        std::vector<int> dumps;
        {
            std::stringstream ds(opt.dump_at);
            std::string n;
            while (std::getline(ds, n, ',')) if (!n.empty()) dumps.push_back(std::atoi(n.c_str()));
        }
        for (int f = 0; f < opt.headless_frames; f++) {
            u16 pad = 0;
            for (auto& p : script) if (f >= p.from && f <= p.to) pad |= p.mask;
            sat->smpc.pad[0] = pad;
            sat->run_frame();
            {
                static s16 abuf[4096];
                size_t n;
                while ((n = sat->scsp.pull_audio(abuf, 2048)) != 0)
                    if (!opt.dump_audio.empty()) audio_rec.insert(audio_rec.end(), abuf, abuf + n * 2);
            }
            if (std::find(dumps.begin(), dumps.end(), f + 1) != dumps.end()) {
                if (!opt.dump_frame.empty()) write_ppm(*sat, frame_path(opt.dump_frame, f + 1));
                if (const char* wf = std::getenv("TM_DUMP_WRAM")) {  // high work RAM, for cheat research
                    std::vector<u8> ram(0x100000);
                    for (u32 i = 0; i < 0x100000; i++) ram[i] = sat->bus.read8(0x06000000 + i);
                    std::ofstream o(u8_to_path(frame_path(wf, f + 1)), std::ios::binary);
                    o.write(reinterpret_cast<const char*>(ram.data()), std::streamsize(ram.size()));
                }
            }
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
        std::fprintf(stderr, "scsp: samples=%llu cdda_frames=%llu cdda_underruns=%llu 68k_cycles=%llu dsp_steps=%d key_ons=%llu\n",
            (unsigned long long)sat->scsp.samples_generated, (unsigned long long)sat->scsp.cdda_frames,
            (unsigned long long)sat->scsp.cdda_underruns, (unsigned long long)sat->scsp.m68k_cycles, sat->scsp.dsp_program_steps(), (unsigned long long)sat->scsp.key_ons);
        if (!opt.dump_audio.empty()) {
            std::ofstream o(u8_to_path(opt.dump_audio), std::ios::binary);
            const u32 data = u32(audio_rec.size() * 2);
            auto le32 = [&](u32 v) { char b[4] = {char(v), char(v >> 8), char(v >> 16), char(v >> 24)}; o.write(b, 4); };
            auto le16 = [&](u16 v) { char b[2] = {char(v), char(v >> 8)}; o.write(b, 2); };
            o.write("RIFF", 4); le32(36 + data); o.write("WAVEfmt ", 8); le32(16); le16(1); le16(2);
            le32(Scsp::kSampleRate); le32(Scsp::kSampleRate * 4); le16(4); le16(16);
            o.write("data", 4); le32(data);
            o.write(reinterpret_cast<const char*>(audio_rec.data()), std::streamsize(data));  // host is little-endian
        }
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
            if (const char* sf = std::getenv("TM_DUMP_SOUND_RAM")) {
                std::ofstream o(sf, std::ios::binary);
                o.write(reinterpret_cast<const char*>(sat->scsp.ram()), 0x80000);
            }
            if (const char* vf = std::getenv("TM_DUMP_VDP2_VRAM")) {
                std::ofstream o(vf, std::ios::binary);
                o.write(reinterpret_cast<const char*>(sat->vdp2.vram()), 0x80000);
            }
            std::fprintf(stderr, "\n");
        }
        if (!opt.dump_frame.empty() && dumps.empty()) write_ppm(*sat, frame_path(opt.dump_frame, int(sat->frame_count)));
        return 0;
    }
    std::fprintf(stderr, "Built without SDL; use --headless.\n");
    return 1;
}
