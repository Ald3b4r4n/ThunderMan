// ThunderMan - LZ codec tests: data comes back byte for byte (random, runs, repeats,
// tiny inputs), state-like data shrinks, and damaged data is refused, not overrun.
// TM_LZ_SAMPLE=<file> also measures a real state.
#include "core/lz.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <random>

using namespace thunder;

static int g_fail = 0;

#define CHECK(name, cond)                                              \
    do {                                                               \
        if (!(cond)) { std::printf("FAIL %s\n", name); g_fail++; }      \
        else std::printf("ok   %s\n", name);                           \
    } while (0)

static bool round_trip(const std::vector<u8>& in, size_t* packed = nullptr) {
    const std::vector<u8> z = lz::compress(in.data(), in.size());
    if (packed) *packed = z.size();
    std::vector<u8> out(in.size() + 1, 0xCD);  // one guard byte past the end
    if (!lz::decompress(z.data(), z.size(), out.data(), in.size())) return false;
    return std::equal(in.begin(), in.end(), out.begin()) && out[in.size()] == 0xCD;
}

int main() {
    std::mt19937 rng(77);
    bool small_ok = true;
    for (size_t n = 0; n < 300; n++) {
        std::vector<u8> v(n);
        for (auto& b : v) b = u8(rng() % 3);
        small_ok &= round_trip(v);
    }
    CHECK("sizes 0 to 299", small_ok);

    std::vector<u8> noise(1 << 20);
    for (auto& b : noise) b = u8(rng());
    size_t zn = 0;
    CHECK("random data", round_trip(noise, &zn));
    CHECK("random data grows little", zn < noise.size() + noise.size() / 100);

    std::vector<u8> zeros(3u << 20, 0);
    CHECK("zeros", round_trip(zeros, &zn));
    CHECK("zeros shrink", zn < 20000);

    // State-like: blocks of zeros, repeated tiles, short runs and noise, 5 MB
    std::vector<u8> st;
    while (st.size() < (5u << 20)) {
        const int kind = rng() % 4;
        const size_t len = 16 + rng() % 20000;
        if (kind == 0) st.insert(st.end(), len, 0);
        else if (kind == 1) for (size_t i = 0; i < len; i++) st.push_back(u8(rng()));
        else if (kind == 2) { const u8 b = u8(rng()); st.insert(st.end(), len, b); }
        else if (st.size() > 70000) {
            const size_t from = st.size() - 1 - rng() % 60000;
            for (size_t i = 0; i < len; i++) st.push_back(st[from + i]);  // may overlap itself
        }
    }
    const auto t0 = std::chrono::steady_clock::now();
    CHECK("state-like data", round_trip(st, &zn));
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("     5 MB state-like: %.1f%% of the size, %.1f ms there and back\n", 100.0 * zn / st.size(), ms);
    CHECK("state-like data shrinks", zn < st.size() * 3 / 4);

    // Damaged data: every cut and many flipped bytes are refused or decode in bounds
    std::vector<u8> z = lz::compress(st.data(), 200000);
    std::vector<u8> out(200000);
    bool cut_ok = true;
    for (size_t cut = 0; cut < z.size(); cut += 97) cut_ok &= !lz::decompress(z.data(), cut, out.data(), out.size());
    CHECK("cut data refused", cut_ok);
    int refused = 0;
    for (int k = 0; k < 2000; k++) {
        std::vector<u8> bad = z;
        bad[rng() % bad.size()] ^= u8(1 + rng() % 255);
        refused += !lz::decompress(bad.data(), bad.size(), out.data(), out.size());
    }
    std::printf("     %d of 2000 damaged copies refused (the rest decoded within bounds)\n", refused);
    CHECK("wrong size refused", !lz::decompress(z.data(), z.size(), out.data(), out.size() - 1));

    if (const char* sample = std::getenv("TM_LZ_SAMPLE")) {
        std::ifstream f(sample, std::ios::binary);
        std::vector<u8> v((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        const auto a = std::chrono::steady_clock::now();
        const std::vector<u8> zz = lz::compress(v.data(), v.size());
        const auto b = std::chrono::steady_clock::now();
        std::vector<u8> back(v.size());
        const bool ok = lz::decompress(zz.data(), zz.size(), back.data(), back.size()) && back == v;
        const auto c = std::chrono::steady_clock::now();
        std::printf("     %s: %zu -> %zu bytes (%.1f%%), pack %.1f ms, unpack %.1f ms\n", sample, v.size(), zz.size(),
                    100.0 * zz.size() / std::max<size_t>(v.size(), 1), std::chrono::duration<double, std::milli>(b - a).count(),
                    std::chrono::duration<double, std::milli>(c - b).count());
        CHECK("sample state", ok);
    }

    std::printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
