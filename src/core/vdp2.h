// ThunderMan - VDP2 (background / compositing processor)
#pragma once
#include "core/common.h"
#include <vector>

namespace thunder {

class StateIO;

struct Saturn;

class Vdp2 {
public:
    explicit Vdp2(Saturn& s);
    void reset();
    void sync_state(StateIO& io);

    u16 reg_read(u32 off);
    void reg_write(u32 off, u16 v);

    u8* vram() { return vram_.data(); }
    u8* cram() { return cram_.data(); }

    // Display geometry for the current TVMD
    int width() const;
    int height() const;

    void begin_frame();
    void render_line(int y);

    // One normal background layer (0..3) on its own, for the frontend's level map:
    // frame_w x frame_h RGBA, alpha 0 where the layer is transparent.
    void render_layer(int n, std::vector<u32>& out);
    // One pattern (character) of a cell-mode layer, as its pattern name data gives it
    struct PatternName {
        u32 charnum = 0;   // in 0x20-byte units
        u32 palette = 0;
        bool hf = false, vf = false;
    };
    // The pattern under position (px, py) of layer n's map (scroll already applied by the
    // caller, wrapped to the map). Returns the pattern's size in dots (8 or 16), 0 for a
    // bitmap layer. Used by the frontend to draw a whole level from the game's block map.
    int pattern_at(int n, int px, int py, PatternName& out) const;
    // Pattern size in 0x20-byte character units (a 16x16 256-colour pattern is 8)
    int pattern_units(int n) const;
    // Draws one pattern of layer n as RGBA (alpha 0 where transparent), size x size dots.
    void draw_pattern(int n, const PatternName& pn, u32* out, int stride) const;

    // Integer screen scroll of NBG0/NBG1 (SCXIN/SCYIN), 0 for NBG2/3
    int scroll_x(int n) const { return n < 2 ? int(regs_[(0x70 + n * 0x10) >> 1] & 0x7FF) : 0; }
    int scroll_y(int n) const { return n < 2 ? int(regs_[(0x74 + n * 0x10) >> 1] & 0x7FF) : 0; }
    bool layer_on(int n) const { return (regs_[0x20 >> 1] >> n) & 1; }
    int layer_prio(int n) const { return n < 4 ? (regs_[(0xF8 + (n >> 1) * 2) >> 1] >> ((n & 1) * 8)) & 7 : 0; }

    // Timing state, driven by the scheduler
    int line = 0;
    bool vblank = false, hblank = false, odd = false;

    // Final RGBA8888 frame (row stride kMaxW)
    static constexpr int kMaxW = 704, kMaxH = 512;
    std::vector<u32> frame;
    int frame_w = 320, frame_h = 224;
    bool skip_render = false;   // leave `frame` as it is this frame (power saver: half frame rate)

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
    // Window 0 and 1 on one line
    struct Windows {
        bool on[2] = {};
        int xs[2] = {}, xe[2] = {};
        bool area(u8 ctl, int x, u8 sprite_win) const;  // inside this control byte's window area?
    };
    u16 reg(u32 off) const { u32 i = (off & 0x1FE) >> 1; return i < 0x90 ? regs_[i] : 0; }
    u32 cram_color(u32 index) const;
    Windows line_windows(int y) const;
    void draw_nbg(int n, int y, Pixel* out);
    // Sprite layer; `win`: sprite window dots, `shadow`: priority of shadow dots (0 = none)
    void draw_sprite(int y, Pixel* out, u8* win, u8* shadow);

    Saturn& s_;
    std::vector<u8> vram_;
    std::vector<u8> cram_;
    u16 regs_[0x90]{};
    bool warned_rbg_ = false;
};

}  // namespace thunder
