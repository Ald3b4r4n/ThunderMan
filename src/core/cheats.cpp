// ThunderMan - built-in cheats for Rayman (USA, T-17701G)
#include "core/cheats.h"
#include "core/bus.h"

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

}  // namespace

void Cheats::apply(Bus& bus) {
    if (!active) return;
    if (infinite_lives) guard_counter(bus, kLives, last_lives_, 99);
    else last_lives_ = -1;
    if (infinite_health) guard_counter(bus, kHealth, last_health_, 5);
    else last_health_ = -1;

    if (super_jump) {
        // A jump starts when the vertical speed goes from resting/falling to
        // upward. Multiply that first upward speed; the game's own gravity then
        // carries Rayman higher.
        s16 vy = s16(bus.read16(kRayVy));
        if (last_vy_ >= 0 && vy < 0 && vy >= -8) {
            vy = s16(vy * jump_boost);
            bus.write16(kRayVy, u16(vy));
        }
        last_vy_ = vy;
    } else {
        last_vy_ = 0;
    }
}

}  // namespace thunder
