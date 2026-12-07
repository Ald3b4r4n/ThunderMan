// ThunderMan - frontend interface
#pragma once
#include "core/common.h"
#include <string>
#include <vector>

namespace thunder {

struct Saturn;

struct Options {
    std::string cue;
    std::string save_dir = "saves";
    int headless_frames = -1;      // >= 0: run without a window for N frames
    std::string dump_frame;        // headless: write the last frame as PPM
    bool dump_regs = false;        // headless: print VDP1/VDP2 state at exit
    std::string input_script;      // BUTTON@from-to,... pad presses by frame (tests; the window too)
    std::string dump_at;           // headless: frame numbers to dump (dump_frame may hold %d)
    std::string dump_audio;        // headless: write the SCSP output to a WAV file
    double cd_speed = 1.0;
    int scale = 3;
    bool scale_set = false;        // --scale given
    bool fullscreen = false;
    bool play = false;             // --play: skip the launcher
    std::string base_dir;          // folder of the executable (UTF-8)
};

int run_sdl(Saturn& s, Options& opt);

// --input: "START@600-610,RIGHT@900-1200" -> pad bits held from frame to frame
struct ScriptedPress { u16 mask; int from, to; };
std::vector<ScriptedPress> parse_input_script(const std::string& spec);

std::string fmt_run_time(u32 frames);  // "1:23.4" from game frames

}  // namespace thunder
