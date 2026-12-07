// ThunderMan - high-level replacement for the Saturn BIOS
//
// No BIOS image is used. Instead the boot sequence is performed natively and the
// BIOS service table in high work RAM points at tiny stubs made of 0xFxxx opcodes
// (illegal on SH-2), which the interpreter routes to HleBios::trap().
#pragma once
#include "core/common.h"
#include <string>

namespace thunder {

class StateIO;

struct Saturn;
class Sh2;

class HleBios {
public:
    explicit HleBios(Saturn& s) : s_(s) {}

    // Builds the stub ROM and system tables.
    void install();
    // Loads IP.BIN + the first-read file and points the master CPU at it.
    bool boot(std::string& err);
    void trap(Sh2& cpu, u16 op);
    void sync_state(StateIO& io);

    // Address of the stub for service `id`
    static u32 stub_addr(int id) { return 0x00000800u + u32(id) * 8; }

private:
    void dispatch_interrupt(Sh2& cpu, int vector);
    void return_from_interrupt(Sh2& cpu);
    void set_scu_mask(u32 mask);

    Saturn& s_;
    u32 scu_handlers_[0x20]{};
};

}  // namespace thunder
