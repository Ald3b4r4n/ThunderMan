// ThunderMan - VDP2 (background / compositing processor)
#pragma once
#include "core/common.h"
#include <vector>

namespace thunder {

struct Saturn;

class Vdp2 {
public:
    explicit Vdp2(Saturn& s);
    void reset();

    u16 reg_read(u32 off);
    void reg_write(u32 off, u16 v);

    u8* vram() { return vram_.data(); }
    u8* cram() { return cram_.data(); }

    // Display geometry for the current TVMD
    int width() const;
    int height() const;

    void begin_frame();
    void render_line(int y);

    // Timing state, driven by the scheduler
    int line = 0;
    bool vblank = false, hblank = false, odd = false;

    // Final RGBA8888 frame (row stride kMaxW)
    static constexpr int kMaxW = 704, kMaxH = 512;
    std::vector<u32> frame;
    int frame_w = 320, frame_h = 224;

    u64 lines_rendered = 0;
    bool display_on() const { return (regs_[0] & 0x8000) != 0; }
    const u16* raw_regs() const { return regs_; }

private:
    struct Pixel {
        u32 rgb;       // 0x00BBGGRR
        u8 prio;       // 0 = transparent
        u8 layer;      // 0..3 NBG, 4 RBG0, 5 back, 6 sprite
        bool cc;       // color calculation enabled for this pixel
        u8 ratio;      // 0..31
    };
    u16 reg(u32 off) const { u32 i = (off & 0x1FE) >> 1; return i < 0x90 ? regs_[i] : 0; }
    u32 cram_color(u32 index) const;
    void draw_nbg(int n, int y, Pixel* out);
    void draw_sprite(int y, Pixel* out);

    Saturn& s_;
    std::vector<u8> vram_;
    std::vector<u8> cram_;
    u16 regs_[0x90]{};
    bool warned_rbg_ = false, warned_vcs_ = false, warned_win_ = false;
};

}  // namespace thunder
