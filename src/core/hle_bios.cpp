// ThunderMan - high-level BIOS replacement
#include "core/hle_bios.h"
#include "core/backup.h"
#include "core/saturn.h"

namespace thunder {

namespace {
// Trap ids
constexpr int kIntEntry = 0x000;       // 0x000..0x01F: SCU vectors 0x40..0x5F
constexpr int kIntReturn = 0x020;
constexpr int kNop = 0x021;            // plain "rts" function
constexpr int kRte = 0x022;            // unhandled interrupt: just return
constexpr int kSetUint = 0x030, kGetUint = 0x031, kSetSint = 0x032, kGetSint = 0x033;
constexpr int kChgSysCk = 0x034, kTasSem = 0x036, kClrSem = 0x037;
constexpr int kSetScuIm = 0x038, kChgScuIm = 0x039, kBupInit = 0x03A;
constexpr int kExecDmp = 0x03B, kChkMpeg = 0x03C, kUnknownSlot = 0x040;   // 0x040..0x0BF
constexpr int kBupFunc = 0x0C0;        // 0x0C0..0x0CA
constexpr int kSlaveIdle = 0x0F0;
constexpr int kNull = 0x0FE;
constexpr int kException = 0x100;      // 0x100..0x13F: CPU exception vectors
constexpr int kCheatRayHit = 0x200;    // god mode, at the start of Rayman's RAY_HIT (see Cheats)

constexpr u32 kSysBase = 0x06000000;
}  // namespace

static void put16(Saturn& s, u32 a, u16 v) { store_be16(&s.bios[a & 0x7FFFF], v); }

void HleBios::install() {
    std::fill(s_.bios.begin(), s_.bios.end(), 0);
    // Every stub: trap ; rts ; nop ; nop
    for (int id = 0; id < 0x200; id++) {
        u32 a = stub_addr(id);
        put16(s_, a + 0, u16(0xF000 | id));
        put16(s_, a + 2, 0x000B);
        put16(s_, a + 4, 0x0009);
        put16(s_, a + 6, 0x0009);
    }
    // Slave idle loop: trap (sleep) ; bra -4 ; nop
    put16(s_, stub_addr(kSlaveIdle) + 2, 0xAFFD);
    // Address 0: catches jumps through null pointers
    put16(s_, 0, u16(0xF000 | kNull));
    put16(s_, 2, 0x0009);
}

bool HleBios::boot(std::string& err) {
    Disc& d = s_.disc;
    u8 ip[2048 * 16];
    for (int i = 0; i < 16; i++)
        if (!d.read_user(u32(i), ip + i * 2048)) { err = "cannot read IP.BIN"; return false; }
    if (std::memcmp(ip, "SEGA SEGASATURN ", 16) != 0) { err = "not a Sega Saturn disc"; return false; }
    s_.game_id.assign(reinterpret_cast<char*>(ip + 0x20), 10);
    while (!s_.game_id.empty() && s_.game_id.back() == ' ') s_.game_id.pop_back();

    const u32 ip_size = load_be32(ip + 0xE0);
    const u32 stack_m = load_be32(ip + 0xE8);
    const u32 stack_s = load_be32(ip + 0xEC);
    const u32 load_addr = load_be32(ip + 0xF0);

    // System area (0x06000000-0x0600FFFF) as the BIOS leaves it
    std::fill(s_.hwram.begin(), s_.hwram.begin() + 0x10000, 0);
    std::memcpy(&s_.hwram[0x2000], ip, std::min<u32>(ip_size ? ip_size : 0x1000, sizeof(ip)));

    // Vector table: CPU exceptions, SCU interrupts, everything else returns.
    for (int v = 0; v < 0x80; v++) {
        u32 target;
        if (v >= 0x40 && v < 0x60) target = stub_addr(kIntEntry + (v - 0x40));
        else if (v < 0x40 && v >= 4 && v <= 12) target = stub_addr(kException + v);
        else target = stub_addr(kRte);
        s_.bus.write32(kSysBase + u32(v) * 4, target);
        s_.bus.write32(kSysBase + 0x400 + u32(v) * 4, target);  // slave table
    }
    for (auto& h : scu_handlers_) h = 0;

    // BIOS service table
    auto fn = [&](u32 addr, int id) { s_.bus.write32(addr, stub_addr(id)); };
    // Only known services get stubs: several words in this area are variables, e.g.
    // 0x06000248 bit 4 tells the game a development file server is attached.
    s_.bus.write32(0x06000248, 0);
    s_.bus.write32(0x06000250, 0);          // slave entry point (set by the game)
    fn(0x0600026C, kExecDmp);
    fn(0x06000274, kChkMpeg);
    fn(0x06000300, kSetUint);
    fn(0x06000304, kGetUint);
    fn(0x06000310, kSetSint);
    fn(0x06000314, kGetSint);
    fn(0x06000320, kChgSysCk);
    s_.bus.write32(0x06000324, 0);          // current clock mode (variable)
    fn(0x06000330, kTasSem);
    fn(0x06000334, kClrSem);
    fn(0x06000340, kSetScuIm);
    fn(0x06000344, kChgScuIm);
    s_.bus.write32(0x06000348, 0xBFFF);     // SCU mask mirror (variable)
    s_.bus.write32(0x06000354, 0);          // BUP library address (variable)
    fn(0x06000358, kBupInit);

    // First-read file: the first file in the root directory
    IsoEntry root;
    std::vector<IsoEntry> ents;
    if (!d.root(root) || !d.list_dir(root.lba, root.size, ents)) { err = "cannot read root directory"; return false; }
    const IsoEntry* first = nullptr;
    for (auto& e : ents)
        if (e.name != "." && e.name != ".." && !e.dir) { first = &e; break; }
    if (!first) { err = "disc has no first-read file"; return false; }
    std::vector<u8> prog = d.read_file(*first);
    if (prog.empty()) { err = "cannot read first-read file"; return false; }
    for (size_t i = 0; i < prog.size(); i++) s_.bus.write8(load_addr + u32(i), prog[i]);
    std::fprintf(stderr, "[boot] %s: loaded '%s' (%zu bytes) at %08X\n", s_.game_id.c_str(), first->name.c_str(), prog.size(), load_addr);

    s_.scu.ims = 0xBFFF;
    s_.msh2.reset(load_addr, stack_m ? stack_m : 0x06002000);
    s_.msh2.vbr = kSysBase;
    s_.msh2.sr = 0xF0;
    s_.ssh2.reset(stub_addr(kSlaveIdle), stack_s ? stack_s : 0x06001000);
    s_.ssh2.vbr = kSysBase + 0x400;
    s_.ssh2.enabled = false;
    return true;
}

void HleBios::set_scu_mask(u32 mask) {
    s_.scu.write32(0xA0, mask);
    s_.bus.write32(0x06000348, mask);
}

void HleBios::dispatch_interrupt(Sh2& cpu, int index) {
    u32 handler = scu_handlers_[index];
    if (!handler) {
        TM_LOG(Hle, "SCU interrupt %02X with no handler", 0x40 + index);
        return_from_interrupt(cpu);
        return;
    }
    // Save the caller-clobbered registers, then call the handler as a C function.
    for (int i = 0; i <= 7; i++) { cpu.r[15] -= 4; cpu.write32(cpu.r[15], cpu.r[i]); }
    cpu.r[15] -= 4; cpu.write32(cpu.r[15], cpu.mach);
    cpu.r[15] -= 4; cpu.write32(cpu.r[15], cpu.macl);
    cpu.r[15] -= 4; cpu.write32(cpu.r[15], cpu.pr);
    cpu.pr = stub_addr(kIntReturn);
    cpu.pc = handler;
}

void HleBios::return_from_interrupt(Sh2& cpu) {
    cpu.pc = cpu.read32(cpu.r[15]); cpu.r[15] += 4;
    cpu.sr = cpu.read32(cpu.r[15]) & Sh2::SR_MASK; cpu.r[15] += 4;
}

void HleBios::trap(Sh2& cpu, u16 op) {
    const int id = op & 0xFFF;
    if (id < 0x20) { dispatch_interrupt(cpu, id); return; }

    auto ret = [&]() { cpu.pc = cpu.pr; };  // behave like the stub's rts
    switch (id) {
    case kIntReturn:
        cpu.pr = cpu.read32(cpu.r[15]); cpu.r[15] += 4;
        cpu.macl = cpu.read32(cpu.r[15]); cpu.r[15] += 4;
        cpu.mach = cpu.read32(cpu.r[15]); cpu.r[15] += 4;
        for (int i = 7; i >= 0; i--) { cpu.r[i] = cpu.read32(cpu.r[15]); cpu.r[15] += 4; }
        return_from_interrupt(cpu);
        return;
    case kNop:
        ret();
        return;
    case kRte:
        TM_LOG(Hle, "%s: unhandled interrupt, returning", cpu.name);
        return_from_interrupt(cpu);
        return;
    // SYS_SETUINT registers a user function (ending in rts) that the BIOS
    // dispatcher calls for SCU interrupts; SYS_SETSINT writes a raw vector
    // (ending in rte) straight into the vector table.
    case kSetUint: {
        const u32 v = cpu.r[4];
        if (v >= 0x40 && v < 0x60) {
            scu_handlers_[v - 0x40] = cpu.r[5];
            cpu.write32(cpu.vbr + v * 4, stub_addr(v - 0x40));
        } else {
            cpu.write32(cpu.vbr + v * 4, cpu.r[5] ? cpu.r[5] : stub_addr(kRte));
        }
        TM_LOG(Hle, "%s SYS_SETUINT(%02X, %08X)", cpu.name, v, cpu.r[5]);
        ret();
        return;
    }
    case kGetUint: {
        const u32 v = cpu.r[4];
        cpu.r[0] = (v >= 0x40 && v < 0x60) ? scu_handlers_[v - 0x40] : cpu.read32(cpu.vbr + v * 4);
        ret();
        return;
    }
    case kSetSint: {
        const u32 v = cpu.r[4];
        u32 h = cpu.r[5];
        if (!h) h = (v >= 0x40 && v < 0x60) ? stub_addr(v - 0x40) : stub_addr(kRte);
        cpu.write32(cpu.vbr + v * 4, h);
        TM_LOG(Hle, "%s SYS_SETSINT(%02X, %08X)", cpu.name, v, cpu.r[5]);
        ret();
        return;
    }
    case kGetSint:
        cpu.r[0] = cpu.read32(cpu.vbr + cpu.r[4] * 4);
        ret();
        return;
    case kChgSysCk:
        s_.smpc.clock_352 = (cpu.r[4] & 1) != 0;
        cpu.write32(0x06000324, cpu.r[4]);
        s_.ssh2.enabled = false;
        ret();
        return;
    case kTasSem: {
        u32 a = 0x06000B00 + (cpu.r[4] & 0xFF);
        u8 v = cpu.read8(a);
        cpu.write8(a, v | 0x80);
        cpu.r[0] = (v & 0x80) ? 0 : 1;
        ret();
        return;
    }
    case kClrSem:
        cpu.write8(0x06000B00 + (cpu.r[4] & 0xFF), 0);
        ret();
        return;
    case kSetScuIm:
        set_scu_mask(cpu.r[4]);
        ret();
        return;
    case kChgScuIm:
        set_scu_mask((s_.scu.ims & cpu.r[4]) | cpu.r[5]);
        ret();
        return;
    case kExecDmp:
        std::fprintf(stderr, "[hle] SYS_EXECDMP called (SCU DSP not emulated)\n");
        cpu.r[0] = 0;
        ret();
        return;
    case kChkMpeg:
        cpu.r[0] = u32(-1);  // no MPEG card
        ret();
        return;
    case kBupInit:
        s_.backup_lib.init(cpu, stub_addr(kBupFunc));
        ret();
        return;
    case kSlaveIdle: {
        u32 entry = cpu.read32(0x06000250);
        if (entry) { cpu.pc = entry; return; }
        cpu.sleeping = true;
        return;
    }
    case kCheatRayHit:
        static_assert((Cheats::kRayHitTrap & 0xFFF) == kCheatRayHit);
        if (s_.cheats.skip_ray_hit(cpu.r[5], cpu.pr)) {
            ret();
            return;
        }
        // Not this hit: run the instruction the trap replaced, mov.l r8,@-r15
        cpu.r[15] -= 4;
        cpu.write32(cpu.r[15], cpu.r[8]);
        return;
    case kNull:
        std::fprintf(stderr, "[hle] %s jumped to address 0 (PR=%08X)\n", cpu.name, cpu.pr);
        cpu.enabled = false;
        return;
    }
    if (id >= kBupFunc && id < kBupFunc + 11) {
        s_.backup_lib.call(cpu, id - kBupFunc);
        ret();
        return;
    }
    if (id >= kUnknownSlot && id < kUnknownSlot + 0x80) {
        std::fprintf(stderr, "[hle] unimplemented BIOS service at %08X (r4=%08X r5=%08X) from %08X\n",
                     0x06000200 + u32(id - kUnknownSlot) * 4, cpu.r[4], cpu.r[5], cpu.pr);
        cpu.r[0] = 0;
        ret();
        return;
    }
    if (id >= kException && id < kException + 0x40) {
        const u32 epc = cpu.read32(cpu.r[15]);
        std::fprintf(stderr, "[hle] %s: CPU exception vector %d, faulting PC=%08X\n", cpu.name, id - kException, epc);
        for (int i = 0; i < 16; i += 4)
            std::fprintf(stderr, "    r%-2d=%08X r%-2d=%08X r%-2d=%08X r%-2d=%08X\n", i, cpu.r[i], i + 1, cpu.r[i + 1], i + 2, cpu.r[i + 2], i + 3, cpu.r[i + 3]);
        std::fprintf(stderr, "    pr=%08X sr=%08X gbr=%08X vbr=%08X\n", cpu.pr, cpu.sr, cpu.gbr, cpu.vbr);
        cpu.enabled = false;
        return;
    }
    std::fprintf(stderr, "[hle] unknown trap %03X at %08X\n", id, cpu.pc);
    ret();
}

}  // namespace thunder
