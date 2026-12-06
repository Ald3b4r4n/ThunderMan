// ThunderMan - common types and helpers
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdarg>

#if defined(_MSC_VER)
#include <stdlib.h>
#define TM_BSWAP16(x) _byteswap_ushort(x)
#define TM_BSWAP32(x) _byteswap_ulong(x)
#define TM_FORCEINLINE __forceinline
#else
#define TM_BSWAP16(x) __builtin_bswap16(x)
#define TM_BSWAP32(x) __builtin_bswap32(x)
#define TM_FORCEINLINE inline __attribute__((always_inline))
#endif

namespace thunder {

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;
using s8 = int8_t;
using s16 = int16_t;
using s32 = int32_t;
using s64 = int64_t;

// Guest memory is stored big-endian, exactly as the Saturn sees it.
TM_FORCEINLINE u16 load_be16(const u8* p) { u16 v; std::memcpy(&v, p, 2); return TM_BSWAP16(v); }
TM_FORCEINLINE u32 load_be32(const u8* p) { u32 v; std::memcpy(&v, p, 4); return TM_BSWAP32(v); }
TM_FORCEINLINE void store_be16(u8* p, u16 v) { v = TM_BSWAP16(v); std::memcpy(p, &v, 2); }
TM_FORCEINLINE void store_be32(u8* p, u32 v) { v = TM_BSWAP32(v); std::memcpy(p, &v, 4); }

enum class LogCat : int { Core, Sh2, Bus, Scu, Smpc, Cd, Vdp1, Vdp2, Scsp, Hle, Count };

void log_set_enabled(LogCat c, bool on);
bool log_enabled(LogCat c);
void log_msg(LogCat c, const char* fmt, ...);

#define TM_LOG(cat, ...) do { if (::thunder::log_enabled(::thunder::LogCat::cat)) ::thunder::log_msg(::thunder::LogCat::cat, __VA_ARGS__); } while (0)

}  // namespace thunder
