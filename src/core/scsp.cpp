// ThunderMan - SCSP register file (synthesis and 68k pending)
#include "core/scsp.h"
#include "core/saturn.h"
#include <algorithm>

namespace thunder {

void Scsp::reset() {
    std::fill(ram_.begin(), ram_.end(), 0);
    std::fill(regs_.begin(), regs_.end(), 0);
    cpu_on_ = false;
}

u16 Scsp::reg_read16(u32 off) {
    off &= 0xFFE;
    return load_be16(&regs_[off]);
}

void Scsp::reg_write16(u32 off, u16 v) {
    off &= 0xFFE;
    store_be16(&regs_[off], v);
}

void Scsp::set_sound_cpu(bool on) {
    if (on != cpu_on_) TM_LOG(Scsp, "sound CPU %s", on ? "on" : "off");
    cpu_on_ = on;
}

}  // namespace thunder
