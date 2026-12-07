// ThunderMan - frontend interface
#pragma once
#include <string>

namespace thunder {

struct Saturn;

struct Options {
    std::string cue;
    std::string save_dir = "saves";
    int headless_frames = -1;      // >= 0: run without a window for N frames
    std::string dump_frame;        // headless: write the last frame as PPM
    bool dump_regs = false;        // headless: print VDP1/VDP2 state at exit
    std::string input_script;      // headless: BUTTON@from-to,... pad presses by frame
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

}  // namespace thunder
