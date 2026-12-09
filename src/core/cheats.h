// ThunderMan - built-in cheats for Rayman (USA, T-17701G)
//
// The cheats patch the game's own variables in work RAM once per frame, the way
// an Action Replay cartridge would. Addresses were located for T-17701G only;
// on any other disc the cheats stay inactive.
#pragma once
#include "core/common.h"
#include <vector>

namespace thunder {

class StateIO;

class Bus;

struct Cheats {
    bool infinite_lives = false;   // a lost life is given back
    bool infinite_health = false;  // a lost hit point is given back
    bool super_jump = false;       // jumps start faster, so they go much higher
    int jump_pct = 200;            // super jump: take-off speed in % (120, 150, 200, 300)
    bool double_jump = false;      // a second jump in the air
    bool all_powers = false;       // every Betilla power, kept for good
    bool infinite_heli = false;    // the helicopter hovers: no falling, Up climbs
    int heli_pct = 150;            // infinite helicopter: flying speed in % (100, 150, 200, 300)
    bool golden_fist = false;      // every punch throws the golden fist
    bool follow_camera = false;    // the screen keeps Rayman in view: leaving it never kills him
    bool safe_spikes = false;      // spikes and thorns are harmless: floors and empty space
    bool walk_through = false;     // walls open up in front of Rayman; floors still hold him
    bool god_mode = false;         // enemies, shots, spikes and thorns never hit Rayman (has safe_spikes)

    bool active = false;           // set by the runtime when the disc is T-17701G

    void apply(Bus& bus, u16 pad);  // pad: Saturn pad bits held this frame
    void sync_state(StateIO& io);
    // Called by the HLE trap that god mode puts at the start of RAY_HIT: true
    // when the hit is to be ignored (the routine then returns at once).
    // obj: the object that hits him (0 for blocks), ret: where the call returns.
    bool skip_ray_hit(u32 obj, u32 ret);
    void reset() {
        last_lives_ = last_health_ = -1;
        last_vy_ = prev_vy_ = 0;
        heli_y_ = fly_x_ = fly_y_ = kNoHeli;
        heli_frac_ = heli_xfrac_ = rise_q_ = 0;
        last_pad_ = 0;
        air_jump_used_ = was_in_air_ = gold_set_ = false;
        spike_cells_.clear();
        spike_sig_ = 0;
        spike_tick_ = 0;
        wall_tick_ = 0;
        god_hit_ = false;
    }

    // Rayman (USA) work RAM layout (high work RAM, big-endian words)
    static constexpr u32 kLives = 0x060A6D20;    // lives left
    // Rayman's object (the game's "ray") starts at 0x060A6D30
    static constexpr u32 kRayMainState = 0x060A6D86;  // 2 = in the air
    static constexpr u32 kRaySubState = 0x060A6D88;   // in the air: 3, 4, 5 = helicopter
    static constexpr u32 kHeliTimer = 0x060ACFCC;     // helicopter frames left (-1 = off)
    static constexpr u8 kSuperHeliStart = 14, kSuperHeliFly = 15;  // in the air: super helicopter
    static constexpr s16 kHeliTime = 50;
    // Top of the level for jumps and flights the cheats make stronger: y 0 is the
    // top of the map, and a little above it (about -36) the game counts Rayman as
    // gone and he loses a life. (0.6-0.8 used 220, which stopped every boosted
    // jump in levels played high up, such as the Dream Forest.)
    static constexpr s16 kRayTopY = 0;
    static constexpr s16 kAirJumpVy = -7;            // double jump take-off speed
    static constexpr u32 kHitPoints = 0x060A6D90;     // real hit points (the HUD copies them)
    // RAY_HIT: "add #-1,r1" that takes one hit point away; the cheat turns it into a nop
    static constexpr u32 kHitDecrement = 0x06060EBE;
    static constexpr u32 kRayX = 0x060A6D4C;     // Rayman x position, level pixels
    static constexpr u32 kRayY = 0x060A6D4E;     // Rayman y position, level pixels
    static constexpr u32 kRayVx = 0x060A6D5C;    // Rayman horizontal speed, px/frame (helicopter: +-2)
    static constexpr u32 kRayVy = 0x060A6D5E;    // Rayman vertical speed, px/frame (negative = up)
    static constexpr u32 kRayOffsetBx = 0x060A6D82;  // from Rayman's x to the middle of his feet
    static constexpr u32 kRayOffsetBy = 0x060A6D83;  // from Rayman's y to his feet
    static constexpr u32 kRayScreenX = 0x060A6D52;   // Rayman's x - camera x (world map: + 52)
    static constexpr u32 kRayScreenY = 0x060A6D54;
    // The game's camera (top left of the screen), level pixels. The scroll of the
    // block layer (0x060A544A, 0x060A5444, used by the map) follows it; written
    // there, nothing would follow.
    static constexpr u32 kCamX = 0x060AB014;
    static constexpr u32 kCamY = 0x060A5110;
    // The game takes a life when Rayman's feet are 20 pixels above the top of the
    // screen, or the middle of his feet within 10 pixels of a side (RAY_DEAD), and
    // when they fall below it. Its camera only follows him up while he moves with
    // his own upward speed, so the infinite helicopter could carry him out.
    static constexpr int kScreenW = 320;
    static constexpr int kFollowTop = 100, kFollowBottom = 216;  // feet kept between these screen lines
    static constexpr int kFollowSide = 48;                       // and this far from the sides
    static constexpr int kEdgeSide = 20;                         // where he is held if the camera cannot move
    // Block map: width, height (s16), count (s32), pointer to 4-byte cells; byte 2
    // of a cell is its block type
    static constexpr u32 kMapData = 0x060A89B0;
    static constexpr u8 kBlockNone = 0, kBlockHurt = 8, kBlockPassThrough = 14, kBlockSpikes = 24;
    // Walk through walls: solid blocks near Rayman, above his feet, become empty
    // space and get their own type back as soon as he has gone. The type is kept
    // in byte 3 of the block (unused, always 0) with kOpenMark, so nothing has to
    // be remembered (savestates, rewind). Types no level uses do not work: the
    // game still pushes Rayman out of a block of type 16 or 31.
    static constexpr u8 kBlockSolid = 15, kBlockSlippery = 30;
    static constexpr u8 kOpenMark = 0x80;
    // God mode: RAY_HIT, where every hit on Rayman starts (r4: takes a hit point,
    // r5: the object or 0). Its first instruction, "mov.l r8,@-r15", becomes an
    // HLE trap. RAY_DEAD also goes through it to end a life when Rayman leaves
    // the screen; that call (it returns to kRayDeadHitRet) is let through.
    static constexpr u32 kRayHit = 0x060289C4;
    static constexpr u16 kRayHitOp = 0x2F86, kRayHitTrap = 0xF200;
    static constexpr u32 kRayDeadHitRet = 0x06060C34;
    static constexpr u32 kRayIframes = 0x060A6D72;  // blinking after a hit, frames (-1: none)
    // Power bits (RayEvts, most significant bit first)
    static constexpr u32 kPowersA = 0x060ACFC4;
    static constexpr u32 kPowersB = 0x060ACFC5;
    static constexpr u8 kFist = 0x80, kHang = 0x40, kHelicopter = 0x20, kSuperHelicopter = 0x10, kSeed = 0x02, kGrab = 0x01;
    static constexpr u8 kRun = 0x80;
    // Where the game is: world (1 = the Dream Forest) and map number in it
    static constexpr u32 kWorld = 0x060A9F40;
    static constexpr u32 kMap = 0x060AB662;
    // World map: 24 entries of 20 bytes; byte 8 is the state (0 = still locked)
    static constexpr u32 kWorldInfo = 0x0608F900;
    static constexpr u32 kWorldInfoSize = 20, kWorldInfoState = 8;
    // The fist is one of the level's objects (0x70 bytes each): the object table
    // starts at the address in kObjects and kFistIndex holds the fist's number.
    static constexpr u32 kObjects = 0x060A4C20;
    static constexpr u32 kFistIndex = 0x060AB9A4;
    static constexpr u32 kObjSize = 0x70;
    static constexpr u32 kObjInitSub = 0x59;  // state a throw starts in: 1 = normal fist, 8 = golden fist
    static constexpr u8 kNormalFist = 1, kGoldenFist = 8;

private:
    int last_lives_ = -1, last_health_ = -1;
    s16 last_vy_ = 0;
    static constexpr s16 kNoHeli = -32768;
    s16 heli_y_ = kNoHeli;           // infinite helicopter: height being held
    int heli_frac_ = 0;              // ... and its fraction of a pixel, in 1/100
    int heli_xfrac_ = 0;             // horizontal boost fraction, in 1/100 px
    s16 fly_x_ = kNoHeli, fly_y_ = kNoHeli;  // where the last frame left him, while flying
    int rise_q_ = 0;                 // upward speed still carried from the jump, in 1/4 px/frame
    s16 prev_vy_ = 0;                // vertical speed of the frame before
    u16 last_pad_ = 0;
    bool air_jump_used_ = false;     // double jump: already used in this jump
    bool was_in_air_ = false;
    bool gold_set_ = false;          // golden fist: the cheat changed the fist
    struct Changed { u32 addr; u8 was, now; };
    std::vector<Changed> spike_cells_;  // safe spikes: block types changed, to put back
    u32 spike_sig_ = 0;              // ... in this level and block map
    u32 spike_tick_ = 0;
    u32 wall_tick_ = 0;
    bool god_hit_ = false;           // god mode: a hit was ignored this frame
    bool in_level(Bus& bus) const;
    void follow(Bus& bus);
    void spikes(Bus& bus);
    void walls(Bus& bus);
};

}  // namespace thunder
