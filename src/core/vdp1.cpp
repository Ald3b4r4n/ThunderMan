// ThunderMan - VDP1 software renderer
#include "core/vdp1.h"
#include "core/saturn.h"
#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <functional>

namespace thunder {

Vdp1::Vdp1(Saturn& s) : s_(s), vram_(0x80000), fb_{std::vector<u8>(0x40000), std::vector<u8>(0x40000)} {}

void Vdp1::reset() {
    std::fill(vram_.begin(), vram_.end(), 0);
    for (auto& f : fb_) std::fill(f.begin(), f.end(), 0);
    tvmr_ = fbcr_ = ptmr_ = ewdr_ = ewlr_ = ewrr_ = 0;
    edsr_ = lopr_ = copr_ = 0;
    draw_ = 0;
    local_x_ = local_y_ = 0;
}

u16 Vdp1::reg_read(u32 off) {
    switch (off & 0x1E) {
    case 0x10: return edsr_;
    case 0x12: return lopr_;
    case 0x14: return copr_;
    case 0x16: return u16(0x1000 | (ptmr_ & 3) << 8 | (fbcr_ & 0x1F) << 3 | (tvmr_ & 7));
    }
    return 0;
}

void Vdp1::reg_write(u32 off, u16 v) {
    switch (off & 0x1E) {
    case 0x00: tvmr_ = v & 0xF; fb_width_ = (tvmr_ & 1) ? 1024 : 512; return;
    case 0x02:
        fbcr_ = v & 0x1F;
        manual_change_ = (v & 3) == 3;
        manual_erase_ = (v & 3) == 2;
        return;
    case 0x04:
        ptmr_ = v & 3;
        if (ptmr_ == 1) draw_list(skip_manual);
        return;
    case 0x06: ewdr_ = v; return;
    case 0x08: ewlr_ = v; return;
    case 0x0A: ewrr_ = v; return;
    case 0x0C: return;  // ENDR: drawing is instantaneous, nothing to abort
    }
}

void Vdp1::erase() {
    // In 16 bpp mode X is in units of 8 pixels (bits 9..14 / 9..15), Y in lines.
    int x1 = ((ewlr_ >> 9) & 0x3F) * 8, y1 = ewlr_ & 0x1FF;
    int x3 = ((ewrr_ >> 9) & 0x7F) * 8, y3 = ewrr_ & 0x1FF;
    if (x3 == 0 || x3 > 512) x3 = 512;
    if (y3 > 255) y3 = 255;
    u8* fb = draw_fb();
    for (int y = y1; y <= y3; y++)
        for (int x = x1; x < x3; x++) store_be16(fb + (y * 512 + x) * 2, ewdr_);
}

void Vdp1::frame_change() {
    bool swap = !(fbcr_ & 2) || manual_change_;
    if (swap) {
        draw_ ^= 1;
        edsr_ = u16((edsr_ & 2) ? 1 : 0);  // BEF <- CEF, CEF cleared
        if (!(fbcr_ & 2)) erase();
    }
    if (manual_erase_) {
        // Erase the display buffer: it becomes the drawing buffer at the next change.
        int keep = draw_;
        draw_ ^= 1;
        erase();
        draw_ = keep;
    }
    manual_change_ = manual_erase_ = false;
    if (ptmr_ == 2) draw_list(skip_at_change);
}

// ---------------------------------------------------------------------------------
bool Vdp1::clip(int x, int y, u16 pmod) const {
    if (x < 0 || y < 0 || x > sys_clip_x_ || y > sys_clip_y_ || x >= 512 || y >= 256) return false;
    if (pmod & 0x0400) {  // user clipping enabled
        bool inside = x >= user_clip_x0_ && x <= user_clip_x1_ && y >= user_clip_y0_ && y <= user_clip_y1_;
        if ((pmod & 0x0200) ? inside : !inside) return false;
    }
    return true;
}

static inline u16 gouraud_apply(u16 c, u16 g) {
    int r = (c & 0x1F) + (g & 0x1F) - 16;
    int gg = ((c >> 5) & 0x1F) + ((g >> 5) & 0x1F) - 16;
    int b = ((c >> 10) & 0x1F) + ((g >> 10) & 0x1F) - 16;
    r = std::clamp(r, 0, 31);
    gg = std::clamp(gg, 0, 31);
    b = std::clamp(b, 0, 31);
    return u16((c & 0x8000) | (b << 10) | (gg << 5) | r);
}

void Vdp1::plot(int x, int y, u16 color, u16 pmod, u16 gouraud) {
    if (!clip(x, y, pmod)) { pixels_clipped++; return; }
    pixels_plotted++;
    if ((pmod & 0x0100) && ((x ^ y) & 1)) return;  // mesh
    u8* p = draw_fb() + (y * 512 + x) * 2;
    if (pmod & 0x8000) {  // MSB on: only set bit 15 of the existing pixel
        store_be16(p, u16(load_be16(p) | 0x8000));
        return;
    }
    switch (pmod & 7) {
    case 0: break;
    case 1: {  // shadow
        u16 d = load_be16(p);
        if (d & 0x8000) color = u16(0x8000 | ((d >> 1) & 0x3DEF));
        else return;
        break;
    }
    case 2:  // half luminance
        if (color & 0x8000) color = u16(0x8000 | ((color >> 1) & 0x3DEF));
        break;
    case 3: {  // half transparency
        u16 d = load_be16(p);
        if ((d & 0x8000) && (color & 0x8000))
            color = u16(0x8000 | (((color & 0x7BDE) + (d & 0x7BDE)) >> 1));
        break;
    }
    case 4:
        if (color & 0x8000) color = gouraud_apply(color, gouraud);
        break;
    case 6:
        if (color & 0x8000) color = u16(0x8000 | ((gouraud_apply(color, gouraud) >> 1) & 0x3DEF));
        break;
    case 7: {
        if (color & 0x8000) color = gouraud_apply(color, gouraud);
        u16 d = load_be16(p);
        if ((d & 0x8000) && (color & 0x8000))
            color = u16(0x8000 | (((color & 0x7BDE) + (d & 0x7BDE)) >> 1));
        break;
    }
    default: break;
    }
    store_be16(p, color);
}

bool Vdp1::texel(const Tex& t, int u, int v, u16& out, bool& end_code) {
    const u32 base = u32(t.srca) * 8;
    const bool spd = (t.pmod & 0x40) != 0;
    const bool ecd = (t.pmod & 0x80) != 0;
    const int cm = (t.pmod >> 3) & 7;
    end_code = false;
    switch (cm) {
    case 0: case 1: {
        u32 a = (base + u32(v * t.w + u) / 2) & 0x7FFFF;
        u8 b = vram_[a];
        u8 pix = (u & 1) ? (b & 0xF) : (b >> 4);
        if (pix == 0xF && !ecd) { end_code = true; return false; }
        if (pix == 0 && !spd) return false;
        if (cm == 0) out = u16((t.colr & 0xFFF0) | pix);
        else out = load_be16(&vram_[(u32(t.colr) * 8 + pix * 2) & 0x7FFFE]);
        return true;
    }
    case 2: case 3: case 4: {
        u8 pix = vram_[(base + u32(v * t.w + u)) & 0x7FFFF];
        if (pix == 0xFF && !ecd) { end_code = true; return false; }
        if (pix == 0 && !spd) return false;
        if (cm == 2) out = u16((t.colr & 0xFFC0) | (pix & 0x3F));
        else if (cm == 3) out = u16((t.colr & 0xFF80) | (pix & 0x7F));
        else out = u16((t.colr & 0xFF00) | pix);
        return true;
    }
    case 5: {
        u16 pix = load_be16(&vram_[(base + u32(v * t.w + u) * 2) & 0x7FFFE]);
        if (pix == 0x7FFF && !ecd) { end_code = true; return false; }
        if (pix == 0 && !spd) return false;
        out = pix;
        return true;
    }
    }
    return false;
}

static inline u16 bilerp_gouraud(const u16 g[4], float s, float t) {
    auto ch = [&](int sh) {
        float a = float((g[0] >> sh) & 0x1F), b = float((g[1] >> sh) & 0x1F);
        float c = float((g[2] >> sh) & 0x1F), d = float((g[3] >> sh) & 0x1F);
        float top = a + (b - a) * s, bot = d + (c - d) * s;
        return int(top + (bot - top) * t + 0.5f) & 0x1F;
    };
    return u16(ch(0) | (ch(5) << 5) | (ch(10) << 10));
}

// Axis-aligned textured rectangle shared by normal and scaled sprites.
static void draw_rect(Vdp1& vdp, int x0, int y0, int dw, int dh, bool hflip, bool vflip,
                      int tw, int th, const std::function<bool(int, int, u16&, bool&)>& tex,
                      const std::function<void(int, int, u16, float, float)>& put) {
    if (dw <= 0 || dh <= 0 || tw <= 0 || th <= 0) return;
    for (int dy = 0; dy < dh; dy++) {
        int v = int(s64(dy) * th / dh);
        if (vflip) v = th - 1 - v;
        int ends = 0;
        for (int dx = 0; dx < dw; dx++) {
            int u = int(s64(dx) * tw / dw);
            if (hflip) u = tw - 1 - u;
            u16 c;
            bool end;
            if (tex(u, v, c, end)) put(x0 + dx, y0 + dy, c, float(dx) / float(dw), float(dy) / float(dh));
            else if (end && ++ends >= 2) break;
        }
    }
    (void)vdp;
}

void Vdp1::cmd_normal_sprite(const u16* c) {
    Tex t{c[2], c[3], c[4], u16(((c[5] >> 8) & 0x3F) * 8), u16(c[5] & 0xFF), c[0]};
    int x = s16(c[6]) + local_x_, y = s16(c[7]) + local_y_;
    u16 g[4]{};
    if ((t.pmod & 4)) for (int i = 0; i < 4; i++) g[i] = load_be16(&vram_[(u32(c[14]) * 8 + i * 2) & 0x7FFFE]);
    draw_rect(*this, x, y, t.w, t.h, c[0] & 0x10, c[0] & 0x20, t.w, t.h,
              [&](int u, int v, u16& o, bool& e) { return texel(t, u, v, o, e); },
              [&](int px, int py, u16 col, float s, float tt) { plot(px, py, col, t.pmod, (t.pmod & 4) ? bilerp_gouraud(g, s, tt) : 0); });
}

void Vdp1::cmd_scaled_sprite(const u16* c) {
    Tex t{c[2], c[3], c[4], u16(((c[5] >> 8) & 0x3F) * 8), u16(c[5] & 0xFF), c[0]};
    int zp = (c[0] >> 8) & 0xF;
    int xa = s16(c[6]), ya = s16(c[7]);
    int x0, y0, x1, y1;
    if (zp == 0) {
        x0 = xa; y0 = ya;
        x1 = s16(c[10]); y1 = s16(c[11]);
    } else {
        int w = s16(c[8]), h = s16(c[9]);
        int hx = zp & 3, vy = (zp >> 2) & 3;
        x0 = hx == 2 ? xa - w / 2 : hx == 3 ? xa - w : xa;
        y0 = vy == 2 ? ya - h / 2 : vy == 3 ? ya - h : ya;
        x1 = x0 + w;
        y1 = y0 + h;
    }
    bool hf = (c[0] & 0x10) != 0, vf = (c[0] & 0x20) != 0;
    if (x1 < x0) { std::swap(x0, x1); hf = !hf; }
    if (y1 < y0) { std::swap(y0, y1); vf = !vf; }
    u16 g[4]{};
    if ((t.pmod & 4)) for (int i = 0; i < 4; i++) g[i] = load_be16(&vram_[(u32(c[14]) * 8 + i * 2) & 0x7FFFE]);
    draw_rect(*this, x0 + local_x_, y0 + local_y_, x1 - x0 + 1, y1 - y0 + 1, hf, vf, t.w, t.h,
              [&](int u, int v, u16& o, bool& e) { return texel(t, u, v, o, e); },
              [&](int px, int py, u16 col, float s, float tt) { plot(px, py, col, t.pmod, (t.pmod & 4) ? bilerp_gouraud(g, s, tt) : 0); });
}

// Distorted sprites and polygons: VDP1 walks the left (A->D) and right (B->C) edges and
// draws one textured line per step, plotting an extra pixel on diagonal moves so the
// quad has no holes.
void Vdp1::cmd_distorted(const u16* c, bool textured) {
    Tex t{c[2], c[3], c[4], u16(((c[5] >> 8) & 0x3F) * 8), u16(c[5] & 0xFF), c[0]};
    if (!textured) { t.w = 1; t.h = 1; }
    int ax = s16(c[6]) + local_x_, ay = s16(c[7]) + local_y_;
    int bx = s16(c[8]) + local_x_, by = s16(c[9]) + local_y_;
    int cx = s16(c[10]) + local_x_, cy = s16(c[11]) + local_y_;
    int dx = s16(c[12]) + local_x_, dy = s16(c[13]) + local_y_;
    u16 g[4]{};
    const bool gour = (t.pmod & 4) != 0;
    if (gour) for (int i = 0; i < 4; i++) g[i] = load_be16(&vram_[(u32(c[14]) * 8 + i * 2) & 0x7FFFE]);
    const bool hf = (c[0] & 0x10) != 0, vf = (c[0] & 0x20) != 0;

    int len_l = std::max(std::abs(dx - ax), std::abs(dy - ay));
    int len_r = std::max(std::abs(cx - bx), std::abs(cy - by));
    int steps = std::max(len_l, len_r);
    if (steps > 2048) return;  // garbage coordinates
    for (int i = 0; i <= steps; i++) {
        float f = steps ? float(i) / float(steps) : 0.f;
        int lx = int(ax + (dx - ax) * f + (dx >= ax ? 0.5f : -0.5f));
        int ly = int(ay + (dy - ay) * f + (dy >= ay ? 0.5f : -0.5f));
        int rx = int(bx + (cx - bx) * f + (cx >= bx ? 0.5f : -0.5f));
        int ry = int(by + (cy - by) * f + (cy >= by ? 0.5f : -0.5f));
        int v = textured ? std::min(int(f * t.h), t.h - 1) : 0;
        if (vf) v = t.h - 1 - v;
        // Bresenham from L to R with texture u stepping
        int ddx = std::abs(rx - lx), ddy = std::abs(ry - ly);
        int sx = lx < rx ? 1 : -1, sy = ly < ry ? 1 : -1;
        int n = std::max(ddx, ddy);
        int err = ddx - ddy;
        int x = lx, y = ly;
        int ends = 0;
        for (int k = 0; k <= n; k++) {
            float s = n ? float(k) / float(n) : 0.f;
            u16 col = c[3];
            bool draw = true;
            if (textured) {
                int u = std::min(int(s * t.w), t.w - 1);
                if (hf) u = t.w - 1 - u;
                bool end;
                draw = texel(t, u, v, col, end);
                if (!draw && end && ++ends >= 2) break;
            }
            u16 gg = gour ? bilerp_gouraud(g, s, f) : 0;
            if (draw) plot(x, y, col, t.pmod, gg);
            int e2 = 2 * err;
            if (e2 > -ddy && e2 < ddx) {
                // diagonal step: fill the gap pixel
                if (draw) plot(x + sx, y, col, t.pmod, gg);
            }
            if (e2 > -ddy) { err -= ddy; x += sx; }
            if (e2 < ddx) { err += ddx; y += sy; }
        }
    }
}

void Vdp1::cmd_line(const u16* c, int points, bool closed) {
    int px[4], py[4];
    for (int i = 0; i < 4; i++) {
        px[i] = s16(c[6 + i * 2]) + local_x_;
        py[i] = s16(c[7 + i * 2]) + local_y_;
    }
    const u16 pmod = c[2];
    const u16 col = c[3];
    auto line = [&](int x0, int y0, int x1, int y1) {
        int ddx = std::abs(x1 - x0), ddy = std::abs(y1 - y0);
        if (ddx > 2048 || ddy > 2048) return;
        int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
        int err = ddx - ddy;
        for (;;) {
            plot(x0, y0, col, pmod, 0);
            if (x0 == x1 && y0 == y1) break;
            int e2 = 2 * err;
            if (e2 > -ddy) { err -= ddy; x0 += sx; }
            if (e2 < ddx) { err += ddx; y0 += sy; }
        }
    };
    for (int i = 0; i + 1 < points; i++) line(px[i], py[i], px[i + 1], py[i + 1]);
    if (closed) line(px[points - 1], py[points - 1], px[0], py[0]);
}

void Vdp1::draw_list(bool skip_draw) {
    u32 addr = 0;
    u32 ret = 0;
    bool have_ret = false;
    for (int guard = 0; guard < 20000; guard++) {
        u16 c[16];
        for (int i = 0; i < 16; i++) c[i] = load_be16(&vram_[(addr + i * 2) & 0x7FFFF]);
        copr_ = u16(addr >> 3);
        const u16 ctrl = c[0];
        if (ctrl & 0x8000) break;  // END
        const int jp = (ctrl >> 12) & 7;
        if (!(jp & 4)) {
            cmd_counts[ctrl & 0xF]++;
            switch (ctrl & 0xF) {
            case 0x0: if (!skip_draw) cmd_normal_sprite(c); break;
            case 0x1: if (!skip_draw) cmd_scaled_sprite(c); break;
            case 0x2: case 0x3: if (!skip_draw) cmd_distorted(c, true); break;
            case 0x4: if (!skip_draw) cmd_distorted(c, false); break;
            case 0x5: case 0x7: if (!skip_draw) cmd_line(c, 4, true); break;
            case 0x6: if (!skip_draw) cmd_line(c, 2, false); break;
            case 0x8: case 0xB:
                user_clip_x0_ = c[6] & 0x3FF; user_clip_y0_ = c[7] & 0x1FF;
                user_clip_x1_ = c[10] & 0x3FF; user_clip_y1_ = c[11] & 0x1FF;
                break;
            case 0x9: sys_clip_x_ = c[10] & 0x3FF; sys_clip_y_ = c[11] & 0x1FF; break;
            case 0xA: local_x_ = s16(c[6]); local_y_ = s16(c[7]); break;
            default:
                TM_LOG(Vdp1, "unknown command %04X at %05X", ctrl, addr);
                goto done;
            }
            commands_drawn++;
        }
        lopr_ = u16(addr >> 3);
        switch (jp & 3) {
        case 0: addr += 0x20; break;
        case 1: addr = u32(c[1]) * 8; break;
        case 2:
            if (!have_ret) { ret = addr + 0x20; have_ret = true; }
            addr = u32(c[1]) * 8;
            break;
        case 3:
            if (have_ret) { addr = ret; have_ret = false; }
            else addr += 0x20;
            break;
        }
        addr &= 0x7FFFF;
    }
done:
    edsr_ |= 2;  // CEF
    s_.scu.raise(Scu::SpriteDrawEnd);
}

}  // namespace thunder
