// ThunderMan - SCSP (sound processor) - memory and register file
//
// The 68EC000 sound CPU and the 32-voice synthesizer are not emulated yet; this
// keeps sound RAM and the register file coherent so the main program can run.
#pragma once
#include "core/common.h"
#include <vector>

namespace thunder {

struct Saturn;

class Scsp {
public:
    explicit Scsp(Saturn& s) : s_(s), ram_(0x80000), regs_(0x1000) {}
    void reset();

    u8* ram() { return ram_.data(); }
    u16 reg_read16(u32 off);
    void reg_write16(u32 off, u16 v);

    void set_sound_cpu(bool on);
    bool sound_cpu_on() const { return cpu_on_; }

private:
    Saturn& s_;
    std::vector<u8> ram_;
    std::vector<u8> regs_;
    bool cpu_on_ = false;
};

}  // namespace thunder
