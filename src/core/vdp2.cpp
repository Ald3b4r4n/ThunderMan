// ThunderMan - VDP2 scanline renderer
//
// Implemented: NBG0-3 cell and bitmap modes (all colour depths), 1/2-word pattern
// names, 1x1 / 2x2 characters, plane/map layout, NBG0/1 fractional scroll and zoom,
// line scroll, vertical cell scroll, mosaic, sprite layer (types 0-7 and 8-bit FB),
// priorities, ratio/additive colour calculation, colour offset A/B, back screen,
// windows (two rectangles, line windows, sprite window; per layer and for colour
// calculation), normal and MSB shadow.
// Not yet: rotation backgrounds, line colour screen.
#include "core/vdp2.h"
#include "core/saturn.h"
#include <algorithm>
#include <cstdlib>

namespace thunder {

Vdp2::Vdp2(Saturn& s) : s_(s), vram_(0x80000), cram_(0x1000), frame(size_t(kMaxW) * kMaxH) {}

void Vdp2::reset() {
    std::fill(vram_.begin(), vram_.end(), 0);
    std::fill(cram_.begin(), cram_.end(), 0);
    std::memset(regs_, 0, sizeof(regs_));
}

u16 Vdp2::reg_read(u32 off) {
    off &= 0x1FE;
    switch (off) {
    case 0x04: {  // TVSTAT
        u16 v = 0;
        if (vblank) v |= 0x0008;
        if (hblank) v |= 0x0004;
        if (odd) v |= 0x0002;
        return v;
    }
    case 0x08: return 0;                      // HCNT
    case 0x0A: return u16(line & 0x3FF);      // VCNT
    case 0x0C: return 0;
    }
    return reg(off);
}

void Vdp2::reg_write(u32 off, u16 v) {
    off &= 0x1FE;
    u32 i = off >> 1;
    if (i < 0x90) regs_[i] = v;
}

int Vdp2::width() const {
    static const int w[8] = {320, 352, 640, 704, 320, 352, 640, 704};
    return w[reg(0x00) & 7];
}

int Vdp2::height() const {
    static const int h[4] = {224, 240, 256, 256};
    return h[(reg(0x00) >> 4) & 3];
}

void Vdp2::begin_frame() {
    frame_w = width();
    frame_h = height();
}

u32 Vdp2::cram_color(u32 index) const {
    switch ((regs_[0x0E >> 1] >> 12) & 3) {
    case 2: case 3: {
        const u8* p = &cram_[(index & 0x3FF) * 4];
        return u32(p[3]) | (u32(p[2]) << 8) | (u32(p[1]) << 16);  // stored as 0BGR (bytes 00 BB GG RR)
    }
    case 1: index &= 0x7FF; break;
    default: index &= 0x3FF; break;
    }
    u16 c = load_be16(&cram_[index * 2]);
    u32 r = (c & 0x1F) << 3, g = ((c >> 5) & 0x1F) << 3, b = ((c >> 10) & 0x1F) << 3;
    return r | (g << 8) | (b << 16);
}

static inline u32 rgb555(u16 c) {
    u32 r = (c & 0x1F) << 3, g = ((c >> 5) & 0x1F) << 3, b = ((c >> 10) & 0x1F) << 3;
    return r | (g << 8) | (b << 16);
}

// ---------------------------------------------------------------------------------
void Vdp2::draw_nbg(int n, int y, Pixel* out) {
    const int W = frame_w;
    const u16 bgon = reg(0x20);
    for (int x = 0; x < W; x++) out[x].prio = 0;
    if (!(bgon & (1 << n))) return;

    int prio;
    switch (n) {
    case 0: prio = reg(0xF8) & 7; break;
    case 1: prio = (reg(0xF8) >> 8) & 7; break;
    case 2: prio = reg(0xFA) & 7; break;
    default: prio = (reg(0xFA) >> 8) & 7; break;
    }
    if (prio == 0) return;

    // Vertical mosaic: blocks of lines repeat their first line (the horizontal
    // part is applied to the finished line in render_line).
    const u16 mzctl = reg(0x22);
    if ((mzctl >> n) & 1) y -= y % (((mzctl >> 12) & 0xF) + 1);

    // Character control
    bool chsz, bmen = false;
    int bmsz = 0, chcn;
    const u16 chctla = reg(0x28), chctlb = reg(0x2A);
    switch (n) {
    case 0: chsz = chctla & 1; bmen = chctla & 2; bmsz = (chctla >> 2) & 3; chcn = (chctla >> 4) & 7; break;
    case 1: chsz = (chctla >> 8) & 1; bmen = (chctla >> 9) & 1; bmsz = (chctla >> 10) & 3; chcn = (chctla >> 12) & 3; break;
    case 2: chsz = chctlb & 1; chcn = (chctlb >> 1) & 1; break;
    default: chsz = (chctlb >> 4) & 1; chcn = (chctlb >> 5) & 1; break;
    }
    const bool tp_off = (bgon >> (8 + n)) & 1;
    const u32 cram_off = u32((reg(0xE4) >> (n * 4)) & 7) << 8;
    const bool cc_en = (reg(0xEC) >> n) & 1;
    const u8 ratio = u8((n < 2 ? (reg(0x108) >> (n * 8)) : (reg(0x10A) >> ((n - 2) * 8))) & 0x1F);
    const int mapofs = (reg(0x3C) >> (n * 4)) & 7;

    // Scroll / zoom (16.16 fixed point)
    s64 sx, sy, zx = 0x10000, zy = 0x10000, sy_reg = 0;
    if (n < 2) {
        const u32 b = n == 0 ? 0x70 : 0x80;
        sx = (s64(reg(b + 0) & 0x7FF) << 16) | (reg(b + 2) & 0xFF00);
        sy = (s64(reg(b + 4) & 0x7FF) << 16) | (reg(b + 6) & 0xFF00);
        zx = (s64(reg(b + 8) & 7) << 16) | (reg(b + 0xA) & 0xFF00);
        zy = (s64(reg(b + 0xC) & 7) << 16) | (reg(b + 0xE) & 0xFF00);
        if (zx == 0) zx = 0x10000;
        if (zy == 0) zy = 0x10000;
        sy_reg = sy;
    } else {
        sx = s64(reg(n == 2 ? 0x90 : 0x94) & 0x7FF) << 16;
        sy = s64(reg(n == 2 ? 0x92 : 0x96) & 0x7FF) << 16;
    }

    // Line scroll (NBG0/NBG1)
    bool vcs = false;
    u32 vcs_addr = 0, vcs_stride = 4;
    s64 vcs_sub = 0;
    if (n < 2) {
        const u16 scr = u16(reg(0x9A) >> (n * 8));
        if (scr & 0x0E) {
            const u32 base = ((u32(reg(n == 0 ? 0xA0 : 0xA4) & 7) << 16) | reg(n == 0 ? 0xA2 : 0xA6)) << 1;
            const int interval = (scr >> 4) & 3;
            const int per = ((scr >> 1) & 1) + ((scr >> 2) & 1) + ((scr >> 3) & 1);
            u32 a = base + u32((y >> interval) * per * 4);
            if (scr & 0x02) { u32 v = load_be32(&vram_[a & 0x7FFFC]); sx += s64(s32(v << 5) >> 5) & ~0xFFLL; a += 4; }
            if (scr & 0x04) { u32 v = load_be32(&vram_[a & 0x7FFFC]); sy = (s64(s32(v << 5) >> 5) & ~0xFFLL) - s64(y) * zy; a += 4; }
            // Line zoom uses the same layout as ZMXIN/ZMXDN: integer in bits 18-16,
            // fraction in bits 15-8, so it is already 16.16.
            if (scr & 0x08) { u32 v = load_be32(&vram_[a & 0x7FFFC]); zx = v & 0x7FF00; if (!zx) zx = 0x10000; }
        }
        // Vertical cell scroll: each column of 8 dots has its own vertical scroll
        // value, in place of the screen's (with vertical line scroll on, added to
        // the line's). One 32-bit entry per column, from the left edge of the
        // screen; with NBG0 and NBG1 both using it, their entries alternate.
        if (scr & 0x01) {
            vcs = true;
            const bool both = (reg(0x9A) & 0x0101) == 0x0101;
            vcs_stride = both ? 8 : 4;
            vcs_addr = (((u32(reg(0x9C)) & 7) << 16) | reg(0x9E)) << 1;
            if (both && n == 1) vcs_addr += 4;
            vcs_sub = (scr & 0x04) ? 0 : sy_reg;
        }
    }

    const s64 fy_line = sy + s64(y) * zy;
    const int col0 = int(sx >> 16) >> 3;  // the layer's cell column at the left edge
    // Vertical position for the column of the cell under layer x position `lx`.
    // The hardware uses each entry one cell late: the first two columns take the
    // first entry (Rayman's Dream Forest puts the seams of its column parallax there).
    auto vcs_y = [&](int lx) -> s64 {
        const int col = std::clamp((lx >> 3) - col0 - 1, 0, 127);
        const u32 v = load_be32(&vram_[(vcs_addr + u32(col) * vcs_stride) & 0x7FFFC]);
        return fy_line - vcs_sub + (s64(s32(v << 5) >> 5) & ~0xFFLL);
    };
    int cur_col = -1;
    const s64 fy = vcs ? vcs_y(int(sx >> 16)) : fy_line;
    int py_full = int(fy >> 16);

    if (bmen) {
        const int bw = (bmsz & 2) ? 1024 : 512, bh = (bmsz & 1) ? 512 : 256;
        const u32 base = u32(mapofs) * 0x20000;
        const u16 bmpna = reg(0x2C);
        const u32 pal = u32((n == 0 ? bmpna : bmpna >> 8) & 7) << 8;
        int by = py_full & (bh - 1);
        s64 fx = sx;
        for (int x = 0; x < W; x++, fx += zx) {
            if (vcs) {
                const int lx = int(fx >> 16), col = lx >> 3;
                if (col != cur_col) {
                    cur_col = col;
                    by = int(vcs_y(lx) >> 16) & (bh - 1);
                }
            }
            const int bx = int(fx >> 16) & (bw - 1);
            u32 rgb;
            bool opaque;
            switch (chcn) {
            case 0: {
                u8 b = vram_[(base + u32(by * bw + bx) / 2) & 0x7FFFF];
                u8 p = (bx & 1) ? (b & 0xF) : (b >> 4);
                opaque = p || tp_off;
                rgb = cram_color(cram_off + (pal >> 4) * 16 + p);
                break;
            }
            case 1: {
                u8 p = vram_[(base + u32(by * bw + bx)) & 0x7FFFF];
                opaque = p || tp_off;
                rgb = cram_color(cram_off + pal + p);
                break;
            }
            case 2: {
                u16 p = load_be16(&vram_[(base + u32(by * bw + bx) * 2) & 0x7FFFE]) & 0x7FF;
                opaque = p || tp_off;
                rgb = cram_color(cram_off + p);
                break;
            }
            case 3: {
                u16 p = load_be16(&vram_[(base + u32(by * bw + bx) * 2) & 0x7FFFE]);
                opaque = (p & 0x8000) || tp_off;
                rgb = rgb555(p);
                break;
            }
            default: {
                u32 p = load_be32(&vram_[(base + u32(by * bw + bx) * 4) & 0x7FFFC]);
                opaque = (p & 0x80000000u) || tp_off;
                rgb = p & 0xFFFFFF;
                break;
            }
            }
            if (opaque) out[x] = Pixel{rgb, u8(prio), u8(n), cc_en, ratio};
        }
        return;
    }

    // Cell mode
    const u16 pncn = reg(0x30 + n * 2);
    const bool pn1 = (pncn & 0x8000) != 0;
    const bool cnsm = (pncn & 0x4000) != 0;
    const int pnd_size = pn1 ? 2 : 4;
    const int psz = chsz ? 16 : 8;
    const int ppr = 512 / psz;  // patterns per page row
    const u32 page_bytes = u32(pnd_size) * u32(ppr) * u32(ppr);
    const int plsz = (reg(0x3A) >> (n * 2)) & 3;
    const int plane_w = (plsz & 1) ? 1024 : 512, plane_h = (plsz & 2) ? 1024 : 512;
    const int map_w = plane_w * 2, map_h = plane_h * 2;
    const u16 mpab = reg(0x40 + n * 4), mpcd = reg(0x42 + n * 4);
    const u32 planes[4] = {u32(mpab & 0x3F), u32((mpab >> 8) & 0x3F), u32(mpcd & 0x3F), u32((mpcd >> 8) & 0x3F)};
    const u32 plane_mask = plsz == 3 ? ~3u : plsz == 1 ? ~1u : ~0u;
    const int cell_shift = chcn == 0 ? 5 : chcn == 1 ? 6 : chcn <= 3 ? 7 : 8;  // bytes per 8x8 cell

    // Every size here is a power of two: use masks and shifts in the pixel loop.
    const int psh = chsz ? 4 : 3;
    const int pw_sh = plane_w == 1024 ? 10 : 9, ph_sh = plane_h == 1024 ? 10 : 9;
    const int pages_per_row_sh = pw_sh - 9;  // pages across a plane: 1 or 2
    int pidx_y = 0, oy = 0;
    u32 page_row = 0, pn_row = 0;
    auto set_row = [&](int pyf) {
        const int py = pyf & (map_h - 1);
        pidx_y = (py >> ph_sh) * 2;
        const int ly = py & (plane_h - 1);
        oy = ly & 511;
        page_row = u32(ly >> 9) << pages_per_row_sh;
        pn_row = u32((oy >> psh) * ppr);
    };
    set_row(py_full);
    s64 fx = sx;
    // Cache the last pattern to avoid re-decoding for each pixel
    u32 last_pn_addr = 0xFFFFFFFF;
    u32 charnum = 0, palette = 0;
    bool hf = false, vf = false;
    for (int x = 0; x < W; x++, fx += zx) {
        if (vcs) {
            const int lx = int(fx >> 16), col = lx >> 3;
            if (col != cur_col) {
                cur_col = col;
                set_row(int(vcs_y(lx) >> 16));
                last_pn_addr = 0xFFFFFFFF;
            }
        }
        const int px = int(fx >> 16) & (map_w - 1);
        const int pidx = pidx_y + (px >> pw_sh);
        const u32 plane_num = ((u32(mapofs) << 6) | planes[pidx]) & plane_mask;
        const int lx = px & (plane_w - 1);
        const u32 page_idx = page_row + u32(lx >> 9);
        const u32 page_addr = plane_num * page_bytes + page_idx * page_bytes;
        const int ox = lx & 511;
        const u32 pn_addr = (page_addr + (pn_row + u32(ox >> psh)) * u32(pnd_size)) & 0x7FFFF;
        if (pn_addr != last_pn_addr) {
            last_pn_addr = pn_addr;
            if (!pn1) {
                const u16 w0 = load_be16(&vram_[pn_addr]);
                const u16 w1 = load_be16(&vram_[(pn_addr + 2) & 0x7FFFF]);
                vf = w0 & 0x8000;
                hf = w0 & 0x4000;
                palette = w0 & 0x7F;
                charnum = w1 & 0x7FFF;
            } else {
                const u16 pn = load_be16(&vram_[pn_addr]);
                if (chcn == 0) palette = ((pn >> 12) & 0xF) | (u32((pncn >> 5) & 7) << 4);
                else palette = u32((pn >> 12) & 7) << 4;
                if (!cnsm) {
                    vf = pn & 0x800;
                    hf = pn & 0x400;
                    if (!chsz) charnum = (u32(pncn & 0x1F) << 10) | (pn & 0x3FF);
                    else charnum = (u32(pncn & 0x1C) << 10) | (u32(pn & 0x3FF) << 2) | (pncn & 3);
                } else {
                    vf = hf = false;
                    if (!chsz) charnum = (u32(pncn & 0x1C) << 10) | (pn & 0xFFF);
                    else charnum = (u32(pncn & 0x10) << 10) | (u32(pn & 0xFFF) << 2) | (pncn & 3);
                }
            }
        }
        int dx = ox & (psz - 1), dy = oy & (psz - 1);
        if (hf) dx = psz - 1 - dx;
        if (vf) dy = psz - 1 - dy;
        u32 cell = 0;
        if (chsz) { cell = u32((dy >> 3) * 2 + (dx >> 3)); dx &= 7; dy &= 7; }
        const u32 caddr = charnum * 0x20 + (cell << cell_shift);
        u32 rgb;
        bool opaque;
        switch (chcn) {
        case 0: {
            u8 b = vram_[(caddr + u32(dy * 4 + dx / 2)) & 0x7FFFF];
            u8 p = (dx & 1) ? (b & 0xF) : (b >> 4);
            opaque = p || tp_off;
            rgb = cram_color(cram_off + palette * 16 + p);
            break;
        }
        case 1: {
            u8 p = vram_[(caddr + u32(dy * 8 + dx)) & 0x7FFFF];
            opaque = p || tp_off;
            rgb = cram_color(cram_off + ((palette & 0x70) << 4) + p);
            break;
        }
        case 2: {
            u16 p = load_be16(&vram_[(caddr + u32(dy * 8 + dx) * 2) & 0x7FFFE]) & 0x7FF;
            opaque = p || tp_off;
            rgb = cram_color(cram_off + p);
            break;
        }
        case 3: {
            u16 p = load_be16(&vram_[(caddr + u32(dy * 8 + dx) * 2) & 0x7FFFE]);
            opaque = (p & 0x8000) || tp_off;
            rgb = rgb555(p);
            break;
        }
        default: {
            u32 p = load_be32(&vram_[(caddr + u32(dy * 8 + dx) * 4) & 0x7FFFC]);
            opaque = (p & 0x80000000u) || tp_off;
            rgb = p & 0xFFFFFF;
            break;
        }
        }
        if (opaque) out[x] = Pixel{rgb, u8(prio), u8(n), cc_en, ratio};
    }
}

void Vdp2::draw_sprite(int y, Pixel* out, u8* win, u8* shadow) {
    const int W = frame_w;
    for (int x = 0; x < W; x++) { out[x].prio = 0; win[x] = 0; shadow[x] = 0; }
    const u16 spctl = reg(0xE0);
    const int type = spctl & 0xF;
    const bool mixed = (spctl & 0x20) != 0;
    const bool sprite_win = (spctl & 0x10) != 0;  // SPWINEN: the MSB makes the sprite window
    const bool has_sd = type >= 2 && type <= 7;   // these types keep bit 15 for shadow / window
    const u32 cram_off = u32((reg(0xE6) >> 4) & 7) << 8;
    const bool cc_en = (reg(0xEC) >> 6) & 1;
    const int cc_cond = (spctl >> 12) & 3, cc_num = (spctl >> 8) & 7;
    u8 prios[8], ratios[8];
    for (int i = 0; i < 8; i++) {
        prios[i] = u8((reg(0xF0 + (i / 2) * 2) >> ((i & 1) * 8)) & 7);
        ratios[i] = u8((reg(0x100 + (i / 2) * 2) >> ((i & 1) * 8)) & 0x1F);
    }
    const u8* fb = s_.vdp1.display_fb();
    const bool fb8 = s_.vdp1.fb_8bit();
    if (y >= 256) return;
    for (int x = 0; x < W && x < 512; x++) {
        u16 pix;
        if (fb8) pix = fb[(y * 1024 + x)];
        else pix = load_be16(&fb[(y * 512 + x) * 2]);
        if (pix == 0) continue;
        u32 rgb;
        int pr = 0, cc = 0;
        bool msb_shadow = false, normal_shadow = false;
        if (!fb8 && mixed && (pix & 0x8000)) {
            rgb = rgb555(pix);
        } else {
            if (!fb8 && has_sd && (pix & 0x8000)) {
                // Sprite window, or (without it) an MSB shadow dot
                if (sprite_win) { win[x] = 1; continue; }  // window dots are not drawn
                else msb_shadow = true;
            }
            u32 dc, dmask;
            switch (type) {
            case 0: pr = (pix >> 14) & 3; cc = (pix >> 11) & 7; dmask = 0x7FF; break;
            case 1: pr = (pix >> 13) & 7; cc = (pix >> 11) & 3; dmask = 0x7FF; break;
            case 2: pr = (pix >> 14) & 1; cc = (pix >> 11) & 7; dmask = 0x7FF; break;
            case 3: pr = (pix >> 13) & 3; cc = (pix >> 11) & 3; dmask = 0x7FF; break;
            case 4: pr = (pix >> 13) & 3; cc = (pix >> 10) & 7; dmask = 0x3FF; break;
            case 5: pr = (pix >> 12) & 7; cc = (pix >> 11) & 1; dmask = 0x7FF; break;
            case 6: pr = (pix >> 12) & 7; cc = (pix >> 10) & 3; dmask = 0x3FF; break;
            case 7: pr = (pix >> 12) & 7; cc = (pix >> 9) & 7; dmask = 0x1FF; break;
            case 8: pr = (pix >> 7) & 1; dmask = 0x7F; break;
            case 9: pr = (pix >> 7) & 1; cc = (pix >> 6) & 1; dmask = 0x3F; break;
            case 10: pr = (pix >> 6) & 3; dmask = 0x3F; break;
            case 11: cc = (pix >> 6) & 3; dmask = 0x3F; break;
            case 12: pr = (pix >> 7) & 1; dmask = 0xFF; break;
            case 13: pr = (pix >> 7) & 1; cc = (pix >> 6) & 1; dmask = 0xFF; break;
            case 14: pr = (pix >> 6) & 3; dmask = 0xFF; break;
            default: cc = (pix >> 6) & 3; dmask = 0xFF; break;
            }
            dc = pix & dmask;
            // Normal shadow: the dot colour one below the largest. MSB shadow: a dot
            // whose only set bit is the MSB. Both darken what is under them and
            // are not drawn themselves.
            normal_shadow = dc == dmask - 1;
            if (msb_shadow && dc != 0) msb_shadow = false;  // a coloured dot with the MSB: drawn as usual
            if (normal_shadow || msb_shadow) {
                if (const u8 sp = prios[pr]) shadow[x] = sp;
                continue;
            }
            // A dot whose colour bits are 0 is transparent only as a whole 0000 word (and
            // in the 8-bit frame buffer): with priority or colour calculation bits set it
            // shows colour 0 of its palette. Rayman draws the frame around the world map so.
            if (dc == 0 && fb8) continue;
            rgb = cram_color(cram_off + dc);
        }
        const u8 p = prios[pr];
        if (p == 0) continue;
        bool cc_ok = cc_en;
        if (cc_ok) {
            switch (cc_cond) {
            case 0: cc_ok = p <= cc_num; break;
            case 1: cc_ok = p == cc_num; break;
            case 2: cc_ok = p >= cc_num; break;
            default: cc_ok = (pix & 0x8000) != 0; break;
            }
        }
        out[x] = Pixel{rgb, p, 6, cc_ok, ratios[cc]};
    }
}

// Window 0 and 1 for line y: rectangles from WPSX/WPSY/WPEX/WPEY, with the
// horizontal edges taken from the line window table when it is on.
Vdp2::Windows Vdp2::line_windows(int y) const {
    Windows w;
    const bool hires = frame_w >= 640;  // horizontal coordinates count half dots below 640
    for (int i = 0; i < 2; i++) {
        const u32 b = 0xC0 + u32(i) * 8;
        int xs = reg(b) & 0x3FF, ys = reg(b + 2) & 0x1FF, xe = reg(b + 4) & 0x3FF, ye = reg(b + 6) & 0x1FF;
        const u16 lwta = reg(0xD8 + u32(i) * 4);
        if (lwta & 0x8000) {
            const u32 a = ((((u32(lwta) & 7) << 16) | reg(0xDA + u32(i) * 4)) << 1) + u32(y) * 4;
            xs = load_be16(&vram_[a & 0x7FFFE]) & 0x3FF;
            xe = load_be16(&vram_[(a + 2) & 0x7FFFE]) & 0x3FF;
        }
        if (!hires) { xs >>= 1; xe >>= 1; }
        w.on[i] = y >= ys && y <= ye && xs <= xe;
        w.xs[i] = xs;
        w.xe[i] = xe;
    }
    return w;
}

// Window area for one layer's control byte (WCTLx): bit 1/3/5 enable window 0,
// window 1 and the sprite window, bit 0/2/4 choose their outside (1) or inside
// (0) as the area, bit 7 combines the enabled ones with AND instead of OR.
bool Vdp2::Windows::area(u8 ctl, int x, u8 sprite_win) const {
    const bool use_and = (ctl & 0x80) != 0;
    bool acc = use_and;
    auto take = [&](bool in_area) { acc = use_and ? (acc && in_area) : (acc || in_area); };
    for (int i = 0; i < 2; i++) {
        if (!((ctl >> (1 + i * 2)) & 1)) continue;
        const bool inside = on[i] && x >= xs[i] && x <= xe[i];
        take(((ctl >> (i * 2)) & 1) ? !inside : inside);
    }
    if (ctl & 0x20) take((ctl & 0x10) ? !sprite_win : sprite_win != 0);
    return acc;
}

// ---------------------------------------------------------------- single patterns

namespace {
struct CellCfg {
    bool chsz = false, bmen = false;
    int chcn = 0;
};
}  // namespace

static CellCfg cell_cfg(const u16* regs, int n) {
    auto reg = [&](u32 off) { return regs[(off & 0x1FE) >> 1]; };
    CellCfg c;
    const u16 chctla = reg(0x28), chctlb = reg(0x2A);
    switch (n) {
    case 0: c.chsz = chctla & 1; c.bmen = chctla & 2; c.chcn = (chctla >> 4) & 7; break;
    case 1: c.chsz = (chctla >> 8) & 1; c.bmen = (chctla >> 9) & 1; c.chcn = (chctla >> 12) & 3; break;
    case 2: c.chsz = chctlb & 1; c.chcn = (chctlb >> 1) & 1; break;
    default: c.chsz = (chctlb >> 4) & 1; c.chcn = (chctlb >> 5) & 1; break;
    }
    return c;
}

int Vdp2::pattern_units(int n) const {
    const CellCfg c = cell_cfg(regs_, n & 3);
    const int cell_bytes = c.chcn == 0 ? 32 : c.chcn == 1 ? 64 : c.chcn <= 3 ? 128 : 256;
    return (c.chsz ? 4 : 1) * cell_bytes / 0x20;
}

int Vdp2::pattern_at(int n, int px, int py, PatternName& out) const {
    n &= 3;
    const CellCfg c = cell_cfg(regs_, n);
    if (c.bmen) return 0;
    // Same addressing as draw_nbg's cell mode
    const u16 pncn = reg(0x30 + n * 2);
    const bool pn1 = (pncn & 0x8000) != 0;
    const bool cnsm = (pncn & 0x4000) != 0;
    const int pnd_size = pn1 ? 2 : 4;
    const int psz = c.chsz ? 16 : 8;
    const int ppr = 512 / psz;
    const u32 page_bytes = u32(pnd_size) * u32(ppr) * u32(ppr);
    const int plsz = (reg(0x3A) >> (n * 2)) & 3;
    const int plane_w = (plsz & 1) ? 1024 : 512, plane_h = (plsz & 2) ? 1024 : 512;
    const int map_w = plane_w * 2, map_h = plane_h * 2;
    const int mapofs = (reg(0x3C) >> (n * 4)) & 7;
    const u16 mpab = reg(0x40 + n * 4), mpcd = reg(0x42 + n * 4);
    const u32 planes[4] = {u32(mpab & 0x3F), u32((mpab >> 8) & 0x3F), u32(mpcd & 0x3F), u32((mpcd >> 8) & 0x3F)};
    const u32 plane_mask = plsz == 3 ? ~3u : plsz == 1 ? ~1u : ~0u;
    px &= map_w - 1;
    py &= map_h - 1;
    const int pidx = (py / plane_h) * 2 + px / plane_w;
    const u32 plane_num = ((u32(mapofs) << 6) | planes[pidx]) & plane_mask;
    const int lx = px & (plane_w - 1), ly = py & (plane_h - 1);
    const u32 page_idx = u32(ly >> 9) * u32(plane_w >> 9) + u32(lx >> 9);
    const u32 page_addr = plane_num * page_bytes + page_idx * page_bytes;
    const int ox = lx & 511, oy = ly & 511;
    const u32 pn_addr = (page_addr + (u32((oy / psz) * ppr) + u32(ox / psz)) * u32(pnd_size)) & 0x7FFFF;
    out = PatternName{};
    if (!pn1) {
        const u16 w0 = load_be16(&vram_[pn_addr]);
        const u16 w1 = load_be16(&vram_[(pn_addr + 2) & 0x7FFFF]);
        out.vf = w0 & 0x8000;
        out.hf = w0 & 0x4000;
        out.palette = w0 & 0x7F;
        out.charnum = w1 & 0x7FFF;
    } else {
        const u16 pn = load_be16(&vram_[pn_addr]);
        if (c.chcn == 0) out.palette = ((pn >> 12) & 0xF) | (u32((pncn >> 5) & 7) << 4);
        else out.palette = u32((pn >> 12) & 7) << 4;
        if (!cnsm) {
            out.vf = pn & 0x800;
            out.hf = pn & 0x400;
            if (!c.chsz) out.charnum = (u32(pncn & 0x1F) << 10) | (pn & 0x3FF);
            else out.charnum = (u32(pncn & 0x1C) << 10) | (u32(pn & 0x3FF) << 2) | (pncn & 3);
        } else {
            if (!c.chsz) out.charnum = (u32(pncn & 0x1C) << 10) | (pn & 0xFFF);
            else out.charnum = (u32(pncn & 0x10) << 10) | (u32(pn & 0xFFF) << 2) | (pncn & 3);
        }
    }
    return psz;
}

void Vdp2::draw_pattern(int n, const PatternName& pn, u32* out, int stride) const {
    n &= 3;
    const CellCfg c = cell_cfg(regs_, n);
    const int psz = c.chsz ? 16 : 8;
    const bool tp_off = (reg(0x20) >> (8 + n)) & 1;
    const u32 cram_off = u32((reg(0xE4) >> (n * 4)) & 7) << 8;
    const int cell_shift = c.chcn == 0 ? 5 : c.chcn == 1 ? 6 : c.chcn <= 3 ? 7 : 8;
    for (int y = 0; y < psz; y++)
        for (int x = 0; x < psz; x++) {
            int dx = pn.hf ? psz - 1 - x : x, dy = pn.vf ? psz - 1 - y : y;
            u32 cell = 0;
            if (c.chsz) { cell = u32((dy >> 3) * 2 + (dx >> 3)); dx &= 7; dy &= 7; }
            const u32 caddr = pn.charnum * 0x20 + (cell << cell_shift);
            u32 rgb = 0;
            bool opaque;
            switch (c.chcn) {
            case 0: {
                const u8 b = vram_[(caddr + u32(dy * 4 + dx / 2)) & 0x7FFFF];
                const u8 p = (dx & 1) ? (b & 0xF) : (b >> 4);
                opaque = p || tp_off;
                rgb = cram_color(cram_off + pn.palette * 16 + p);
                break;
            }
            case 1: {
                const u8 p = vram_[(caddr + u32(dy * 8 + dx)) & 0x7FFFF];
                opaque = p || tp_off;
                rgb = cram_color(cram_off + ((pn.palette & 0x70) << 4) + p);
                break;
            }
            case 2: {
                const u16 p = load_be16(&vram_[(caddr + u32(dy * 8 + dx) * 2) & 0x7FFFE]) & 0x7FF;
                opaque = p || tp_off;
                rgb = cram_color(cram_off + p);
                break;
            }
            case 3: {
                const u16 p = load_be16(&vram_[(caddr + u32(dy * 8 + dx) * 2) & 0x7FFFE]);
                opaque = (p & 0x8000) || tp_off;
                rgb = rgb555(p);
                break;
            }
            default: {
                const u32 p = load_be32(&vram_[(caddr + u32(dy * 8 + dx) * 4) & 0x7FFFC]);
                opaque = (p & 0x80000000u) || tp_off;
                rgb = p & 0xFFFFFF;
                break;
            }
            }
            out[size_t(y) * stride + x] = opaque ? (rgb | 0xFF000000u) : 0;
        }
}

void Vdp2::render_layer(int n, std::vector<u32>& out) {
    const int W = frame_w, H = frame_h;
    out.assign(size_t(W) * H, 0);
    if (n < 0 || n > 3 || !display_on()) return;
    std::vector<Pixel> line(kMaxW);
    for (int y = 0; y < H; y++) {
        draw_nbg(n, y, line.data());
        u32* o = &out[size_t(y) * W];
        for (int x = 0; x < W; x++)
            if (line[x].prio) o[x] = line[x].rgb | 0xFF000000u;
    }
}

void Vdp2::render_line(int y) {
    if (y >= frame_h || y >= kMaxH) return;
    lines_rendered++;
    u32* dst = &frame[size_t(y) * kMaxW];
    const int W = frame_w;
    if (!display_on()) {
        std::fill(dst, dst + W, 0xFF000000u);
        return;
    }
    if ((reg(0x20) & 0x30) && !warned_rbg_) {
        warned_rbg_ = true;
        std::fprintf(stderr, "[vdp2] rotation background enabled (not emulated yet)\n");
    }
    static const bool audit = std::getenv("TM_VDP2_AUDIT") != nullptr;  // research aid: feature registers per frame
    if (y == 0 && audit) {
        static u64 last = ~0ull;
        static int fr = 0;
        fr++;
        u64 h = 1469598103934665603ull;
        static const u32 rs[] = {0x20, 0x22, 0x24, 0x9A, 0xA8, 0xC0, 0xC2, 0xC4, 0xC6, 0xC8, 0xCA, 0xCC, 0xCE, 0xD0, 0xD2, 0xD4, 0xD6, 0xD8, 0xDA, 0xDC, 0xDE, 0xE2, 0xE8, 0xEA, 0xEC, 0xEE, 0x110, 0x112};
        for (u32 r : rs) h = (h ^ reg(r)) * 1099511628211ull;
        if (h != last) {
            last = h;
            std::fprintf(stderr, "vdp2 f%d:", fr);
            for (u32 r : rs) if (reg(r)) std::fprintf(stderr, " %02X=%04X", r, reg(r));
            std::fprintf(stderr, "\n");
        }
    }

    static Pixel layers[5][kMaxW];
    static u8 sp_win[kMaxW], sp_shadow[kMaxW];
    const u16 mzctl = reg(0x22);
    const int mzh = ((mzctl >> 8) & 0xF) + 1;
    for (int n = 0; n < 4; n++) {
        draw_nbg(n, y, layers[n]);
        if (((mzctl >> n) & 1) && mzh > 1)  // horizontal mosaic
            for (int x = 0; x < W; x++)
                if (x % mzh) layers[n][x] = layers[n][x - x % mzh];
    }
    draw_sprite(y, layers[4], sp_win, sp_shadow);

    // Windows: layers are transparent, and colour calculation is off, inside
    // their window area.
    const Windows wins = line_windows(y);
    auto clip_layer = [&](Pixel* px, u8 ctl) {
        if (!(ctl & 0x2A)) return;
        for (int x = 0; x < W; x++)
            if (px[x].prio && wins.area(ctl, x, sp_win[x])) px[x].prio = 0;
    };
    clip_layer(layers[0], u8(reg(0xD0)));
    clip_layer(layers[1], u8(reg(0xD0) >> 8));
    clip_layer(layers[2], u8(reg(0xD2)));
    clip_layer(layers[3], u8(reg(0xD2) >> 8));
    clip_layer(layers[4], u8(reg(0xD4) >> 8));
    const u8 cc_win = u8(reg(0xD6) >> 8);
    const u16 sdctl = reg(0xE2);

    // Back screen
    const u16 bktau = reg(0xAC);
    u32 bk_addr = ((u32(bktau & 7) << 16) | reg(0xAE)) << 1;
    if (bktau & 0x8000) bk_addr += u32(y) * 2;
    const u32 back = rgb555(load_be16(&vram_[bk_addr & 0x7FFFE]));

    const u16 ccctl = reg(0xEC);
    const bool add_mode = (ccctl & 0x100) != 0;
    const u16 clofen = reg(0x110), clofsl = reg(0x112);
    auto offs = [&](u32 r) { s32 v = s32(reg(r) & 0x1FF); return v & 0x100 ? v - 0x200 : v; };
    const s32 oa[3] = {offs(0x114), offs(0x116), offs(0x118)};
    const s32 ob[3] = {offs(0x11A), offs(0x11C), offs(0x11E)};

    // Tie-break order: sprite, RBG0, NBG0, NBG1, NBG2, NBG3
    static const int order[5] = {4, 0, 1, 2, 3};
    for (int x = 0; x < W; x++) {
        const Pixel* top = nullptr;
        const Pixel* second = nullptr;
        for (int k = 0; k < 5; k++) {
            const Pixel& p = layers[order[k]][x];
            if (!p.prio) continue;
            if (!top || p.prio > top->prio) { second = top; top = &p; }
            else if (!second || p.prio > second->prio) second = &p;
        }
        u32 rgb;
        int layer_id;
        if (!top) {
            rgb = back;
            layer_id = 5;
        } else {
            rgb = top->rgb;
            layer_id = top->layer;
            if (top->cc && !((cc_win & 0x2A) && wins.area(cc_win, x, sp_win[x]))) {
                const u32 under = second ? second->rgb : back;
                u32 out = 0;
                for (int sh = 0; sh < 24; sh += 8) {
                    int a = int((rgb >> sh) & 0xFF), b = int((under >> sh) & 0xFF);
                    int c = add_mode ? std::min(a + b, 255) : (a * (32 - top->ratio) + b * top->ratio) >> 5;
                    out |= u32(c) << sh;
                }
                rgb = out;
            }
        }
        // Shadow from a sprite dot in front of the layer shown, if that layer takes shadows
        if (sp_shadow[x] && layer_id != 6 && (!top || sp_shadow[x] >= top->prio) && ((sdctl >> std::min(layer_id, 5)) & 1))
            rgb = (rgb >> 1) & 0x7F7F7F;
        if (clofen & (1 << layer_id)) {
            const s32* o = (clofsl & (1 << layer_id)) ? ob : oa;
            u32 out = 0;
            for (int c = 0; c < 3; c++) {
                int v = int((rgb >> (c * 8)) & 0xFF) + o[c];
                out |= u32(std::clamp(v, 0, 255)) << (c * 8);
            }
            rgb = out;
        }
        dst[x] = 0xFF000000u | rgb;
    }
}

}  // namespace thunder
