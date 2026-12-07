// ThunderMan - CD block (CS2) high-level emulation
#include "core/cdblock.h"
#include "core/disc.h"
#include "core/saturn.h"
#include <algorithm>

namespace thunder {

static u8 to_bcd(u32 v) { return u8(((v / 10) << 4) | (v % 10)); }

void CdBlock::reset() {
    hirq_ = CMOK | PEND | ESEL | EHST | ECPY | EFLS | SCDQ;
    hirq_mask_ = 0;
    status_ = disc_.is_open() ? ST_PAUSE : ST_NODISC;
    cur_fad_ = 150;
    playing_ = false;
    for (int i = 0; i < kFilters; i++) {
        filters_[i] = Filter{};
        filters_[i].true_conn = u8(i);
        parts_[i].clear();
    }
    cd_conn_ = 0;
    get_len_ = put_len_ = 2048;
    xfer_ = Xfer::None;
    dir_.clear();
    // The BIOS leaves the "CDBLOCK" signature... but games only see the post-boot state.
    report();
}

int CdBlock::free_blocks() const {
    size_t used = 0;
    for (auto& p : parts_) used += p.size();
    return kMaxBlocks - int(used);
}

u32 CdBlock::sector_bytes(u32 len) const { return len; }

void CdBlock::set_status_regs(u16 c1, u16 c2, u16 c3, u16 c4) {
    cr_[0] = c1; cr_[1] = c2; cr_[2] = c3; cr_[3] = c4;
}

void CdBlock::report() {
    const DiscTrack* t = disc_.track_at(cur_fad_);
    u8 track = t ? u8(t->number) : 0xFF;
    u8 ctrladr = t ? (t->audio ? 0x01 : 0x41) : 0xFF;
    u8 st = u8(status_ | (xfer_ != Xfer::None ? 0x40 : 0));
    set_status_regs(u16((st << 8) | (repeat_cnt_ & 0xF)), u16((ctrladr << 8) | track),
                    u16((1 << 8) | ((cur_fad_ >> 16) & 0xFF)), u16(cur_fad_));
}

// ---------------------------------------------------------------------------------
u16 CdBlock::read16(u32 a) {
    a &= 0xFFFFF;
    if ((a & 0x78000) == 0x18000) {  // data port: 0x25818000 and its 0x25898000 mirror
        if (xfer_ == Xfer::None || xpos_ >= xbuf_.size()) {
            TM_LOG(Cd, "data port read with no transfer");
            return 0;
        }
        u16 v = xbuf_[xpos_++];
        return v;
    }
    switch (a & 0x3F) {
    case 0x08: return hirq_;
    case 0x0C: return hirq_mask_;
    case 0x18: return cr_[0];
    case 0x1C: return cr_[1];
    case 0x20: return cr_[2];
    case 0x24: return cr_[3];
    }
    TM_LOG(Cd, "CS2 read16 %05X", a);
    return 0;
}

u32 CdBlock::read32(u32 a) {
    u32 hi = read16(a);
    u32 lo = read16(a);  // the data port advances on each half
    if ((a & 0x78000) != 0x18000) lo = read16(a + 2);
    return (hi << 16) | lo;
}

void CdBlock::write16(u32 a, u16 v) {
    a &= 0xFFFFF;
    switch (a & 0x3F) {
    case 0x08: hirq_ &= v; return;
    case 0x0C: hirq_mask_ = v; return;
    case 0x18: cmd_[0] = v; return;
    case 0x1C: cmd_[1] = v; return;
    case 0x20: cmd_[2] = v; return;
    case 0x24: cmd_[3] = v; execute(); return;
    }
    TM_LOG(Cd, "CS2 write16 %05X = %04X", a, v);
}

// ---------------------------------------------------------------------------------
u32 CdBlock::resolve_pos(u32 pos, bool is_end, u32 start) {
    if (pos == 0xFFFFFF) return is_end ? play_end_ : cur_fad_;
    if (pos & 0x800000) {
        u32 v = pos & 0x0FFFFF;
        return is_end ? start + v : v;
    }
    int track = (pos >> 8) & 0xFF;
    const auto& tr = disc_.tracks();
    if (is_end) {
        if (pos == 0 || track == 0 || track > int(tr.size())) return disc_.leadout_fad();
        const DiscTrack& t = tr[track - 1];
        return t.file_fad + t.length;
    }
    if (track == 0 || track > int(tr.size())) return cur_fad_;
    return tr[track - 1].start_fad;
}

void CdBlock::start_play(u32 start_fad, u32 end_fad) {
    play_start_ = start_fad;
    play_end_ = end_fad;
    cur_fad_ = start_fad;
    playing_ = true;
    const DiscTrack* t = disc_.track_at(start_fad);
    audio_ = t && t->audio;
    status_ = ST_PLAY;
    repeat_cnt_ = 0;
    read_accum_ = 0;
    TM_LOG(Cd, "play %s FAD %u..%u", audio_ ? "CDDA" : "data", start_fad, end_fad);
}

void CdBlock::route_sector(std::unique_ptr<Sector> sec) {
    u8 f = cd_conn_;
    for (int hop = 0; hop < kFilters && f != 0xFF && f < kFilters; hop++) {
        const Filter& fl = filters_[f];
        bool pass = true;
        if (fl.mode & 0x40) pass = sec->fad >= fl.fad && sec->fad < fl.fad + fl.range;
        if (pass && (fl.mode & 0x01)) pass = sec->fn == fl.fid;
        if (pass && (fl.mode & 0x02)) pass = sec->cn == fl.chan;
        if (pass && (fl.mode & 0x04)) pass = (sec->sm & fl.smmask) == fl.smval;
        if (pass && (fl.mode & 0x08)) pass = (sec->ci & fl.cimask) == fl.cival;
        if (fl.mode & 0x10) pass = !pass;
        if (pass) {
            if (fl.true_conn == 0xFF || fl.true_conn >= kFilters) return;
            parts_[fl.true_conn].push_back(std::move(sec));
            last_dest_ = fl.true_conn;
            hirq_ |= CSCT;
            return;
        }
        f = fl.false_conn;
    }
}

void CdBlock::read_one_sector() {
    if (audio_) {
        u8 raw[2352];
        if (disc_.read_raw(cur_fad_, raw)) {
            std::lock_guard<std::mutex> lk(audio_mtx_);
            const s16* smp = reinterpret_cast<const s16*>(raw);
            if (cdda_.size() < 44100 * 2)
                cdda_.insert(cdda_.end(), smp, smp + 1176);
        }
    } else {
        if (free_blocks() <= 0) { hirq_ |= BFUL; return; }
        auto sec = std::make_unique<Sector>();
        if (!disc_.read_raw(cur_fad_, sec->data)) {
            status_ = ST_ERROR;
            playing_ = false;
            return;
        }
        sec->fad = cur_fad_;
        route_sector(std::move(sec));
        sectors_read++;
    }
    cur_fad_++;
    if (cur_fad_ >= play_end_) {
        if (repeat_cnt_ < repeat_max_ || repeat_max_ == 0xF) {
            if (repeat_max_ != 0xF) repeat_cnt_++;
            cur_fad_ = play_start_;
            return;
        }
        playing_ = false;
        status_ = ST_PAUSE;
        hirq_ |= PEND | EFLS;
        TM_LOG(Cd, "play end at FAD %u", cur_fad_);
    }
}

void CdBlock::tick(double seconds) {
    since_cmd_ += seconds;
    if (playing_) {
        double rate = audio_ ? 75.0 : 150.0 * 2.0 * speed_multiplier;
        read_accum_ += seconds * rate;
        while (read_accum_ >= 1.0 && playing_) {
            read_accum_ -= 1.0;
            if (!audio_ && free_blocks() <= 0) { hirq_ |= BFUL; read_accum_ = 0; break; }
            read_one_sector();
        }
    }
    // The drive refreshes subcode Q at the sector rate whenever a disc is
    // spinning (play, pause or seek), independent of host commands.
    subq_accum_ += seconds;
    if (subq_accum_ >= 1.0 / 75.0) {
        subq_accum_ = 0;
        if (status_ != ST_NODISC && status_ != ST_OPEN && status_ != ST_BUSY) hirq_ |= SCDQ;
    }
    // Periodic status report in CR1-4, only while the host is not talking to us.
    report_accum_ += seconds;
    if (report_accum_ >= 1.0 / 60.0) {
        report_accum_ = 0;
        if (since_cmd_ > 0.05 && xfer_ == Xfer::None) {
            report();
            cr_[0] |= 0x2000;  // PERI: periodic response
        }
    }
}

size_t CdBlock::pull_cdda(s16* out, size_t frames) {
    std::lock_guard<std::mutex> lk(audio_mtx_);
    size_t n = std::min(frames, cdda_.size() / 2);
    for (size_t i = 0; i < n * 2; i++) {
        out[i] = cdda_.front();
        cdda_.pop_front();
    }
    return n;
}

// ---------------------------------------------------------------------------------
void CdBlock::start_sector_transfer(int part, int offset, int count, bool del) {
    auto& p = parts_[part];
    if (offset == 0xFFFF) offset = int(p.size()) - 1;
    if (count == 0xFFFF) count = int(p.size()) - offset;
    if (offset < 0 || offset + count > int(p.size()) || count <= 0) {
        xfer_ = Xfer::None;
        return;
    }
    xbuf_.clear();
    const u32 skip = get_len_ == 2048 ? 16 : get_len_ == 2336 ? 16 : get_len_ == 2340 ? 12 : 0;
    for (int i = 0; i < count; i++) {
        const u8* d = p[size_t(offset + i)]->data + skip;
        for (u32 k = 0; k < get_len_; k += 2) xbuf_.push_back(u16((d[k] << 8) | d[k + 1]));
    }
    xpos_ = 0;
    xfer_ = Xfer::Sectors;
    xpart_ = part;
    xoffset_ = offset;
    xcount_ = count;
    xdelete_ = del;
}

void CdBlock::finish_transfer() {
    last_xfer_words_ = u32(xpos_);
    have_last_xfer_ = xfer_ != Xfer::None;
    if (xfer_ == Xfer::Sectors && xdelete_) {
        auto& p = parts_[xpart_];
        p.erase(p.begin() + xoffset_, p.begin() + xoffset_ + xcount_);
        hirq_ &= ~BFUL;
    }
    if (xfer_ == Xfer::Sectors) hirq_ |= EHST;
    xfer_ = Xfer::None;
    xbuf_.clear();
    xpos_ = 0;
}

void CdBlock::load_directory(u32 lba, u32 size) {
    std::vector<IsoEntry> ents;
    dir_.clear();
    if (!disc_.list_dir(lba, size, ents)) return;
    for (auto& e : ents) dir_.push_back(FileInfo{e.lba, e.size, u8(e.dir ? 0x02 : 0x00)});
    dir_lba_ = lba;
    dir_size_ = size;
    dir_offset_ = 2;
}

// ---------------------------------------------------------------------------------
void CdBlock::execute() {
    commands++;
    since_cmd_ = 0;
    const u16 c1 = cmd_[0], c2 = cmd_[1], c3 = cmd_[2], c4 = cmd_[3];
    const u8 op = u8(c1 >> 8);
    const u16 st = u16(status_ << 8);
    TM_LOG(Cd, "cmd %02X  %04X %04X %04X %04X", op, c1, c2, c3, c4);

    switch (op) {
    case 0x00:  // Get status
        report();
        hirq_ |= CMOK;
        break;
    case 0x01:  // Get hardware info
        set_status_regs(st, 0x0201, 0x0000, 0x0400);
        hirq_ |= CMOK;
        break;
    case 0x02: {  // Get TOC
        xbuf_.clear();
        const auto& tr = disc_.tracks();
        auto push32 = [&](u32 v) { xbuf_.push_back(u16(v >> 16)); xbuf_.push_back(u16(v)); };
        for (int i = 0; i < 99; i++) {
            if (i < int(tr.size())) push32((u32(tr[i].audio ? 0x01 : 0x41) << 24) | tr[i].start_fad);
            else push32(0xFFFFFFFF);
        }
        u32 first_ca = tr.empty() ? 0 : (tr.front().audio ? 0x01 : 0x41);
        u32 last_ca = tr.empty() ? 0 : (tr.back().audio ? 0x01 : 0x41);
        push32((first_ca << 24) | (1u << 16));
        push32((last_ca << 24) | (u32(tr.size()) << 16));
        push32((last_ca << 24) | disc_.leadout_fad());
        xpos_ = 0;
        xfer_ = Xfer::Words;
        set_status_regs(st, 0xCC, 0, 0);
        hirq_ |= CMOK | DRDY;
        break;
    }
    case 0x03: {  // Get session info
        u32 lo = disc_.leadout_fad();
        if ((c1 & 0xFF) == 0) set_status_regs(st, 0, u16(0x0100 | ((lo >> 16) & 0xFF)), u16(lo));
        else if ((c1 & 0xFF) == 1) set_status_regs(st, 0, 0x0100, 0);
        else set_status_regs(st, 0, 0xFFFF, 0xFFFF);
        hirq_ |= CMOK;
        break;
    }
    case 0x04:  // Initialize CD system
        if (c1 & 1) {
            for (auto& p : parts_) p.clear();
            playing_ = false;
            status_ = ST_PAUSE;
        }
        report();
        hirq_ |= CMOK | ESEL;
        break;
    case 0x05:  // Open tray
        report();
        hirq_ |= CMOK;
        break;
    case 0x06:  // End data transfer
        finish_transfer();
        if (have_last_xfer_)
            set_status_regs(u16(st | ((last_xfer_words_ >> 16) & 0xFF)), u16(last_xfer_words_), 0, 0);
        else
            set_status_regs(u16(st | 0xFF), 0xFFFF, 0, 0);
        hirq_ |= CMOK;
        break;
    case 0x10: {  // Play disc
        u32 spos = (u32(c1 & 0xFF) << 16) | c2;
        u32 epos = (u32(c3 & 0xFF) << 16) | c4;
        u32 s = resolve_pos(spos, false, 0);
        u32 e = resolve_pos(epos, true, s);
        u8 mode = u8(c3 >> 8);
        if (mode != 0xFF) repeat_max_ = mode & 0xF;
        start_play(s, e);
        report();
        hirq_ |= CMOK;
        break;
    }
    case 0x11: {  // Seek disc
        u32 pos = (u32(c1 & 0xFF) << 16) | c2;
        playing_ = false;
        if (pos == 0xFFFFFF) status_ = ST_PAUSE;
        else if (pos == 0) { status_ = ST_STANDBY; cur_fad_ = 150; }
        else { cur_fad_ = resolve_pos(pos, false, 0); status_ = ST_PAUSE; }
        report();
        hirq_ |= CMOK;
        break;
    }
    case 0x12:  // Scan disc
        report();
        hirq_ |= CMOK;
        break;
    case 0x20: {  // Get subcode Q / RW
        xbuf_.clear();
        if ((c1 & 0xFF) == 0) {
            const DiscTrack* t = disc_.track_at(cur_fad_);
            u32 rel = t && cur_fad_ >= t->start_fad ? cur_fad_ - t->start_fad : 0;
            u32 abs = cur_fad_;
            u8 q[10] = {u8(t ? (t->audio ? 0x01 : 0x41) : 0), to_bcd(t ? t->number : 0), 1,
                        to_bcd(rel / 75 / 60), to_bcd(rel / 75 % 60), to_bcd(rel % 75), 0,
                        to_bcd(abs / 75 / 60), to_bcd(abs / 75 % 60), to_bcd(abs % 75)};
            for (int i = 0; i < 10; i += 2) xbuf_.push_back(u16((q[i] << 8) | q[i + 1]));
            set_status_regs(st, 5, 0, 0);
        } else {
            xbuf_.assign(12, 0);
            set_status_regs(st, 12, 0, 0);
        }
        xpos_ = 0;
        xfer_ = Xfer::Words;
        hirq_ |= CMOK | DRDY;
        break;
    }
    case 0x30:  // Set CD device connection
        cd_conn_ = u8(c3 >> 8);
        report();
        hirq_ |= CMOK | ESEL;
        break;
    case 0x31:
        set_status_regs(st, 0, u16(cd_conn_ << 8), 0);
        hirq_ |= CMOK;
        break;
    case 0x32:
        set_status_regs(st, 0, u16(last_dest_ << 8), 0);
        hirq_ |= CMOK;
        break;
    case 0x40: {  // Set filter range
        int f = c3 >> 8;
        if (f < kFilters) {
            filters_[f].fad = (u32(c1 & 0xFF) << 16) | c2;
            filters_[f].range = (u32(c3 & 0xFF) << 16) | c4;
        }
        report();
        hirq_ |= CMOK | ESEL;
        break;
    }
    case 0x41: {
        int f = (c3 >> 8) % kFilters;
        const Filter& fl = filters_[f];
        set_status_regs(u16(st | ((fl.fad >> 16) & 0xFF)), u16(fl.fad), u16((f << 8) | ((fl.range >> 16) & 0xFF)), u16(fl.range));
        hirq_ |= CMOK;
        break;
    }
    case 0x42: {  // Set filter subheader conditions
        int f = c3 >> 8;
        if (f < kFilters) {
            Filter& fl = filters_[f];
            fl.chan = u8(c1);
            fl.smmask = u8(c2 >> 8);
            fl.cimask = u8(c2);
            fl.fid = u8(c3);
            fl.smval = u8(c4 >> 8);
            fl.cival = u8(c4);
        }
        report();
        hirq_ |= CMOK | ESEL;
        break;
    }
    case 0x43: {
        int f = (c3 >> 8) % kFilters;
        const Filter& fl = filters_[f];
        set_status_regs(u16(st | fl.chan), u16((fl.smmask << 8) | fl.cimask), u16((f << 8) | fl.fid), u16((fl.smval << 8) | fl.cival));
        hirq_ |= CMOK;
        break;
    }
    case 0x44: {  // Set filter mode
        int f = c3 >> 8;
        if (f < kFilters) {
            u8 mode = u8(c1);
            if (mode & 0x80) {
                u8 tc = filters_[f].true_conn, fc = filters_[f].false_conn;
                filters_[f] = Filter{};
                filters_[f].true_conn = tc;
                filters_[f].false_conn = fc;
            } else {
                filters_[f].mode = mode;
            }
        }
        report();
        hirq_ |= CMOK | ESEL;
        break;
    }
    case 0x45: {
        int f = (c3 >> 8) % kFilters;
        set_status_regs(u16(st | filters_[f].mode), 0, u16(f << 8), 0);
        hirq_ |= CMOK;
        break;
    }
    case 0x46: {  // Set filter connection
        int f = c3 >> 8;
        if (f < kFilters) {
            if (c1 & 1) filters_[f].true_conn = u8(c2 >> 8);
            if (c1 & 2) filters_[f].false_conn = u8(c2);
        }
        report();
        hirq_ |= CMOK | ESEL;
        break;
    }
    case 0x47: {
        int f = (c3 >> 8) % kFilters;
        set_status_regs(st, u16((filters_[f].true_conn << 8) | filters_[f].false_conn), u16(f << 8), 0);
        hirq_ |= CMOK;
        break;
    }
    case 0x48: {  // Reset selector
        u8 flags = u8(c1);
        int b = c3 >> 8;
        if (flags == 0) {
            if (b < kFilters) parts_[b].clear();
        } else {
            if (flags & 0x04) for (auto& p : parts_) p.clear();
            for (int i = 0; i < kFilters; i++) {
                if (flags & 0x10) {
                    u8 tc = filters_[i].true_conn, fc = filters_[i].false_conn;
                    filters_[i] = Filter{};
                    filters_[i].true_conn = tc;
                    filters_[i].false_conn = fc;
                }
                if (flags & 0x40) filters_[i].true_conn = u8(i);
                if (flags & 0x80) filters_[i].false_conn = 0xFF;
            }
            if (flags & 0x20) cd_conn_ = 0xFF;
        }
        hirq_ &= ~BFUL;
        report();
        hirq_ |= CMOK | ESEL;
        break;
    }
    case 0x50:  // Get buffer size
        set_status_regs(st, u16(free_blocks()), 0x1800, kMaxBlocks);
        hirq_ |= CMOK;
        break;
    case 0x51: {  // Get sector number
        int b = (c3 >> 8) % kFilters;
        set_status_regs(st, 0, 0, u16(parts_[b].size()));
        hirq_ |= CMOK | DRDY;
        break;
    }
    case 0x52: {  // Calculate actual size
        int b = (c3 >> 8) % kFilters;
        int off = c2, cnt = c4;
        auto& p = parts_[b];
        if (off == 0xFFFF) off = int(p.size()) - 1;
        if (cnt == 0xFFFF) cnt = int(p.size()) - off;
        calc_size_ = 0;
        for (int i = off; i >= 0 && i < off + cnt && i < int(p.size()); i++) calc_size_ += get_len_ / 2;
        report();
        hirq_ |= CMOK | ESEL;
        break;
    }
    case 0x53:  // Get actual size
        set_status_regs(u16(st | ((calc_size_ >> 16) & 0xFF)), u16(calc_size_), 0, 0);
        hirq_ |= CMOK | ESEL;
        break;
    case 0x54: {  // Get sector info
        int b = (c3 >> 8) % kFilters;
        int off = c2 & 0xFF;
        auto& p = parts_[b];
        if (off < int(p.size())) {
            const Sector& s = *p[size_t(off)];
            set_status_regs(u16(st | ((s.fad >> 16) & 0xFF)), u16(s.fad), u16((s.fn << 8) | s.cn), u16((s.sm << 8) | s.ci));
        } else {
            set_status_regs(u16(0xFF << 8), 0, 0, 0);
        }
        hirq_ |= CMOK | ESEL;
        break;
    }
    case 0x60: {  // Set sector length
        static const u32 lens[4] = {2048, 2336, 2340, 2352};
        if ((c1 & 0xFF) < 4) get_len_ = lens[c1 & 0xFF];
        if ((c2 >> 8) < 4) put_len_ = lens[c2 >> 8];
        report();
        hirq_ |= CMOK | ESEL;
        break;
    }
    case 0x61:    // Get sector data
    case 0x63: {  // Get then delete sector data
        int b = (c3 >> 8) % kFilters;
        start_sector_transfer(b, c2, c4, op == 0x63);
        report();
        hirq_ |= CMOK | DRDY;
        break;
    }
    case 0x62: {  // Delete sector data
        int b = (c3 >> 8) % kFilters;
        auto& p = parts_[b];
        int off = c2, cnt = c4;
        if (off == 0xFFFF) off = int(p.size()) - 1;
        if (cnt == 0xFFFF) cnt = int(p.size()) - off;
        if (off >= 0 && off < int(p.size())) {
            cnt = std::min(cnt, int(p.size()) - off);
            p.erase(p.begin() + off, p.begin() + off + cnt);
        }
        hirq_ &= ~BFUL;
        report();
        hirq_ |= CMOK | EHST;
        break;
    }
    case 0x64:  // Put sector data (unsupported: host -> buffer)
        report();
        hirq_ |= CMOK | EHST;
        break;
    case 0x65:    // Copy sector data
    case 0x66: {  // Move sector data
        int dst = c1 & 0xFF;
        int src = (c3 >> 8) % kFilters;
        int off = c2, cnt = c4;
        auto& p = parts_[src];
        if (off == 0xFFFF) off = int(p.size()) - 1;
        if (cnt == 0xFFFF) cnt = int(p.size()) - off;
        if (dst < kFilters && off >= 0) {
            for (int i = 0; i < cnt && off + i < int(p.size()); i++) {
                auto copy = std::make_unique<Sector>(*p[size_t(off + i)]);
                parts_[dst].push_back(std::move(copy));
            }
            if (op == 0x66) p.erase(p.begin() + off, p.begin() + std::min<int>(off + cnt, int(p.size())));
        }
        report();
        hirq_ |= CMOK | ECPY;
        break;
    }
    case 0x67:  // Get copy error
        set_status_regs(st, 0, 0, 0);
        hirq_ |= CMOK;
        break;
    case 0x70:    // Change directory
    case 0x71: {  // Read directory
        u32 fid = (u32(c3 & 0xFF) << 16) | c4;
        if (dir_.empty() || fid == 0xFFFFFF) {
            IsoEntry r;
            if (disc_.root(r)) load_directory(r.lba, r.size);
            if (fid != 0xFFFFFF && op == 0x71) dir_offset_ = fid;
        } else if (fid < dir_.size() && (dir_[fid].attr & 0x02)) {
            load_directory(dir_[fid].lba, dir_[fid].size);
        } else if (op == 0x71) {
            dir_offset_ = fid;
        }
        report();
        hirq_ |= CMOK | EFLS;
        break;
    }
    case 0x72: {  // Get file system scope
        u32 n = dir_.size() > dir_offset_ ? u32(dir_.size()) - dir_offset_ : 0;
        if (n > 254) n = 254;
        bool end = dir_offset_ + n >= dir_.size();
        set_status_regs(st, u16(n), u16((end ? 0x0100 : 0) | ((dir_offset_ >> 16) & 0xFF)), u16(dir_offset_));
        hirq_ |= CMOK | EFLS;
        break;
    }
    case 0x73: {  // Get file info
        u32 fid = (u32(c3 & 0xFF) << 16) | c4;
        xbuf_.clear();
        auto push = [&](const FileInfo& fi) {
            u32 fad = fi.lba + 150;
            xbuf_.push_back(u16(fad >> 16));
            xbuf_.push_back(u16(fad));
            xbuf_.push_back(u16(fi.size >> 16));
            xbuf_.push_back(u16(fi.size));
            xbuf_.push_back(0x0000);               // unit size, gap size
            xbuf_.push_back(u16(fi.attr));         // file number, attribute
        };
        if (fid == 0xFFFFFF) {
            for (u32 i = dir_offset_; i < dir_.size() && i < dir_offset_ + 254; i++) push(dir_[i]);
        } else if (fid < dir_.size()) {
            push(dir_[fid]);
        }
        xpos_ = 0;
        xfer_ = Xfer::Words;
        set_status_regs(st, u16(xbuf_.size()), 0, 0);
        hirq_ |= CMOK | DRDY;
        break;
    }
    case 0x74: {  // Read file
        u32 off = (u32(c1 & 0xFF) << 16) | c2;
        int f = c3 >> 8;
        u32 fid = (u32(c3 & 0xFF) << 16) | c4;
        if (fid < dir_.size()) {
            const FileInfo& fi = dir_[fid];
            u32 start = fi.lba + 150 + off;
            u32 end = fi.lba + 150 + (fi.size + 2047) / 2048;
            cd_conn_ = u8(f);
            filters_[f].mode = 0;
            start_play(start, end);
        }
        report();
        hirq_ |= CMOK | EFLS;
        break;
    }
    case 0x75:  // Abort file
        playing_ = false;
        status_ = ST_PAUSE;
        report();
        hirq_ |= CMOK | EFLS;
        break;
    case 0xE0:  // Authenticate device
        auth_ = 4;
        report();
        hirq_ |= CMOK | EFLS | CSCT;
        break;
    case 0xE1:  // Is device authenticated
        set_status_regs(st, u16(auth_), 0, 0);
        hirq_ |= CMOK;
        break;
    case 0xE2:  // Get MPEG ROM
        report();
        hirq_ |= CMOK;
        break;
    default:
        std::fprintf(stderr, "[cd] unknown command %02X (%04X %04X %04X %04X)\n", op, c1, c2, c3, c4);
        set_status_regs(0xFF00, 0, 0, 0);  // REJECT
        hirq_ |= CMOK;
        break;
    }
}

}  // namespace thunder
