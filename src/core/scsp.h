// ThunderMan - SCSP (Saturn Custom Sound Processor) and its 68EC000 sound CPU
//
// Implemented: 512 KB sound RAM, the 68000 (Musashi core) with its memory map,
// the register file, timers A/B/C, 68000 and main-CPU interrupt logic, SCSP DMA,
// 32-slot PCM synthesis (8/16-bit, loop modes, pitch, ADSR envelope, total level,
// FM modulation through the sound stack, pitch/amplitude LFO, noise), direct
// output with pan and master volume, and the CD-DA (EXTS) mix.
// Effect DSP: 128-step microprogram with TEMP/MEMS/MIXS/EFREG and a ring buffer in
// sound RAM (reverb, echo). Not emulated: MIDI.
#pragma once
#include "core/common.h"
#include <deque>
#include <mutex>
#include <vector>

namespace thunder {

class StateIO;

struct Saturn;

class Scsp {
public:
    static constexpr int kSampleRate = 44100;
    static constexpr int kCyclesPerSample = 256;  // 68EC000 at 11.2896 MHz

    explicit Scsp(Saturn& s);
    void reset();
    void sync_state(StateIO& io);

    u8* ram() { return ram_.data(); }
    u16 reg_read16(u32 off);
    void reg_write16(u32 off, u16 v);

    void set_sound_cpu(bool on);
    bool sound_cpu_on() const { return cpu_on_; }

    // Advances the sound CPU and generates `samples` output samples.
    void run_samples(int samples);

    // Pulls mixed stereo output (s16 interleaved). Returns frames written.
    size_t pull_audio(s16* out, size_t frames);
    size_t queued_frames();

    // 68000 bus (called from the Musashi callbacks)
    u32 m68k_read8(u32 a);
    u32 m68k_read16(u32 a);
    void m68k_write8(u32 a, u32 v);
    void m68k_write16(u32 a, u32 v);

    u64 m68k_cycles = 0;
    u64 samples_generated = 0;
    u64 cdda_frames = 0, cdda_underruns = 0;
    u64 key_ons = 0;
    int music_volume = 256;  // CD-DA (music) level, 0..256; set by the frontend
    int dsp_program_steps() const { return dsp_.last_step + 1; }

private:
    enum EgState : u8 { EG_ATTACK, EG_DECAY1, EG_DECAY2, EG_RELEASE, EG_OFF };
    struct Slot {
        // decoded from registers on demand
        u32 phase = 0;       // 16.16 sample position
        s32 env = 0x3FF << 16;  // attenuation 16.16, 0 = loudest, 0x3FF = silent
        EgState state = EG_OFF;
        bool backwards = false;
        bool looped = false;
        bool key = false;    // latched KYONB from the last KYONEX
        u8 lfo_phase = 0;
        u32 lfo_count = 0;
        s16 last_out = 0;
    };

    u16 sreg(int slot, int word) const { return load_be16(&regs_[slot * 0x20 + word * 2]); }
    u16 creg(u32 off) const { return load_be16(&regs_[off]); }
    void set_creg(u32 off, u16 v) { store_be16(&regs_[off], v); }

    void key_on_off();
    void update_68k_irq();
    void update_main_irq();
    void raise(int bit);
    void timers_step();
    void dma();
    s32 eg_rate(int slot, int rate) const;
    void slot_step(int i, s32& out_l, s32& out_r);
    s16 read_sample(int i, s32 pos) const;
    void dsp_run();
    void dsp_find_last_step();
    s32 efsdl_gain(int slot, bool left) const;

    struct Dsp {
        s32 temp[128]{};   // 24-bit work registers
        s32 mems[32]{};    // 24-bit memory input registers
        s32 mixs[16]{};    // 20-bit slot send accumulators
        s32 efreg[16]{};   // 16-bit effect outputs
        s32 exts[2]{};     // 16-bit external inputs (CD-DA)
        s32 acc = 0, frc_reg = 0, y_reg = 0, adrs_reg = 0, memval = 0;
        u32 dec = 0;
        int last_step = -1;
        bool dirty = true;
    } dsp_;

    Saturn& s_;
    std::vector<u8> ram_;
    std::vector<u8> regs_;
    Slot slots_[32];
    s16 stack_[64]{};
    u32 stack_pos_ = 0;
    u32 noise_ = 1;
    u32 timer_count_[3]{};
    u32 timer_pre_[3]{};
    u16 scipd_ = 0, mcipd_ = 0;
    bool main_irq_line_ = false;
    bool cpu_on_ = false;
    s32 cycle_debt_ = 0;
    u32 sample_counter_ = 0;
    bool cd_primed_ = false;  // CD-DA buffered far enough ahead to play without gaps
    std::vector<s16> line_buf_;
    std::mutex out_mtx_;
    std::deque<s16> out_;
};

}  // namespace thunder
