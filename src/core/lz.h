// ThunderMan - a small LZ77 codec for save state files
//
// Byte-oriented, in the manner of LZ4: each sequence is a token (literal count in
// the high nibble, match length - 4 in the low one, 15 = more length bytes follow),
// the literals, then a 16-bit little-endian match offset. The last sequence has
// literals only. A Saturn state is about 5 MB, half of it zeros; this keeps it to
// a fraction of that and decodes in a few milliseconds.
#pragma once
#include "core/common.h"
#include <vector>

namespace thunder::lz {

std::vector<u8> compress(const u8* src, size_t n);
// Decodes exactly `out_size` bytes into `out`. False if the data is damaged.
bool decompress(const u8* src, size_t n, u8* out, size_t out_size);

}  // namespace thunder::lz
