// ThunderMan - Hitachi SH-2 (SH7604) CPU core
#pragma once
#include "core/common.h"
#include <functional>

namespace thunder {

class StateIO;

class Bus;

class Sh2 {
public:
    enum : u32 { SR_T = 1u << 0, SR_S = 1u << 1, SR_Q = 1u << 8, SR_M = 1u << 9, SR_MASK = 0x3F3 };

    Sh2(Bus& bus, const char* name);

    void reset(u32 pc, u32 sp);
    void sync_state(StateIO& io);
    // Runs until at least `cycles` cycles were consumed (or the CPU sleeps).
    void run(s32 cycles);
    void step();

    // External interrupt line (IRL). level 0 clears it. vector < 0 means auto-vector (64 + level/2).
    void set_irl(int level, int vector);
    // Free-running timer input capture (MINIT/SINIT on the Saturn).
    void frt_input_capture();

    u32 imask() const { return (sr >> 4) & 0xF; }

    // Memory access as seen by this CPU (handles cache areas and on-chip modules).
    u8 read8(u32 a);
    u16 read16(u32 a);
    u32 read32(u32 a);
    void write8(u32 a, u8 v);
    void write16(u32 a, u16 v);
    void write32(u32 a, u32 v);

    // Register file. Public on purpose: the HLE layer and the debugger poke it.
    u32 r[16]{};
    u32 sr = 0xF0, gbr = 0, vbr = 0, mach = 0, macl = 0, pr = 0, pc = 0;

    const char* name;
    bool enabled = true;      // slave CPU is held in reset until SMPC SSHON
    bool sleeping = false;
    u64 total_cycles = 0;
    s32 cycle_budget = 0;

    // Called for 0xFxxx opcodes (illegal on SH-2); used as HLE traps.
    std::function<void(Sh2&, u16)> hle_trap;
    // Called when an external (IRL) interrupt is accepted (interrupt acknowledge cycle).
    std::function<void(int level)> irl_ack;
    // Optional per-instruction trace hook (debug builds / --trace).
    std::function<void(Sh2&, u32 pc, u16 op)> trace;

    // Pushes an exception frame and vectors through VBR.
    void raise_exception(u32 vector, int new_imask = -1);
    u64 idle_cycles = 0;       // cycles given up in idle loops (statistics)
    bool idle_skip = true;

private:
    void exec(u16 op);
    void delay_slot(u32 target);
    void check_interrupts();
    u16 fetch(u32 a);

    // Idle-loop skipping: a short backward branch whose loop only reads memory and
    // tests it (waiting for an interrupt, the other CPU or DMA) gives up the rest of
    // the current time slice instead of spinning through it.
    bool idle_loop(u32 target, u32 branch_pc, bool has_slot);
    void maybe_idle(u32 target, u32 branch_pc, bool has_slot) {
        if (target < branch_pc && branch_pc - target <= 16 && idle_loop(target, branch_pc, has_slot) && cycle_budget > 0) {
            idle_cycles += u64(cycle_budget);
            cycle_budget = 0;
        }
    }
    struct IdleEntry { u32 pc = 0xFFFFFFFF, sum = 0; bool idle = false; };
    IdleEntry idle_cache_[64];

    void op_div1(int n, int m);
    void op_macl(int n, int m);
    void op_macw(int n, int m);

    // ---- on-chip peripherals (sh2_onchip.cpp) ----
    u8 onchip_read8(u32 a);
    u16 onchip_read16(u32 a);
    u32 onchip_read32(u32 a);
    void onchip_write8(u32 a, u8 v);
    void onchip_write16(u32 a, u16 v);
    void onchip_write32(u32 a, u32 v);
    void divu_start32();
    void divu_start64();
    void frt_update(s32 cycles);
    void dmac_run(int ch);
    void onchip_irq_eval();

    Bus& bus_;
    bool branched_ = false;
    bool in_slot_ = false;

    int irl_level_ = 0;
    int irl_vector_ = -1;
    int onchip_level_ = 0;
    int onchip_vector_ = 0;

    u8 cache_data_[0x1000]{};
    u8 ccr_ = 0;

    // INTC
    u16 ipra_ = 0, iprb_ = 0, vcra_ = 0, vcrb_ = 0, vcrc_ = 0, vcrd_ = 0, vcrwdt_ = 0, icr_ = 0;
    u32 vcrdiv_ = 0;
    u32 vcrdma_[2]{};
    // DIVU
    u32 dvsr_ = 0, dvcr_ = 0, dvdnth_ = 0, dvdntl_ = 0;
    // FRT
    u8 frt_tier_ = 0x01, frt_ftcsr_ = 0, frt_tcr_ = 0, frt_tocr_ = 0xE0, frt_temp_ = 0;
    u16 frt_frc_ = 0, frt_ocra_ = 0xFFFF, frt_ocrb_ = 0xFFFF, frt_icr_ = 0;
    u32 frt_frac_ = 0;
    // WDT
    u8 wtcsr_ = 0x18, wtcnt_ = 0, rstcsr_ = 0x1F;
    // DMAC
    u32 dma_sar_[2]{}, dma_dar_[2]{}, dma_tcr_[2]{}, dma_chcr_[2]{};
    u32 dmaor_ = 0;
    u8 drcr_[2]{};
    // BSC and misc (stored, not modelled)
    u32 bsc_[8]{};
    u8 sbycr_ = 0;
};

}  // namespace thunder
