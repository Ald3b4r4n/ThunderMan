// ThunderMan - SH7604 on-chip modules: INTC, DIVU, FRT, WDT, DMAC, BSC, cache control
#include "core/sh2.h"

namespace thunder {

void Sh2::onchip_irq_eval() {
    int level = 0, vector = 0;
    auto consider = [&](int l, int v) {
        if (l > level) { level = l; vector = v; }
    };
    // DIVU overflow
    if ((dvcr_ & 3) == 3) consider((ipra_ >> 12) & 0xF, vcrdiv_ & 0x7F);
    // DMAC transfer end
    for (int ch = 0; ch < 2; ch++)
        if ((dma_chcr_[ch] & 0x6) == 0x6) consider((ipra_ >> 8) & 0xF, vcrdma_[ch] & 0x7F);
    // FRT
    const int frt_level = (iprb_ >> 8) & 0xF;
    if ((frt_ftcsr_ & 0x80) && (frt_tier_ & 0x80)) consider(frt_level, (vcrc_ >> 8) & 0x7F);
    if ((frt_ftcsr_ & 0x0C) & ((frt_tier_ & 0x0C))) consider(frt_level, vcrc_ & 0x7F);
    if ((frt_ftcsr_ & 0x02) && (frt_tier_ & 0x02)) consider(frt_level, (vcrd_ >> 8) & 0x7F);
    onchip_level_ = level;
    onchip_vector_ = vector;
}

void Sh2::frt_update(s32 cycles) {
    if (cycles <= 0) return;
    static const int shift[4] = {3, 5, 7, 31};
    int sh = shift[frt_tcr_ & 3];
    if (sh == 31) return;
    frt_frac_ += u32(cycles);
    u32 ticks = frt_frac_ >> sh;
    frt_frac_ &= (1u << sh) - 1;
    if (!ticks) return;
    u32 old = frt_frc_;
    u32 now = old + ticks;
    bool changed = false;
    if (old < frt_ocra_ && now >= frt_ocra_) {
        frt_ftcsr_ |= 0x08;
        changed = true;
        if (frt_ftcsr_ & 0x01) now = (now - frt_ocra_) ;  // CCLRA: counter clears on compare A
    }
    if (old < frt_ocrb_ && now >= frt_ocrb_) { frt_ftcsr_ |= 0x04; changed = true; }
    if (now > 0xFFFF) { frt_ftcsr_ |= 0x02; changed = true; }
    frt_frc_ = u16(now);
    if (changed) onchip_irq_eval();
}

void Sh2::divu_start32() {
    s32 dividend = s32(dvdntl_);
    s32 divisor = s32(dvsr_);
    if (divisor == 0 || (dividend == INT32_MIN && divisor == -1)) {
        dvdnth_ = u32(dividend);
        dvdntl_ = dividend < 0 ? 0x80000000u : 0x7FFFFFFFu;
        dvcr_ |= 1;
    } else {
        dvdntl_ = u32(dividend / divisor);
        dvdnth_ = u32(dividend % divisor);
    }
    onchip_irq_eval();
}

void Sh2::divu_start64() {
    s64 dividend = s64((u64(dvdnth_) << 32) | dvdntl_);
    s32 divisor = s32(dvsr_);
    if (divisor == 0) {
        dvdntl_ = dividend < 0 ? 0x80000000u : 0x7FFFFFFFu;
        dvcr_ |= 1;
    } else {
        s64 q = dividend / divisor;
        s64 rem = dividend % divisor;
        if (q > INT32_MAX || q < INT32_MIN) {
            dvdntl_ = q < 0 ? 0x80000000u : 0x7FFFFFFFu;
            dvcr_ |= 1;
        } else {
            dvdntl_ = u32(q);
            dvdnth_ = u32(rem);
        }
    }
    onchip_irq_eval();
}

void Sh2::dmac_run(int ch) {
    u32& chcr = dma_chcr_[ch];
    if (!(dmaor_ & 1) || !(chcr & 1) || (chcr & 2) || (dmaor_ & 6)) return;
    if (!(chcr & 0x200)) {
        // External request (DREQ). Nothing on the Saturn drives it in this game path yet.
        TM_LOG(Sh2, "%s: DMAC ch%d with external request not modelled (CHCR=%08X)", name, ch, chcr);
        return;
    }
    static const int unit[4] = {1, 2, 4, 16};
    const int size = unit[(chcr >> 10) & 3];
    const int sm = (chcr >> 12) & 3, dm = (chcr >> 14) & 3;
    u32 count = dma_tcr_[ch] & 0xFFFFFF;
    if (count == 0) count = 0x1000000;
    if (size == 16) count = (count + 3) / 4;
    auto step = [&](int mode, int amount) { return mode == 1 ? amount : mode == 2 ? -amount : 0; };
    u32 src = dma_sar_[ch], dst = dma_dar_[ch];
    for (u32 i = 0; i < count; i++) {
        switch (size) {
        case 1: write8(dst, read8(src)); break;
        case 2: write16(dst, read16(src)); break;
        case 4: write32(dst, read32(src)); break;
        case 16:
            for (int k = 0; k < 4; k++) write32(dst + k * 4, read32(src + k * 4));
            break;
        }
        src += step(sm, size);
        dst += step(dm, size);
        cycle_budget -= size == 16 ? 4 : 1;
    }
    dma_sar_[ch] = src;
    dma_dar_[ch] = dst;
    dma_tcr_[ch] = 0;
    chcr |= 2;  // TE
    onchip_irq_eval();
}

// ---------------------------------------------------------------------------------
u8 Sh2::onchip_read8(u32 a) {
    a &= 0x1FF;
    switch (a) {
    case 0x010: return frt_tier_ | 0x01;
    case 0x011: return frt_ftcsr_;
    case 0x012: frt_temp_ = u8(frt_frc_); return u8(frt_frc_ >> 8);
    case 0x013: return frt_temp_;
    case 0x014: return u8(((frt_tocr_ & 0x10) ? frt_ocrb_ : frt_ocra_) >> 8);
    case 0x015: return u8((frt_tocr_ & 0x10) ? frt_ocrb_ : frt_ocra_);
    case 0x016: return frt_tcr_;
    case 0x017: return frt_tocr_;
    case 0x018: frt_temp_ = u8(frt_icr_); return u8(frt_icr_ >> 8);
    case 0x019: return frt_temp_;
    case 0x060: return u8(iprb_ >> 8);
    case 0x061: return u8(iprb_);
    case 0x062: return u8(vcra_ >> 8);
    case 0x063: return u8(vcra_);
    case 0x064: return u8(vcrb_ >> 8);
    case 0x065: return u8(vcrb_);
    case 0x066: return u8(vcrc_ >> 8);
    case 0x067: return u8(vcrc_);
    case 0x068: return u8(vcrd_ >> 8);
    case 0x069: return u8(vcrd_);
    case 0x071: return drcr_[0];
    case 0x072: return drcr_[1];
    case 0x080: return wtcsr_;
    case 0x081: return wtcnt_;
    case 0x083: return rstcsr_;
    case 0x091: return sbycr_;
    case 0x092: return ccr_;
    case 0x0E0: return u8(icr_ >> 8);
    case 0x0E1: return u8(icr_);
    case 0x0E2: return u8(ipra_ >> 8);
    case 0x0E3: return u8(ipra_);
    case 0x0E4: return u8(vcrwdt_ >> 8);
    case 0x0E5: return u8(vcrwdt_);
    }
    if (a >= 0x100) {
        u32 v = onchip_read32(0xFFFFFE00 | (a & ~3u));
        return u8(v >> ((3 - (a & 3)) * 8));
    }
    return 0;
}

u16 Sh2::onchip_read16(u32 a) {
    a &= 0x1FE;
    if (a >= 0x100) {
        u32 v = onchip_read32(0xFFFFFE00 | (a & ~3u));
        return (a & 2) ? u16(v) : u16(v >> 16);
    }
    return u16((onchip_read8(0xFFFFFE00 | a) << 8) | onchip_read8(0xFFFFFE00 | (a + 1)));
}

u32 Sh2::onchip_read32(u32 a) {
    a &= 0x1FC;
    if (a >= 0x100 && a < 0x140) {
        switch (a & 0x1C) {
        case 0x00: return dvsr_;
        case 0x04: return dvdntl_;
        case 0x08: return dvcr_;
        case 0x0C: return vcrdiv_;
        case 0x10: return dvdnth_;
        case 0x14: return dvdntl_;
        case 0x18: return dvdnth_;
        case 0x1C: return dvdntl_;
        }
    }
    switch (a) {
    case 0x180: return dma_sar_[0];
    case 0x184: return dma_dar_[0];
    case 0x188: return dma_tcr_[0];
    case 0x18C: return dma_chcr_[0];
    case 0x190: return dma_sar_[1];
    case 0x194: return dma_dar_[1];
    case 0x198: return dma_tcr_[1];
    case 0x19C: return dma_chcr_[1];
    case 0x1A0: return vcrdma_[0];
    case 0x1A8: return vcrdma_[1];
    case 0x1B0: return dmaor_;
    }
    if (a >= 0x1E0) return bsc_[(a - 0x1E0) >> 2];
    if (a < 0x100) return (u32(onchip_read16(0xFFFFFE00 | a)) << 16) | onchip_read16(0xFFFFFE00 | (a + 2));
    return 0;
}

void Sh2::onchip_write8(u32 a, u8 v) {
    a &= 0x1FF;
    switch (a) {
    case 0x010: frt_tier_ = v | 0x01; onchip_irq_eval(); return;
    case 0x011: frt_ftcsr_ = (frt_ftcsr_ & v & 0x8E) | (v & 0x01); onchip_irq_eval(); return;
    case 0x012: frt_temp_ = v; return;
    case 0x013: frt_frc_ = u16((frt_temp_ << 8) | v); return;
    case 0x014: frt_temp_ = v; return;
    case 0x015:
        if (frt_tocr_ & 0x10) frt_ocrb_ = u16((frt_temp_ << 8) | v);
        else frt_ocra_ = u16((frt_temp_ << 8) | v);
        return;
    case 0x016: frt_tcr_ = v; return;
    case 0x017: frt_tocr_ = v | 0xE0; return;
    case 0x060: iprb_ = u16((iprb_ & 0x00FF) | (v << 8)); onchip_irq_eval(); return;
    case 0x061: return;
    case 0x062: vcra_ = u16((vcra_ & 0x00FF) | (v << 8)); return;
    case 0x063: vcra_ = u16((vcra_ & 0xFF00) | v); return;
    case 0x064: vcrb_ = u16((vcrb_ & 0x00FF) | (v << 8)); return;
    case 0x065: vcrb_ = u16((vcrb_ & 0xFF00) | v); return;
    case 0x066: vcrc_ = u16((vcrc_ & 0x00FF) | (v << 8)); return;
    case 0x067: vcrc_ = u16((vcrc_ & 0xFF00) | v); return;
    case 0x068: vcrd_ = u16((vcrd_ & 0x00FF) | (v << 8)); return;
    case 0x069: return;
    case 0x071: drcr_[0] = v & 3; return;
    case 0x072: drcr_[1] = v & 3; return;
    case 0x091: sbycr_ = v; return;
    case 0x092: ccr_ = v & ~0x10; return;  // CP (purge) self-clears; no cache model
    case 0x0E0: icr_ = u16((icr_ & 0x00FF) | (v << 8)); return;
    case 0x0E1: icr_ = u16((icr_ & 0xFF00) | v); return;
    case 0x0E2: ipra_ = u16((ipra_ & 0x00FF) | (v << 8)); onchip_irq_eval(); return;
    case 0x0E3: ipra_ = u16((ipra_ & 0xFF00) | (v & 0xF0)); onchip_irq_eval(); return;
    case 0x0E4: vcrwdt_ = u16((vcrwdt_ & 0x00FF) | (v << 8)); return;
    case 0x0E5: vcrwdt_ = u16((vcrwdt_ & 0xFF00) | v); return;
    }
    if (a >= 0x100) {
        // 8-bit writes to 32-bit-only modules: merge into the word.
        u32 aa = 0xFFFFFE00 | (a & ~3u);
        int sh = (3 - (a & 3)) * 8;
        u32 old = onchip_read32(aa);
        onchip_write32(aa, (old & ~(0xFFu << sh)) | (u32(v) << sh));
        return;
    }
    TM_LOG(Sh2, "%s: on-chip write8 %08X = %02X", name, 0xFFFFFE00 | a, v);
}

void Sh2::onchip_write16(u32 a, u16 v) {
    a &= 0x1FE;
    switch (a) {
    case 0x080:  // WDT: 0xA5xx -> WTCSR, 0x5Axx -> WTCNT
        if ((v >> 8) == 0xA5) wtcsr_ = u8(v);
        else if ((v >> 8) == 0x5A) wtcnt_ = u8(v);
        return;
    case 0x082:
        if ((v >> 8) == 0x5A) rstcsr_ = u8(v);
        return;
    case 0x0E2: ipra_ = v & 0xFFF0; onchip_irq_eval(); return;
    case 0x060: iprb_ = v & 0xFF00; onchip_irq_eval(); return;
    }
    if (a >= 0x100) {
        onchip_write32(0xFFFFFE00 | (a & ~3u), v);  // 16-bit write to 32-bit module: value in low half
        return;
    }
    onchip_write8(0xFFFFFE00 | a, u8(v >> 8));
    onchip_write8(0xFFFFFE00 | (a + 1), u8(v));
}

void Sh2::onchip_write32(u32 a, u32 v) {
    a &= 0x1FC;
    if (a >= 0x100 && a < 0x140) {
        switch (a & 0x1C) {
        case 0x00: dvsr_ = v; return;
        case 0x04: dvdntl_ = v; dvdnth_ = (s32(v) < 0) ? 0xFFFFFFFFu : 0; divu_start32(); return;
        case 0x08: dvcr_ = v & 3; onchip_irq_eval(); return;
        case 0x0C: vcrdiv_ = v & 0xFFFF; return;
        case 0x10: dvdnth_ = v; return;
        case 0x14: dvdntl_ = v; divu_start64(); return;
        case 0x18: dvdnth_ = v; return;
        case 0x1C: dvdntl_ = v; return;
        }
    }
    switch (a) {
    case 0x180: dma_sar_[0] = v; return;
    case 0x184: dma_dar_[0] = v; return;
    case 0x188: dma_tcr_[0] = v & 0xFFFFFF; return;
    case 0x18C: dma_chcr_[0] = (v & ~2u) | (dma_chcr_[0] & v & 2); dmac_run(0); onchip_irq_eval(); return;
    case 0x190: dma_sar_[1] = v; return;
    case 0x194: dma_dar_[1] = v; return;
    case 0x198: dma_tcr_[1] = v & 0xFFFFFF; return;
    case 0x19C: dma_chcr_[1] = (v & ~2u) | (dma_chcr_[1] & v & 2); dmac_run(1); onchip_irq_eval(); return;
    case 0x1A0: vcrdma_[0] = v & 0x7F; return;
    case 0x1A8: vcrdma_[1] = v & 0x7F; return;
    case 0x1B0:
        dmaor_ = (v & 0x9) | (dmaor_ & v & 0x6);
        dmac_run(0);
        dmac_run(1);
        return;
    }
    if (a >= 0x1E0) { bsc_[(a - 0x1E0) >> 2] = v; return; }
    if (a < 0x100) {
        onchip_write16(0xFFFFFE00 | a, u16(v >> 16));
        onchip_write16(0xFFFFFE00 | (a + 2), u16(v));
        return;
    }
    TM_LOG(Sh2, "%s: on-chip write32 %08X = %08X", name, 0xFFFFFE00 | a, v);
}

}  // namespace thunder
