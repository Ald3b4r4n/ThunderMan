// ThunderMan - SMPC (System Manager & Peripheral Control): reset control, clock, RTC, pads
#pragma once
#include "core/common.h"

namespace thunder {

class StateIO;

struct Saturn;

// Saturn digital pad buttons (bit = 1 when pressed; inverted when reported).
enum PadButton : u16 {
    PAD_B = 1 << 0, PAD_C = 1 << 1, PAD_A = 1 << 2, PAD_START = 1 << 3,
    PAD_UP = 1 << 4, PAD_DOWN = 1 << 5, PAD_LEFT = 1 << 6, PAD_RIGHT = 1 << 7,
    PAD_L = 1 << 11, PAD_Z = 1 << 12, PAD_Y = 1 << 13, PAD_X = 1 << 14, PAD_R = 1 << 15,
};

class Smpc {
public:
    explicit Smpc(Saturn& s) : s_(s) {}
    void reset();
    void sync_state(StateIO& io);

    u8 read(u32 off);
    void write(u32 off, u8 v);

    // Called once per frame by the scheduler (command completion latency).
    void tick();

    u16 pad[2]{};          // pressed buttons, set by the frontend
    bool clock_352 = false;

private:
    void execute(u8 cmd);
    void intback_status();
    void intback_peripheral();
    u8 pdr_read(int port);

    Saturn& s_;
    u8 ireg_[7]{};
    u8 oreg_[32]{};
    u8 comreg_ = 0, sr_ = 0, sf_ = 0;
    u8 pdr_[2]{}, ddr_[2]{}, iosel_ = 0, exle_ = 0;
    int pending_cmd_ = -1;
    int delay_ = 0;
    bool intback_more_ = false;
};

}  // namespace thunder
