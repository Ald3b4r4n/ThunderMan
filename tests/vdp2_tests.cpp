// ThunderMan - VDP2 compositing unit tests: windows and mosaic on a bitmap layer
#include "core/saturn.h"
#include <memory>
#include <vector>

using namespace thunder;

static int g_fail = 0;

#define CHECK_EQ(name, got, want)                                                              \
    do {                                                                                       \
        u32 g_ = u32(got), w_ = u32(want);                                                     \
        if (g_ != w_) { std::printf("FAIL %s: got %08X want %08X\n", name, g_, w_); g_fail++; } \
        else std::printf("ok   %s\n", name);                                                   \
    } while (0)

namespace {

constexpr u32 kRed = 0xFF0000F8u, kGreen = 0xFF00F800u, kBlue = 0xFFF80000u;  // 0xAABBGGRR from RGB555

// NBG0: 512x256 RGB555 bitmap, red everywhere except a blue column at x 8..15.
// Back screen: green.
void setup(Vdp2& v) {
    v.reset();
    v.reg_write(0x00, 0x8000);          // TVMD: display on, 320x224
    v.reg_write(0x20, 0x0001);          // BGON: NBG0
    v.reg_write(0x28, 0x0032);          // CHCTLA: NBG0 bitmap, 512x256, RGB555
    v.reg_write(0xF8, 0x0001);          // NBG0 priority 1
    u8* vram = v.vram();
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 512; x++) {
            const u16 c = (x >= 8 && x < 16) ? 0xFC00 : 0x801F;  // blue / red, MSB = opaque
            vram[(y * 512 + x) * 2] = u8(c >> 8);
            vram[(y * 512 + x) * 2 + 1] = u8(c);
        }
    v.reg_write(0xAC, 0x0003);          // back screen colour at 0x7FFF0
    v.reg_write(0xAE, 0xFFF8);
    vram[0x7FFF0] = 0x03;
    vram[0x7FFF1] = 0xE0;
    v.begin_frame();
}

u32 px(Vdp2& v, int x, int y) {
    v.render_line(y);
    return v.frame[size_t(y) * Vdp2::kMaxW + x];
}

}  // namespace

int main() {
    auto s = std::make_unique<Saturn>();
    Vdp2& v = s->vdp2;

    setup(v);
    CHECK_EQ("no window: layer shown", px(v, 50, 5), kRed);

    // Window 0: x 40..79 (half dots 80..158), y 0..10; NBG0 hidden inside it
    v.reg_write(0xC0, 80); v.reg_write(0xC2, 0); v.reg_write(0xC4, 158); v.reg_write(0xC6, 10);
    v.reg_write(0xD0, 0x02);
    CHECK_EQ("window 0 inside: back screen", px(v, 50, 5), kGreen);
    CHECK_EQ("window 0 left of it", px(v, 39, 5), kRed);
    CHECK_EQ("window 0 right edge", px(v, 79, 5), kGreen);
    CHECK_EQ("window 0 below it", px(v, 50, 20), kRed);

    // Area = outside: hidden everywhere but inside
    v.reg_write(0xD0, 0x03);
    CHECK_EQ("window 0 outside area: inside shown", px(v, 50, 5), kRed);
    CHECK_EQ("window 0 outside area: outside hidden", px(v, 100, 5), kGreen);

    // Window 1: x 60..119. OR: hidden in either; AND: hidden only where both overlap
    v.reg_write(0xC8, 120); v.reg_write(0xCA, 0); v.reg_write(0xCC, 238); v.reg_write(0xCE, 10);
    v.reg_write(0xD0, 0x0A);
    CHECK_EQ("OR: window 0 only", px(v, 45, 5), kGreen);
    CHECK_EQ("OR: window 1 only", px(v, 100, 5), kGreen);
    CHECK_EQ("OR: neither", px(v, 150, 5), kRed);
    v.reg_write(0xD0, 0x8A);
    CHECK_EQ("AND: window 0 only", px(v, 45, 5), kRed);
    CHECK_EQ("AND: both", px(v, 70, 5), kGreen);

    // Line window for window 0: line 5 covers x 0..9 only
    v.reg_write(0xD0, 0x02);
    v.reg_write(0xD8, 0x8003);          // table at 0x7FF00
    v.reg_write(0xDA, 0xFF80);
    u8* vram = v.vram();
    const u32 t = 0x7FF00 + 5 * 4;
    vram[t] = 0; vram[t + 1] = 0; vram[t + 2] = 0; vram[t + 3] = 18;  // half dots 0..18 -> 0..9
    CHECK_EQ("line window: inside", px(v, 5, 5), kGreen);
    CHECK_EQ("line window: past its end", px(v, 50, 5), kRed);
    v.reg_write(0xD8, 0);

    // Colour calculation window: NBG0 at ratio 16 (half) over the back screen,
    // but not inside window 0
    v.reg_write(0xD0, 0);
    v.reg_write(0xEC, 0x0001);
    v.reg_write(0x108, 0x0010);
    v.reg_write(0xD6, 0x0200);
    CHECK_EQ("colour calculation outside its window", px(v, 150, 5), 0xFF007C7Cu);
    CHECK_EQ("no colour calculation inside its window", px(v, 50, 5), kRed);
    v.reg_write(0xD6, 0);
    v.reg_write(0xEC, 0);

    // Mosaic 4x2: x 8..15 is blue, so dots 4..7 copy x 4 (red) and 8..11 copy x 8 (blue)
    setup(v);
    v.reg_write(0x22, 0x1301);
    CHECK_EQ("mosaic block start", px(v, 8, 3), kBlue);
    CHECK_EQ("mosaic inside block", px(v, 11, 3), kBlue);
    CHECK_EQ("mosaic block before", px(v, 7, 3), kRed);

    // Single patterns (the frontend's whole-level map): a cell layer set up like Rayman's
    // NBG0 (16x16 patterns, 256 colours, 2-word pattern names) drawn pattern by pattern
    // must equal the layer as the VDP2 draws it.
    {
        v.reset();
        v.reg_write(0x00, 0x8000);
        v.reg_write(0x0E, 0x1000);       // RAMCTL: CRAM mode 1
        v.reg_write(0x20, 0x0001);
        v.reg_write(0x28, 0x0011);       // NBG0: 16x16 patterns, 256 colours
        v.reg_write(0x30, 0x0000);       // 2-word pattern names
        v.reg_write(0x3C, 0x0001);       // map offset 1
        v.reg_write(0x40, 0x3F3F);
        v.reg_write(0x42, 0x3F3F);
        v.reg_write(0xF8, 0x0004);
        v.reg_write(0x70, 37);           // scroll 37, 290
        v.reg_write(0x74, 290);
        u8* vram = v.vram();
        u32 seed = 12345;
        auto rnd = [&] { seed = seed * 1103515245u + 12345u; return seed >> 16; };
        for (u32 a = 0x40000; a < 0x7F000; a++) vram[a] = u8(rnd() % 7 == 0 ? 0 : rnd());
        for (u32 i = 0; i < 32 * 32; i++) {
            const u32 a = 0x7F000 + i * 4;
            const u16 w0 = u16(0x40 + (rnd() % 3) * 0x10 | ((rnd() & 1) ? 0x4000 : 0));
            const u16 w1 = u16(0x2000 + (rnd() % 0x300) * 8);
            vram[a] = u8(w0 >> 8); vram[a + 1] = u8(w0); vram[a + 2] = u8(w1 >> 8); vram[a + 3] = u8(w1);
        }
        u8* cram = v.cram();
        for (u32 i = 0; i < 0x1000; i++) cram[i] = u8(rnd());
        v.begin_frame();
        std::vector<u32> layer;
        v.render_layer(0, layer);
        u32 diff = 0;
        u32 tile[16 * 16];
        for (int y = 0; y < v.frame_h; y++)
            for (int x = 0; x < v.frame_w; x++) {
                Vdp2::PatternName pn;
                const int lx = 37 + x, ly = 290 + y;
                const int psz = v.pattern_at(0, lx, ly, pn);
                v.draw_pattern(0, pn, tile, 16);
                const u32 got = psz == 16 ? tile[(ly & 15) * 16 + (lx & 15)] : 1;
                diff += got != layer[size_t(y) * v.frame_w + x];
            }
        CHECK_EQ("patterns drawn one by one match the layer", diff, 0);
        CHECK_EQ("16x16 256-colour pattern units", v.pattern_units(0), 8);
    }

    std::printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
