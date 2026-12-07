// ThunderMan - built-in cheats for Rayman (USA, T-17701G)
//
// The cheats patch the game's own variables in work RAM once per frame, the way
// an Action Replay cartridge would. Addresses were located for T-17701G only;
// on any other disc the cheats stay inactive.
#pragma once
#include "core/common.h"

namespace thunder {

class StateIO;

class Bus;

struct Cheats {
    bool infinite_lives = false;   // a lost life is given back
    bool infinite_health = false;  // a lost hit point is given back
    bool super_jump = false;       // jumps start faster, so they go much higher
    int jump_pct = 200;            // super jump: take-off speed in % (150, 200, 300)
    bool all_powers = false;       // every Betilla power, kept for good

    bool active = false;           // set by the runtime when the disc is T-17701G

    void apply(Bus& bus);
    void sync_state(StateIO& io);
    void reset() { last_lives_ = last_health_ = -1; last_vy_ = 0; }

    // Rayman (USA) work RAM layout (high work RAM, big-endian words)
    static constexpr u32 kLives = 0x060A6D20;    // lives left
    static constexpr u32 kHealth = 0x060A6D24;   // hit points
    static constexpr u32 kRayVy = 0x060A6D5E;    // Rayman vertical speed, px/frame (negative = up)
    // Power bits (RayEvts, most significant bit first)
    static constexpr u32 kPowersA = 0x060ACFC4;
    static constexpr u32 kPowersB = 0x060ACFC5;
    static constexpr u8 kFist = 0x80, kHang = 0x40, kHelicopter = 0x20, kSuperHelicopter = 0x10, kSeed = 0x02, kGrab = 0x01;
    static constexpr u8 kRun = 0x80;

private:
    int last_lives_ = -1, last_health_ = -1;
    s16 last_vy_ = 0;
};

}  // namespace thunder
