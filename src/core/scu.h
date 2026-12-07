// ThunderMan - SCU (System Control Unit): interrupts, DMA, timers, DSP registers
#pragma once
#include "core/common.h"

namespace thunder {

class StateIO;

struct Saturn;

class Scu {
public:
    enum Irq : int {
        VBlankIn = 0, VBlankOut, HBlankIn, Timer0, Timer1, DspEnd, SoundRequest, SystemManager,
        PadInterrupt, Level2DmaEnd, Level1DmaEnd, Level0DmaEnd, DmaIllegal, SpriteDrawEnd,
        Count
    };

    explicit Scu(Saturn& s) : s_(s) {}
    void reset();
    void sync_state(StateIO& io);

    u32 read32(u32 off);
    void write32(u32 off, u32 v);

    void raise(Irq irq);
    void update_irl();
    void acknowledge(int level);

    // Timing hooks called by the scheduler.
    void on_hblank_in(int line);
    void on_vblank_in();
    void on_vblank_out();

    u32 ims = 0xBFFF;   // interrupt mask (1 = masked)
    u32 ist = 0;        // interrupt status (pending)

private:
    void dma_start(int level);
    void dma_transfer(int level, u32 src, u32 dst, u32 count);

    struct Dma { u32 r = 0, w = 0, c = 0, ad = 0x101, en = 0, md = 0x7; };
    Saturn& s_;
    Dma dma_[3];
    u32 t0c_ = 0, t1s_ = 0, t1md_ = 0;
    u32 line_counter_ = 0;
    u32 asr0_ = 0, asr1_ = 0, aref_ = 0, rsel_ = 0, aiack_ = 0;
    u32 dsp_ppaf_ = 0, dsp_pda_ = 0;
    u32 dsp_prog_[256]{};
    u32 dsp_data_[4][64]{};
    u32 dsp_ram_page_ = 0, dsp_ram_addr_ = 0;
    bool warned_dsp_ = false;
};

}  // namespace thunder
