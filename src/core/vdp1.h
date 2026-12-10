// ThunderMan - VDP1 (sprite / polygon processor)
#pragma once
#include "core/common.h"
#include <vector>

namespace thunder {

class StateIO;

struct Saturn;

class Vdp1 {
public:
    explicit Vdp1(Saturn& s);
    void reset();
    void sync_state(StateIO& io);

    u16 reg_read(u32 off);
    void reg_write(u32 off, u16 v);

    // Called at the frame change point (start of VBlank).
    void frame_change();

    u8* vram() { return vram_.data(); }
    u8* draw_fb() { return fb_[draw_].data(); }
    const u8* display_fb() const { return fb_[draw_ ^ 1].data(); }
    u8* fb_raw(int i) { return fb_[i].data(); }
    int display_index() const { return draw_ ^ 1; }
    bool fb_8bit() const { return (tvmr_ & 1) != 0; }

    // Frame skip: lists drawn this frame that would never be shown are not
    // drawn (still walked, for the clipping and local coordinates they set).
    // A list drawn at the frame change is shown two frames later (after the
    // next change), one started by the CPU (plot mode 1) one frame later.
    bool skip_at_change = false, skip_manual = false;
    u64 commands_drawn = 0;
    u64 pixels_plotted = 0, pixels_clipped = 0;
    u64 cmd_counts[16]{};

private:
    void draw_list(bool skip);
    void cmd_normal_sprite(const u16* c);
    void cmd_scaled_sprite(const u16* c);
    void cmd_distorted(const u16* c, bool textured);
    void cmd_line(const u16* c, int points, bool closed);
    void erase();

    struct Tex {
        u16 pmod, colr, srca, w, h, ctrl;
    };
    // Fetches a texel. Returns false when transparent.
    bool texel(const Tex& t, int u, int v, u16& out, bool& end_code);
    void plot(int x, int y, u16 color, u16 pmod, u16 gouraud);
    bool clip(int x, int y, u16 pmod) const;

    Saturn& s_;
    std::vector<u8> vram_;
    std::vector<u8> fb_[2];
    int draw_ = 0;

    u16 tvmr_ = 0, fbcr_ = 0, ptmr_ = 0, ewdr_ = 0, ewlr_ = 0, ewrr_ = 0;
    u16 edsr_ = 0, lopr_ = 0, copr_ = 0;
    bool manual_change_ = false, manual_erase_ = false;

    s32 local_x_ = 0, local_y_ = 0;
    s32 sys_clip_x_ = 319, sys_clip_y_ = 223;
    s32 user_clip_x0_ = 0, user_clip_y0_ = 0, user_clip_x1_ = 319, user_clip_y1_ = 223;
    int fb_width_ = 512;
};

}  // namespace thunder
