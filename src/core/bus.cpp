// ThunderMan - Saturn external bus
#include "core/bus.h"
#include "core/saturn.h"

namespace thunder {

Bus::Bus(Saturn& s) : s_(s) {}

void Bus::map_ram() {
    std::memset(page_, 0, sizeof(page_));
    std::memset(wpage_, 0, sizeof(wpage_));
    // BIOS ROM: 512 KB mirrored over 1 MB, read-only
    for (u32 p = 0x000; p < 0x010; p++) page_[p] = s_.bios.data() + ((p & 7) << 16);
    // Low work RAM: 1 MB
    for (u32 p = 0x020; p < 0x030; p++) page_[p] = wpage_[p] = s_.lwram.data() + ((p & 0xF) << 16);
    // Sound RAM: 512 KB mirrored over 1 MB
    for (u32 p = 0x5A0; p < 0x5B0; p++) page_[p] = wpage_[p] = s_.scsp.ram() + ((p & 7) << 16);
    // VDP1 VRAM: 512 KB
    for (u32 p = 0x5C0; p < 0x5C8; p++) page_[p] = wpage_[p] = s_.vdp1.vram() + ((p & 7) << 16);
    // VDP2 VRAM: 512 KB mirrored over 1 MB
    for (u32 p = 0x5E0; p < 0x5F0; p++) page_[p] = wpage_[p] = s_.vdp2.vram() + ((p & 7) << 16);
    // High work RAM: 1 MB mirrored over 32 MB
    for (u32 p = 0x600; p < 0x800; p++) page_[p] = wpage_[p] = s_.hwram.data() + ((p & 0xF) << 16);
}

u8* Bus::host_ptr(u32 a) {
    a &= 0x07FFFFFF;
    if (u8* p = wpage_[a >> 16]) return p + (a & 0xFFFF);
    return nullptr;
}

void Bus::unmapped(const char* what, u32 a, u32 v) {
    unmapped_accesses++;
    TM_LOG(Bus, "unmapped %s %07X (%08X)", what, a, v);
}

// ---------------------------------------------------------------------------------
u16 Bus::mmio_read16(u32 a) {
    if (a >= 0x0100000 && a < 0x0180000) return u16(0xFF00 | s_.smpc.read(a | 1));
    if (a >= 0x0180000 && a < 0x0200000) return u16(0xFF00 | s_.backup[(a >> 1) & 0x7FFF]);
    if (a >= 0x2000000 && a < 0x5800000) return 0xFFFF;  // no cartridge
    if (a >= 0x5800000 && a < 0x5900000) return s_.cd.read16(a);
    if (a >= 0x5B00000 && a < 0x5C00000) return s_.scsp.reg_read16(a);
    if (a >= 0x5C80000 && a < 0x5D00000) return load_be16(s_.vdp1.draw_fb() + (a & 0x3FFFE));
    if (a >= 0x5D00000 && a < 0x5D80000) return s_.vdp1.reg_read(a);
    if (a >= 0x5F00000 && a < 0x5F80000) return load_be16(s_.vdp2.cram() + (a & 0xFFE));
    if (a >= 0x5F80000 && a < 0x5FC0000) return s_.vdp2.reg_read(a);
    if (a >= 0x5FE0000 && a < 0x5FF0000) {
        u32 v = s_.scu.read32(a & 0xFC);
        return (a & 2) ? u16(v) : u16(v >> 16);
    }
    unmapped("read16", a, 0);
    return 0;
}

u8 Bus::mmio_read8(u32 a) {
    if (a >= 0x0100000 && a < 0x0180000) return s_.smpc.read(a);
    if (a >= 0x0180000 && a < 0x0200000) return (a & 1) ? s_.backup[(a >> 1) & 0x7FFF] : 0xFF;
    if (a >= 0x2000000 && a < 0x5800000) return 0xFF;
    u16 v = mmio_read16(a & ~1u);
    return (a & 1) ? u8(v) : u8(v >> 8);
}

u32 Bus::mmio_read32(u32 a) {
    if (a >= 0x5FE0000 && a < 0x5FF0000) return s_.scu.read32(a & 0xFC);
    if (a >= 0x5800000 && a < 0x5900000) return s_.cd.read32(a);
    return (u32(mmio_read16(a)) << 16) | mmio_read16(a + 2);
}

void Bus::mmio_write16(u32 a, u16 v) {
    if (a >= 0x0100000 && a < 0x0180000) { s_.smpc.write(a | 1, u8(v)); return; }
    if (a >= 0x0180000 && a < 0x0200000) { s_.backup[(a >> 1) & 0x7FFF] = u8(v); return; }
    if (a < 0x0100000) return;  // ROM
    if (a >= 0x1000000 && a < 0x1800000) { s_.ssh2.frt_input_capture(); return; }  // MINIT
    if (a >= 0x1800000 && a < 0x2000000) { s_.msh2.frt_input_capture(); return; }  // SINIT
    if (a >= 0x2000000 && a < 0x5800000) return;
    if (a >= 0x5800000 && a < 0x5900000) { s_.cd.write16(a, v); return; }
    if (a >= 0x5B00000 && a < 0x5C00000) { s_.scsp.reg_write16(a, v); return; }
    if (a >= 0x5C80000 && a < 0x5D00000) { store_be16(s_.vdp1.draw_fb() + (a & 0x3FFFE), v); return; }
    if (a >= 0x5D00000 && a < 0x5D80000) { s_.vdp1.reg_write(a, v); return; }
    if (a >= 0x5F00000 && a < 0x5F80000) { store_be16(s_.vdp2.cram() + (a & 0xFFE), v); return; }
    if (a >= 0x5F80000 && a < 0x5FC0000) { s_.vdp2.reg_write(a, v); return; }
    if (a >= 0x5FE0000 && a < 0x5FF0000) {
        u32 old = s_.scu.read32(a & 0xFC);
        u32 nv = (a & 2) ? ((old & 0xFFFF0000u) | v) : ((old & 0xFFFF) | (u32(v) << 16));
        s_.scu.write32(a & 0xFC, nv);
        return;
    }
    unmapped("write16", a, v);
}

void Bus::mmio_write8(u32 a, u8 v) {
    if (a >= 0x0100000 && a < 0x0180000) { s_.smpc.write(a, v); return; }
    if (a >= 0x0180000 && a < 0x0200000) { if (a & 1) s_.backup[(a >> 1) & 0x7FFF] = v; return; }
    if (a < 0x0100000) return;
    if (a >= 0x1000000 && a < 0x2000000) { mmio_write16(a & ~1u, v); return; }
    if (a >= 0x2000000 && a < 0x5800000) return;
    if (a >= 0x5C80000 && a < 0x5D00000) { s_.vdp1.draw_fb()[a & 0x3FFFF] = v; return; }
    if (a >= 0x5F00000 && a < 0x5F80000) { s_.vdp2.cram()[a & 0xFFF] = v; return; }
    if (a >= 0x5B00000 && a < 0x5C00000) {
        u16 old = s_.scsp.reg_read16(a & ~1u);
        s_.scsp.reg_write16(a & ~1u, (a & 1) ? u16((old & 0xFF00) | v) : u16((old & 0x00FF) | (v << 8)));
        return;
    }
    if (a >= 0x5FE0000 && a < 0x5FF0000) {
        u32 old = s_.scu.read32(a & 0xFC);
        int sh = (3 - int(a & 3)) * 8;
        s_.scu.write32(a & 0xFC, (old & ~(0xFFu << sh)) | (u32(v) << sh));
        return;
    }
    // Byte writes to 16-bit-only registers: replicate the byte (VDP behaviour)
    mmio_write16(a & ~1u, u16((v << 8) | v));
}

void Bus::mmio_write32(u32 a, u32 v) {
    if (a >= 0x5FE0000 && a < 0x5FF0000) { s_.scu.write32(a & 0xFC, v); return; }
    mmio_write16(a, u16(v >> 16));
    mmio_write16(a + 2, u16(v));
}

}  // namespace thunder
