// ThunderMan - save state serialization
//
// One sync function per component walks its fields in a fixed order; the same
// code both writes (saving) and reads (loading) the state, so the two can never
// drift apart.
#pragma once
#include "core/common.h"
#include <deque>
#include <string>
#include <type_traits>
#include <vector>

namespace thunder {

class StateIO {
public:
    // Writer
    StateIO() = default;
    // Reader over `data`
    StateIO(const u8* data, size_t size) : loading(true), in_(data), in_size_(size) {}

    const bool loading = false;
    bool ok = true;  // false after a read past the end or a section mismatch

    std::vector<u8> out;

    void raw(void* p, size_t n) {
        if (loading) {
            if (!ok || pos_ + n > in_size_) { ok = false; std::memset(p, 0, n); return; }
            std::memcpy(p, in_ + pos_, n);
            pos_ += n;
        } else {
            const u8* b = static_cast<const u8*>(p);
            out.insert(out.end(), b, b + n);
        }
    }

    template <class T> void pod(T& v) {
        static_assert(std::is_trivially_copyable<T>::value, "pod() needs a trivially copyable type");
        raw(&v, sizeof(T));
    }
    template <class T, size_t N> void arr(T (&a)[N]) { raw(a, sizeof(T) * N); }

    // A vector whose size is fixed by the machine (RAM, VRAM): sizes must match.
    template <class T> void fixed(std::vector<T>& v) {
        u32 n = u32(v.size());
        pod(n);
        if (loading && n != v.size()) { ok = false; return; }
        raw(v.data(), sizeof(T) * v.size());
    }
    // A vector of any length.
    template <class T> void vec(std::vector<T>& v) {
        u32 n = u32(v.size());
        pod(n);
        if (loading) {
            if (!ok || size_t(n) * sizeof(T) > in_size_ - pos_) { ok = false; return; }
            v.resize(n);
        }
        if (n) raw(v.data(), sizeof(T) * n);
    }
    template <class T> void deq(std::deque<T>& d) {
        std::vector<T> v;
        if (!loading) v.assign(d.begin(), d.end());
        vec(v);
        if (loading && ok) d.assign(v.begin(), v.end());
    }
    void str(std::string& s) {
        std::vector<char> v(s.begin(), s.end());
        vec(v);
        if (loading && ok) s.assign(v.begin(), v.end());
    }

    // Section marker: catches a reader and a writer that walk different layouts.
    void section(u32 tag) {
        u32 t = tag;
        pod(t);
        if (loading && t != tag) ok = false;
    }

private:
    const u8* in_ = nullptr;
    size_t in_size_ = 0;
    size_t pos_ = 0;
};

constexpr u32 fourcc(const char (&s)[5]) {
    return u32(u8(s[0])) | (u32(u8(s[1])) << 8) | (u32(u8(s[2])) << 16) | (u32(u8(s[3])) << 24);
}

}  // namespace thunder
