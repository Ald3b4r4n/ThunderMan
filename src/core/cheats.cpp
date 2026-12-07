// ThunderMan - built-in cheats for Rayman (USA, T-17701G)
#include "core/cheats.h"
#include "core/bus.h"
#include "core/smpc.h"
#include <algorithm>

namespace thunder {

namespace {

// Gives back a counter's last value when it drops by exactly one step. Bigger
// jumps (new game, level load, game over screen) are taken as the new value.
void guard_counter(Bus& bus, u32 addr, int& last, int max_valid) {
    const int v = bus.read16(addr);
    if (v > max_valid) { last = -1; return; }  // not in a level: leave it alone
    if (last >= 0 && v == last - 1) {
        bus.write16(addr, u16(last));
        return;
    }
    last = v;
}

// Code patch for infinite health. The game's hit routine is checked word for word
// around the patch, so nothing is written unless it is really that code.
void patch_hit_points(Bus& bus, bool on) {
    constexpr u32 a = Cheats::kHitDecrement;
    constexpr u16 kAdd = 0x71FF, kNop = 0x0009;  // add #-1,r1 / nop
    if (bus.read16(a - 4) != 0x6843 || bus.read16(a - 2) != 0x7842 || bus.read16(a + 2) != 0x2210) return;
    const u16 op = bus.read16(a);
    if (on && op == kAdd) bus.write16(a, kNop);
    else if (!on && op == kNop) bus.write16(a, kAdd);
}

// Address of the fist object's byte `field`, or 0 when the level has none.
u32 fist_field(Bus& bus, u32 field) {
    const u32 table = bus.read32(Cheats::kObjects);
    const int index = s16(bus.read16(Cheats::kFistIndex));
    const bool low = table >= 0x00200000 && table < 0x00300000, high = table >= 0x06000000 && table < 0x06100000;
    if ((!low && !high) || index < 0 || index > 400) return 0;
    const u32 a = table + u32(index) * Cheats::kObjSize + field;
    return (a & 0xFFF00000) == (table & 0xFFF00000) ? a : 0;
}

}  // namespace

void Cheats::apply(Bus& bus, u16 pad) {
    if (!active) return;
    if (infinite_lives) guard_counter(bus, kLives, last_lives_, 99);
    else last_lives_ = -1;
    // Hits still knock Rayman back, but never take a hit point away.
    patch_hit_points(bus, infinite_health);

    const u8 sub = bus.read8(kRaySubState);
    const bool heli = bus.read8(kRayMainState) == 2 && sub >= 3 && sub <= 5;
    if (infinite_heli) {
        if (heli) {
            // The helicopter sinks Rayman a pixel a frame on its own. Hold his
            // height instead; Up climbs, Down sinks faster.
            const s16 y = s16(bus.read16(kRayY));
            if (heli_y_ == kNoHeli) heli_y_ = y;
            if (pad & PAD_UP) heli_y_ = s16(heli_y_ - 2);
            else if (pad & PAD_DOWN) heli_y_ = s16(heli_y_ + 3);
            if (y > heli_y_) bus.write16(kRayY, u16(heli_y_));
            else heli_y_ = y;  // something pushed him up (a ceiling, a bounce): follow
            // The game gives the helicopter 50 frames (a countdown that it sets to
            // -1 when the time is up). Keep it full.
            const s16 t = s16(bus.read16(kHeliTimer));
            if (t >= 0 && t < kHeliTime) bus.write16(kHeliTimer, u16(kHeliTime));
        } else {
            heli_y_ = kNoHeli;
        }
    } else {
        heli_y_ = kNoHeli;
    }

    if (all_powers) {
        // Rayman's power bits (the game's RayEvts). Set them every frame so the
        // game can never take them away. The seed and the super helicopter
        // stay off: the seed replaces the fist, and the super helicopter is a
        // one-level power that replaces the normal helicopter.
        bus.write8(kPowersA, u8(bus.read8(kPowersA) | kFist | kHang | kHelicopter | kGrab));
        bus.write8(kPowersB, u8(bus.read8(kPowersB) | kRun));
    }

    if (golden_fist || gold_set_) {
        // The game picks the fist's look and strength from the state each throw
        // starts in; the golden fist's are 8 (going) and 9 (coming back).
        if (const u32 a = fist_field(bus, kObjInitSub)) {
            const u8 v = bus.read8(a);
            if (golden_fist && v == kNormalFist) { bus.write8(a, kGoldenFist); gold_set_ = true; }
            else if (!golden_fist) { if (v == kGoldenFist) bus.write8(a, kNormalFist); gold_set_ = false; }
        }
    }

    const bool in_air = bus.read8(kRayMainState) == 2;
    const bool jump_pressed = (pad & PAD_C) && !(last_pad_ & PAD_C);
    const bool was_in_air = was_in_air_;  // a press on the ground is the normal jump
    last_pad_ = pad;
    was_in_air_ = in_air;
    bool boosted = false;

    if (double_jump) {
        if (!in_air) {
            air_jump_used_ = false;
        } else if (jump_pressed && was_in_air && !air_jump_used_) {
            // A press in the air: jump again. With the helicopter power the game
            // has just started the helicopter for this press; the double jump
            // comes first and the next press brings the helicopter.
            const s16 t = s16(bus.read16(kHeliTimer));
            const bool heli_started = sub == 3 && t == kHeliTime;
            if (sub <= 2 || heli_started) {
                if (heli_started) {
                    bus.write16(kHeliTimer, 0xFFFF);
                    heli_y_ = kNoHeli;
                }
                // Sub-state 2 is the free fall, where the game's gravity uses the
                // speed; while rising (0) the jump code sets the speed itself.
                bus.write8(kRaySubState, 2);
                bus.write16(kRayVy, u16(kAirJumpVy));
                air_jump_used_ = true;
                boosted = true;
            }
        }
    }

    s16 vy = s16(bus.read16(kRayVy));
    if (super_jump) {
        // A jump starts when the vertical speed goes from resting/falling to
        // upward. Multiply that first upward speed; the game's own gravity then
        // carries Rayman higher.
        if (last_vy_ >= 0 && vy < 0 && vy >= -8 && !heli) {
            vy = s16(-((-vy * jump_pct + 50) / 100));  // rounded: -5 at 150% -> -8
            bus.write16(kRayVy, u16(vy));
            boosted = true;
        }
        last_vy_ = vy;
    } else {
        last_vy_ = 0;
    }
    // Stronger jumps must not carry Rayman out of the top of the level.
    if ((super_jump || double_jump) && in_air && vy < 0) {
        const s16 y = s16(bus.read16(kRayY));
        if (y + vy < kRayTopY) bus.write16(kRayVy, u16(s16(std::min(0, kRayTopY - y))));
    }
    (void)boosted;
}

}  // namespace thunder
