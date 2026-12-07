// ThunderMan - a small LZ77 codec for save state files (see lz.h)
#include "core/lz.h"
#include <cstring>

namespace thunder::lz {

namespace {

constexpr int kMinMatch = 4;
constexpr int kHashBits = 16;
constexpr size_t kMaxOffset = 65535;
constexpr int kChain = 8;  // candidates looked at per position

inline u32 read32(const u8* p) {
    u32 v;
    std::memcpy(&v, p, 4);
    return v;
}
inline u32 hash4(u32 v) { return (v * 2654435761u) >> (32 - kHashBits); }

void put_length(std::vector<u8>& o, size_t len) {
    while (len >= 255) {
        o.push_back(255);
        len -= 255;
    }
    o.push_back(u8(len));
}

void put_sequence(std::vector<u8>& o, const u8* lit, size_t nlit, size_t mlen, size_t off) {
    const size_t ml = mlen ? mlen - kMinMatch : 0;
    o.push_back(u8((nlit >= 15 ? 15 : nlit) << 4 | (ml >= 15 ? 15 : ml)));
    if (nlit >= 15) put_length(o, nlit - 15);
    o.insert(o.end(), lit, lit + nlit);
    if (!mlen) return;
    o.push_back(u8(off));
    o.push_back(u8(off >> 8));
    if (ml >= 15) put_length(o, ml - 15);
}

}  // namespace

std::vector<u8> compress(const u8* src, size_t n) {
    std::vector<u8> out;
    out.reserve(n / 2 + 16);
    // head: last position with each hash; prev: the one before it with the same hash
    // (a window-sized ring), so a few older candidates can be tried too.
    std::vector<u32> head(size_t(1) << kHashBits, ~0u);
    std::vector<u32> prev(kMaxOffset + 1, ~0u);
    auto insert = [&](size_t p) {
        const u32 h = hash4(read32(src + p));
        prev[p & kMaxOffset] = head[h];
        head[h] = u32(p);
    };

    size_t anchor = 0, i = 0;
    const size_t last = n >= kMinMatch + 8 ? n - kMinMatch - 8 : 0;  // matches stop before the end
    while (i < last) {
        const u32 v = read32(src + i);
        size_t best_len = 0, best_off = 0;
        u32 cand = head[hash4(v)];
        for (int c = 0; c < kChain && cand != ~0u && i - cand <= kMaxOffset; c++) {
            if (read32(src + cand) == v) {
                size_t len = kMinMatch;
                const size_t max = n - i;
                while (len < max && src[cand + len] == src[i + len]) len++;
                if (len > best_len) {
                    best_len = len;
                    best_off = i - cand;
                    if (len >= 4096) break;
                }
            }
            const u32 nx = prev[cand & kMaxOffset];
            if (nx == ~0u || nx >= cand) break;
            cand = nx;
        }
        // A run of one byte: offset 1 against itself
        if (best_len < 16 && i > 0 && src[i - 1] == src[i] && read32(src + i) == u32(src[i]) * 0x01010101u) {
            size_t len = 4;
            while (i + len < n && src[i + len] == src[i]) len++;
            if (len > best_len) {
                best_len = len;
                best_off = 1;
            }
        }
        if (best_len < kMinMatch) {
            insert(i);
            i++;
            continue;
        }
        put_sequence(out, src + anchor, i - anchor, best_len, best_off);
        // Index the start of the match and a few spots in it, not every byte of a long run
        const size_t end = i + best_len;
        const size_t idx_end = end < last ? end : last;
        if (best_len <= 64) {
            for (size_t p = i; p < idx_end; p++) insert(p);
        } else {
            for (size_t p = i; p < i + 16 && p < idx_end; p++) insert(p);
            for (size_t p = (end > 16 ? end - 16 : 0); p < idx_end; p++)
                if (p >= i + 16) insert(p);
        }
        i = end;
        anchor = i;
    }
    put_sequence(out, src + anchor, n - anchor, 0, 0);
    return out;
}

bool decompress(const u8* src, size_t n, u8* out, size_t out_size) {
    size_t ip = 0, op = 0;
    auto get_length = [&](size_t& len) -> bool {
        for (;;) {
            if (ip >= n) return false;
            const u8 b = src[ip++];
            len += b;
            if (b != 255) return true;
        }
    };
    while (ip < n) {
        const u8 token = src[ip++];
        size_t nlit = token >> 4;
        if (nlit == 15 && !get_length(nlit)) return false;
        if (nlit > n - ip || nlit > out_size - op) return false;
        std::memcpy(out + op, src + ip, nlit);
        ip += nlit;
        op += nlit;
        if (ip == n) break;  // the last sequence: literals only
        if (n - ip < 2) return false;
        const size_t off = size_t(src[ip]) | size_t(src[ip + 1]) << 8;
        ip += 2;
        size_t mlen = token & 15;
        if (mlen == 15 && !get_length(mlen)) return false;
        mlen += kMinMatch;
        if (off == 0 || off > op || mlen > out_size - op) return false;
        u8* d = out + op;
        const u8* s = d - off;
        if (off >= mlen) std::memcpy(d, s, mlen);
        else if (off == 1) std::memset(d, *s, mlen);
        else
            for (size_t k = 0; k < mlen; k++) d[k] = s[k];
        op += mlen;
    }
    return op == out_size;
}

}  // namespace thunder::lz
