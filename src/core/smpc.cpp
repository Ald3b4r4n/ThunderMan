// ThunderMan - SMPC
#include "core/smpc.h"
#include "core/saturn.h"
#include <ctime>

namespace thunder {

static u8 bcd(int v) { return u8(((v / 10) % 10) << 4 | (v % 10)); }

void Smpc::reset() {
    std::memset(ireg_, 0, sizeof(ireg_));
    std::memset(oreg_, 0, sizeof(oreg_));
    comreg_ = sr_ = sf_ = 0;
    pending_cmd_ = -1;
    intback_more_ = false;
}

u8 Smpc::read(u32 off) {
    off &= 0x7F;
    if (off >= 0x21 && off <= 0x5F && (off & 1)) return oreg_[(off - 0x21) >> 1];
    switch (off) {
    case 0x61: return sr_;
    case 0x63: return sf_;
    case 0x75: return pdr_read(0);
    case 0x77: return pdr_read(1);
    case 0x79: return ddr_[0];
    case 0x7B: return ddr_[1];
    case 0x7D: return iosel_;
    case 0x7F: return exle_;
    }
    return 0xFF;
}

void Smpc::write(u32 off, u8 v) {
    off &= 0x7F;
    if (off >= 0x01 && off <= 0x0D && (off & 1)) {
        int i = (off - 1) >> 1;
        ireg_[i] = v;
        // INTBACK continue / break request while peripheral data is pending
        if (i == 0 && intback_more_) {
            if (v & 0x40) {         // BREAK
                intback_more_ = false;
                sr_ &= ~0x20;
            } else if (v & 0x80) {  // CONTINUE
                pending_cmd_ = 0x100;  // peripheral phase
                delay_ = 1;
            }
        }
        return;
    }
    switch (off) {
    case 0x1F: comreg_ = v; pending_cmd_ = v; delay_ = 1; return;
    case 0x63: sf_ = v & 1; return;
    case 0x75: pdr_[0] = v; return;
    case 0x77: pdr_[1] = v; return;
    case 0x79: ddr_[0] = v & 0x7F; return;
    case 0x7B: ddr_[1] = v & 0x7F; return;
    case 0x7D: iosel_ = v & 3; return;
    case 0x7F: exle_ = v & 3; return;
    }
}

void Smpc::tick() {
    if (pending_cmd_ < 0) return;
    if (--delay_ > 0) return;
    int cmd = pending_cmd_;
    pending_cmd_ = -1;
    if (cmd == 0x100) {
        intback_peripheral();
        s_.scu.raise(Scu::SystemManager);
        return;
    }
    execute(u8(cmd));
}

void Smpc::execute(u8 cmd) {
    TM_LOG(Smpc, "SMPC command %02X", cmd);
    switch (cmd) {
    case 0x00: break;                                                 // MSHON
    case 0x02: s_.start_slave(); break;                               // SSHON
    case 0x03: s_.ssh2.enabled = false; break;                        // SSHOFF
    case 0x06: s_.scsp.set_sound_cpu(true); break;                    // SNDON
    case 0x07: s_.scsp.set_sound_cpu(false); break;                   // SNDOFF
    case 0x08: case 0x09: break;                                      // CDON / CDOFF
    case 0x0D: std::fprintf(stderr, "[smpc] SYSRES requested\n"); break;
    case 0x0E: clock_352 = true; s_.ssh2.enabled = false; break;      // CKCHG352
    case 0x0F: clock_352 = false; s_.ssh2.enabled = false; break;     // CKCHG320
    case 0x10:                                                        // INTBACK
        if (ireg_[0] & 1) {
            intback_status();
        } else if (ireg_[1] & 0x08) {
            intback_peripheral();
        }
        s_.scu.raise(Scu::SystemManager);
        break;
    case 0x16: break;                                                 // SETTIME
    case 0x17: for (int i = 0; i < 4; i++) oreg_[12 + i] = ireg_[i]; break;  // SETSMEM
    case 0x18: s_.msh2.raise_exception(11, 15); break;                // NMIREQ
    case 0x19: case 0x1A: break;                                      // RESENAB / RESDISA
    default:
        std::fprintf(stderr, "[smpc] unknown command %02X\n", cmd);
        break;
    }
    oreg_[31] = cmd;
    sf_ = 0;
}

void Smpc::intback_status() {
    std::time_t t = std::time(nullptr);
    std::tm lt{};
#if defined(_WIN32)
    localtime_s(&lt, &t);
#else
    localtime_r(&t, &lt);
#endif
    int year = lt.tm_year + 1900;
    oreg_[0] = 0x80;  // STE: clock set, reset button enabled
    oreg_[1] = bcd(year / 100);
    oreg_[2] = bcd(year % 100);
    oreg_[3] = u8((lt.tm_wday << 4) | (lt.tm_mon + 1));
    oreg_[4] = bcd(lt.tm_mday);
    oreg_[5] = bcd(lt.tm_hour);
    oreg_[6] = bcd(lt.tm_min);
    oreg_[7] = bcd(lt.tm_sec);
    oreg_[8] = 0;                         // cartridge code
    oreg_[9] = 0x04;                      // area: North America (matches the USA disc)
    oreg_[10] = u8(0x34 | (clock_352 ? 0x40 : 0));
    oreg_[11] = 0;
    bool want_periph = (ireg_[1] & 0x08) != 0;
    intback_more_ = want_periph;
    sr_ = u8(0x40 | (want_periph ? 0x20 : 0));
}

void Smpc::intback_peripheral() {
    std::memset(oreg_, 0xFF, sizeof(oreg_) - 1);
    u16 p = u16(~pad[0]);
    oreg_[0] = 0xF1;            // port 1: directly connected, 1 peripheral
    oreg_[1] = 0x02;            // Saturn digital pad, 2 data bytes
    oreg_[2] = u8(p);
    oreg_[3] = u8((p >> 8) | 0x07);
    u16 p2 = u16(~pad[1]);
    oreg_[4] = 0xF1;
    oreg_[5] = 0x02;
    oreg_[6] = u8(p2);
    oreg_[7] = u8((p2 >> 8) | 0x07);
    intback_more_ = false;
    sr_ = 0xC0 | 0x0F;  // peripheral data present, no more pending
}

// Direct (parallel) pad access via TH/TR select lines.
u8 Smpc::pdr_read(int port) {
    u16 p = u16(~pad[port]);
    u8 sel = pdr_[port] & 0x60;
    u8 nib;
    switch (sel) {
    case 0x60: nib = u8(((p >> 8) & 0x08) | 0x04); break;            // L, ID 100
    case 0x20: nib = u8(((p >> 4) & 0x0F)); break;                    // Right Left Down Up
    case 0x40: nib = u8(p & 0x0F); break;                             // Start A C B
    default:   nib = u8((p >> 12) & 0x0F); break;                     // R X Y Z
    }
    return u8((pdr_[port] & 0x60) | 0x10 | nib);
}

}  // namespace thunder
