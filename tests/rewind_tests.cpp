// ThunderMan - rewind buffer tests: states come back byte for byte, in order,
// across size changes and when the memory budget drops the oldest ones.
#include "core/rewind.h"
#include <chrono>
#include <cstdio>
#include <random>

using namespace thunder;

static int g_fail = 0;

#define CHECK(name, cond)                                              \
    do {                                                               \
        if (!(cond)) { std::printf("FAIL %s\n", name); g_fail++; }      \
        else std::printf("ok   %s\n", name);                           \
    } while (0)

int main() {
    std::mt19937 rng(1234);
    // A 5 MB "machine" where each step changes a few scattered bytes and one block
    std::vector<u8> machine(5u << 20);
    for (auto& b : machine) b = u8(rng());
    std::vector<std::vector<u8>> history;
    Rewind rw;
    double push_ms = 0;
    for (int step = 0; step < 40; step++) {
        for (int k = 0; k < 2000; k++) machine[rng() % machine.size()] = u8(rng());
        const size_t blk = rng() % (machine.size() - 70000);
        for (size_t i = 0; i < 65536; i++) machine[blk + i] ^= u8(i * 7 + step);
        if (step == 20) machine.resize(machine.size() + 333, 0x5A);  // a variable-length part grows
        if (step == 30) machine.resize(machine.size() - 1000);       // ... and shrinks
        history.push_back(machine);
        std::vector<u8> copy = machine;
        const auto t0 = std::chrono::steady_clock::now();
        rw.push(copy);
        push_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    }
    std::printf("     40 pushes of 5 MB: %.2f ms each, %.1f MB kept\n", push_ms / 40, rw.bytes() / 1048576.0);
    CHECK("steps kept", rw.steps() == 40);
    CHECK("compact", rw.bytes() < size_t(40) << 20);

    bool all_same = true;
    std::vector<u8> out;
    for (int step = 39; step >= 0; step--) {
        if (!rw.pop(out) || out != history[size_t(step)]) { all_same = false; std::printf("     step %d differs\n", step); break; }
    }
    CHECK("every state back, newest first", all_same);
    CHECK("the oldest stays", rw.pop(out) && out == history[0]);

    // Budget: only the newest steps survive
    Rewind small;
    small.budget = 1u << 20;
    for (int step = 0; step < 40; step++) {
        std::vector<u8> copy = history[size_t(step)];
        small.push(copy);
    }
    CHECK("budget drops the oldest", small.steps() < 40 && small.bytes() <= (1u << 20) + history.back().size());
    bool tail_same = true;
    const size_t kept = small.steps();
    for (size_t i = 0; i < kept; i++)
        if (!small.pop(out) || out != history[39 - i]) tail_same = false;
    CHECK("kept steps are the newest ones", tail_same);

    std::printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
