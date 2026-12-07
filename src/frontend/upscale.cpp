// ThunderMan - pixel-art upscalers
#include "frontend/upscale.h"
#include <algorithm>

namespace thunder {

namespace {

// Neighbour fetch with edge clamping.
struct Grid {
    const u32* p; int w, h, stride;
    u32 at(int x, int y) const {
        x = std::clamp(x, 0, w - 1);
        y = std::clamp(y, 0, h - 1);
        return p[size_t(y) * stride + x];
    }
};

}  // namespace

void scale2x(const u32* src, int w, int h, int src_stride, std::vector<u32>& dst) {
    const Grid g{src, w, h, src_stride};
    const int dw = w * 2;
    dst.resize(size_t(dw) * h * 2);
    for (int y = 0; y < h; y++) {
        u32* o0 = &dst[size_t(y * 2) * dw];
        u32* o1 = o0 + dw;
        for (int x = 0; x < w; x++) {
            const u32 B = g.at(x, y - 1), D = g.at(x - 1, y), E = g.at(x, y), F = g.at(x + 1, y), H = g.at(x, y + 1);
            if (B != H && D != F) {
                o0[x * 2] = D == B ? D : E;
                o0[x * 2 + 1] = B == F ? F : E;
                o1[x * 2] = D == H ? D : E;
                o1[x * 2 + 1] = H == F ? F : E;
            } else {
                o0[x * 2] = o0[x * 2 + 1] = o1[x * 2] = o1[x * 2 + 1] = E;
            }
        }
    }
}

void scale3x(const u32* src, int w, int h, int src_stride, std::vector<u32>& dst) {
    const Grid g{src, w, h, src_stride};
    const int dw = w * 3;
    dst.resize(size_t(dw) * h * 3);
    for (int y = 0; y < h; y++) {
        u32* o0 = &dst[size_t(y * 3) * dw];
        u32* o1 = o0 + dw;
        u32* o2 = o1 + dw;
        for (int x = 0; x < w; x++) {
            const u32 A = g.at(x - 1, y - 1), B = g.at(x, y - 1), C = g.at(x + 1, y - 1);
            const u32 D = g.at(x - 1, y), E = g.at(x, y), F = g.at(x + 1, y);
            const u32 G = g.at(x - 1, y + 1), H = g.at(x, y + 1), I = g.at(x + 1, y + 1);
            u32* r0 = o0 + x * 3;
            u32* r1 = o1 + x * 3;
            u32* r2 = o2 + x * 3;
            if (B != H && D != F) {
                r0[0] = D == B ? D : E;
                r0[1] = (D == B && E != C) || (B == F && E != A) ? B : E;
                r0[2] = B == F ? F : E;
                r1[0] = (D == B && E != G) || (D == H && E != A) ? D : E;
                r1[1] = E;
                r1[2] = (B == F && E != I) || (H == F && E != C) ? F : E;
                r2[0] = D == H ? D : E;
                r2[1] = (D == H && E != I) || (H == F && E != G) ? H : E;
                r2[2] = H == F ? F : E;
            } else {
                r0[0] = r0[1] = r0[2] = r1[0] = r1[1] = r1[2] = r2[0] = r2[1] = r2[2] = E;
            }
        }
    }
}

}  // namespace thunder
