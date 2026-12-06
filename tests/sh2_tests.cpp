// ThunderMan - SH-2 interpreter unit tests (hand-assembled programs)
#include "core/saturn.h"
#include <initializer_list>
#include <memory>

using namespace thunder;

static int g_fail = 0;

#define CHECK_EQ(name, got, want)                                                              \
    do {                                                                                       \
        u32 g_ = u32(got), w_ = u32(want);                                                     \
        if (g_ != w_) { std::printf("FAIL %s: got %08X want %08X\n", name, g_, w_); g_fail++; } \
        else std::printf("ok   %s\n", name);                                                   \
    } while (0)

// Loads `code` at `addr`, appends SLEEP and runs until the CPU sleeps.
static Sh2& run(Saturn& s, u32 addr, std::initializer_list<u16> code) {
    u32 a = addr;
    for (u16 op : code) { s.bus.write16(a, op); a += 2; }
    s.bus.write16(a, 0x001B);  // SLEEP
    s.bus.write16(a + 2, 0x0009);
    s.msh2.reset(addr, 0x06008000);
    s.msh2.enabled = true;
    for (int i = 0; i < 100 && !s.msh2.sleeping; i++) s.msh2.run(100);
    return s.msh2;
}

int main() {
    auto s = std::make_unique<Saturn>();

    {
        Sh2& c = run(*s, 0x06004000, {0xE005, 0x7003});  // mov #5,r0 ; add #3,r0
        CHECK_EQ("mov/add imm", c.r[0], 8);
    }
    {
        // bra +2 ; mov #1,r1 (slot) ; mov #2,r1 (skipped) ; nop (skipped) ; mov #3,r2
        Sh2& c = run(*s, 0x06004000, {0xA002, 0xE101, 0xE102, 0x0009, 0xE203});
        CHECK_EQ("delay slot executes", c.r[1], 1);
        CHECK_EQ("branch target", c.r[2], 3);
    }
    {
        // At 0x06004002: bra +3 ; mov.l @(0,pc),r3 in the slot. PC-relative base must be
        // (branch + 4) & ~3 = 0x06004004, i.e. the slot opcode itself followed by 0x0009.
        s->bus.write16(0x06004000, 0x0009);
        Sh2& c = run(*s, 0x06004002, {0xA003, 0xD300, 0x0009, 0x0009, 0x0009, 0x0009});
        CHECK_EQ("pc-relative load in delay slot", c.r[3], 0xD3000009);
    }
    {
        // clrt ; mov #-1,r0 ; mov #1,r1 ; addc r1,r0
        Sh2& c = run(*s, 0x06004000, {0x0008, 0xE0FF, 0xE101, 0x301E});
        CHECK_EQ("addc result", c.r[0], 0);
        CHECK_EQ("addc carry", c.sr & 1, 1);
    }
    {
        // 100 / 7 with DIV0U + 16 x DIV1 (manual's 32/16 unsigned routine)
        //   mov #100,r1 ; mov #7,r0 ; shll16 r0 ; div0u ; div1 r0,r1 x16 ; rotcl r1 ; extu.w r1,r1
        Sh2& c = run(*s, 0x06004000, {0xE164, 0xE007, 0x4028, 0x0019,
                                      0x3104, 0x3104, 0x3104, 0x3104, 0x3104, 0x3104, 0x3104, 0x3104,
                                      0x3104, 0x3104, 0x3104, 0x3104, 0x3104, 0x3104, 0x3104, 0x3104,
                                      0x4124, 0x611D});
        CHECK_EQ("div1 unsigned 100/7", c.r[1], 14);
    }
    {
        // mov #-50,r0 ; mov #7,r1 ; dmuls.l r1,r0 ; sts macl,r2
        Sh2& c = run(*s, 0x06004000, {0xE0CE, 0xE107, 0x301D, 0x021A});
        CHECK_EQ("dmuls.l", c.r[2], u32(-350));
    }
    {
        // On-chip DIVU: DVSR=7, DVDNT=-50 -> quotient -7, remainder -1
        Sh2& c = s->msh2;
        c.write32(0xFFFFFF00, 7);
        c.write32(0xFFFFFF04, u32(-50));
        CHECK_EQ("divu quotient", c.read32(0xFFFFFF1C), u32(-7));
        CHECK_EQ("divu remainder", c.read32(0xFFFFFF10), u32(-1));
    }
    {
        // 64/32: DVDNTH:DVDNTL = 0x00000001_00000000 / 16 = 0x10000000
        Sh2& c = s->msh2;
        c.write32(0xFFFFFF00, 16);
        c.write32(0xFFFFFF10, 1);
        c.write32(0xFFFFFF14, 0);
        CHECK_EQ("divu 64/32", c.read32(0xFFFFFF14), 0x10000000);
    }
    {
        // mov #0x41,r0 ; mov #0x42,r1 ; shll8 r1 ; or r0,r1 ; mov r1,r2 ; swap.b r2,r3 ; cmp/str r1,r3
        Sh2& c = run(*s, 0x06004000, {0xE041, 0xE142, 0x4118, 0x210B, 0x6213, 0x6328, 0x213C});
        CHECK_EQ("swap.b", c.r[3], 0x4142);
        CHECK_EQ("cmp/str (upper bytes equal)", c.sr & 1, 1);
    }
    {
        // 0: bsr +1 ; 2: nop ; 4: bra +2 ; 6: nop ; 8: sts pr,r2 ; A: rts ; C: nop ; E: sleep
        // bsr -> 6 -> 8 (r2 = 4) -> rts -> 4 -> bra -> C -> E
        Sh2& c = run(*s, 0x06004000, {0xB001, 0x0009, 0xA002, 0x0009, 0x022A, 0x000B, 0x0009});
        CHECK_EQ("bsr saves return address", c.r[2], 0x06004004);
    }

    std::printf(g_fail ? "\n%d test(s) FAILED\n" : "\nall tests passed\n", g_fail);
    return g_fail ? 1 : 0;
}
