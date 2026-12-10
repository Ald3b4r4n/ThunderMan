// ThunderMan - entry point
//
// ThunderMan runs the Sega Saturn release of Rayman natively on Windows. It contains
// no game code or data: everything is loaded at run time from the user's own disc
// image (CUE/BIN).
#include "core/path_util.h"
#include "core/saturn.h"
#include "core/smpc.h"
#include "frontend/frontend.h"
#include "frontend/mapper.h"
#if defined(__ANDROID__)
#include <SDL3/SDL_main.h>  // SDL calls main() from its Java activity
#endif
#include <algorithm>
#include <cstdlib>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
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
        "  --input SPEC        scripted pad input (tests), e.g. START@600-610,RIGHT@900-1200\n"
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


std::vector<ScriptedPress> thunder::parse_input_script(const std::string& spec) {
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
            if (cs.find("jump150") != std::string::npos) sat->cheats.jump_pct = 150;
            if (cs.find("jump120") != std::string::npos) sat->cheats.jump_pct = 120;
            if (cs.find("jump300") != std::string::npos) sat->cheats.jump_pct = 300;
            sat->cheats.double_jump = cs.find("double") != std::string::npos;
            sat->cheats.all_powers = cs.find("powers") != std::string::npos;
            sat->cheats.infinite_heli = cs.find("heli") != std::string::npos;
            if (cs.find("heli100") != std::string::npos) sat->cheats.heli_pct = 100;
            if (cs.find("heli200") != std::string::npos) sat->cheats.heli_pct = 200;
            if (cs.find("heli300") != std::string::npos) sat->cheats.heli_pct = 300;
            sat->cheats.golden_fist = cs.find("gold") != std::string::npos;
            sat->cheats.follow_camera = cs.find("follow") != std::string::npos;
            sat->cheats.safe_spikes = cs.find("spikes") != std::string::npos;
            sat->cheats.walk_through = cs.find("walls") != std::string::npos;
            sat->cheats.god_mode = cs.find("god") != std::string::npos;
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
        // Research aid: TM_TRACE_READS=FROM,TO,FILE logs the work RAM addresses the master
        // CPU reads with byte/word/long loads during frames [FROM,TO], as "pc addr size".
        std::FILE* reads_out = nullptr;
        int reads_from = 0, reads_to = -1;
        if (const char* tr = std::getenv("TM_TRACE_READS")) {
            char path[1024] = {};
            if (std::sscanf(tr, "%d,%d,%1023s", &reads_from, &reads_to, path) == 3) reads_out = std::fopen(path, "w");
        }
        int cur_frame = 0;
        // TM_TRACE_WRITES=ADDR,FILE: every CPU store that touches ADDR (any size),
        // as "frame pc value-register-before".
        std::FILE* writes_out = nullptr;
        unsigned write_addr = 0;
        if (const char* tw = std::getenv("TM_TRACE_WRITES")) {
            char path[1024] = {};
            if (std::sscanf(tw, "%x,%1023s", &write_addr, path) == 2) writes_out = std::fopen(path, "w");
        }
        if (writes_out) {
            sat->msh2.trace = [&](Sh2& c, u32 pc, u16 op) {
                const int n = (op >> 8) & 0xF, m = (op >> 4) & 0xF;
                u32 addr = 0, val = 0;
                int size = 0;
                switch (op >> 12) {
                case 0x2:
                    if ((op & 0xF) <= 2) { addr = c.r[n]; size = 1 << (op & 3); val = c.r[m]; }                       // MOV.x Rm,@Rn
                    else if ((op & 0xF) >= 4 && (op & 0xF) <= 6) { size = 1 << ((op & 0xF) - 4); addr = c.r[n] - size; val = c.r[m]; }
                    break;
                case 0x1: addr = c.r[n] + (op & 0xF) * 4; size = 4; val = c.r[m]; break;                               // MOV.L Rm,@(d,Rn)
                case 0x8:
                    if (n == 0) { addr = c.r[m] + (op & 0xF); size = 1; val = c.r[0]; }                                // MOV.B R0,@(d,Rn)
                    else if (n == 1) { addr = c.r[m] + (op & 0xF) * 2; size = 2; val = c.r[0]; }                       // MOV.W R0,@(d,Rn)
                    break;
                case 0x0: if ((op & 0xF) >= 4 && (op & 0xF) <= 6) { size = 1 << ((op & 0xF) - 4); addr = c.r[0] + c.r[n]; val = c.r[m]; } break;
                case 0xC:
                    if (n <= 2) { size = 1 << n; addr = c.gbr + (op & 0xFF) * size; val = c.r[0]; }                      // MOV.x R0,@(d,GBR)
                    break;
                }
                addr &= 0x07FFFFFF;
                if (size && write_addr >= addr && write_addr < addr + u32(size))
                    std::fprintf(writes_out, "%d %08X %08X size=%d at=%08X pr=%08X\n", cur_frame, pc, val, size, addr, c.pr);
            };
        }
        if (reads_out) {
            sat->msh2.trace = [&](Sh2& c, u32 pc, u16 op) {
                if (cur_frame < reads_from || cur_frame > reads_to) return;
                const int n = (op >> 8) & 0xF, m = (op >> 4) & 0xF;
                u32 addr = 0;
                int size = 0;
                switch (op >> 12) {
                case 0x6: if ((op & 0xF) <= 2) { addr = c.r[m]; size = 1 << (op & 3); } break;      // MOV.x @Rm,Rn
                case 0x5: addr = c.r[m] + (op & 0xF) * 4; size = 4; break;                          // MOV.L @(d,Rm),Rn
                case 0x8:
                    if (n == 4) { addr = c.r[m] + (op & 0xF); size = 1; }                            // MOV.B @(d,Rm),R0
                    else if (n == 5) { addr = c.r[m] + (op & 0xF) * 2; size = 2; }                   // MOV.W @(d,Rm),R0
                    break;
                case 0x0: if ((op & 0xF) >= 0xC && (op & 0xF) <= 0xE) { addr = c.r[0] + c.r[m]; size = 1 << ((op & 0xF) - 0xC); } break;
                case 0xC:
                    if (n >= 4 && n <= 6) { size = 1 << (n - 4); addr = c.gbr + (op & 0xFF) * size; }  // MOV.x @(d,GBR),R0
                    else if (n == 0xC) { addr = c.gbr + c.r[0]; size = 1; }                          // TST.B #i,@(R0,GBR)
                    break;
                }
                addr &= 0x07FFFFFF;
                if (size && addr >= 0x06000000 && addr < 0x06100000) std::fprintf(reads_out, "%08X %08X %d\n", pc, addr, size);
            };
        }
        int first_frame = 0;
        if (const char* lp = std::getenv("TM_LOAD_STATE")) {  // start from a save state file
            std::ifstream in(u8_to_path(lp), std::ios::binary);
            std::vector<u8> blob((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            std::string e;
            if (!sat->load_state(blob, e)) { std::fprintf(stderr, "load state failed: %s\n", e.c_str()); return 1; }
            first_frame = int(sat->frame_count);
        }
        // Research aid: TM_SCAN=LO,HI,VALUE,BUTTON (needs TM_LOAD_STATE). For each byte
        // in [LO,HI) it pokes VALUE, then runs 24 frames with and without BUTTON held and
        // reports the addresses where pressing the button changes the picture.
        if (const char* sc = std::getenv("TM_SCAN")) {
            unsigned lo = 0, hi = 0, val = 0xFF, mask = PAD_A;
            std::sscanf(sc, "%x,%x,%x,%x", &lo, &hi, &val, &mask);
            const std::vector<u8> base = sat->save_state();
            auto run = [&](bool press, int poke) {
                std::string e;
                sat->load_state(base, e);
                for (int k = 0; k < 24; k++) {
                    if (poke >= 0) sat->bus.write8(u32(poke), u8(val));
                    sat->smpc.pad[0] = (press && k >= 1 && k < 7) ? u16(mask) : 0;
                    sat->run_frame();
                    while (sat->scsp.pull_audio(nullptr, 0)) {}
                }
                u64 h = 1469598103934665603ull;
                for (int y = 0; y < sat->vdp2.frame_h; y++)
                    for (int x = 0; x < sat->vdp2.frame_w; x++) h = (h ^ sat->vdp2.frame[size_t(y) * Vdp2::kMaxW + x]) * 1099511628211ull;
                return h;
            };
            // A hit changes what the button does, and nothing while the button is idle.
            const u64 p0 = run(true, -1), i0 = run(false, -1);
            for (unsigned a = lo; a < hi; a++) {
                const u64 p = run(true, int(a)), q = run(false, int(a));
                if (p != p0 && q == i0) std::fprintf(stderr, "scan: %08X reacts\n", a);
            }
            return 0;
        }
        // TM_MAP_DIR=folder: run the level mapper and write its PNG there (TM_MAP_LEVEL=JUN01
        // names the level when starting from a state taken inside it).
        std::unique_ptr<Mapper> mapper;
        if (const char* md = std::getenv("TM_MAP_DIR")) {
            mapper = std::make_unique<Mapper>();
            mapper->dir = md;
            if (const char* ml = std::getenv("TM_MAP_LEVEL")) { mapper->set_level(ml); mapper->in_level = true; }
        }
        sat->profile = std::getenv("TM_PROF") != nullptr;
        // TM_PC_HIST: most executed instructions of both CPUs (for idle-loop hunting)
        std::map<u32, u64> pc_hist[2];
        if (std::getenv("TM_PC_HIST")) {
            sat->msh2.trace = [&](Sh2&, u32 pc, u16) { pc_hist[0][pc]++; };
            sat->ssh2.trace = [&](Sh2&, u32 pc, u16) { pc_hist[1][pc]++; };
        }
        // From a save state, a frame count below the state's own frame counts from it.
        if (first_frame > 0 && opt.headless_frames < first_frame) opt.headless_frames += first_frame;
        for (int f = first_frame; f < opt.headless_frames; f++) {
            cur_frame = f + 1;
            u16 pad = 0;
            for (auto& p : script) if (f >= p.from && f <= p.to) pad |= p.mask;
            sat->smpc.pad[0] = pad;
            // TM_POKE: ADDR=BYTE,... written every frame (up to frame TM_POKE_UNTIL, if given)
            const char* pk = std::getenv("TM_POKE");
            if (const char* pu = std::getenv("TM_POKE_UNTIL"); pk && pu && f >= std::atoi(pu)) pk = nullptr;
            if (pk) {
                std::stringstream ps(pk);
                std::string item;
                while (std::getline(ps, item, ',')) {
                    unsigned addr = 0, val = 0;
                    if (std::sscanf(item.c_str(), "%x=%x", &addr, &val) == 2) sat->bus.write8(addr, u8(val));
                }
            }
            if (const char* fs = std::getenv("TM_FRAME_SKIP")) {  // the frontend's frame skip: "P", or "P,UNTIL,AFTER"
                int p = 1, until = 1 << 30, after = 1;                 // (period P, then AFTER from frame UNTIL)
                std::sscanf(fs, "%d,%d,%d", &p, &until, &after);
                const u64 block = sat->frame_count - sat->frame_count % 6;
                sat->set_picture_skip(block < u64(until) ? p : after, block + 6 < u64(until) ? p : after);
            }
            sat->run_frame();
            sat->set_picture_skip(1, 1);
            if (std::getenv("TM_RUN_AHEAD")) {  // the frontend's run-ahead: a frame ahead, then back
                const std::vector<u8> st = sat->save_state();
                const Cheats keep = sat->cheats;
                sat->run_frame();
                std::string err;
                sat->load_state(st, err, false);
                if (!std::getenv("TM_RUN_AHEAD_RESET")) sat->cheats = keep;
            }
            if (mapper) {
                const u64 v = mapper->map.version;
                mapper->frame(*sat, sat->frame_count);
                if (std::getenv("TM_MAP_DEBUG") && mapper->map.version != v)
                    std::fprintf(stderr, "mapcap %d cam=%d,%d ray=%d,%d scroll=%d,%d\n", f + 1, mapper->cam_x, mapper->cam_y,
                                 mapper->ray_x, mapper->ray_y, sat->vdp2.scroll_x(0), sat->vdp2.scroll_y(0));
            }
            {
                static s16 abuf[4096];
                size_t n;
                while ((n = sat->scsp.pull_audio(abuf, 2048)) != 0)
                    if (!opt.dump_audio.empty()) audio_rec.insert(audio_rec.end(), abuf, abuf + n * 2);
            }
            if (const char* w = std::getenv("TM_WATCH")) {  // ADDR:SIZE,... printed every frame
                std::string line = "watch " + std::to_string(f + 1);
                std::stringstream ws(w);
                std::string item;
                while (std::getline(ws, item, ',')) {
                    unsigned addr = 0, size = 1;
                    std::sscanf(item.c_str(), "%x:%u", &addr, &size);
                    const u32 v = size == 4 ? sat->bus.read32(addr) : size == 2 ? sat->bus.read16(addr) : sat->bus.read8(addr);
                    char buf[32];
                    std::snprintf(buf, sizeof(buf), " %X", v);
                    line += buf;
                }
                std::fprintf(stderr, "%s\n", line.c_str());
            }
            if (std::getenv("TM_TRACE_FILES")) {  // which disc file each CD read starts in
                static u32 last = 0;
                const u32 fad = sat->cd.last_play_start();
                if (fad != last) {
                    last = fad;
                    std::fprintf(stderr, "frame %d: cd read at %u %s\n", f + 1, fad, sat->disc.file_at(fad).c_str());
                }
            }
            if (const char* sp = std::getenv("TM_SAVE_STATE")) {  // FRAME:PATH
                const char* colon = std::strchr(sp, ':');
                if (colon && std::atoi(sp) == f + 1) {
                    const std::vector<u8> blob = sat->save_state();
                    std::ofstream o(u8_to_path(colon + 1), std::ios::binary);
                    o.write(reinterpret_cast<const char*>(blob.data()), std::streamsize(blob.size()));
                }
            }
            if (std::find(dumps.begin(), dumps.end(), f + 1) != dumps.end()) {
                if (!opt.dump_frame.empty()) write_ppm(*sat, frame_path(opt.dump_frame, f + 1));
                if (const char* wf = std::getenv("TM_DUMP_WRAM")) {  // high work RAM, for cheat research
                    std::vector<u8> ram(0x100000);
                    const u32 base = std::getenv("TM_DUMP_LOW") ? 0x00200000 : 0x06000000;  // low or high work RAM
                    for (u32 i = 0; i < 0x100000; i++) ram[i] = sat->bus.read8(base + i);
                    std::ofstream o(u8_to_path(frame_path(wf, f + 1)), std::ios::binary);
                    o.write(reinterpret_cast<const char*>(ram.data()), std::streamsize(ram.size()));
                }
            }
            if (!sat->msh2.enabled) { std::fprintf(stderr, "master CPU halted at frame %d\n", f); break; }
            // Save state self-test: TM_STATE_TEST=A,B saves at frame A, runs to B, loads
            // the state, runs to B again and checks the machine ended up identical.
            if (const char* st = std::getenv("TM_STATE_TEST")) {
                static int a = -1, b = -1, pass = 0;
                static std::vector<u8> at_a, at_b;
                if (a < 0) std::sscanf(st, "%d,%d", &a, &b);
                if (f + 1 == a && pass == 0) {
                    at_a = sat->save_state();
                    std::fprintf(stderr, "state test: saved %zu bytes at frame %d\n", at_a.size(), a);
                } else if (f + 1 == b && pass == 0) {
                    at_b = sat->save_state();
                    std::string e;
                    if (!sat->load_state(at_a, e)) { std::fprintf(stderr, "state test: load failed: %s\n", e.c_str()); return 1; }
                    pass = 1;
                    f = a - 1;
                } else if (f + 1 == b && pass == 1) {
                    std::vector<u8> again = sat->save_state();
                    size_t diff = 0;
                    while (diff < std::min(again.size(), at_b.size()) && again[diff] == at_b[diff]) diff++;
                    if (again.size() == at_b.size() && diff == again.size())
                        std::fprintf(stderr, "state test: OK (frame %d identical after reload)\n", b);
                    else
                        std::fprintf(stderr, "state test: MISMATCH at byte %zu of %zu\n", diff, at_b.size());
                    pass = 2;
                }
            }
        }
        if (reads_out) std::fclose(reads_out);
        for (int c = 0; c < 2; c++) {
            if (pc_hist[c].empty()) continue;
            std::vector<std::pair<u64, u32>> v;
            u64 total = 0;
            for (auto& [pc, n] : pc_hist[c]) { v.push_back({n, pc}); total += n; }
            std::sort(v.rbegin(), v.rend());
            std::fprintf(stderr, "pc hist %s: %llu instructions\n", c ? "slave" : "master", (unsigned long long)total);
            for (size_t i = 0; i < v.size() && i < 16; i++)
                std::fprintf(stderr, "  %08X %5.1f%%\n", v[i].second, 100.0 * double(v[i].first) / double(total));
        }
        if (sat->profile) {
            const char* names[6] = {"master SH-2", "slave SH-2", "VDP2 lines", "SCSP+68k", "VDP1 draw", "other"};
            double total = 0;
            for (double v : sat->prof_ns) total += v;
            for (int i = 0; i < 6; i++)
                std::fprintf(stderr, "prof: %-12s %7.2f ms/frame  %5.1f%%\n", names[i], sat->prof_ns[i] / 1e6 / std::max(1, opt.headless_frames - first_frame),
                             100.0 * sat->prof_ns[i] / std::max(total, 1.0));
        }
        if (writes_out) std::fclose(writes_out);
        if (mapper) {
            mapper->flush();
            std::fprintf(stderr, "map: level=%s in_level=%d cam=%d,%d ray=%d,%d size=%dx%d\n", mapper->level.c_str(),
                         int(mapper->in_level), mapper->cam_x, mapper->cam_y, mapper->ray_x, mapper->ray_y, mapper->map.x1,
                         mapper->map.y1);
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
        if (const char* lp = std::getenv("TM_DUMP_LAYERS")) {  // research aid: NBG0-3 alone, as PPM files
            std::vector<u32> px;
            for (int n = 0; n < 4; n++) {
                sat->vdp2.render_layer(n, px);
                std::ofstream f(u8_to_path(std::string(lp) + std::to_string(n) + ".ppm"), std::ios::binary);
                const int w = sat->vdp2.frame_w, h = sat->vdp2.frame_h;
                f << "P6\n" << w << " " << h << "\n255\n";
                for (u32 p : px) { char rgb[3] = {char(p & 0xFF), char((p >> 8) & 0xFF), char((p >> 16) & 0xFF)}; f.write(rgb, 3); }
            }
        }
        if (!opt.dump_frame.empty() && dumps.empty()) write_ppm(*sat, frame_path(opt.dump_frame, int(sat->frame_count)));
        return 0;
    }
    std::fprintf(stderr, "Built without SDL; use --headless.\n");
    return 1;
}
