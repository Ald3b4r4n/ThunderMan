// ThunderMan - built-in cheats for Rayman (USA, T-17701G)
#include "core/cheats.h"
#include "core/bus.h"
#include "core/smpc.h"
#include <algorithm>
#include <cstdlib>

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

// God mode: an HLE trap in place of RAY_HIT's first instruction (see kRayHit).
// The words around it are checked, as for the hit point patch.
void patch_ray_hit(Bus& bus, bool on) {
    constexpr u32 a = Cheats::kRayHit;
    if (bus.read16(a + 2) != 0x2F96 || bus.read16(a + 4) != 0x2FA6 || bus.read16(a + 6) != 0x2FB6 ||
        bus.read16(a + 8) != 0x4F22 || bus.read16(a + 10) != 0x644C)
        return;
    const u16 op = bus.read16(a);
    if (on && op == Cheats::kRayHitOp) bus.write16(a, Cheats::kRayHitTrap);
    else if (!on && op == Cheats::kRayHitTrap) bus.write16(a, Cheats::kRayHitOp);
}

// The level's block map, when there is a valid one.
struct BlockMap {
    int w = 0, h = 0;
    u32 count = 0, ptr = 0, sig = 0;  // sig: 0 when there is none
};

BlockMap block_map(Bus& bus) {
    BlockMap m;
    m.w = s16(bus.read16(Cheats::kMapData));
    m.h = s16(bus.read16(Cheats::kMapData + 2));
    m.count = bus.read32(Cheats::kMapData + 4);
    m.ptr = bus.read32(Cheats::kMapData + 8) & 0x07FFFFFF;
    const bool low = m.ptr >= 0x00200000 && m.ptr + m.count * 4 <= 0x00300000;
    const bool high = m.ptr >= 0x06000000 && m.ptr + m.count * 4 <= 0x06100000;
    const bool valid = m.w > 0 && m.h > 0 && m.count == u32(m.w) * u32(m.h) && m.count <= 0x10000 && (low || high);
    // Which level and map: another level with the same size and place is another map.
    if (valid)
        m.sig = (m.ptr ^ (u32(m.w) << 20) ^ (u32(m.h) << 8) ^ (u32(bus.read16(Cheats::kWorld)) << 28) ^
                 (u32(bus.read16(Cheats::kMap)) << 24)) | 1;
    return m;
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

// Betilla's maps. When Rayman leaves the map before one of them, the game checks
// whether he already has the power she gives there and, if he does, sends him
// back to the world map without it. Only the exit of her map opens the next
// part of the world map, so a power given early (the All powers cheat, or a save
// made with it) would lock the game there for good. She also stays away from a
// Rayman who already has it, and her map's exit is reached with that power.
// So until her map has opened the way, as in a normal game: the map before hers
// takes the power away, and on hers only she gives it.
struct BetillaGate {
    u16 world, map;  // the map whose exit checks the power; hers is map + 1
    u32 powers;      // kPowersA or kPowersB
    u8 bit;
    int entry;       // world map entry her map opens
};
constexpr BetillaGate kBetillaGates[] = {
    {1, 7, Cheats::kPowersA, Cheats::kHang, 2},         // Anguish Lagoon -> The Swamps of Forgetfulness
    {2, 10, Cheats::kPowersA, Cheats::kHelicopter, 6},  // Allegro Presto -> Gong Heights
    {3, 10, Cheats::kPowersB, Cheats::kRun, 11},        // Mr Stone's Peaks -> Eraser Plains
};

struct BetillaHold {
    u32 powers = 0;      // byte of the power held back (0: none)
    u8 bit = 0;
    bool before = false; // on the map before hers (else on hers)
};

BetillaHold betilla_hold(Bus& bus) {
    const u16 world = bus.read16(Cheats::kWorld), map = bus.read16(Cheats::kMap);
    for (const BetillaGate& g : kBetillaGates) {
        if (g.world != world || (map != g.map && map != g.map + 1)) continue;
        const u32 state = Cheats::kWorldInfo + u32(g.entry) * Cheats::kWorldInfoSize + Cheats::kWorldInfoState;
        if (bus.read8(state) & 0xE0) return {};  // already open: her map is done
        return {g.powers, g.bit, map == g.map};
    }
    return {};
}

}  // namespace

void Cheats::apply(Bus& bus, u16 pad) {
    if (!active) return;
    if (infinite_lives) guard_counter(bus, kLives, last_lives_, 99);
    else last_lives_ = -1;
    // Hits still knock Rayman back, but never take a hit point away.
    patch_hit_points(bus, infinite_health);
    patch_ray_hit(bus, god_mode);
    if (god_hit_) {
        // The game makes Rayman blink (and look past further hits) after the hit
        // it thinks it gave: nothing happened, so no blinking.
        const s16 t = s16(bus.read16(kRayIframes));
        if (god_mode && t > 0 && t <= 120) bus.write16(kRayIframes, 0xFFFF);
        god_hit_ = false;
    }

    const u8 sub = bus.read8(kRaySubState);
    const bool heli = bus.read8(kRayMainState) == 2 && sub >= 3 && sub <= 5;
    // The Musician's super helicopter: it lasts the whole level already, and
    // climbs on its own; only its speed changes.
    const bool super_heli = bus.read8(kRayMainState) == 2 && (sub == kSuperHeliStart || sub == kSuperHeliFly);
    const s16 vy_now = s16(bus.read16(kRayVy));
    const int pct = std::clamp(heli_pct, 100, 300);
    bool flying = false;
    if (infinite_heli) {
        if (heli || super_heli) {
            // Faster sideways: the move the game has made since the last frame
            // (2 px a frame with the helicopter), times heli_pct. Measured rather
            // than taken from his speed, so a wall that stops him stops this too.
            flying = true;
            const s16 x = s16(bus.read16(kRayX));
            const int dx = fly_x_ == kNoHeli ? 0 : x - fly_x_;
            if (dx != 0 && std::abs(dx) <= 12 && pct > 100) {
                heli_xfrac_ += dx * (pct - 100);
                const int wx = heli_xfrac_ / 100;  // toward zero; the rest waits for the next frame
                heli_xfrac_ -= wx * 100;
                if (wx) bus.write16(kRayX, u16(s16(x + wx)));
            } else {
                heli_xfrac_ = 0;
            }
        }
        if (super_heli) {
            // Faster up and down too: its climbs and its sinking
            const s16 y = s16(bus.read16(kRayY));
            const int dy = fly_y_ == kNoHeli ? 0 : y - fly_y_;
            if (dy != 0 && std::abs(dy) <= 12 && pct > 100) {
                heli_frac_ += dy * (pct - 100);
                const int wy = heli_frac_ / 100;
                heli_frac_ -= wy * 100;
                if (wy) bus.write16(kRayY, u16(s16(std::max(int(kRayTopY), y + wy))));
            } else {
                heli_frac_ = 0;
            }
            heli_y_ = kNoHeli;
        } else if (heli) {
            // The helicopter sinks Rayman a pixel a frame on its own. Hold his
            // height instead; Up climbs, Down sinks faster, both at heli_pct.
            const s16 y = s16(bus.read16(kRayY));
            if (heli_y_ == kNoHeli) {
                heli_y_ = y;
                heli_frac_ = 0;
                // Started while still going up: the jump keeps its rise (the game
                // would stop it dead), slowing down like a jump does.
                rise_q_ = prev_vy_ < 0 ? prev_vy_ * 4 : 0;
            }
            int dy100 = 0;  // this frame's move, 1/100 px
            if (rise_q_ < 0) {
                dy100 += rise_q_ * 25;
                rise_q_ = std::min(0, rise_q_ + 1);
            }
            if (pad & PAD_UP) dy100 -= 2 * pct;
            else if (pad & PAD_DOWN) dy100 += 3 * pct;
            heli_frac_ += dy100;
            const int whole = heli_frac_ / 100;  // toward zero; the rest waits for the next frame
            heli_frac_ -= whole * 100;
            if (y < heli_y_) {
                heli_y_ = y;  // something pushed him up (a ceiling, a bounce): follow
            } else {
                // Held, raised or lowered to where the cheat wants him: Down sinks
                // him faster than the game's own pixel a frame.
                heli_y_ = s16(std::max(int(kRayTopY), heli_y_ + whole));
                if (y != heli_y_) bus.write16(kRayY, u16(heli_y_));
            }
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
    prev_vy_ = vy_now;

    const BetillaHold hold = betilla_hold(bus);
    if (all_powers) {
        // Rayman's power bits (the game's RayEvts). Set them every frame so the
        // game can never take them away. The seed and the super helicopter
        // stay off: the seed replaces the fist, and the super helicopter is a
        // one-level power that replaces the normal helicopter. A power Betilla
        // is about to give is left to her (see BetillaGate).
        u8 a = kFist | kHang | kHelicopter | kGrab, b = kRun;
        if (hold.powers == kPowersA) a = u8(a & ~hold.bit);
        if (hold.powers == kPowersB) b = u8(b & ~hold.bit);
        bus.write8(kPowersA, u8(bus.read8(kPowersA) | a));
        bus.write8(kPowersB, u8(bus.read8(kPowersB) | b));
    }
    // On the map before hers the power goes, with the cheat off too: a save made
    // with it still has the bit.
    if (hold.before && (bus.read8(hold.powers) & hold.bit))
        bus.write8(hold.powers, u8(bus.read8(hold.powers) & ~hold.bit));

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

    if (follow_camera) follow(bus);
    spikes(bus);
    walls(bus);
    // Where this frame leaves him, to measure the game's next move from
    if (flying) {
        fly_x_ = s16(bus.read16(kRayX));
        fly_y_ = s16(bus.read16(kRayY));
    } else {
        fly_x_ = fly_y_ = kNoHeli;
        heli_xfrac_ = 0;
    }
}

bool Cheats::skip_ray_hit(u32 obj, u32 ret) {
    (void)obj;
    if (!active || !god_mode || ret == kRayDeadHitRet) return false;
    god_hit_ = true;
    return true;
}

// In a level the game draws Rayman at his position minus the camera. On the world
// map it adds 52 and 55, and these addresses hold something else.
bool Cheats::in_level(Bus& bus) const {
    const int x = s16(bus.read16(kRayX)), y = s16(bus.read16(kRayY));
    const int cx = s16(bus.read16(kCamX)), cy = s16(bus.read16(kCamY));
    const int dx = s16(bus.read16(kRayScreenX)) - (x - cx), dy = s16(bus.read16(kRayScreenY)) - (y - cy);
    return std::abs(dx) <= 16 && std::abs(dy) <= 16;
}

// Moves the game's camera so that Rayman stays on screen. Only the danger zones
// are handled: elsewhere the game's own camera is left alone. Its scroll code
// keeps the camera inside the level (and inside a locked area) on the next
// frame, so where it cannot go further, Rayman is held at the edge instead.
void Cheats::follow(Bus& bus) {
    if (!in_level(bus)) return;  // the world map
    const int x = s16(bus.read16(kRayX)), y = s16(bus.read16(kRayY));
    const int cx = s16(bus.read16(kCamX)), cy = s16(bus.read16(kCamY));
    const int bx = bus.read8(kRayOffsetBx), by = bus.read8(kRayOffsetBy);
    const int feet_x = x + bx - cx, feet_y = y + by - cy;  // on screen
    int ncx = cx, ncy = cy;
    if (feet_y < kFollowTop) ncy = cy - (kFollowTop - feet_y);
    else if (feet_y > kFollowBottom) ncy = cy + (feet_y - kFollowBottom);
    if (feet_x < kFollowSide) ncx = cx - (kFollowSide - feet_x);
    else if (feet_x > kScreenW - kFollowSide) ncx = cx + (feet_x - (kScreenW - kFollowSide));
    ncx = std::max(0, ncx);
    ncy = std::max(0, ncy);
    if (ncx != cx) bus.write16(kCamX, u16(s16(ncx)));
    if (ncy != cy) bus.write16(kCamY, u16(s16(ncy)));
    // The camera may be held back: never let Rayman get near the lines where the
    // game takes his life (20 px above the top, 10 px from a side), so that one
    // more frame of movement cannot carry him over them.
    if (feet_y < 0) bus.write16(kRayY, u16(s16(cy - by)));
    if (feet_x < kEdgeSide) bus.write16(kRayX, u16(s16(cx - bx + kEdgeSide)));
    else if (feet_x > kScreenW - kEdgeSide) bus.write16(kRayX, u16(s16(cx - bx + kScreenW - kEdgeSide)));
}

// Spikes kill Rayman at once, whatever his hit points, and thorn blocks (often
// the top of a row of spikes) take one away. With safe_spikes spike blocks become
// pass-through floors (he stands on them, and jumps or flies up through them) and
// thorn blocks empty space. The block types are put back when the cheat goes off.
void Cheats::spikes(Bus& bus) {
    const BlockMap m = block_map(bus);
    const u32 count = m.count, ptr = m.ptr;
    if (m.sig != spike_sig_) {
        spike_cells_.clear();
        spike_sig_ = m.sig;
        spike_tick_ = 0;
    }
    if (!m.sig) return;
    if (!safe_spikes && !god_mode) {  // god mode needs them too: spikes kill without a hit
        for (const Changed& c : spike_cells_)
            if (bus.read8(c.addr) == c.now) bus.write8(c.addr, c.was);
        spike_cells_.clear();
        return;
    }
    // A level's map is loaded once; look again now and then, for one loaded later.
    if (spike_tick_++ % 8 != 0) return;
    for (u32 i = 0; i < count; i++) {
        const u32 a = ptr + i * 4 + 2;
        const u8 t = bus.read8(a);
        const u8 to = t == kBlockSpikes ? kBlockPassThrough : t == kBlockHurt ? kBlockNone : t;
        if (to != t) {
            bus.write8(a, to);
            spike_cells_.push_back({a, t, to});
        }
    }
}

}  // namespace thunder

namespace thunder {

// Walk through walls. Every frame the solid blocks just around Rayman, from the
// top of the block his feet are in up to above his head, become empty space, and
// the ones he has left get their own type back. What lies
// under his feet stays: he walks on the floor through a wall, lands on the top of
// a block he falls onto, and jumps up through ceilings.
void Cheats::walls(Bus& bus) {
    const BlockMap m = block_map(bus);
    if (!m.sig) return;
    const bool on = active && walk_through && in_level(bus);
    int c0 = 1, c1 = 0, r0 = 1, r1 = 0;  // the open window (none)
    int bc0 = 0, bc1 = m.w - 1, br0 = 0, br1 = m.h - 1;  // the blocks looked at
    if (on) {
        const int fx = s16(bus.read16(kRayX)) + bus.read8(kRayOffsetBx);
        const int fy = s16(bus.read16(kRayY)) + bus.read8(kRayOffsetBy);
        const int col = fx >> 4;
        const int row = (fy - 1) >> 4;  // the block his feet are in (standing: the one above the floor)
        c0 = col - 2; c1 = col + 2;
        r0 = row - 5; r1 = row;
        // Around him every frame; the whole map now and then (a savestate or a
        // rewind can leave open blocks anywhere).
        if (wall_tick_++ % 32 != 0) {
            bc0 = std::max(0, c0 - 6); bc1 = std::min(m.w - 1, c1 + 6);
            br0 = std::max(0, r0 - 6); br1 = std::min(m.h - 1, r1 + 6);
        }
    } else if (wall_tick_++ % 32 != 0) {
        return;  // off: the whole map is looked at now and then, for open blocks left over
    }
    for (int r = br0; r <= br1; r++) {
        for (int c = bc0; c <= bc1; c++) {
            const u32 a = m.ptr + u32(r * m.w + c) * 4 + 2;  // type; a + 1: the open mark
            const bool open = r >= r0 && r <= r1 && c >= c0 && c <= c1;
            if (open) {
                const u8 t = bus.read8(a);
                if (t == kBlockSolid || t == kBlockSlippery) {
                    bus.write8(a + 1, u8(kOpenMark | t));
                    bus.write8(a, kBlockNone);
                }
            } else if (const u8 mark = bus.read8(a + 1); mark & kOpenMark) {
                if (bus.read8(a) == kBlockNone) bus.write8(a, u8(mark & ~kOpenMark));
                bus.write8(a + 1, 0);
            }
        }
    }
}

}  // namespace thunder
