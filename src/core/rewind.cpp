// ThunderMan - rewind buffer
#include "core/rewind.h"
#include <cstring>

namespace thunder {

namespace {

void put32(std::vector<u8>& v, u32 x) {
    const u8 b[4] = {u8(x), u8(x >> 8), u8(x >> 16), u8(x >> 24)};
    v.insert(v.end(), b, b + 4);
}

u32 get32(const u8* p) { return u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24); }

}  // namespace

// Delta format: older size, then (zero run, literal count, literal bytes)
// records over older XOR newer (newer counts as zero past its end).
void Rewind::encode(const std::vector<u8>& older, const std::vector<u8>& newer, std::vector<u8>& out) {
    out.clear();
    const size_t n = older.size(), m = newer.size();
    put32(out, u32(n));
    auto x = [&](size_t i) -> u8 { return u8(older[i] ^ (i < m ? newer[i] : 0)); };
    size_t i = 0;
    while (i < n) {
        // Unchanged run, eight bytes at a time where both sides have them
        const size_t z0 = i;
        while (i + 8 <= n && i + 8 <= m) {
            u64 a, b;
            std::memcpy(&a, &older[i], 8);
            std::memcpy(&b, &newer[i], 8);
            if (a != b) break;
            i += 8;
        }
        while (i < n && x(i) == 0) i++;
        const size_t zeros = i - z0;
        // Changed bytes, up to the next run of 8 unchanged ones
        const size_t l0 = i;
        size_t quiet = 0;
        while (i < n && quiet < 8) {
            quiet = x(i) == 0 ? quiet + 1 : 0;
            i++;
        }
        if (quiet == 8) i -= 8;
        put32(out, u32(zeros));
        put32(out, u32(i - l0));
        for (size_t k = l0; k < i; k++) out.push_back(x(k));
    }
}

void Rewind::decode(const std::vector<u8>& newer, const std::vector<u8>& delta, std::vector<u8>& out) {
    const size_t n = get32(delta.data()), m = newer.size();
    out.assign(n, 0);
    std::memcpy(out.data(), newer.data(), std::min(n, m));
    size_t p = 4, i = 0;
    while (p + 8 <= delta.size() && i < n) {
        i += get32(&delta[p]);
        const size_t lits = get32(&delta[p + 4]);
        p += 8;
        for (size_t k = 0; k < lits && i < n && p < delta.size(); k++) out[i++] ^= delta[p++];
    }
}

void Rewind::clear() {
    cur_.clear();
    have_ = false;
    deltas_.clear();
    bytes_ = 0;
}

void Rewind::push(std::vector<u8>& state) {
    if (have_) {
        encode(cur_, state, scratch_);
        deltas_.emplace_back(scratch_.begin(), scratch_.end());
        bytes_ += deltas_.back().size();
        while (!deltas_.empty() && (bytes_ > budget || (max_steps && deltas_.size() + 1 > max_steps))) {
            bytes_ -= deltas_.front().size();
            deltas_.pop_front();
        }
    }
    cur_.swap(state);
    state.clear();
    have_ = true;
}

bool Rewind::pop(std::vector<u8>& out) {
    if (!have_) return false;
    out = cur_;
    if (deltas_.empty()) {
        // The oldest step: keep it, so holding rewind stays at the earliest moment
        return true;
    }
    decode(cur_, deltas_.back(), scratch_);
    bytes_ -= deltas_.back().size();
    deltas_.pop_back();
    cur_.swap(scratch_);
    return true;
}

}  // namespace thunder
