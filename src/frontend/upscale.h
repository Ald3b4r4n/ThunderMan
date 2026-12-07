// ThunderMan - pixel-art upscalers (Scale2x / Scale3x, after Andrea Mazzoleni's
// AdvanceMAME rules). They run on the CPU on the 320x224 frame, which is cheap,
// and need no GPU shaders, so they work the same on every renderer.
#pragma once
#include "core/common.h"
#include <vector>

namespace thunder {

// src: w x h pixels, row stride src_stride (in pixels). dst is resized to (w*2) x (h*2).
void scale2x(const u32* src, int w, int h, int src_stride, std::vector<u32>& dst);
// dst is resized to (w*3) x (h*3).
void scale3x(const u32* src, int w, int h, int src_stride, std::vector<u32>& dst);

}  // namespace thunder
