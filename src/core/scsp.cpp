// ThunderMan - SCSP and 68EC000 sound CPU
#include "core/scsp.h"
#include "core/saturn.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdlib>

extern "C" {
#include "m68k.h"
}

namespace thunder {

static Scsp* g_scsp = nullptr;

}  // namespace thunder

// ---- Musashi bus callbacks -----------------------------------------------------
extern "C" {
unsigned int m68k_read_memory_8(unsigned int a) { return thunder::g_scsp->m68k_read8(a); }
unsigned int m68k_read_memory_16(unsigned int a) { return thunder::g_scsp->m68k_read16(a); }
unsigned int m68k_read_memory_32(unsigned int a) {
    return (thunder::g_scsp->m68k_read16(a) << 16) | thunder::g_scsp->m68k_read16(a + 2);
}
void m68k_write_memory_8(unsigned int a, unsigned int v) { thunder::g_scsp->m68k_write8(a, v); }
void m68k_write_memory_16(unsigned int a, unsigned int v) { thunder::g_scsp->m68k_write16(a, v); }
void m68k_write_memory_32(unsigned int a, unsigned int v) {
    thunder::g_scsp->m68k_write16(a, v >> 16);
    thunder::g_scsp->m68k_write16(a + 2, v & 0xFFFF);
}
unsigned int m68k_read_disassembler_8(unsigned int a) { return m68k_read_memory_8(a); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return m68k_read_memory_16(a); }
unsigned int m68k_read_disassembler_32(unsigned int a) { return m68k_read_memory_32(a); }
}

namespace thunder {

namespace {

// Full-range (96 dB) envelope times in milliseconds per effective rate 0..63.
const double kAttackMs[64] = {
    1e9, 1e9, 8100.0, 6900.0, 6000.0, 4800.0, 4000.0, 3400.0, 3000.0, 2400.0, 2000.0, 1700.0, 1500.0,
    1200.0, 1000.0, 860.0, 760.0, 600.0, 500.0, 430.0, 380.0, 300.0, 250.0, 220.0, 190.0, 150.0, 130.0,
    110.0, 95.0, 76.0, 63.0, 55.0, 47.0, 38.0, 31.0, 27.0, 24.0, 19.0, 15.0, 13.0, 12.0, 9.4, 7.9, 6.8,
    6.0, 4.7, 3.8, 3.4, 3.0, 2.4, 2.0, 1.8, 1.6, 1.3, 1.1, 0.93, 0.85, 0.65, 0.53, 0.44, 0.40, 0.35, 0.0, 0.0};
const double kDecayMs[64] = {
    1e9, 1e9, 118200.0, 101300.0, 88600.0, 70900.0, 59100.0, 50700.0, 44300.0, 35500.0, 29600.0, 25300.0,
    22200.0, 17700.0, 14800.0, 12700.0, 11100.0, 8900.0, 7400.0, 6300.0, 5500.0, 4400.0, 3700.0, 3200.0,
    2800.0, 2200.0, 1800.0, 1600.0, 1400.0, 1100.0, 920.0, 790.0, 690.0, 550.0, 460.0, 390.0, 340.0, 270.0,
    230.0, 200.0, 170.0, 140.0, 110.0, 98.0, 85.0, 68.0, 57.0, 49.0, 43.0, 34.0, 28.0, 25.0, 22.0, 18.0,
    14.0, 12.0, 11.0, 8.5, 7.1, 6.1, 5.4, 4.3, 3.6, 3.1};
const double kLfoHz[32] = {0.17, 0.19, 0.23, 0.27, 0.34, 0.39, 0.45, 0.55, 0.68, 0.78, 0.92, 1.10, 1.39, 1.60, 1.87, 2.27,
                           2.87, 3.31, 3.92, 4.79, 6.15, 7.18, 8.60, 10.8, 14.4, 17.2, 21.5, 28.7, 43.1, 57.4, 86.1, 172.3};
const double kPlfoCents[8] = {0, 7, 13.5, 27, 55, 112, 230, 494};

struct Tables {
    s32 attack[64], decay[64];   // 16.16 attenuation units per sample
    u32 lfo_step[32];            // 16.16 LFO phase units (0..255) per sample
    s32 vol[2048];               // 2^(-att/64) in 1.12 fixed point
    Tables() {
        for (int i = 0; i < 64; i++) {
            attack[i] = kAttackMs[i] <= 0.0 ? (0x400 << 16) : kAttackMs[i] >= 1e8 ? 0
                        : s32((1024.0 * 65536.0) / (kAttackMs[i] * 44.1));
            decay[i] = kDecayMs[i] >= 1e8 ? 0 : s32((1024.0 * 65536.0) / (kDecayMs[i] * 44.1));
        }
        for (int i = 0; i < 32; i++) lfo_step[i] = u32(kLfoHz[i] * 256.0 * 65536.0 / 44100.0);
        for (int i = 0; i < 2048; i++) vol[i] = s32(4096.0 * std::pow(2.0, -i / 64.0));
    }
};
const Tables& tables() { static Tables t; return t; }

}  // namespace

Scsp::Scsp(Saturn& s) : s_(s), ram_(0x80000), regs_(0x1000) {
    g_scsp = this;
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);
}

void Scsp::reset() {
    std::fill(ram_.begin(), ram_.end(), 0);
    std::fill(regs_.begin(), regs_.end(), 0);
    for (auto& sl : slots_) sl = Slot{};
    std::memset(stack_, 0, sizeof(stack_));
    scipd_ = mcipd_ = 0;
    main_irq_line_ = false;
    cpu_on_ = false;
    cycle_debt_ = 0;
    cd_primed_ = false;
    dsp_ = Dsp{};
    for (int t = 0; t < 3; t++) timer_count_[t] = timer_pre_[t] = 0;
    std::lock_guard<std::mutex> lk(out_mtx_);
    out_.clear();
}

void Scsp::set_sound_cpu(bool on) {
    if (on && !cpu_on_) {
        m68k_pulse_reset();
        m68k_set_irq(0);
        cycle_debt_ = 0;
        TM_LOG(Scsp, "sound CPU on: SSP=%08X PC=%08X", m68k_read16(0) << 16 | m68k_read16(2), m68k_read16(4) << 16 | m68k_read16(6));
    } else if (!on && cpu_on_) {
        TM_LOG(Scsp, "sound CPU off");
    }
    cpu_on_ = on;
}

// ---------------------------------------------------------------------------------
// Interrupts
void Scsp::raise(int bit) {
    scipd_ |= u16(1u << bit);
    mcipd_ |= u16(1u << bit);
    update_68k_irq();
    update_main_irq();
}

void Scsp::update_68k_irq() {
    const u16 pending = scipd_ & creg(0x41E) & 0x7FF;
    int level = 0;
    if (pending) {
        const u16 lv0 = creg(0x424), lv1 = creg(0x426), lv2 = creg(0x428);
        for (int b = 0; b < 11; b++) {
            if (!(pending & (1 << b))) continue;
            const int k = b < 8 ? b : 7;
            const int l = ((lv0 >> k) & 1) | (((lv1 >> k) & 1) << 1) | (((lv2 >> k) & 1) << 2);
            level = std::max(level, l);
        }
    }
    m68k_set_irq(unsigned(level));
}

void Scsp::update_main_irq() {
    const bool line = (mcipd_ & creg(0x42A) & 0x7FF) != 0;
    if (line && !main_irq_line_) s_.scu.raise(Scu::SoundRequest);
    main_irq_line_ = line;
}

void Scsp::timers_step() {
    for (int t = 0; t < 3; t++) {
        const u32 mask = (1u << timer_pre_[t]) - 1;
        if ((sample_counter_ & mask) != 0) continue;
        if (++timer_count_[t] > 0xFF) {
            timer_count_[t] = 0;
            raise(6 + t);
        }
    }
}

void Scsp::dma() {
    const u16 r412 = creg(0x412), r414 = creg(0x414), r416 = creg(0x416);
    u32 mem = (u32(r414 >> 12) << 16) | (r412 & 0xFFFE);
    u32 reg = r414 & 0xFFE;
    u32 len = r416 & 0xFFE;
    const bool to_mem = (r416 & 0x2000) != 0, gate = (r416 & 0x4000) != 0;
    for (u32 i = 0; i < len; i += 2) {
        if (to_mem) store_be16(&ram_[(mem + i) & 0x7FFFE], gate ? 0 : reg_read16(reg + i));
        else reg_write16(reg + i, gate ? 0 : load_be16(&ram_[(mem + i) & 0x7FFFE]));
    }
    set_creg(0x416, r416 & ~0x1000);
    raise(4);
}

// KYONEX applies KYONB to every slot, but a slot only keys on or off when its
// latched key state changes. A one-shot sample that reached its end stays keyed
// on (silent) until the driver keys it off, so key-ons aimed at other slots must
// not replay it.
void Scsp::key_on_off() {
    for (int i = 0; i < 32; i++) {
        Slot& sl = slots_[i];
        const bool kyonb = (sreg(i, 0) & 0x0800) != 0;
        if (kyonb == sl.key) continue;
        sl.key = kyonb;
        if (kyonb) {
            if (log_enabled(LogCat::Scsp)) {
                const u16 w0 = sreg(i, 0);
                TM_LOG(Scsp, "t=%u KEYON slot %2d (state %d) SA=%05X LSA=%04X LEA=%04X LP=%d 8B=%d AR=%d RR=%d TL=%d OCT=%d FNS=%03X DISDL=%d",
                       sample_counter_, i, int(sl.state), ((w0 & 0xF) << 16) | sreg(i, 1), sreg(i, 2), sreg(i, 3),
                       (w0 >> 5) & 3, (w0 >> 4) & 1, sreg(i, 4) & 0x1F, sreg(i, 5) & 0x1F, sreg(i, 6) & 0xFF,
                       (sreg(i, 8) >> 11) & 0xF, sreg(i, 8) & 0x3FF, (sreg(i, 11) >> 13) & 7);
            }
            key_ons++;
            sl.phase = 0;
            sl.backwards = false;
            sl.looped = false;
            sl.env = 0x3FF << 16;
            sl.state = EG_ATTACK;
            if (sreg(i, 4) & 0x20) {  // EGHOLD: full level immediately
                sl.env = 0;
                sl.state = EG_DECAY1;
            }
        } else if (sl.state != EG_OFF) {
            sl.state = EG_RELEASE;
        }
    }
}

// ---------------------------------------------------------------------------------
// Registers
u16 Scsp::reg_read16(u32 off) {
    off &= 0xFFE;
    switch (off) {
    case 0x404: return 0x0900;  // MIDI in/out buffers empty
    case 0x408: {
        const int sl = (creg(0x408) >> 11) & 0x1F;
        const Slot& s = slots_[sl];
        const u16 ca = u16(((s.phase >> 16) >> 12) & 0xF);
        const u16 sgc = s.state == EG_OFF ? 3 : (s.state > 3 ? 3 : s.state);
        return u16((creg(0x408) & 0xF800) | (ca << 7) | (sgc << 5) | ((s.env >> 16) >> 5 & 0x1F));
    }
    case 0x418: return u16((timer_pre_[0] << 8) | timer_count_[0]);
    case 0x41A: return u16((timer_pre_[1] << 8) | timer_count_[1]);
    case 0x41C: return u16((timer_pre_[2] << 8) | timer_count_[2]);
    case 0x420: return scipd_;
    case 0x42C: return mcipd_;
    }
    return creg(off);
}

void Scsp::reg_write16(u32 off, u16 v) {
    off &= 0xFFE;
    if (off < 0x400) {
        if ((off & 0x1F) == 0) {
            set_creg(off, v & ~0x1000);
            if (v & 0x1000) key_on_off();
            return;
        }
        set_creg(off, v);
        return;
    }
    if (off >= 0x800 && off < 0xC00) dsp_.dirty = true;
    switch (off) {
    case 0x416:
        set_creg(off, v);
        if (v & 0x1000) dma();
        return;
    case 0x418: case 0x41A: case 0x41C: {
        const int t = (off - 0x418) >> 1;
        timer_pre_[t] = (v >> 8) & 7;
        timer_count_[t] = v & 0xFF;
        set_creg(off, v);
        return;
    }
    case 0x41E: set_creg(off, v & 0x7FF); update_68k_irq(); return;
    case 0x420: if (v & 0x20) { scipd_ |= 0x20; update_68k_irq(); } return;
    case 0x422: scipd_ &= ~v; update_68k_irq(); return;
    case 0x424: case 0x426: case 0x428: set_creg(off, v & 0xFF); update_68k_irq(); return;
    case 0x42A: set_creg(off, v & 0x7FF); update_main_irq(); return;
    case 0x42C: if (v & 0x20) { mcipd_ |= 0x20; update_main_irq(); } return;
    case 0x42E: mcipd_ &= ~v; update_main_irq(); return;
    }
    set_creg(off, v);
}

// ---------------------------------------------------------------------------------
// 68000 bus: 0x000000-0x0FFFFF sound RAM (512 KB mirrored), 0x100000-0x1FFFFF registers
u32 Scsp::m68k_read8(u32 a) {
    a &= 0xFFFFFF;
    if (a < 0x100000) return ram_[a & 0x7FFFF];
    if (a < 0x200000) { u16 w = reg_read16(a & 0xFFE); return (a & 1) ? (w & 0xFF) : (w >> 8); }
    return 0;
}
u32 Scsp::m68k_read16(u32 a) {
    a &= 0xFFFFFE;
    if (a < 0x100000) return load_be16(&ram_[a & 0x7FFFE]);
    if (a < 0x200000) return reg_read16(a & 0xFFE);
    return 0;
}
void Scsp::m68k_write8(u32 a, u32 v) {
    a &= 0xFFFFFF;
    if (a < 0x100000) { ram_[a & 0x7FFFF] = u8(v); return; }
    if (a < 0x200000) {
        // Byte writes to registers merge into the word (KYONEX lives in the high byte).
        const u32 w = a & 0xFFE;
        u16 old = creg(w) & ((w < 0x400 && (w & 0x1F) == 0) ? 0xEFFF : 0xFFFF);
        if (w >= 0x418 && w <= 0x41C) old = reg_read16(w);
        if (w == 0x420 || w == 0x422 || w == 0x42C || w == 0x42E) old = 0;  // write-1 registers
        u16 nv = (a & 1) ? u16((old & 0xFF00) | (v & 0xFF)) : u16((old & 0x00FF) | ((v & 0xFF) << 8));
        reg_write16(w, nv);
    }
}
void Scsp::m68k_write16(u32 a, u32 v) {
    a &= 0xFFFFFE;
    if (a < 0x100000) { store_be16(&ram_[a & 0x7FFFE], u16(v)); return; }
    if (a < 0x200000) reg_write16(a & 0xFFE, u16(v));
}

// ---------------------------------------------------------------------------------
// Synthesis
s32 Scsp::eg_rate(int i, int r) const {
    if (r == 0) return 0;
    const int krs = (sreg(i, 5) >> 10) & 0xF;
    int base = 0;
    if (krs != 0xF) {
        int oct = (sreg(i, 8) >> 11) & 0xF;
        if (oct & 8) oct -= 16;
        base = oct + 2 * krs + ((sreg(i, 8) >> 9) & 1);
    }
    return std::clamp(base + r * 2, 0, 63);
}

s16 Scsp::read_sample(int i, s32 pos) const {
    const u16 w0 = sreg(i, 0);
    const u32 sa = (u32(w0 & 0xF) << 16) | sreg(i, 1);
    s32 v;
    if (w0 & 0x10) v = s32(s8(ram_[(sa + u32(pos)) & 0x7FFFF])) << 8;
    else v = s16(load_be16(&ram_[(sa + u32(pos) * 2) & 0x7FFFE]));
    const int sbctl = (w0 >> 9) & 3;
    if (sbctl & 1) v ^= 0x7FFF;
    if (sbctl & 2) v ^= 0x8000;
    return s16(v);
}

void Scsp::slot_step(int i, s32& out_l, s32& out_r) {
    Slot& sl = slots_[i];
    const Tables& T = tables();
    const u32 stack_index = (stack_pos_ + u32(i)) & 63;
    if (sl.state == EG_OFF) {
        if (!(sreg(i, 6) & 0x200)) stack_[stack_index] = 0;
        return;
    }
    const u16 w0 = sreg(i, 0), w4 = sreg(i, 4), w5 = sreg(i, 5), w6 = sreg(i, 6), w7 = sreg(i, 7);
    const u16 w8 = sreg(i, 8), w9 = sreg(i, 9), w11 = sreg(i, 11);
    const u32 lsa = sreg(i, 2), lea = sreg(i, 3);
    const int lpctl = (w0 >> 5) & 3, ssctl = (w0 >> 7) & 3;

    // LFO
    if (w9 & 0x8000) { sl.lfo_phase = 0; sl.lfo_count = 0; }
    sl.lfo_count += T.lfo_step[(w9 >> 10) & 0x1F];
    sl.lfo_phase = u8(sl.lfo_count >> 16);
    auto lfo_wave = [&](int ws) -> int {
        const int p = sl.lfo_phase;
        switch (ws) {
        case 0: return p;
        case 1: return p < 128 ? 255 : 0;
        case 2: return p < 128 ? p * 2 : 255 - (p - 128) * 2;
        default: return int((noise_ >> 3) & 0xFF);
        }
    };

    // Pitch
    int oct = (w8 >> 11) & 0xF;
    if (oct & 8) oct -= 16;
    u32 step = u32(0x400 | (w8 & 0x3FF)) << 6;
    step = oct >= 0 ? (step << oct) : (step >> -oct);
    const int plfos = (w9 >> 5) & 7;
    if (plfos) {
        const double dev = (lfo_wave((w9 >> 8) & 3) - 128) / 128.0 * kPlfoCents[plfos] / 1200.0;
        step = u32(step * std::pow(2.0, dev));
    }

    // FM modulation through the sound stack
    s32 mod = 0;
    const int mdl = (w7 >> 12) & 0xF;
    if (mdl) {
        s32 smp = (s32(stack_[(stack_pos_ + i + ((w7 >> 6) & 0x3F)) & 63]) + stack_[(stack_pos_ + i + (w7 & 0x3F)) & 63]) / 2;
        smp = (smp << 10) >> (26 - mdl);
        mod = smp;
    }

    // Sample fetch with linear interpolation
    s32 pos = s32(sl.phase >> 16) + mod;
    s32 sample;
    if (ssctl == 1) sample = s16(noise_ & 0xFFFF);
    else if (ssctl != 0) sample = 0;
    else {
        const s32 a = read_sample(i, pos), b = read_sample(i, pos + (sl.backwards ? -1 : 1));
        const s32 frac = s32(sl.phase & 0xFFFF);
        sample = a + (((b - a) * frac) >> 16);
    }

    // Advance position and handle loops
    if (sl.backwards) sl.phase -= step;
    else sl.phase += step;
    const u32 p = sl.phase >> 16;
    switch (lpctl) {
    case 0:
        if (p >= lea) { sl.state = EG_OFF; sl.env = 0x3FF << 16; }
        break;
    case 1:
        if (p >= lea) { sl.phase -= (lea > lsa ? (lea - lsa) : lea) << 16; sl.looped = true; }
        break;
    case 2:
        if (!sl.backwards && p >= lsa) { sl.backwards = true; sl.phase = lea << 16; sl.looped = true; }
        else if (sl.backwards && (p <= lsa || s32(sl.phase) < 0)) sl.phase = lea << 16;
        break;
    case 3:
        if (!sl.backwards && p >= lea) { sl.backwards = true; sl.phase = lea << 16; sl.looped = true; }
        else if (sl.backwards && (p <= lsa || s32(sl.phase) < 0)) { sl.backwards = false; sl.phase = lsa << 16; }
        break;
    }

    // Envelope
    switch (sl.state) {
    case EG_ATTACK: {
        sl.env -= T.attack[eg_rate(i, w4 & 0x1F)];
        if (sl.env <= 0) {
            sl.env = 0;
            if (!(w5 & 0x4000) || sl.looped || p >= lsa) sl.state = EG_DECAY1;
        }
        break;
    }
    case EG_DECAY1:
        sl.env += T.decay[eg_rate(i, (w4 >> 6) & 0x1F)];
        if ((sl.env >> 16) >= s32(((w5 >> 5) & 0x1F) << 5)) sl.state = EG_DECAY2;
        break;
    case EG_DECAY2:
        sl.env += T.decay[eg_rate(i, (w4 >> 11) & 0x1F)];
        break;
    case EG_RELEASE:
        sl.env += T.decay[eg_rate(i, w5 & 0x1F)];
        break;
    default: break;
    }
    if (sl.env >= (0x3FF << 16)) {
        sl.env = 0x3FF << 16;
        if (sl.state == EG_RELEASE) sl.state = EG_OFF;
    }

    // Level
    s32 out;
    if (w6 & 0x100) {
        out = sample;  // SDIR: bypass envelope and level
    } else {
        int att = (sl.env >> 16) + ((w6 & 0xFF) << 2);
        const int alfos = w9 & 7;
        if (alfos) att += lfo_wave((w9 >> 3) & 3) >> (7 - alfos);
        out = att >= 2048 ? 0 : (sample * T.vol[att]) >> 12;
    }
    if (!(w6 & 0x200)) stack_[stack_index] = s16(std::clamp(out, -32768, 32767));
    sl.last_out = s16(std::clamp(out, -32768, 32767));

    // Effect send: ISEL picks the MIXS input, IMXL its level (7 = 0 dB)
    const u16 w10 = sreg(i, 10);
    const int imxl = w10 & 7;
    if (imxl) dsp_.mixs[(w10 >> 3) & 0xF] += (out << 4) >> (7 - imxl);

    // Direct output with pan
    const int disdl = (w11 >> 13) & 7;
    if (!disdl) return;
    s32 o = out >> (7 - disdl);
    // Pan: bits 0-3 attenuate one side by 3 dB a step (15 = off); bit 4 clear
    // attenuates the left side, set the right. Rayman's CD-DA levels (EXTS0, the
    // left CD channel, at 0x11; EXTS1 at 0x02) only keep each side on its own
    // speaker this way round.
    const int dipan = (w11 >> 8) & 0x1F;
    s32 l = o, r = o;
    const int pan_att = dipan & 0xF;
    if (pan_att) {
        const s32 g = pan_att == 0xF ? 0 : T.vol[std::min(2047, pan_att * 32)];  // 3 dB per step
        if (dipan & 0x10) r = (r * g) >> 12;
        else l = (l * g) >> 12;
    }
    out_l += l;
    out_r += r;
}

// Effect send level of `slot` (EFSDL, 7 = 0 dB) with EFPAN (as DIPAN), as 1.12 fixed point.
s32 Scsp::efsdl_gain(int slot, bool left) const {
    const u16 w11 = sreg(slot, 11);
    const int efsdl = (w11 >> 5) & 7;
    if (!efsdl) return 0;
    s32 g = 4096 >> (7 - efsdl);
    const int efpan = w11 & 0x1F, pa = efpan & 0xF;
    if (pa && ((efpan & 0x10) ? !left : left)) g = pa == 0xF ? 0 : (g * tables().vol[pa * 32]) >> 12;
    return g;
}

void Scsp::run_samples(int samples) {
    if (samples <= 0) return;
    line_buf_.assign(size_t(samples) * 2, 0);

    // CD-DA feeds EXTS0/1. Sectors arrive 588 frames at a time at 75 Hz; keep two
    // sectors queued before consuming so sector boundaries never leave a gap.
    static s16 cd[4096];
    const size_t queued = s_.cd.cdda_queued();
    if (!cd_primed_ && queued >= 588 * 2) cd_primed_ = true;
    if (cd_primed_ && queued == 0) cd_primed_ = false;
    size_t got = cd_primed_ ? s_.cd.pull_cdda(cd, size_t(samples)) : 0;
    static const bool mute_cd = std::getenv("TM_MUTE_CDDA") != nullptr;  // debugging aid
    if (mute_cd) got = 0;
    if (music_volume < 256)
        for (size_t i = 0; i < got * 2; i++) cd[i] = s16((s32(cd[i]) * music_volume) >> 8);
    if (cd_primed_ && got < size_t(samples)) cdda_underruns++;
    cdda_frames += got;

    s32 eg_l[18], eg_r[18];
    for (int k = 0; k < 18; k++) { eg_l[k] = efsdl_gain(k, true); eg_r[k] = efsdl_gain(k, false); }

    for (int n = 0; n < samples; n++) {
        if (cpu_on_) {
            cycle_debt_ += kCyclesPerSample;
            while (cycle_debt_ > 0) {
                int used = m68k_execute(cycle_debt_);
                if (used <= 0) used = cycle_debt_;
                cycle_debt_ -= used;
                m68k_cycles += u64(used);
            }
        }
        sample_counter_++;
        timers_step();
        raise(10);

        noise_ = noise_ * 1103515245u + 12345u;
        s32 l = 0, r = 0;
        for (int i = 0; i < 32; i++) slot_step(i, l, r);
        stack_pos_ = (stack_pos_ + 32) & 63;

        dsp_.exts[0] = size_t(n) < got ? cd[n * 2] : 0;
        dsp_.exts[1] = size_t(n) < got ? cd[n * 2 + 1] : 0;
        dsp_run();
        for (int k = 0; k < 16; k++) {
            if (!dsp_.efreg[k]) continue;
            l += (dsp_.efreg[k] * eg_l[k]) >> 12;
            r += (dsp_.efreg[k] * eg_r[k]) >> 12;
        }
        // EXTS also reach the output directly through slots 16/17's effect levels.
        l += (dsp_.exts[0] * eg_l[16]) >> 12;
        r += (dsp_.exts[0] * eg_r[16]) >> 12;
        l += (dsp_.exts[1] * eg_l[17]) >> 12;
        r += (dsp_.exts[1] * eg_r[17]) >> 12;

        const int mvol = creg(0x400) & 0xF;
        if (mvol == 0) { l = r = 0; }
        else if (mvol < 15) {
            const s32 g = tables().vol[(15 - mvol) * 32];
            l = (l * g) >> 12;
            r = (r * g) >> 12;
        }
        line_buf_[size_t(n) * 2] = s16(std::clamp(l, -32768, 32767));
        line_buf_[size_t(n) * 2 + 1] = s16(std::clamp(r, -32768, 32767));
        samples_generated++;
    }

    std::lock_guard<std::mutex> lk(out_mtx_);
    if (out_.size() < size_t(kSampleRate) * 2)
        out_.insert(out_.end(), line_buf_.begin(), line_buf_.end());
}

// ---------------------------------------------------------------------------------
// Effect DSP
namespace {
inline s32 sx24(s32 v) { return s32(u32(v) << 8) >> 8; }
inline s32 sx26(s32 v) { return s32(u32(v) << 6) >> 6; }
inline s32 sx13(s32 v) { return s32(u32(v) << 19) >> 19; }

// 24-bit value -> 16-bit DSP float: sign, 4-bit exponent, 11-bit mantissa.
u16 dsp_pack(s32 v) {
    const u32 sign = (u32(v) >> 23) & 1;
    u32 t = (u32(v) ^ (u32(v) << 1)) & 0xFFFFFF;
    int e = 0;
    while (!(t & 0x800000) && e < 12) { e++; t <<= 1; }
    u32 m = e < 12 ? ((u32(v) << e) & 0x3FFFFF) : (u32(v) << 11);
    m = (m >> 11) & 0x7FF;
    return u16((sign << 15) | (u32(e) << 11) | m);
}

s32 dsp_unpack(u16 v) {
    const u32 sign = (v >> 15) & 1;
    int e = (v >> 11) & 0xF;
    u32 u = u32(v & 0x7FF) << 11;
    if (e > 11) { e = 11; u |= sign << 22; }
    else u |= (sign ^ 1) << 22;
    u |= sign << 23;
    return sx24(s32(u)) >> e;
}
}  // namespace

void Scsp::dsp_find_last_step() {
    dsp_.last_step = -1;
    for (int st = 127; st >= 0; st--) {
        const u8* p = &regs_[0x800 + st * 8];
        if (load_be32(p) | load_be32(p + 4)) { dsp_.last_step = st; break; }
    }
    dsp_.dirty = false;
}

void Scsp::dsp_run() {
    Dsp& d = dsp_;
    if (d.dirty) dsp_find_last_step();
    for (auto& e : d.efreg) e = 0;
    if (d.last_step < 0) {
        for (auto& m : d.mixs) m = 0;
        return;
    }
    const u16 r402 = creg(0x402);
    const u32 rbl = 0x2000u << ((r402 >> 7) & 3);  // ring buffer length, words
    const u32 rbp = u32(r402 & 0x7F) << 12;        // ring buffer base, words

    for (int st = 0; st <= d.last_step; st++) {
        const u8* ip = &regs_[0x800 + st * 8];
        const u16 i0 = load_be16(ip), i1 = load_be16(ip + 2), i2 = load_be16(ip + 4), i3 = load_be16(ip + 6);
        const u32 tra = (i0 >> 8) & 0x7F, twa = i0 & 0x7F;
        const bool twt = (i0 >> 7) & 1;
        const bool xsel = (i1 >> 15) & 1, iwt = (i1 >> 5) & 1;
        const int ysel = (i1 >> 13) & 3, ira = (i1 >> 6) & 0x3F, iwa = i1 & 0x1F;
        const bool table = (i2 >> 15) & 1, mwt = (i2 >> 14) & 1, mrd = (i2 >> 13) & 1, ewt = (i2 >> 12) & 1;
        const int ewa = (i2 >> 8) & 0xF, shift = (i2 >> 4) & 3;
        const bool adrl = (i2 >> 7) & 1, frcl = (i2 >> 6) & 1, yrl = (i2 >> 3) & 1;
        const bool negb = (i2 >> 2) & 1, zero = (i2 >> 1) & 1, bsel = i2 & 1;
        const bool nofl = (i3 >> 15) & 1, adreb = (i3 >> 1) & 1, nxadr = i3 & 1;
        const int coef = (i3 >> 9) & 0x3F, masa = (i3 >> 2) & 0x1F;

        s32 inputs;
        if (ira <= 0x1F) inputs = d.mems[ira];
        else if (ira <= 0x2F) inputs = d.mixs[ira - 0x20] << 4;
        else if (ira <= 0x31) inputs = d.exts[ira - 0x30] << 8;
        else inputs = 0;
        inputs = sx24(inputs);

        if (iwt) d.mems[iwa] = d.memval;

        s32 b = 0;
        if (!zero) {
            b = bsel ? d.acc : sx24(d.temp[(tra + d.dec) & 0x7F]);
            if (negb) b = -b;
        }
        const s32 x = xsel ? inputs : sx24(d.temp[(tra + d.dec) & 0x7F]);
        s32 y;
        switch (ysel) {
        case 0: y = d.frc_reg; break;
        case 1: y = s16(load_be16(&regs_[0x700 + coef * 2])) >> 3; break;
        case 2: y = (d.y_reg >> 11) & 0x1FFF; break;
        default: y = (d.y_reg >> 4) & 0x0FFF; break;
        }
        y = sx13(y);
        if (yrl) d.y_reg = inputs & 0xFFFFFF;

        s32 shifted;
        switch (shift) {
        case 0: shifted = std::clamp(d.acc, -0x800000, 0x7FFFFF); break;
        case 1: shifted = std::clamp(d.acc * 2, -0x800000, 0x7FFFFF); break;
        case 2: shifted = sx24(d.acc * 2); break;
        default: shifted = sx24(d.acc); break;
        }

        d.acc = sx26(s32((s64(x) * y) >> 12) + b);

        if (twt) d.temp[(twa + d.dec) & 0x7F] = shifted;
        if (frcl) d.frc_reg = shift == 3 ? (shifted & 0xFFF) : ((shifted >> 11) & 0x1FFF);

        if ((mrd || mwt) && (st & 1)) {
            u32 addr = load_be16(&regs_[0x780 + masa * 2]);
            if (adreb) addr += u32(d.adrs_reg) & 0xFFF;
            if (nxadr) addr++;
            if (!table) addr += d.dec;
            addr &= table ? 0xFFFFu : (rbl - 1);
            u8* p = &ram_[((addr + rbp) * 2) & 0x7FFFE];
            if (mrd) d.memval = nofl ? sx24(s32(u32(load_be16(p)) << 8)) : dsp_unpack(load_be16(p));
            if (mwt) store_be16(p, nofl ? u16(shifted >> 8) : dsp_pack(shifted));
        }
        if (adrl) d.adrs_reg = shift == 3 ? ((shifted >> 12) & 0xFFF) : (inputs >> 16);
        if (ewt) d.efreg[ewa] += shifted >> 8;
    }
    d.dec--;
    for (auto& m : d.mixs) m = 0;
    for (int k = 0; k < 16; k++) {
        d.efreg[k] = std::clamp(d.efreg[k], -32768, 32767);
        store_be16(&regs_[0xEC0 + k * 2], u16(d.efreg[k]));
    }
}

size_t Scsp::pull_audio(s16* out, size_t frames) {
    std::lock_guard<std::mutex> lk(out_mtx_);
    const size_t n = std::min(frames, out_.size() / 2);
    std::copy(out_.begin(), out_.begin() + std::ptrdiff_t(n * 2), out);
    out_.erase(out_.begin(), out_.begin() + std::ptrdiff_t(n * 2));
    return n;
}

size_t Scsp::queued_frames() {
    std::lock_guard<std::mutex> lk(out_mtx_);
    return out_.size() / 2;
}

}  // namespace thunder
