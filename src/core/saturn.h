// ThunderMan - the whole machine and its scheduler
#pragma once
#include "core/backup.h"
#include "core/bus.h"
#include "core/cdblock.h"
#include "core/cheats.h"
#include "core/disc.h"
#include "core/hle_bios.h"
#include "core/scsp.h"
#include "core/scu.h"
#include "core/sh2.h"
#include "core/smpc.h"
#include "core/vdp1.h"
#include "core/vdp2.h"
#include <string>
#include <vector>

namespace thunder {

struct Saturn {
    Saturn();

    // Loads the disc, validates it is the supported game and performs the HLE boot.
    bool boot(const std::string& cue_path, std::string& err);
    // Runs one full video frame (263 NTSC lines).
    void run_frame();
    // Frame skip, for the next run_frame: 1 picture in `period` is drawn (frame F
    // when F % period == 0), and nothing that only skipped pictures would show.
    // Periods are 1, 2 or 3 and change at multiples of 6 frames, where every
    // period draws; `next` is the one that starts at the next multiple of 6
    // (needed two frames ahead: a sprite list shows two frames after it is drawn).
    // Returns whether this frame's picture is drawn.
    bool set_picture_skip(int period, int next);
    void start_slave();

    // Save states: the whole machine (CPUs, memories, video, sound, CD drive) as a
    // byte blob. The backup RAM file is not part of it, so in-game saves survive
    // loading an older state.
    std::vector<u8> save_state();
    // `keep_undo`: keep the current state to go back to if `data` turns out
    // damaged half way (off for the states rewind and run-ahead just made).
    bool load_state(const std::vector<u8>& data, std::string& err, bool keep_undo = true);
    static constexpr u32 kStateVersion = 1;

    // Memory
    std::vector<u8> bios;    // 512 KB, synthesized: HLE trap stubs only
    std::vector<u8> lwram;   // 1 MB low work RAM
    std::vector<u8> hwram;   // 1 MB high work RAM
    std::vector<u8> backup;  // 32 KB battery backup RAM (odd bytes on bus)

    Disc disc;
    Bus bus;
    Sh2 msh2;
    Sh2 ssh2;
    Scu scu;
    Smpc smpc;
    Vdp1 vdp1;
    Vdp2 vdp2;
    Scsp scsp;
    CdBlock cd;
    HleBios hle;
    BackupLib backup_lib;
    Cheats cheats;

    u64 frame_count = 0;
    // Development profiling (TM_PROF): nanoseconds spent per part since the last reset
    bool profile = false;
    double prof_ns[6]{};  // master SH-2, slave SH-2, VDP2 lines, SCSP, VDP1 frame change, other
    double audio_acc = 0.0;  // fractional SCSP samples owed
    std::string game_id;

    static constexpr int kLinesPerFrame = 263;
    static constexpr double kFrameHz = 59.94;  // NTSC field rate; the frontend paces at this
    static constexpr int kCyclesPerLine = 1820;  // ~28.6 MHz / (60 * 263)
};

}  // namespace thunder
