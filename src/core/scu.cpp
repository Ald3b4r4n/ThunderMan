// ThunderMan - SCU
#include "core/scu.h"
#include "core/saturn.h"

namespace thunder {

namespace {
struct IrqInfo { int vector, level; };
constexpr IrqInfo kIrq[Scu::Count] = {
    {0x40, 0xF}, {0x41, 0xE}, {0x42, 0xD}, {0x43, 0xC}, {0x44, 0xB}, {0x45, 0xA}, {0x46, 0x9},
    {0x47, 0x8}, {0x48, 0x8}, {0x49, 0x6}, {0x4A, 0x6}, {0x4B, 0x5}, {0x4C, 0x3}, {0x4D, 0x2},
};
}  // namespace

void Scu::reset() {
    ims = 0xBFFF;
    ist = 0;
    for (auto& d : dma_) d = Dma{};
    t0c_ = t1s_ = t1md_ = 0;
    line_counter_ = 0;
}

void Scu::raise(Irq irq) {
    ist |= 1u << irq;
    update_irl();
}

void Scu::update_irl() {
    int best = -1;
    for (int i = 0; i < Count; i++) {
        if ((ist & (1u << i)) && !(ims & (1u << i))) {
            if (best < 0 || kIrq[i].level > kIrq[best].level) best = i;
        }
    }
    if (best < 0) s_.msh2.set_irl(0, -1);
    else s_.msh2.set_irl(kIrq[best].level, kIrq[best].vector);
}

void Scu::acknowledge(int level) {
    for (int i = 0; i < Count; i++) {
        if ((ist & (1u << i)) && !(ims & (1u << i)) && kIrq[i].level == level) {
            ist &= ~(1u << i);
            break;
        }
    }
    update_irl();
}

void Scu::on_hblank_in(int line) {
    raise(HBlankIn);
    if (t1md_ & 1) {
        if (line_counter_ == (t0c_ & 0x3FF)) raise(Timer0);
        // Timer 1 fires every line (or only on the Timer 0 line when T1MD.MD is set).
        if (!(t1md_ & 0x100) || line_counter_ == (t0c_ & 0x3FF)) raise(Timer1);
    }
    line_counter_++;
    for (int l = 0; l < 3; l++)
        if ((dma_[l].en & 0x100) && (dma_[l].md & 7) == 2) dma_start(l);
}

void Scu::on_vblank_in() {
    raise(VBlankIn);
    for (int l = 0; l < 3; l++)
        if ((dma_[l].en & 0x100) && (dma_[l].md & 7) == 0) dma_start(l);
}

void Scu::on_vblank_out() {
    line_counter_ = 0;
    raise(VBlankOut);
    for (int l = 0; l < 3; l++)
        if ((dma_[l].en & 0x100) && (dma_[l].md & 7) == 1) dma_start(l);
}

void Scu::dma_transfer(int level, u32 src, u32 dst, u32 count) {
    static const u32 wadd_tab[8] = {0, 2, 4, 8, 16, 32, 64, 128};
    const u32 radd = (dma_[level].ad & 0x100) ? 4 : 0;
    const u32 wadd = wadd_tab[dma_[level].ad & 7];
    Bus& bus = s_.bus;
    // Fast path: RAM -> RAM, both incrementing by 4
    u32 done = 0;
    while (done + 4 <= count) {
        u32 v = bus.read32(src);
        if (wadd == 2) {
            bus.write16(dst, u16(v >> 16));
            bus.write16(dst + 2, u16(v));
            dst += 4;
        } else {
            bus.write32(dst, v);
            dst += wadd;
        }
        src += radd;
        done += 4;
    }
    while (done < count) {
        bus.write8(dst, bus.read8(src));
        dst += wadd ? 1 : 0;
        src += radd ? 1 : 0;
        done++;
    }
}

void Scu::dma_start(int level) {
    Dma& d = dma_[level];
    if (d.md & 0x01000000) {
        // Indirect mode: table of {count, write addr, read addr | end bit}
        u32 table = d.w;
        for (int guard = 0; guard < 4096; guard++) {
            u32 count = s_.bus.read32(table);
            u32 dst = s_.bus.read32(table + 4);
            u32 src = s_.bus.read32(table + 8);
            dma_transfer(level, src & 0x07FFFFFF, dst, count ? count : (level == 0 ? 0x100000 : 0x1000));
            table += 12;
            if (src & 0x80000000u) break;
        }
    } else {
        u32 count = d.c;
        if (level == 0) count = count ? (count & 0xFFFFF) : 0x100000;
        else count = count ? (count & 0xFFF) : 0x1000;
        dma_transfer(level, d.r, d.w, count);
        // "Update" bits: keep the advanced addresses when RUP/WUP are set.
        if (d.md & 0x10000) d.r += count;
        if (d.md & 0x100) d.w += count;
    }
    raise(level == 0 ? Level0DmaEnd : level == 1 ? Level1DmaEnd : Level2DmaEnd);
}

u32 Scu::read32(u32 off) {
    off &= 0xFC;
    if (off < 0x60) {
        Dma& d = dma_[off / 0x20];
        switch (off & 0x1F) {
        case 0x00: return d.r;
        case 0x04: return d.w;
        case 0x08: return d.c;
        case 0x0C: return d.ad;
        case 0x10: return d.en;
        case 0x14: return d.md;
        }
        return 0;
    }
    switch (off) {
    case 0x7C: return 0;  // DSTA: no DMA in progress (transfers are instantaneous)
    case 0x80: return (dsp_ppaf_ & 0xFF) | 0x00040000u * 0;  // DSP idle
    case 0x8C: {
        u32 v = dsp_data_[dsp_ram_page_ & 3][dsp_ram_addr_ & 63];
        dsp_ram_addr_++;
        return v;
    }
    case 0xA0: return ims;
    case 0xA4: return ist;
    case 0xA8: return aiack_;
    case 0xB0: return asr0_;
    case 0xB4: return asr1_;
    case 0xB8: return aref_;
    case 0xC4: return rsel_;
    case 0xC8: return 4;  // SCU version
    }
    TM_LOG(Scu, "SCU read %02X", off);
    return 0;
}

void Scu::write32(u32 off, u32 v) {
    off &= 0xFC;
    if (off < 0x60) {
        int level = off / 0x20;
        Dma& d = dma_[level];
        switch (off & 0x1F) {
        case 0x00: d.r = v & 0x07FFFFFF; return;
        case 0x04: d.w = v & 0x07FFFFFF; return;
        case 0x08: d.c = v; return;
        case 0x0C: d.ad = v & 0x107; return;
        case 0x10:
            d.en = v & 0x101;
            if ((v & 0x101) == 0x101 && (d.md & 7) == 7) dma_start(level);
            return;
        case 0x14: d.md = v & 0x01010107; return;
        }
        return;
    }
    switch (off) {
    case 0x60: return;  // DSTP
    case 0x80:
        if (v & 0x8000) dsp_pda_ = v & 0xFF;
        dsp_ppaf_ = v;
        if (v & 0x10000) {
            if (!warned_dsp_) { std::fprintf(stderr, "[scu] SCU DSP program execution requested (not emulated yet)\n"); warned_dsp_ = true; }
            raise(DspEnd);
        }
        return;
    case 0x84: dsp_prog_[dsp_pda_++ & 0xFF] = v; return;
    case 0x88: dsp_ram_page_ = (v >> 6) & 3; dsp_ram_addr_ = v & 63; return;
    case 0x8C: dsp_data_[dsp_ram_page_ & 3][dsp_ram_addr_++ & 63] = v; return;
    case 0x90: t0c_ = v & 0x3FF; return;
    case 0x94: t1s_ = v & 0x1FF; return;
    case 0x98: t1md_ = v & 0x101; return;
    case 0xA0: ims = v & 0xBFFF; update_irl(); return;
    case 0xA4: ist &= v; update_irl(); return;
    case 0xA8: aiack_ = v & 1; return;
    case 0xB0: asr0_ = v; return;
    case 0xB4: asr1_ = v; return;
    case 0xB8: aref_ = v & 0x1F; return;
    case 0xC4: rsel_ = v & 1; return;
    }
    TM_LOG(Scu, "SCU write %02X = %08X", off, v);
}

}  // namespace thunder
