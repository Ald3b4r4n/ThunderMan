// ThunderMan - SH-2 interpreter
//
// Conventions:
//  * `pc` always holds the address of the instruction being executed.
//  * PC-relative operands use pc + 4, as on hardware.
//  * A delayed branch executes its slot immediately while `pc` still points at the
//    branch, so a PC-relative slot instruction sees (branch + 4) = (slot + 2), which is
//    the documented SH-2 behaviour.
#include "core/sh2.h"
#include "core/bus.h"

namespace thunder {

Sh2::Sh2(Bus& bus, const char* n) : name(n), bus_(bus) {}

void Sh2::reset(u32 new_pc, u32 sp) {
    std::memset(r, 0, sizeof(r));
    r[15] = sp;
    pc = new_pc;
    sr = 0xF0;
    gbr = 0;
    vbr = 0;
    mach = macl = pr = 0;
    sleeping = false;
    irl_level_ = 0;
    irl_vector_ = -1;
    onchip_level_ = 0;
    frt_frc_ = 0;
    frt_ftcsr_ = 0;
    frt_tier_ = 0x01;
    dvcr_ = 0;
    dmaor_ = 0;
    dma_chcr_[0] = dma_chcr_[1] = 0;
}

// ---------------------------------------------------------------------------------
// Memory
// ---------------------------------------------------------------------------------
// Address areas (A31..A29): 0 cached, 1 cache-through, 2 associative purge,
// 3 address array, 6 data array (on-chip RAM), 7 on-chip I/O.
u8 Sh2::read8(u32 a) {
    switch (a >> 29) {
    case 0: case 1: return bus_.read8(a);
    case 6: return cache_data_[a & 0xFFF];
    case 7: return onchip_read8(a);
    default: return 0;
    }
}
u16 Sh2::read16(u32 a) {
    switch (a >> 29) {
    case 0: case 1: return bus_.read16(a);
    case 6: return load_be16(&cache_data_[a & 0xFFE]);
    case 7: return onchip_read16(a);
    default: return 0;
    }
}
u32 Sh2::read32(u32 a) {
    switch (a >> 29) {
    case 0: case 1: return bus_.read32(a);
    case 6: return load_be32(&cache_data_[a & 0xFFC]);
    case 7: return onchip_read32(a);
    default: return 0;
    }
}
void Sh2::write8(u32 a, u8 v) {
    switch (a >> 29) {
    case 0: case 1: bus_.write8(a, v); return;
    case 6: cache_data_[a & 0xFFF] = v; return;
    case 7: onchip_write8(a, v); return;
    default: return;  // associative purge / address array: no cache model
    }
}
void Sh2::write16(u32 a, u16 v) {
    switch (a >> 29) {
    case 0: case 1: bus_.write16(a, v); return;
    case 6: store_be16(&cache_data_[a & 0xFFE], v); return;
    case 7: onchip_write16(a, v); return;
    default: return;
    }
}
void Sh2::write32(u32 a, u32 v) {
    switch (a >> 29) {
    case 0: case 1: bus_.write32(a, v); return;
    case 6: store_be32(&cache_data_[a & 0xFFC], v); return;
    case 7: onchip_write32(a, v); return;
    default: return;
    }
}

TM_FORCEINLINE u16 Sh2::fetch(u32 a) {
    if ((a >> 29) <= 1) return bus_.read16(a);
    return read16(a);
}

// ---------------------------------------------------------------------------------
// Interrupts / exceptions
// ---------------------------------------------------------------------------------
void Sh2::set_irl(int level, int vector) {
    irl_level_ = level;
    irl_vector_ = vector;
}

void Sh2::raise_exception(u32 vector, int new_imask) {
    r[15] -= 4;
    write32(r[15], sr);
    r[15] -= 4;
    write32(r[15], pc);
    if (new_imask >= 0) sr = (sr & ~0xF0u) | (u32(new_imask) << 4);
    pc = read32(vbr + vector * 4);
}

void Sh2::check_interrupts() {
    int level = irl_level_;
    int vector = irl_vector_ >= 0 ? irl_vector_ : 64 + (irl_level_ >> 1);
    bool external = true;
    if (onchip_level_ > level) {
        level = onchip_level_;
        vector = onchip_vector_;
        external = false;
    }
    if (level == 0 || level <= int(imask())) return;
    sleeping = false;
    raise_exception(u32(vector), level);
    if (external && irl_ack) irl_ack(level);
    cycle_budget -= 13;
}

void Sh2::frt_input_capture() {
    frt_icr_ = frt_frc_;
    frt_ftcsr_ |= 0x80;  // ICF
    onchip_irq_eval();
}

// ---------------------------------------------------------------------------------
// Execution
// ---------------------------------------------------------------------------------
void Sh2::run(s32 cycles) {
    if (!enabled) { total_cycles += cycles; return; }
    cycle_budget += cycles;
    s32 start = cycle_budget;
    while (cycle_budget > 0 && enabled) {
        check_interrupts();
        if (sleeping) { cycle_budget = 0; break; }
        step();
    }
    s32 used = start - cycle_budget;
    total_cycles += used;
    frt_update(used);
}

void Sh2::step() {
    u16 op = fetch(pc);
    if (trace) trace(*this, pc, op);
    branched_ = false;
    u32 cur = pc;
    exec(op);
    if (!branched_) pc = cur + 2;
    cycle_budget -= 1;
}

// Decides whether [target, branch_pc] (plus the delay slot) is a pure polling
// loop: only loads, register moves, tests and compares, and no register carries a
// value from one pass to the next. Then every pass does the same thing until
// memory changes, which only something outside this CPU can do.
bool Sh2::idle_loop(u32 target, u32 branch_pc, bool has_slot) {
    const u32 end = branch_pc + (has_slot ? 2 : 0);
    u32 sum = 0;
    for (u32 a = target; a <= end; a += 2) sum = sum * 31 + fetch(a);
    IdleEntry& e = idle_cache_[(branch_pc >> 1) & 63];
    if (e.pc == branch_pc && e.sum == sum) return e.idle;
    e.pc = branch_pc;
    e.sum = sum;
    e.idle = false;

    u32 written = 0, carried = 0;  // register bit masks
    auto rd = [&](int reg) { if (!(written & (1u << reg))) carried |= 1u << reg; };
    auto wr = [&](int reg) { written |= 1u << reg; };
    for (u32 a = target; a <= end; a += 2) {
        if (a == branch_pc) continue;  // the branch itself only reads T
        const u16 op = fetch(a);
        const int n = (op >> 8) & 0xF, m = (op >> 4) & 0xF;
        switch (op >> 12) {
        case 0x6:
            switch (op & 0xF) {
            case 0x0: case 0x1: case 0x2: case 0x3:   // mov.x @Rm,Rn / mov Rm,Rn
            case 0xC: case 0xD: case 0xE: case 0xF:   // extu / exts
                rd(m); wr(n); break;
            default: return false;
            }
            break;
        case 0x5: rd(m); wr(n); break;                                  // mov.l @(d,Rm),Rn
        case 0x9: case 0xD: case 0xE: wr(n); break;                     // mov.w/l @(d,PC),Rn, mov #i,Rn
        case 0x2:
            if ((op & 0xF) == 0x8) { rd(n); rd(m); break; }             // tst Rm,Rn
            if ((op & 0xF) == 0x9) { rd(n); rd(m); wr(n); break; }      // and Rm,Rn
            return false;
        case 0x3:
            switch (op & 0xF) {
            case 0x0: case 0x2: case 0x3: case 0x6: case 0x7: rd(n); rd(m); break;  // cmp/xx
            default: return false;
            }
            break;
        case 0x4:
            if ((op & 0xFF) == 0x11 || (op & 0xFF) == 0x15) { rd(n); break; }  // cmp/pz, cmp/pl
            return false;
        case 0x8:
            if (n == 0x4 || n == 0x5) { rd(m); wr(0); break; }          // mov.b/w @(d,Rm),R0
            if (n == 0x8) { rd(0); break; }                              // cmp/eq #i,R0
            return false;
        case 0xC:
            if (n == 0x4 || n == 0x5 || n == 0x6) { wr(0); break; }     // mov.x @(d,GBR),R0
            if (n == 0x8) { rd(0); break; }                              // tst #i,R0
            if (n == 0x9) { rd(0); wr(0); break; }                       // and #i,R0
            return false;
        case 0x0:
            if (op == 0x0009) break;                                     // nop
            if ((op & 0xF) >= 0xC && (op & 0xF) <= 0xE) { rd(0); rd(m); wr(n); break; }  // mov.x @(R0,Rm),Rn
            return false;
        default: return false;
        }
    }
    e.idle = (written & carried) == 0;
    return e.idle;
}

void Sh2::delay_slot(u32 target) {
    u16 op = fetch(pc + 2);
    in_slot_ = true;
    exec(op);
    in_slot_ = false;
    pc = target;
    branched_ = true;
    cycle_budget -= 1;
}

void Sh2::op_div1(int n, int m) {
    u32 old_q = (sr & SR_Q) ? 1 : 0;
    u32 q = (r[n] & 0x80000000u) ? 1 : 0;
    u32 mbit = (sr & SR_M) ? 1 : 0;
    u32 tmp2 = r[m];
    r[n] = (r[n] << 1) | (sr & SR_T);
    u32 tmp0 = r[n];
    u32 tmp1;
    if (old_q == 0) {
        if (mbit == 0) {
            r[n] -= tmp2;
            tmp1 = r[n] > tmp0;
            q = q == 0 ? tmp1 : (tmp1 == 0);
        } else {
            r[n] += tmp2;
            tmp1 = r[n] < tmp0;
            q = q == 0 ? (tmp1 == 0) : tmp1;
        }
    } else {
        if (mbit == 0) {
            r[n] += tmp2;
            tmp1 = r[n] < tmp0;
            q = q == 0 ? tmp1 : (tmp1 == 0);
        } else {
            r[n] -= tmp2;
            tmp1 = r[n] > tmp0;
            q = q == 0 ? (tmp1 == 0) : tmp1;
        }
    }
    sr = (sr & ~(SR_Q | SR_T)) | (q ? SR_Q : 0) | (q == mbit ? SR_T : 0);
}

void Sh2::op_macl(int n, int m) {
    s32 a = s32(read32(r[n])); r[n] += 4;
    s32 b = s32(read32(r[m])); r[m] += 4;
    s64 mul = s64(a) * s64(b);
    s64 acc = s64((u64(mach) << 32) | macl);
    if (sr & SR_S) {
        // 48-bit saturating accumulate
        acc = (acc << 16) >> 16;
        s64 res = acc + mul;
        const s64 hi = 0x00007FFFFFFFFFFFLL, lo = -0x0000800000000000LL;
        if (res > hi) res = hi;
        if (res < lo) res = lo;
        acc = res;
    } else {
        acc += mul;
    }
    mach = u32(u64(acc) >> 32);
    macl = u32(acc);
    cycle_budget -= 2;
}

void Sh2::op_macw(int n, int m) {
    s16 a = s16(read16(r[n])); r[n] += 2;
    s16 b = s16(read16(r[m])); r[m] += 2;
    s32 mul = s32(a) * s32(b);
    if (sr & SR_S) {
        s64 res = s64(s32(macl)) + mul;
        if (res > 0x7FFFFFFF) { res = 0x7FFFFFFF; mach |= 1; }
        else if (res < -0x7FFFFFFFLL - 1) { res = -0x7FFFFFFFLL - 1; mach |= 1; }
        macl = u32(res);
    } else {
        s64 acc = s64((u64(mach) << 32) | macl) + mul;
        mach = u32(u64(acc) >> 32);
        macl = u32(acc);
    }
    cycle_budget -= 2;
}

#define RN r[n]
#define RM r[m]
#define TBIT (sr & SR_T)
#define SET_T(c) (sr = (c) ? (sr | SR_T) : (sr & ~SR_T))

void Sh2::exec(u16 op) {
    const int n = (op >> 8) & 0xF;
    const int m = (op >> 4) & 0xF;
    switch (op >> 12) {
    case 0x0:
        switch (op & 0xF) {
        case 0x2:
            switch (m) {
            case 0: RN = sr; return;
            case 1: RN = gbr; return;
            case 2: RN = vbr; return;
            }
            break;
        case 0x3:
            if (m == 0) {  // BSRF Rn
                u32 t = pc + 4 + RN;
                pr = pc + 4;
                delay_slot(t);
                cycle_budget -= 1;
                return;
            }
            if (m == 2) {  // BRAF Rn
                u32 t = pc + 4 + RN;
                delay_slot(t);
                cycle_budget -= 1;
                return;
            }
            break;
        case 0x4: write8(RN + r[0], u8(RM)); return;
        case 0x5: write16(RN + r[0], u16(RM)); return;
        case 0x6: write32(RN + r[0], RM); return;
        case 0x7: macl = RN * RM; cycle_budget -= 1; return;  // MUL.L
        case 0x8:
            switch (m) {
            case 0: sr &= ~SR_T; return;           // CLRT
            case 1: sr |= SR_T; return;            // SETT
            case 2: mach = macl = 0; return;       // CLRMAC
            }
            break;
        case 0x9:
            switch (m) {
            case 0: return;                                         // NOP
            case 1: sr &= ~(SR_M | SR_Q | SR_T); return;            // DIV0U
            case 2: RN = TBIT; return;                              // MOVT
            }
            break;
        case 0xA:
            switch (m) {
            case 0: RN = mach; return;
            case 1: RN = macl; return;
            case 2: RN = pr; return;
            }
            break;
        case 0xB:
            switch (m) {
            case 0: delay_slot(pr); cycle_budget -= 1; return;   // RTS
            case 1: sleeping = true; return;                     // SLEEP (pc advances)
            case 2: {                                            // RTE
                u32 npc = read32(r[15]); r[15] += 4;
                sr = read32(r[15]) & SR_MASK; r[15] += 4;
                delay_slot(npc);
                cycle_budget -= 3;
                return;
            }
            }
            break;
        case 0xC: RN = u32(s32(s8(read8(RM + r[0])))); return;
        case 0xD: RN = u32(s32(s16(read16(RM + r[0])))); return;
        case 0xE: RN = read32(RM + r[0]); return;
        case 0xF: op_macl(n, m); return;
        }
        break;

    case 0x1: write32(RN + ((op & 0xF) << 2), RM); return;

    case 0x2:
        switch (op & 0xF) {
        case 0x0: write8(RN, u8(RM)); return;
        case 0x1: write16(RN, u16(RM)); return;
        case 0x2: write32(RN, RM); return;
        case 0x4: write8(RN - 1, u8(RM)); RN -= 1; return;
        case 0x5: write16(RN - 2, u16(RM)); RN -= 2; return;
        case 0x6: write32(RN - 4, RM); RN -= 4; return;
        case 0x7: {  // DIV0S
            u32 q = RN >> 31, mm = RM >> 31;
            sr = (sr & ~(SR_Q | SR_M | SR_T)) | (q ? SR_Q : 0) | (mm ? SR_M : 0) | ((q ^ mm) ? SR_T : 0);
            return;
        }
        case 0x8: SET_T((RN & RM) == 0); return;
        case 0x9: RN &= RM; return;
        case 0xA: RN ^= RM; return;
        case 0xB: RN |= RM; return;
        case 0xC: {  // CMP/STR
            u32 t = RN ^ RM;
            SET_T(!(t & 0xFF000000) || !(t & 0x00FF0000) || !(t & 0x0000FF00) || !(t & 0x000000FF));
            return;
        }
        case 0xD: RN = (RN >> 16) | (RM << 16); return;  // XTRCT
        case 0xE: macl = u32(u16(RN)) * u32(u16(RM)); return;  // MULU.W
        case 0xF: macl = u32(s32(s16(RN)) * s32(s16(RM))); return;  // MULS.W
        }
        break;

    case 0x3:
        switch (op & 0xF) {
        case 0x0: SET_T(RN == RM); return;
        case 0x2: SET_T(RN >= RM); return;
        case 0x3: SET_T(s32(RN) >= s32(RM)); return;
        case 0x4: op_div1(n, m); return;
        case 0x5: { u64 res = u64(RN) * u64(RM); mach = u32(res >> 32); macl = u32(res); cycle_budget -= 1; return; }
        case 0x6: SET_T(RN > RM); return;
        case 0x7: SET_T(s32(RN) > s32(RM)); return;
        case 0x8: RN -= RM; return;
        case 0xA: {  // SUBC
            u32 tmp1 = RN - RM;
            u32 tmp0 = RN;
            RN = tmp1 - TBIT;
            SET_T((tmp0 < tmp1) || (tmp1 < RN));
            return;
        }
        case 0xB: {  // SUBV
            s64 res = s64(s32(RN)) - s64(s32(RM));
            RN = u32(res);
            SET_T(res > 0x7FFFFFFF || res < -0x7FFFFFFFLL - 1);
            return;
        }
        case 0xC: RN += RM; return;
        case 0xD: { s64 res = s64(s32(RN)) * s64(s32(RM)); mach = u32(u64(res) >> 32); macl = u32(res); cycle_budget -= 1; return; }
        case 0xE: {  // ADDC
            u32 tmp1 = RN + RM;
            u32 tmp0 = RN;
            RN = tmp1 + TBIT;
            SET_T((tmp0 > tmp1) || (tmp1 > RN));
            return;
        }
        case 0xF: {  // ADDV
            s64 res = s64(s32(RN)) + s64(s32(RM));
            RN = u32(res);
            SET_T(res > 0x7FFFFFFF || res < -0x7FFFFFFFLL - 1);
            return;
        }
        }
        break;

    case 0x4:
        if ((op & 0xF) == 0xF) { op_macw(n, m); return; }
        switch (op & 0xFF) {
        case 0x00: SET_T(RN & 0x80000000u); RN <<= 1; return;                    // SHLL
        case 0x01: SET_T(RN & 1); RN >>= 1; return;                               // SHLR
        case 0x02: RN -= 4; write32(RN, mach); return;
        case 0x03: RN -= 4; write32(RN, sr); return;
        case 0x04: { u32 c = RN >> 31; RN = (RN << 1) | c; SET_T(c); return; }    // ROTL
        case 0x05: { u32 c = RN & 1; RN = (RN >> 1) | (c << 31); SET_T(c); return; }  // ROTR
        case 0x06: mach = read32(RN); RN += 4; return;
        case 0x07: sr = read32(RN) & SR_MASK; RN += 4; return;
        case 0x08: RN <<= 2; return;
        case 0x09: RN >>= 2; return;
        case 0x0A: mach = RN; return;
        case 0x0B: { u32 t = RN; pr = pc + 4; delay_slot(t); cycle_budget -= 1; return; }  // JSR
        case 0x0E: sr = RN & SR_MASK; return;
        case 0x10: RN -= 1; SET_T(RN == 0); return;                                // DT
        case 0x11: SET_T(s32(RN) >= 0); return;                                    // CMP/PZ
        case 0x12: RN -= 4; write32(RN, macl); return;
        case 0x13: RN -= 4; write32(RN, gbr); return;
        case 0x15: SET_T(s32(RN) > 0); return;                                     // CMP/PL
        case 0x16: macl = read32(RN); RN += 4; return;
        case 0x17: gbr = read32(RN); RN += 4; return;
        case 0x18: RN <<= 8; return;
        case 0x19: RN >>= 8; return;
        case 0x1A: macl = RN; return;
        case 0x1B: {  // TAS.B
            u8 v = read8(RN);
            SET_T(v == 0);
            write8(RN, v | 0x80);
            cycle_budget -= 3;
            return;
        }
        case 0x1E: gbr = RN; return;
        case 0x20: SET_T(RN & 0x80000000u); RN <<= 1; return;                     // SHAL
        case 0x21: SET_T(RN & 1); RN = u32(s32(RN) >> 1); return;                  // SHAR
        case 0x22: RN -= 4; write32(RN, pr); return;
        case 0x23: RN -= 4; write32(RN, vbr); return;
        case 0x24: { u32 c = RN >> 31; RN = (RN << 1) | TBIT; SET_T(c); return; } // ROTCL
        case 0x25: { u32 c = RN & 1; RN = (RN >> 1) | (TBIT << 31); SET_T(c); return; }  // ROTCR
        case 0x26: pr = read32(RN); RN += 4; return;
        case 0x27: vbr = read32(RN); RN += 4; return;
        case 0x28: RN <<= 16; return;
        case 0x29: RN >>= 16; return;
        case 0x2A: pr = RN; return;
        case 0x2B: { u32 t = RN; delay_slot(t); cycle_budget -= 1; return; }       // JMP
        case 0x2E: vbr = RN; return;
        }
        break;

    case 0x5: RN = read32(RM + ((op & 0xF) << 2)); return;

    case 0x6:
        switch (op & 0xF) {
        case 0x0: RN = u32(s32(s8(read8(RM)))); return;
        case 0x1: RN = u32(s32(s16(read16(RM)))); return;
        case 0x2: RN = read32(RM); return;
        case 0x3: RN = RM; return;
        case 0x4: { u32 v = u32(s32(s8(read8(RM)))); if (n != m) RM += 1; RN = v; return; }
        case 0x5: { u32 v = u32(s32(s16(read16(RM)))); if (n != m) RM += 2; RN = v; return; }
        case 0x6: { u32 v = read32(RM); if (n != m) RM += 4; RN = v; return; }
        case 0x7: RN = ~RM; return;
        case 0x8: RN = (RM & 0xFFFF0000u) | ((RM & 0xFF) << 8) | ((RM >> 8) & 0xFF); return;
        case 0x9: RN = (RM >> 16) | (RM << 16); return;
        case 0xA: {  // NEGC
            u32 temp = 0 - RM;
            RN = temp - TBIT;
            SET_T((0 < temp) || (temp < RN));
            return;
        }
        case 0xB: RN = 0 - RM; return;
        case 0xC: RN = RM & 0xFF; return;
        case 0xD: RN = RM & 0xFFFF; return;
        case 0xE: RN = u32(s32(s8(RM))); return;
        case 0xF: RN = u32(s32(s16(RM))); return;
        }
        break;

    case 0x7: RN += u32(s32(s8(op & 0xFF))); return;

    case 0x8:
        switch (n) {
        case 0x0: write8(RM + (op & 0xF), u8(r[0])); return;
        case 0x1: write16(RM + ((op & 0xF) << 1), u16(r[0])); return;
        case 0x4: r[0] = u32(s32(s8(read8(RM + (op & 0xF))))); return;
        case 0x5: r[0] = u32(s32(s16(read16(RM + ((op & 0xF) << 1))))); return;
        case 0x8: SET_T(r[0] == u32(s32(s8(op & 0xFF)))); return;
        case 0x9:  // BT
        case 0xB:  // BF
            if (TBIT == (n == 0x9)) {
                const u32 b = pc, t = pc + 4 + (s32(s8(op & 0xFF)) << 1);
                pc = t; branched_ = true; cycle_budget -= 2;
                if (idle_skip) maybe_idle(t, b, false);
            }
            return;
        case 0xD:  // BT/S
        case 0xF:  // BF/S
            if (TBIT == (n == 0xD)) {
                const u32 b = pc, t = pc + 4 + (s32(s8(op & 0xFF)) << 1);
                delay_slot(t); cycle_budget -= 1;
                if (idle_skip) maybe_idle(t, b, true);
            }
            return;
        }
        break;

    case 0x9: RN = u32(s32(s16(read16(pc + 4 + ((op & 0xFF) << 1))))); return;

    case 0xA: {  // BRA
        s32 d = s32(op & 0xFFF);
        if (d & 0x800) d -= 0x1000;
        delay_slot(pc + 4 + (d << 1));
        cycle_budget -= 1;
        return;
    }
    case 0xB: {  // BSR
        s32 d = s32(op & 0xFFF);
        if (d & 0x800) d -= 0x1000;
        pr = pc + 4;
        delay_slot(pc + 4 + (d << 1));
        cycle_budget -= 1;
        return;
    }

    case 0xC: {
        const u32 imm = op & 0xFF;
        switch (n) {
        case 0x0: write8(gbr + imm, u8(r[0])); return;
        case 0x1: write16(gbr + (imm << 1), u16(r[0])); return;
        case 0x2: write32(gbr + (imm << 2), r[0]); return;
        case 0x3:  // TRAPA
            pc += 2;  // return address is the next instruction
            raise_exception(imm);
            branched_ = true;
            cycle_budget -= 7;
            return;
        case 0x4: r[0] = u32(s32(s8(read8(gbr + imm)))); return;
        case 0x5: r[0] = u32(s32(s16(read16(gbr + (imm << 1))))); return;
        case 0x6: r[0] = read32(gbr + (imm << 2)); return;
        case 0x7: r[0] = ((pc + 4) & ~3u) + (imm << 2); return;  // MOVA
        case 0x8: SET_T((r[0] & imm) == 0); return;
        case 0x9: r[0] &= imm; return;
        case 0xA: r[0] ^= imm; return;
        case 0xB: r[0] |= imm; return;
        case 0xC: SET_T((read8(gbr + r[0]) & imm) == 0); cycle_budget -= 2; return;
        case 0xD: write8(gbr + r[0], read8(gbr + r[0]) & imm); cycle_budget -= 2; return;
        case 0xE: write8(gbr + r[0], read8(gbr + r[0]) ^ imm); cycle_budget -= 2; return;
        case 0xF: write8(gbr + r[0], read8(gbr + r[0]) | imm); cycle_budget -= 2; return;
        }
        break;
    }

    case 0xD: RN = read32(((pc + 4) & ~3u) + ((op & 0xFF) << 2)); return;
    case 0xE: RN = u32(s32(s8(op & 0xFF))); return;

    case 0xF:
        if (hle_trap) {
            u32 before = pc;
            hle_trap(*this, op);
            if (pc != before) branched_ = true;
            return;
        }
        break;
    }

    // General illegal instruction (vector 4) / slot illegal (vector 6)
    TM_LOG(Sh2, "%s: illegal opcode %04X at %08X%s", name, op, pc, in_slot_ ? " (slot)" : "");
    raise_exception(in_slot_ ? 6 : 4);
    branched_ = true;
}

}  // namespace thunder
