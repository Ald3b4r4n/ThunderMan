// ThunderMan - on-screen touch controls (Android)
//
// A D-pad on the left, the Saturn's six face buttons on the right (X Y Z over
// A B C), L and R above them, Start at the bottom and Menu / fast forward at
// the top. Each finger is tested again every frame, so sliding a thumb from one
// button to the next (or between two, pressing both) works like a real pad.
#include "frontend/touch.h"
#include "core/smpc.h"
#include "imgui.h"
#include <algorithm>
#include <cmath>

namespace thunder {

void TouchControls::layout(float ww, float wh, int size_pct) {
    ww_ = std::max(ww, 1.0f);
    wh_ = std::max(wh, 1.0f);
    const float u = wh_ / 100.0f * std::clamp(size_pct, 50, 160) / 100.0f;  // 1% of the height
    const float m = 4.0f * u;

    dpad_r_ = 17.0f * u;
    dpad_x_ = m + dpad_r_ + 3.0f * u;
    dpad_y_ = wh_ - m - dpad_r_ - 3.0f * u;

    buttons_.clear();
    const float r = 7.5f * u, step = 17.0f * u;
    const float yb = wh_ - m - 9.0f * u, yt = yb - step;
    const float xc = ww_ - m - 9.0f * u;
    buttons_.push_back({kPadButton, PAD_A, "A", xc - 2 * step, yb, 0, r});
    buttons_.push_back({kPadButton, PAD_B, "B", xc - step, yb, 0, r});
    buttons_.push_back({kPadButton, PAD_C, "C", xc, yb, 0, r});
    buttons_.push_back({kPadButton, PAD_X, "X", xc - 2 * step, yt, 0, r});
    buttons_.push_back({kPadButton, PAD_Y, "Y", xc - step, yt, 0, r});
    buttons_.push_back({kPadButton, PAD_Z, "Z", xc, yt, 0, r});
    const float sw = 18.0f * u, sh = 7.5f * u;
    const float shoulder_y = std::min(dpad_y_ - dpad_r_, yt - r) - 9.0f * u;
    buttons_.push_back({kPadButton, PAD_L, "L", m + sw * 0.5f, shoulder_y, sw, sh});
    buttons_.push_back({kPadButton, PAD_R, "R", ww_ - m - sw * 0.5f, shoulder_y, sw, sh});
    buttons_.push_back({kPadButton, PAD_START, "START", ww_ * 0.5f, wh_ - m - sh * 0.5f, sw, sh});
    buttons_.push_back({kMenu, 0, "MENU", ww_ * 0.5f - sw * 0.6f, m + sh * 0.5f, sw, sh});
    buttons_.push_back({kFast, 0, ">>", ww_ * 0.5f + sw * 0.6f, m + sh * 0.5f, sw, sh});
}

bool TouchControls::hit(const Button& b, float x, float y, float grow) const {
    if (b.w <= 0) {
        const float dx = x - b.x, dy = y - b.y, r = b.h * grow;
        return dx * dx + dy * dy <= r * r;
    }
    const float g = b.h * (grow - 1.0f);
    return std::fabs(x - b.x) <= b.w * 0.5f + g && std::fabs(y - b.y) <= b.h * 0.5f + g;
}

u16 TouchControls::dpad_bits(float x, float y) const {
    const float dx = x - dpad_x_, dy = y - dpad_y_;
    const float d = std::sqrt(dx * dx + dy * dy);
    if (d < dpad_r_ * 0.22f) return 0;
    // 8 directions: each axis counts beyond 22.5 degrees from the other one
    const float nx = dx / d, ny = dy / d;
    u16 b = 0;
    if (nx > 0.38f) b |= PAD_RIGHT;
    if (nx < -0.38f) b |= PAD_LEFT;
    if (ny > 0.38f) b |= PAD_DOWN;
    if (ny < -0.38f) b |= PAD_UP;
    return b;
}

void TouchControls::finger(const SDL_TouchFingerEvent& f, Uint32 type, bool active) {
    const float x = f.x * ww_, y = f.y * wh_;
    if (type == SDL_EVENT_FINGER_UP || type == SDL_EVENT_FINGER_CANCELED) {
        fingers_.erase(f.fingerID);
        return;
    }
    if (type == SDL_EVENT_FINGER_DOWN) {
        if (!active) return;
        used = true;
        for (const Button& b : buttons_) {
            if (b.kind == kPadButton || !hit(b, x, y, 1.25f)) continue;
            if (b.kind == kMenu) menu_tap_ = true;
            else fast_tap_ = true;
            return;  // a tap, not a held finger
        }
        const float dx = x - dpad_x_, dy = y - dpad_y_;
        fingers_[f.fingerID] = {x, y, dx * dx + dy * dy <= dpad_r_ * dpad_r_ * 1.8f};
        return;
    }
    auto it = fingers_.find(f.fingerID);  // motion
    if (it != fingers_.end()) { it->second.x = x; it->second.y = y; }
}

u16 TouchControls::buttons() {
    u16 bits = 0;
    for (const auto& [id, fg] : fingers_) {
        if (fg.dpad) { bits |= dpad_bits(fg.x, fg.y); continue; }
        for (const Button& b : buttons_)
            if (b.kind == kPadButton && hit(b, fg.x, fg.y, 1.2f)) bits |= b.bit;
    }
    held_ = bits;
    return bits;
}

bool TouchControls::take_menu() { const bool t = menu_tap_; menu_tap_ = false; return t; }
bool TouchControls::take_fast() { const bool t = fast_tap_; fast_tap_ = false; return t; }

void TouchControls::draw(ImDrawList* dl, ImFont* font, int opacity_pct, bool fast) const {
    const float a = std::clamp(opacity_pct, 10, 100) / 100.0f;
    auto col = [&](int r, int g, int b, float alpha) { return IM_COL32(r, g, b, int(std::clamp(alpha * a, 0.0f, 1.0f) * 255)); };
    const float line = std::max(2.0f, wh_ / 400.0f);

    // D-pad: a ring with four arrows; the pressed directions light up
    dl->AddCircleFilled(ImVec2(dpad_x_, dpad_y_), dpad_r_, col(20, 24, 44, 0.45f), 48);
    dl->AddCircle(ImVec2(dpad_x_, dpad_y_), dpad_r_, col(255, 255, 255, 0.55f), 48, line);
    const struct { u16 bit; float dx, dy; } dirs[] = {{PAD_UP, 0, -1}, {PAD_DOWN, 0, 1}, {PAD_LEFT, -1, 0}, {PAD_RIGHT, 1, 0}};
    for (const auto& d : dirs) {
        const bool on = held_ & d.bit;
        const float c = dpad_r_ * 0.62f, s = dpad_r_ * 0.2f;
        const ImVec2 tip(dpad_x_ + d.dx * (c + s), dpad_y_ + d.dy * (c + s));
        const ImVec2 b1(dpad_x_ + d.dx * (c - s) - d.dy * s * 1.2f, dpad_y_ + d.dy * (c - s) + d.dx * s * 1.2f);
        const ImVec2 b2(dpad_x_ + d.dx * (c - s) + d.dy * s * 1.2f, dpad_y_ + d.dy * (c - s) - d.dx * s * 1.2f);
        dl->AddTriangleFilled(tip, b1, b2, on ? col(255, 214, 64, 1.0f) : col(255, 255, 255, 0.6f));
    }

    for (const Button& b : buttons_) {
        const bool on = (b.kind == kPadButton && (held_ & b.bit)) || (b.kind == kFast && fast);
        const ImU32 fill = on ? col(255, 214, 64, 0.75f) : col(20, 24, 44, 0.45f);
        const ImU32 edge = on ? col(255, 230, 140, 1.0f) : col(255, 255, 255, 0.55f);
        const ImU32 text = on ? col(30, 24, 8, 1.0f) : col(255, 255, 255, 0.85f);
        float fs;
        if (b.w <= 0) {
            dl->AddCircleFilled(ImVec2(b.x, b.y), b.h, fill, 40);
            dl->AddCircle(ImVec2(b.x, b.y), b.h, edge, 40, line);
            fs = b.h * 1.1f;
        } else {
            const ImVec2 p0(b.x - b.w * 0.5f, b.y - b.h * 0.5f), p1(b.x + b.w * 0.5f, b.y + b.h * 0.5f);
            dl->AddRectFilled(p0, p1, fill, b.h * 0.5f);
            dl->AddRect(p0, p1, edge, b.h * 0.5f, line);
            fs = b.h * 0.55f;
        }
        const ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, b.label);
        dl->AddText(font, fs, ImVec2(b.x - ts.x * 0.5f, b.y - ts.y * 0.5f), text, b.label);
    }
}

}  // namespace thunder
