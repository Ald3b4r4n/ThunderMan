// ThunderMan - CD block (CS2) high-level emulation
//
// Implements the host command interface (HIRQ, CR1-CR4, data port) on top of the
// disc image: buffer partitions, filters, sector transfers, the built-in ISO9660
// file system commands, TOC/subcode queries and CD-DA playback.
#pragma once
#include "core/common.h"
#include <deque>
#include <memory>
#include <mutex>
#include <vector>

namespace thunder {

class StateIO;

struct Saturn;
class Disc;

class CdBlock {
public:
    enum : u16 {
        CMOK = 0x0001, DRDY = 0x0002, CSCT = 0x0004, BFUL = 0x0008, PEND = 0x0010, DCHG = 0x0020,
        ESEL = 0x0040, EHST = 0x0080, ECPY = 0x0100, EFLS = 0x0200, SCDQ = 0x0400,
    };
    enum : u8 { ST_BUSY = 0, ST_PAUSE = 1, ST_STANDBY = 2, ST_PLAY = 3, ST_SEEK = 4, ST_SCAN = 5,
                ST_OPEN = 6, ST_NODISC = 7, ST_ERROR = 9 };

    CdBlock(Saturn& s, Disc& d) : s_(s), disc_(d) {}
    void reset();
    void sync_state(StateIO& io);

    u16 read16(u32 a);
    u32 read32(u32 a);
    void write16(u32 a, u16 v);

    // Advances the drive by `seconds` of emulated time.
    void tick(double seconds);

    // Pulls CD-DA samples (interleaved stereo s16). Returns the number of frames written.
    size_t pull_cdda(s16* out, size_t frames);
    size_t cdda_queued() { std::lock_guard<std::mutex> lk(audio_mtx_); return cdda_.size() / 2; }

    // Start of the most recent read/play request (FAD), for the frontend's level tracker
    u32 last_play_start() const { return play_start_; }

    double speed_multiplier = 1.0;  // 1.0 = real 2x drive; higher = faster loading

    // Diagnostic counters
    u64 sectors_read = 0;
    u64 commands = 0;

private:
    struct Sector {
        u8 data[2352];
        u32 fad = 0;
        u8 fn = 0, cn = 0, sm = 0, ci = 0;
    };
    struct Filter {
        u32 fad = 0, range = 0;
        u8 mode = 0, chan = 0, smmask = 0, cimask = 0, fid = 0, smval = 0, cival = 0;
        u8 true_conn = 0, false_conn = 0xFF;
    };
    struct FileInfo { u32 lba = 0, size = 0; u8 attr = 0; };

    void execute();
    void report();
    void set_status_regs(u16 c1, u16 c2, u16 c3, u16 c4);
    u32 resolve_pos(u32 pos, bool is_end, u32 start);
    void start_play(u32 start_fad, u32 end_fad);
    void read_one_sector();
    void route_sector(std::unique_ptr<Sector> s);
    int free_blocks() const;
    void start_sector_transfer(int part, int offset, int count, bool del);
    void finish_transfer();
    void load_directory(u32 lba, u32 size);
    u32 sector_bytes(u32 len_code) const;

    Saturn& s_;
    Disc& disc_;

    u16 hirq_ = 0, hirq_mask_ = 0;
    u16 cr_[4]{};
    u16 cmd_[4]{};
    u8 status_ = ST_PAUSE;
    u32 cur_fad_ = 150;
    u32 play_start_ = 0, play_end_ = 0;
    bool playing_ = false;
    bool audio_ = false;
    u8 repeat_max_ = 0, repeat_cnt_ = 0;
    double read_accum_ = 0;
    double report_accum_ = 0;
    double subq_accum_ = 0;
    double since_cmd_ = 0;

    static constexpr int kMaxBlocks = 200;
    static constexpr int kFilters = 24;
    Filter filters_[kFilters];
    std::deque<std::unique_ptr<Sector>> parts_[kFilters];
    u8 cd_conn_ = 0;
    u8 last_dest_ = 0xFF;
    u32 get_len_ = 2048, put_len_ = 2048;
    u32 calc_size_ = 0;

    // Data transfer state
    enum class Xfer { None, Words, Sectors };
    Xfer xfer_ = Xfer::None;
    std::vector<u16> xbuf_;
    size_t xpos_ = 0;
    int xpart_ = 0, xoffset_ = 0, xcount_ = 0;
    bool xdelete_ = false;
    u32 last_xfer_words_ = 0;
    bool have_last_xfer_ = false;

    // File system
    std::vector<FileInfo> dir_;
    u32 dir_offset_ = 0;
    u32 dir_lba_ = 0, dir_size_ = 0;
    u32 auth_ = 4;

    // CD-DA ring buffer (stereo frames)
    std::mutex audio_mtx_;
    std::deque<s16> cdda_;
};

}  // namespace thunder
