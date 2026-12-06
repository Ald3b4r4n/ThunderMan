// ThunderMan - Saturn system bus (external address space, 27 bits)
#pragma once
#include "core/common.h"

namespace thunder {

struct Saturn;

class Bus {
public:
    explicit Bus(Saturn& s);
    void map_ram();

    TM_FORCEINLINE u8 read8(u32 a) {
        a &= 0x07FFFFFF;
        if (u8* p = page_[a >> 16]) return p[a & 0xFFFF];
        return mmio_read8(a);
    }
    TM_FORCEINLINE u16 read16(u32 a) {
        a &= 0x07FFFFFE;
        if (u8* p = page_[a >> 16]) return load_be16(p + (a & 0xFFFF));
        return mmio_read16(a);
    }
    TM_FORCEINLINE u32 read32(u32 a) {
        a &= 0x07FFFFFC;
        if (u8* p = page_[a >> 16]) return load_be32(p + (a & 0xFFFF));
        return mmio_read32(a);
    }
    TM_FORCEINLINE void write8(u32 a, u8 v) {
        a &= 0x07FFFFFF;
        if (u8* p = wpage_[a >> 16]) { p[a & 0xFFFF] = v; return; }
        mmio_write8(a, v);
    }
    TM_FORCEINLINE void write16(u32 a, u16 v) {
        a &= 0x07FFFFFE;
        if (u8* p = wpage_[a >> 16]) { store_be16(p + (a & 0xFFFF), v); return; }
        mmio_write16(a, v);
    }
    TM_FORCEINLINE void write32(u32 a, u32 v) {
        a &= 0x07FFFFFC;
        if (u8* p = wpage_[a >> 16]) { store_be32(p + (a & 0xFFFF), v); return; }
        mmio_write32(a, v);
    }

    // Host pointer for a RAM address (nullptr for MMIO). Used by DMA fast paths and HLE.
    u8* host_ptr(u32 a);

    u64 unmapped_accesses = 0;

private:
    u8 mmio_read8(u32 a);
    u16 mmio_read16(u32 a);
    u32 mmio_read32(u32 a);
    void mmio_write8(u32 a, u8 v);
    void mmio_write16(u32 a, u16 v);
    void mmio_write32(u32 a, u32 v);

    void unmapped(const char* what, u32 a, u32 v);

    Saturn& s_;
    u8* page_[0x800]{};
    u8* wpage_[0x800]{};
};

}  // namespace thunder
