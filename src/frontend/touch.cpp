// ThunderMan - on-screen touch controls (Android)
//
// Input: every finger belongs to the control it first touched (the D-pad, the
// action buttons or one of the L / R / START pills) until it is lifted, and its
// position is tested again each frame. So a thumb rolls around the D-pad through
// all eight directions, or slides from one action button to the next, without
// leaving the screen; any number of fingers count at once.
//
// Floating D-pad (the default): a thumb put down anywhere in the left part of the
// screen becomes the D-pad's centre, the way phone games do it, and a thumb that
// slides further than the pad's edge drags the pad along. Lifted, the pad goes
// back to its place (dimmed), which shows where it is.
//
// Look: dark glass bases with a violet-to-blue lit rim, a bevelled cross, and
// round, individually coloured action buttons with a glossy top. Everything is
// drawn with ImGui shapes, sized from the layout, so it stays sharp at any size.
#include "frontend/touch.h"
#include "core/smpc.h"
#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace thunder {

namespace {

constexpr float kPi = 3.14159265358979f;

// Action buttons: two rows like the Saturn pad, X Y Z on top and A B C below.
const u16 kActionBits[6] = {PAD_X, PAD_Y, PAD_Z, PAD_A, PAD_B, PAD_C};
const char* const kActionLabels[6] = {"X", "Y", "Z", "A", "B", "C"};
const int kActionColors[6][3] = {
    {44, 116, 236},  // X blue
    {104, 72, 236},  // Y purple
    {156, 74, 222},  // Z violet
    {44, 176, 84},   // A green
    {244, 186, 34},  // B yellow
    {226, 46, 64},   // C red
};

int bit_index(u16 bit) {
    for (int i = 0; i < 16; i++)
        if (bit == (1u << i)) return i;
    return 0;
}

struct Paint {
    ImDrawList* dl;
    float op;    // overall opacity
    float glow;  // rim light strength

    ImU32 c(int r, int g, int b, float a) const {
        return IM_COL32(std::clamp(r, 0, 255), std::clamp(g, 0, 255), std::clamp(b, 0, 255), int(std::clamp(a * op, 0.0f, 1.0f) * 255));
    }

    // Violet / blue lit rim: a soft halo, then a crisp line (blue on top, violet below).
    void rim_circle(float x, float y, float r, float strength = 1.0f) const {
        const float t = std::max(1.0f, r * 0.028f);
        for (int i = 1; i <= 4; i++)
            dl->AddCircle(ImVec2(x, y), r + t * 1.1f * i, c(140, 96, 255, 0.16f * glow * strength / i), 64, t * 1.4f);
        dl->PathArcTo(ImVec2(x, y), r, kPi, 2 * kPi, 48);
        dl->PathStroke(c(112, 150, 255, 0.85f * strength), t);
        dl->PathArcTo(ImVec2(x, y), r, 0, kPi, 48);
        dl->PathStroke(c(156, 98, 255, 0.85f * strength), t);
    }
    void rim_pill(ImVec2 a, ImVec2 b, float round, float strength = 1.0f) const {
        const float t = std::max(1.0f, (b.y - a.y) * 0.06f);
        for (int i = 1; i <= 3; i++) {
            const float g = t * 1.2f * i;
            dl->AddRect(ImVec2(a.x - g, a.y - g), ImVec2(b.x + g, b.y + g), c(140, 96, 255, 0.15f * glow * strength / i), round + g, t * 1.4f);
        }
        dl->AddRect(a, b, c(130, 128, 255, 0.85f * strength), round, t);
    }
    // Dark glass disc: drop shadow, translucent body, faint sheen on top.
    void glass_circle(float x, float y, float r) const {
        dl->AddCircleFilled(ImVec2(x, y + r * 0.04f), r * 1.02f, c(0, 0, 0, 0.35f), 64);
        dl->AddCircleFilled(ImVec2(x, y), r, c(16, 15, 34, 0.80f), 64);
        dl->AddCircleFilled(ImVec2(x, y), r * 0.9f, c(24, 22, 48, 0.55f), 64);
        dl->AddEllipseFilled(ImVec2(x, y - r * 0.42f), ImVec2(r * 0.72f, r * 0.42f), c(255, 255, 255, 0.045f), 0.0f, 48);
    }
    void glass_pill(ImVec2 a, ImVec2 b, float press) const {
        const float h = b.y - a.y, round = h * 0.5f;
        dl->AddRectFilled(ImVec2(a.x, a.y + h * 0.06f), ImVec2(b.x, b.y + h * 0.06f), c(0, 0, 0, 0.35f), round);
        dl->AddRectFilled(a, b, c(18, 17, 38, 0.82f), round);
        dl->AddRectFilled(ImVec2(a.x + h * 0.12f, a.y + h * 0.08f), ImVec2(b.x - h * 0.12f, a.y + h * 0.5f), c(255, 255, 255, 0.05f),
                          round * 0.8f, ImDrawFlags_RoundCornersTop);
        if (press > 0.01f) dl->AddRectFilled(a, b, c(140, 96, 255, 0.45f * press), round);
    }
};

}  // namespace

// ---------------------------------------------------------------- layout

void TouchHud::anchor(int e, float& x, float& y) {
    x += off_[e][0] * wh_;
    y += off_[e][1] * wh_;
    // Never off the screen, whatever the editor did
    x = std::clamp(x, 0.0f, ww_);
    y = std::clamp(y, 0.0f, wh_);
}

void TouchHud::layout(const SDL_FRect& win, const SDL_FRect& safe, float aspect, const Config& c) {
    if (!editing_)
        for (int e = 0; e < TE_COUNT; e++) { off_[e][0] = c.touch_off[e][0]; off_[e][1] = c.touch_off[e][1]; }
    ww_ = std::max(win.w, 1.0f);
    wh_ = std::max(win.h, 1.0f);
    const float W = ww_, H = wh_;
    // Display cutouts and rounded corners: keep the controls inside the safe area
    const float sl = std::clamp(safe.x - win.x, 0.0f, W * 0.2f);
    const float sr = std::clamp(win.x + win.w - (safe.x + safe.w), 0.0f, W * 0.2f);
    const float st = std::clamp(safe.y - win.y, 0.0f, H * 0.2f);
    const float sb = std::clamp(win.y + win.h - (safe.y + safe.h), 0.0f, H * 0.2f);

    const float k = std::clamp(c.touch_size, 60, 140) / 100.0f;
    // Each group's own size, on top of the overall one
    const float kd = std::clamp(c.touch_size_dpad, 60, 160) / 100.0f;
    const float ka = std::clamp(c.touch_size_actions, 60, 160) / 100.0f;
    const float ks = std::clamp(c.touch_size_small, 60, 160) / 100.0f;
    const float m = H * 0.035f;                          // margin
    const float D = std::min(H * 0.40f * k, H * 0.50f);  // D-pad and action ring diameter
    const float Rd = std::min(D * kd, H * 0.62f) * 0.5f, Ra = std::min(D * ka, H * 0.62f) * 0.5f;
    const float Rmax = std::max(Rd, Ra);
    const float pw = D * 0.52f * ks, ph = std::max(D * 0.17f, H * 0.06f) * ks;  // L / R / START pills
    const float strip = ph + H * 0.045f;                 // band under the picture for START
    const float ru = H * 0.042f * std::min(k, 1.2f) * ks;  // round utility buttons

    // The picture takes the biggest rectangle of its aspect ratio between the two
    // clusters and above the START strip.
    const float x0 = sl + m + Rd * 2 + m, x1 = W - (sr + m + Ra * 2 + m);
    const float y0 = st, y1 = H - sb - strip;
    float gw = std::max(x1 - x0, 1.0f), gh = std::max(y1 - y0, 1.0f);
    if (aspect > 0) {
        if (gw / gh > aspect) gw = gh * aspect;
        else gh = gw / aspect;
    }
    split_ = c.touch_mode == TOUCH_SPLIT && gh >= H * 0.55f;
    float dx, rx;
    if (split_) {
        picture_ = {(x0 + x1 - gw) * 0.5f, y0 + (y1 - y0 - gh) * 0.5f, gw, gh};
        // Clusters in the middle of the side bands
        dx = std::max((sl + picture_.x) * 0.5f, sl + m + Rd);
        rx = std::min((picture_.x + picture_.w + W - sr) * 0.5f, W - sr - m - Ra);
    } else {
        picture_ = {win.x, win.y, W, H};
        dx = sl + m + Rd + H * 0.02f;
        rx = W - sr - m - Ra - H * 0.02f;
    }
    const float ph_room = st + H * 0.16f + ph + Rmax;
    float cy = H * 0.60f + H * std::clamp(c.touch_vpos, -20, 20) / 100.0f;
    cy = std::clamp(cy, std::min(ph_room, H * 0.5f), std::max(H - sb - m * 0.6f - Rmax, H * 0.5f));

    // Clusters
    float x = dx, y = cy;
    anchor(TE_DPAD, x, y);
    dpad_ = {x, y, Rd};
    x = rx; y = cy;
    anchor(TE_ACTIONS, x, y);
    ring_ = {x, y, Ra};
    // Two rows on a glass base as wide as the D-pad; the bottom row (A B C, jump
    // and punch) a little bigger and set off to the right, as on the Saturn pad.
    {
        const float br = Ra * 0.29f, gap = Ra * 0.62f, row = Ra * 0.34f, skew = Ra * 0.05f;
        for (int i = 0; i < 3; i++) {
            act_[i] = {ring_.x + (i - 1) * gap - skew, ring_.y - row, br * 0.92f};
            act_[i + 3] = {ring_.x + (i - 1) * gap + skew, ring_.y + row, br};
        }
        act_w_ = 2 * gap + 2 * br + 2 * skew + Ra * 0.2f;
        act_h_ = 2 * row + 2 * br + Ra * 0.2f;
    }

    // Shoulders above the clusters, START under the picture
    x = dx; y = cy - (Rd + H * 0.07f + ph * 0.5f);
    anchor(TE_L, x, y);
    l_ = {x, y, pw, ph};
    x = rx; y = cy - (act_h_ * 0.5f + H * 0.07f + ph * 0.5f);
    anchor(TE_R, x, y);
    r_ = {x, y, pw, ph};
    x = split_ ? picture_.x + picture_.w * 0.5f : W * 0.5f;
    y = H - sb - strip * 0.5f;
    anchor(TE_START, x, y);
    start_ = {x, y, pw, ph};

    // Corners: Menu top left; display mode and fast forward top right
    const float top = st + m * 0.55f + ru;
    top_row_bottom_ = top + ru * 1.9f;  // with the labels under the buttons
    x = std::max(sl + m * 0.6f + ru, dx - Rd + ru); y = top;
    anchor(TE_MENU, x, y);
    menu_ = {x, y, ru};
    const float fx = std::min(W - sr - m * 0.6f - ru, rx + Ra - ru);
    x = fx; y = top;
    anchor(TE_FAST, x, y);
    fast_ = {x, y, ru};
    x = fx - ru * 2.7f; y = top;
    anchor(TE_DISPLAY, x, y);
    display_ = {x, y, ru};
    // Quick save and quick load, to the right of Menu
    quick_ = c.touch_quick_states;
    const float mx = std::max(sl + m * 0.6f + ru, dx - Rd + ru);
    x = mx + ru * 2.7f; y = top;
    anchor(TE_SAVE, x, y);
    save_ = {x, y, ru};
    x = mx + ru * 5.4f; y = top;
    anchor(TE_LOAD, x, y);
    load_ = {x, y, ru};
    // Level map, after them
    map_on_ = c.touch_map;
    x = mx + ru * (quick_ ? 8.1f : 2.7f); y = top;
    anchor(TE_MAP, x, y);
    map_ = {x, y, ru};
    // Rewind (hold), left of the display button
    rewind_on_ = c.touch_rewind && c.rewind;
    x = fx - ru * 5.4f; y = top;
    anchor(TE_REWIND, x, y);
    rewind_ = {x, y, ru};

    // Where a thumb brings the floating D-pad: the left part of the screen, under
    // the row of small buttons (those, L and START are tested first).
    float_dpad_ = c.touch_float_dpad;
    const float zy = std::min(top_row_bottom_, H * 0.3f);
    dpad_zone_ = {0, zy, std::max(W * 0.45f, dpad_.x + Rd * 1.2f), H - zy};
}

// ---------------------------------------------------------------- input

bool TouchHud::in_pill(const Pill& p, float x, float y, float grow) const {
    const float g = p.h * (grow - 1.0f);
    return std::fabs(x - p.x) <= p.w * 0.5f + g && std::fabs(y - p.y) <= p.h * 0.5f + g;
}

bool TouchHud::in_circle(const Circle& c, float x, float y, float grow) const {
    const float dx = x - c.x, dy = y - c.y, r = c.r * grow;
    return dx * dx + dy * dy <= r * r;
}

u16 TouchHud::dpad_bits(float cx, float cy, float x, float y, u16 prev) const {
    const float dx = x - cx, dy = y - cy, d2 = dx * dx + dy * dy, r = dpad_.r;
    // A small dead centre, smaller still once a direction is held
    const float dead = prev ? 0.07f : 0.11f;
    if (d2 < r * r * dead * dead) return 0;
    // Eight sectors, starting at "right" and going clockwise (y points down). The
    // four straight directions get 56 degrees and the diagonals 34, so that
    // running left or right does not slip into crouching or looking up.
    static const u16 kDirs[8] = {PAD_RIGHT, PAD_RIGHT | PAD_DOWN, PAD_DOWN, PAD_DOWN | PAD_LEFT,
                                 PAD_LEFT,  PAD_LEFT | PAD_UP,    PAD_UP,   PAD_UP | PAD_RIGHT};
    constexpr float kStraight = 28.0f, kDiagonal = 17.0f, kKeep = 9.0f;  // half widths, degrees
    float a = std::atan2(dy, dx) * (180.0f / kPi);  // -180..180
    if (a < 0) a += 360.0f;
    auto off = [&](int i) {  // degrees from sector i's middle
        const float o = std::fabs(a - float(i) * 45.0f);
        return std::min(o, 360.0f - o);
    };
    for (int i = 0; i < 8; i++)
        if (kDirs[i] == prev && off(i) <= (i % 2 ? kDiagonal : kStraight) + kKeep) return prev;
    for (int i = 0; i < 8; i++)
        if (off(i) <= (i % 2 ? kDiagonal : kStraight)) return kDirs[i];
    return kDirs[0];  // not reached: the sectors cover the circle
}

int TouchHud::action_at(float x, float y) const {
    // The nearest button, so that a thumb between two of them still presses one
    // and slides from one to the next; nothing once it has left the group.
    int best = -1;
    float best_d2 = 0;
    for (int i = 0; i < 6; i++) {
        const float dx = x - act_[i].x, dy = y - act_[i].y, d2 = dx * dx + dy * dy;
        if (best < 0 || d2 < best_d2) { best = i; best_d2 = d2; }
    }
    const float reach = act_[3].r * 2.2f;
    return best_d2 <= reach * reach ? best : -1;
}

bool TouchHud::in_dpad_zone(float x, float y) const {
    return x >= dpad_zone_.x && x < dpad_zone_.x + dpad_zone_.w && y >= dpad_zone_.y && y < dpad_zone_.y + dpad_zone_.h;
}

const TouchHud::Finger* TouchHud::dpad_finger() const {
    for (const auto& [id, fg] : fingers_)
        if (fg.owner == kDpad) return &fg;
    return nullptr;
}

void TouchHud::finger(const SDL_TouchFingerEvent& f, Uint32 type, bool active) {
    const float x = f.x * ww_, y = f.y * wh_;
    if (type == SDL_EVENT_FINGER_UP || type == SDL_EVENT_FINGER_CANCELED) {
        // MAP: a short press opens the map, a long one (handled while drawing) toggles the minimap
        auto it = fingers_.find(f.fingerID);
        if (it != fingers_.end() && it->second.owner == kMap && !map_hold_done_ && type == SDL_EVENT_FINGER_UP) map_tap_ = true;
        // LOAD: a short press loads the slot, a long one goes back to the map's start
        if (it != fingers_.end() && it->second.owner == kLoad && !load_hold_done_ && type == SDL_EVENT_FINGER_UP) load_tap_ = true;
        fingers_.erase(f.fingerID);
        return;
    }
    if (type == SDL_EVENT_FINGER_MOTION) {
        auto it = fingers_.find(f.fingerID);
        if (it != fingers_.end()) {
            Finger& fg = it->second;
            fg.x = x;
            fg.y = y;
            if (fg.owner == kDpad && float_dpad_) {
                // Past the pad's edge the pad follows the thumb
                const float dx = x - fg.ox, dy = y - fg.oy, d = std::sqrt(dx * dx + dy * dy), R = dpad_.r;
                if (d > R) {
                    fg.ox = x - dx / d * R;
                    fg.oy = y - dy / d * R;
                }
            }
        }
        return;
    }
    if (!active) return;  // a new touch while the controls are not on screen
    used = true;
    if (rewind_on_ && in_circle(rewind_, x, y, 1.35f)) {  // held, not tapped
        fingers_[f.fingerID] = {x, y, kRewind};
        haptic_ = true;
        return;
    }
    if (map_on_ && in_circle(map_, x, y, 1.35f)) {  // tap or hold, decided on release
        fingers_[f.fingerID] = {x, y, kMap};
        map_hold_ = 0;
        map_hold_done_ = false;
        haptic_ = true;
        anim_tap_[5] = 1.0f;
        return;
    }
    if (quick_ && in_circle(load_, x, y, 1.35f)) {  // tap or hold, decided on release
        fingers_[f.fingerID] = {x, y, kLoad};
        load_hold_ = 0;
        load_hold_done_ = false;
        haptic_ = true;
        anim_tap_[4] = 1.0f;
        return;
    }
    // Taps
    bool* const taps[6] = {&menu_tap_, &display_tap_, &fast_tap_, &save_tap_, &load_tap_, &map_tap_};
    const Circle* const tc[6] = {&menu_, &display_, &fast_, &save_, &load_, &map_};
    const bool shown[6] = {true, true, true, quick_, false, false};  // LOAD and MAP are handled above
    for (int i = 0; i < 6; i++)
        if (shown[i] && in_circle(*tc[i], x, y, 1.35f)) {
            *taps[i] = true;
            haptic_ = true;
            anim_tap_[i] = 1.0f;
            return;
        }
    Owner o = kNone;
    float ox = dpad_.x, oy = dpad_.y;
    if (in_pill(l_, x, y, 1.3f) || in_pill(r_, x, y, 1.3f) || in_pill(start_, x, y, 1.3f)) {
        o = kPills;
    } else if (action_at(x, y) >= 0 ||
               (std::fabs(x - ring_.x) <= act_w_ * 0.6f && std::fabs(y - ring_.y) <= act_h_ * 0.6f)) {
        o = kActions;
    } else if (float_dpad_) {
        if (!dpad_finger() && (in_dpad_zone(x, y) || in_circle(dpad_, x, y, 1.25f))) {
            o = kDpad;
            // The pad is centred under the thumb, kept whole on the screen
            const float R = dpad_.r;
            ox = std::clamp(x, R * 0.8f, std::max(R * 0.8f, ww_ - R * 0.8f));
            oy = std::clamp(y, R * 0.8f, std::max(R * 0.8f, wh_ - R * 0.8f));
        }
    } else if (!dpad_finger() && in_circle(dpad_, x, y, 1.8f)) {
        o = kDpad;  // fixed: a thumb anywhere around it steers it, from its centre
    }
    if (o != kNone) fingers_[f.fingerID] = {x, y, o, ox, oy};
}

constexpr float kConfirmTime = 1.1f;

void TouchHud::confirm(bool save, bool ok) {
    confirm_[save ? 0 : 1] = kConfirmTime;
    confirm_ok_[save ? 0 : 1] = ok;
}

bool TouchHud::rewind_held() const {
    for (const auto& [id, fg] : fingers_)
        if (fg.owner == kRewind) return true;
    return false;
}

void TouchHud::clear() {
    fingers_.clear();
    held_ = prev_held_ = 0;
}

u16 TouchHud::buttons() {
    u16 bits = 0;
    for (auto& [id, fg] : fingers_) {
        switch (fg.owner) {
        case kDpad:
            fg.dir = dpad_bits(fg.ox, fg.oy, fg.x, fg.y, fg.dir);
            bits |= fg.dir;
            break;
        case kActions:
            if (const int a = action_at(fg.x, fg.y); a >= 0) bits |= kActionBits[a];
            break;
        case kPills:
            if (in_pill(l_, fg.x, fg.y, 1.3f)) bits |= PAD_L;
            if (in_pill(r_, fg.x, fg.y, 1.3f)) bits |= PAD_R;
            if (in_pill(start_, fg.x, fg.y, 1.3f)) bits |= PAD_START;
            break;
        default: break;
        }
    }
    if (bits & ~prev_held_) haptic_ = true;  // a new button or direction
    prev_held_ = bits;
    held_ = bits;
    return bits;
}

// ---------------------------------------------------------------- layout editor

int TouchHud::element_at(float x, float y) const {
    if (in_circle(menu_, x, y, 1.3f)) return TE_MENU;
    if (in_circle(display_, x, y, 1.3f)) return TE_DISPLAY;
    if (in_circle(fast_, x, y, 1.3f)) return TE_FAST;
    if (quick_ && in_circle(save_, x, y, 1.3f)) return TE_SAVE;
    if (quick_ && in_circle(load_, x, y, 1.3f)) return TE_LOAD;
    if (rewind_on_ && in_circle(rewind_, x, y, 1.3f)) return TE_REWIND;
    if (map_on_ && in_circle(map_, x, y, 1.3f)) return TE_MAP;
    if (in_pill(l_, x, y, 1.3f)) return TE_L;
    if (in_pill(r_, x, y, 1.3f)) return TE_R;
    if (in_pill(start_, x, y, 1.3f)) return TE_START;
    if (in_circle(dpad_, x, y, 1.1f)) return TE_DPAD;
    if (std::fabs(x - ring_.x) <= act_w_ * 0.55f && std::fabs(y - ring_.y) <= act_h_ * 0.55f) return TE_ACTIONS;
    return -1;
}

void TouchHud::edit_begin(const Config& c) {
    for (int e = 0; e < TE_COUNT; e++) { off_[e][0] = c.touch_off[e][0]; off_[e][1] = c.touch_off[e][1]; }
    editing_ = true;
    drag_ = -1;
    clear();
}

void TouchHud::edit_reset() {
    for (auto& o : off_) o[0] = o[1] = 0.0f;
}

bool TouchHud::edit_finger(const SDL_TouchFingerEvent& f, Uint32 type) {
    const float x = f.x * ww_, y = f.y * wh_;
    if (type == SDL_EVENT_FINGER_DOWN) {
        if (drag_ >= 0) return true;  // one control at a time; ignore the extra finger
        drag_ = element_at(x, y);
        if (drag_ < 0) return false;
        drag_finger_ = f.fingerID;
    } else if (drag_ >= 0 && f.fingerID == drag_finger_) {
        if (type == SDL_EVENT_FINGER_MOTION) {
            off_[drag_][0] = std::clamp(off_[drag_][0] + (x - drag_x_) / wh_, -3.0f, 3.0f);
            off_[drag_][1] = std::clamp(off_[drag_][1] + (y - drag_y_) / wh_, -1.0f, 1.0f);
        } else {
            drag_ = -1;
        }
    } else {
        return false;
    }
    drag_x_ = x;
    drag_y_ = y;
    return true;
}

void TouchHud::edit_mouse(float x, float y, bool down) {
    SDL_TouchFingerEvent f{};
    f.fingerID = SDL_FingerID(0x7FFFFFF0);
    f.x = x / ww_;
    f.y = y / wh_;
    const bool dragging = drag_ >= 0 && drag_finger_ == f.fingerID;
    if (down && !dragging) (void)edit_finger(f, SDL_EVENT_FINGER_DOWN);
    else if (down) (void)edit_finger(f, SDL_EVENT_FINGER_MOTION);
    else if (dragging) (void)edit_finger(f, SDL_EVENT_FINGER_UP);
}

// ---------------------------------------------------------------- drawing

void TouchHud::draw(ImDrawList* dl, ImFont* font, const Config& c, bool fast, float dt) {
    const Paint p{dl, std::clamp(c.touch_opacity, 20, 100) / 100.0f, std::clamp(c.touch_glow, 0, 100) / 100.0f * 1.6f};
    const float k = std::min(1.0f, dt * 28.0f);  // press animation speed
    for (int i = 0; i < 16; i++) {
        const float target = ((held_ >> i) & 1) ? 1.0f : 0.0f;
        anim_[i] += (target - anim_[i]) * k;
    }
    for (float& t : anim_tap_) t = std::max(0.0f, t - dt * 5.0f);
    // MAP held: after half a second the minimap is switched on or off
    constexpr float kMapHold = 0.5f;
    bool map_held = false;
    for (const auto& [id, fg] : fingers_)
        if (fg.owner == kMap) map_held = true;
    // LOAD held: after 0.6 s, back to the start of the map
    constexpr float kLoadHold = 0.6f;
    bool load_held = false;
    for (const auto& [id, fg] : fingers_)
        if (fg.owner == kLoad) load_held = true;
    if (load_held && !load_hold_done_) {
        load_hold_ += dt;
        if (load_hold_ >= kLoadHold) {
            load_hold_done_ = true;
            restart_tap_ = true;
            haptic_ = true;
            anim_tap_[4] = 1.0f;
        }
    }
    if (map_held && !map_hold_done_) {
        map_hold_ += dt;
        if (map_hold_ >= kMapHold) {
            map_hold_done_ = true;
            minimap_tap_ = true;
            haptic_ = true;
            anim_tap_[5] = 1.0f;
        }
    }
    auto anim = [&](u16 bit) { return anim_[bit_index(bit)]; };
    auto text = [&](const char* s, float x, float y, float size, ImU32 col) {
        const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, s);
        dl->AddText(font, size, ImVec2(x - ts.x * 0.5f + size * 0.04f, y - ts.y * 0.5f + size * 0.06f), p.c(0, 0, 0, 0.45f), s);
        dl->AddText(font, size, ImVec2(x - ts.x * 0.5f, y - ts.y * 0.5f), col, s);
    };

    // ---- D-pad: glass base, bevelled cross with rounded ends, arrows. A floating
    // pad is drawn under the thumb, or dimmed in its place while not touched.
    {
        const Finger* df = dpad_finger();
        const float x = df ? df->ox : dpad_.x, y = df ? df->oy : dpad_.y, R = dpad_.r;
        const Paint p{dl, (float_dpad_ && !df && !editing_ ? 0.55f : 1.0f) * std::clamp(c.touch_opacity, 20, 100) / 100.0f,
                      std::clamp(c.touch_glow, 0, 100) / 100.0f * 1.6f};
        p.glass_circle(x, y, R);
        p.rim_circle(x, y, R);
        const float aw = R * 0.58f, al = R * 1.66f, round = aw * 0.32f, e = R * 0.03f;
        const ImVec2 hv0(x - al * 0.5f, y - aw * 0.5f), hv1(x + al * 0.5f, y + aw * 0.5f);  // horizontal arm
        const ImVec2 vv0(x - aw * 0.5f, y - al * 0.5f), vv1(x + aw * 0.5f, y + al * 0.5f);  // vertical arm
        auto arms = [&](float grow, float dy, ImU32 col) {
            dl->AddRectFilled(ImVec2(hv0.x - grow, hv0.y - grow + dy), ImVec2(hv1.x + grow, hv1.y + grow + dy), col, round + grow);
            dl->AddRectFilled(ImVec2(vv0.x - grow, vv0.y - grow + dy), ImVec2(vv1.x + grow, vv1.y + grow + dy), col, round + grow);
        };
        arms(e, R * 0.05f, p.c(0, 0, 0, 0.5f));                // shadow
        arms(e, 0, p.c(14, 14, 24, 0.95f));                    // outline
        arms(0, 0, p.c(44, 46, 64, 0.96f));                    // body
        arms(-aw * 0.12f, -R * 0.02f, p.c(58, 60, 82, 0.9f));  // raised top face
        // Pressed arms light up from the centre outwards
        const struct { u16 bit; float dx, dy; } dirs[4] = {{PAD_UP, 0, -1}, {PAD_DOWN, 0, 1}, {PAD_LEFT, -1, 0}, {PAD_RIGHT, 1, 0}};
        for (const auto& d : dirs) {
            const float a = anim(d.bit);
            if (a < 0.01f) continue;
            const float hx = d.dx != 0 ? al * 0.25f : aw * 0.5f, hy = d.dy != 0 ? al * 0.25f : aw * 0.5f;
            const float cx = x + d.dx * al * 0.25f, cyy = y + d.dy * al * 0.25f;
            dl->AddRectFilled(ImVec2(cx - hx, cyy - hy), ImVec2(cx + hx, cyy + hy), p.c(140, 100, 255, 0.55f * a), round);
            for (int i = 1; i <= 3; i++)
                dl->AddRect(ImVec2(cx - hx - i * e, cyy - hy - i * e), ImVec2(cx + hx + i * e, cyy + hy + i * e),
                            p.c(150, 110, 255, 0.18f * a * p.glow / i), round + i * e, e * 1.5f);
        }
        // Centre dimple
        dl->AddCircleFilled(ImVec2(x, y), aw * 0.36f, p.c(30, 31, 46, 0.95f), 32);
        dl->AddCircle(ImVec2(x, y), aw * 0.36f, p.c(12, 12, 22, 0.9f), 32, e);
        // Arrows
        for (const auto& d : dirs) {
            const float a = anim(d.bit);
            const float c0 = R * 0.62f, s = R * 0.13f;
            const ImVec2 tip(x + d.dx * (c0 + s), y + d.dy * (c0 + s));
            const ImVec2 b1(x + d.dx * (c0 - s * 0.6f) - d.dy * s * 1.15f, y + d.dy * (c0 - s * 0.6f) + d.dx * s * 1.15f);
            const ImVec2 b2(x + d.dx * (c0 - s * 0.6f) + d.dy * s * 1.15f, y + d.dy * (c0 - s * 0.6f) - d.dx * s * 1.15f);
            dl->AddTriangleFilled(tip, b1, b2, p.c(int(235 - 40 * a), int(238 - 60 * a), 255, 0.92f));
        }
    }

    // ---- Action buttons: a glass base with two rows of six coloured buttons
    {
        const ImVec2 a(ring_.x - act_w_ * 0.5f, ring_.y - act_h_ * 0.5f), b(ring_.x + act_w_ * 0.5f, ring_.y + act_h_ * 0.5f);
        const float round = act_h_ * 0.32f, t = std::max(1.0f, ring_.r * 0.028f);
        dl->AddRectFilled(ImVec2(a.x, a.y + act_h_ * 0.03f), ImVec2(b.x, b.y + act_h_ * 0.03f), p.c(0, 0, 0, 0.35f), round);
        dl->AddRectFilled(a, b, p.c(16, 15, 34, 0.80f), round);
        dl->AddRectFilled(ImVec2(a.x + t * 3, a.y + t * 3), ImVec2(b.x - t * 3, ring_.y), p.c(255, 255, 255, 0.04f), round * 0.8f,
                          ImDrawFlags_RoundCornersTop);
        for (int i = 1; i <= 4; i++)
            dl->AddRect(ImVec2(a.x - t * 1.1f * i, a.y - t * 1.1f * i), ImVec2(b.x + t * 1.1f * i, b.y + t * 1.1f * i),
                        p.c(140, 96, 255, 0.16f * p.glow / i), round + t * 1.1f * i, t * 1.4f);
        dl->AddRect(a, b, p.c(130, 128, 255, 0.85f), round, t);
        for (int i = 0; i < 6; i++) {
            const Circle& b = act_[i];
            const float a = anim(kActionBits[i]);
            const int* col = kActionColors[i];
            const float r = b.r * (1.0f - 0.07f * a);
            auto shade = [&](float f, float alpha) { return p.c(int(col[0] * f), int(col[1] * f), int(col[2] * f), alpha); };
            auto tint = [&](float f, float alpha) {  // towards white
                return p.c(int(col[0] + (255 - col[0]) * f), int(col[1] + (255 - col[1]) * f), int(col[2] + (255 - col[2]) * f), alpha);
            };
            if (a > 0.01f)  // glow when pressed
                for (int g = 1; g <= 4; g++)
                    dl->AddCircle(ImVec2(b.x, b.y), b.r * (1.0f + 0.07f * g), shade(1.0f, 0.22f * a * p.glow / g), 40, b.r * 0.08f);
            dl->AddCircleFilled(ImVec2(b.x, b.y + b.r * 0.1f), b.r * 1.02f, p.c(0, 0, 0, 0.45f), 40);         // shadow
            dl->AddCircleFilled(ImVec2(b.x, b.y), r, shade(0.45f, 0.98f), 40);                                // rim
            dl->AddCircleFilled(ImVec2(b.x, b.y), r * 0.88f, shade(1.0f - 0.18f * a, 0.98f), 40);              // body
            dl->AddCircleFilled(ImVec2(b.x, b.y + r * 0.12f), r * 0.7f, shade(0.82f - 0.1f * a, 0.6f), 40);   // depth
            dl->AddEllipseFilled(ImVec2(b.x, b.y - r * 0.4f), ImVec2(r * 0.56f, r * 0.3f),
                                 p.c(255, 255, 255, 0.30f * (1.0f - 0.6f * a)), 0.0f, 32);                    // gloss
            dl->AddCircle(ImVec2(b.x, b.y), r * 0.88f, tint(0.35f, 0.75f), 40, std::max(1.0f, r * 0.05f));
            text(kActionLabels[i], b.x, b.y, r * 1.05f, p.c(255, 255, 255, 0.97f));
        }
    }

    // ---- L, R, START
    auto pill = [&](const Pill& q, const char* label, float a) {
        const ImVec2 p0(q.x - q.w * 0.5f, q.y - q.h * 0.5f), p1(q.x + q.w * 0.5f, q.y + q.h * 0.5f);
        p.glass_pill(p0, p1, a);
        p.rim_pill(p0, p1, q.h * 0.5f, 0.8f + 0.4f * a);
        text(label, q.x, q.y, q.h * (std::strlen(label) > 1 ? 0.5f : 0.62f), p.c(255, 255, 255, 0.95f));
    };
    pill(l_, "L", anim(PAD_L));
    pill(r_, "R", anim(PAD_R));
    pill(start_, "START", anim(PAD_START));

    // ---- Corner buttons with drawn icons
    auto round_button = [&](const Circle& b, float a, bool lit) {
        p.glass_circle(b.x, b.y, b.r);
        p.rim_circle(b.x, b.y, b.r, lit ? 1.4f : 0.9f);
        if (a > 0.01f) dl->AddCircleFilled(ImVec2(b.x, b.y), b.r, p.c(140, 96, 255, 0.4f * a), 40);
    };
    const ImU32 icon = p.c(240, 242, 255, 0.95f);
    round_button(menu_, anim_tap_[0], false);
    {
        const float w = menu_.r * 0.95f, t = std::max(1.5f, menu_.r * 0.13f), g = menu_.r * 0.32f;
        for (int i = -1; i <= 1; i++)
            dl->AddLine(ImVec2(menu_.x - w * 0.5f, menu_.y + i * g), ImVec2(menu_.x + w * 0.5f, menu_.y + i * g), icon, t);
    }
    // Level map: a folded map with a pin
    if (map_on_) {
        round_button(map_, anim_tap_[5], false);
        const float s = map_.r * 0.5f, t = std::max(1.3f, map_.r * 0.1f);
        const ImVec2 pts[8] = {ImVec2(map_.x - s, map_.y - s * 0.62f), ImVec2(map_.x - s * 0.33f, map_.y - s * 0.85f),
                               ImVec2(map_.x + s * 0.33f, map_.y - s * 0.62f), ImVec2(map_.x + s, map_.y - s * 0.85f),
                               ImVec2(map_.x + s, map_.y + s * 0.62f), ImVec2(map_.x + s * 0.33f, map_.y + s * 0.85f),
                               ImVec2(map_.x - s * 0.33f, map_.y + s * 0.62f), ImVec2(map_.x - s, map_.y + s * 0.85f)};
        dl->AddPolyline(pts, 8, icon, t, ImDrawFlags_Closed);
        dl->AddLine(pts[1], pts[6], icon, t * 0.8f);
        dl->AddLine(pts[2], pts[5], icon, t * 0.8f);
        if (map_held && !map_hold_done_ && map_hold_ > 0.1f) {  // the hold filling up
            const float a0 = -kPi * 0.5f, a1 = a0 + 2 * kPi * std::min(1.0f, map_hold_ / kMapHold);
            dl->PathArcTo(ImVec2(map_.x, map_.y), map_.r * 1.12f, a0, a1, 40);
            dl->PathStroke(p.c(255, 210, 63, 0.95f), std::max(2.0f, map_.r * 0.12f));
        }
        dl->AddCircleFilled(ImVec2(map_.x + s * 0.05f, map_.y - s * 0.1f), s * 0.26f, p.c(255, 210, 63, 0.95f), 16);
        text("MAP", map_.x, map_.y + map_.r * 1.45f, map_.r * 0.5f, p.c(226, 226, 255, 0.9f));
    }
    round_button(display_, anim_tap_[1], false);
    {
        const float s = display_.r * 0.62f, t = std::max(1.2f, display_.r * 0.09f), o = display_.r * 0.17f;
        const ImVec2 b0(display_.x - s * 0.5f + o, display_.y - s * 0.5f - o), b1(b0.x + s, b0.y + s);
        const ImVec2 f0(display_.x - s * 0.5f - o, display_.y - s * 0.5f + o), f1(f0.x + s, f0.y + s);
        dl->AddRect(b0, b1, icon, s * 0.18f, t);
        dl->AddRectFilled(f0, f1, p.c(22, 20, 44, 0.95f), s * 0.18f);
        dl->AddRect(f0, f1, icon, s * 0.18f, t);
    }
    round_button(fast_, anim_tap_[2], fast);
    {
        const float h = fast_.r * 0.36f, w = fast_.r * 0.4f;
        const ImU32 fc = fast ? p.c(255, 214, 90, 1.0f) : icon;
        for (int i = 0; i < 2; i++) {
            const float x0 = fast_.x - w + i * w;
            dl->AddTriangleFilled(ImVec2(x0, fast_.y - h), ImVec2(x0 + w, fast_.y), ImVec2(x0, fast_.y + h), fc);
        }
    }

    // Quick save: a floppy disk; quick load: an arrow turning back. "SAVE 1" /
    // "LOAD 1" under them names the slot. After a tap the button shows the outcome.
    if (quick_) {
        const int slot = std::clamp(c.state_slot, 1, kStateSlots);
        auto label = [&](const Circle& b, const char* word, float alpha) {
            char t[16];
            std::snprintf(t, sizeof(t), "%s %d", word, slot);
            text(t, b.x, b.y + b.r * 1.45f, b.r * 0.5f, p.c(226, 226, 255, alpha));
        };
        // Returns true while the confirmation is shown (it replaces the icon).
        auto confirmation = [&](const Circle& b, int i, int r, int g, int bl) {
            if (confirm_[i] <= 0.0f) return false;
            confirm_[i] = std::max(0.0f, confirm_[i] - dt);
            const float t = confirm_[i] / kConfirmTime;  // 1 -> 0
            const bool ok = confirm_ok_[i];
            if (!ok) { r = 232; g = 64; bl = 76; }
            const float fade = std::min(1.0f, t * 3.0f);
            // A ring spreading out, the button filled with the colour, a tick or a cross
            const float grow = 1.0f + (1.0f - t) * 1.1f;
            dl->AddCircle(ImVec2(b.x, b.y), b.r * grow, p.c(r, g, bl, 0.9f * t), 48, b.r * 0.14f);
            dl->AddCircleFilled(ImVec2(b.x, b.y), b.r * 0.98f, p.c(r, g, bl, 0.95f * fade), 48);
            const ImU32 mark = p.c(255, 255, 255, fade);
            const float w = std::max(2.0f, b.r * 0.17f), k2 = b.r;
            if (ok) {
                const ImVec2 pts[3] = {ImVec2(b.x - k2 * 0.4f, b.y + k2 * 0.02f), ImVec2(b.x - k2 * 0.1f, b.y + k2 * 0.32f),
                                       ImVec2(b.x + k2 * 0.42f, b.y - k2 * 0.3f)};
                dl->AddPolyline(pts, 3, mark, w);
            } else {
                dl->AddLine(ImVec2(b.x - k2 * 0.3f, b.y - k2 * 0.3f), ImVec2(b.x + k2 * 0.3f, b.y + k2 * 0.3f), mark, w);
                dl->AddLine(ImVec2(b.x + k2 * 0.3f, b.y - k2 * 0.3f), ImVec2(b.x - k2 * 0.3f, b.y + k2 * 0.3f), mark, w);
            }
            return fade >= 0.99f;
        };
        round_button(save_, anim_tap_[3], false);
        label(save_, "SAVE", 0.9f);
        if (!confirmation(save_, 0, 52, 196, 110)) {
            const float s = save_.r * 0.9f, t = std::max(1.2f, save_.r * 0.1f);
            const ImVec2 a(save_.x - s * 0.5f, save_.y - s * 0.5f), b(save_.x + s * 0.5f, save_.y + s * 0.5f);
            dl->AddRect(a, b, icon, s * 0.14f, t);
            dl->AddRectFilled(ImVec2(a.x + s * 0.24f, a.y + t * 0.5f), ImVec2(b.x - s * 0.2f, a.y + s * 0.34f), icon, s * 0.04f);  // shutter
            dl->AddRect(ImVec2(a.x + s * 0.2f, a.y + s * 0.56f), ImVec2(b.x - s * 0.2f, b.y - t * 0.5f), icon, s * 0.06f, t * 0.8f);  // label
        }
        round_button(load_, anim_tap_[4], false);
        label(load_, "LOAD", load_ready_ ? 0.9f : 0.4f);
        if (!confirmation(load_, 1, 64, 150, 255)) {
            // Dimmed while the slot is empty
            const ImU32 icon = load_ready_ ? p.c(240, 242, 255, 0.95f) : p.c(240, 242, 255, 0.35f);
            const float r = load_.r * 0.4f, t = std::max(1.3f, load_.r * 0.11f);
            dl->PathArcTo(ImVec2(load_.x, load_.y), r, kPi * 1.15f, kPi * 2.85f, 32);
            dl->PathStroke(icon, t);
            const float a0 = kPi * 1.15f;  // arrow head at the start of the arc, pointing back up
            const ImVec2 tip(load_.x + std::cos(a0) * r, load_.y + std::sin(a0) * r);
            const float h = load_.r * 0.24f;
            dl->AddTriangleFilled(ImVec2(tip.x - h * 0.75f, tip.y - h * 0.15f), ImVec2(tip.x + h * 0.55f, tip.y - h * 0.35f),
                                  ImVec2(tip.x - h * 0.1f, tip.y + h * 0.85f), icon);
        }
        if (load_held && !load_hold_done_ && load_hold_ > 0.12f) {  // the hold filling up: restart the map
            const float a0 = -kPi * 0.5f, a1 = a0 + 2 * kPi * std::min(1.0f, load_hold_ / kLoadHold);
            dl->PathArcTo(ImVec2(load_.x, load_.y), load_.r * 1.12f, a0, a1, 40);
            dl->PathStroke(p.c(90, 220, 140, 0.95f), std::max(2.0f, load_.r * 0.12f));
        }
    }

    // Rewind: two triangles pointing back, lit while held
    if (rewind_on_) {
        const bool held = rewind_held();
        anim_rewind_ += ((held ? 1.0f : 0.0f) - anim_rewind_) * k;
        round_button(rewind_, anim_rewind_, held);
        const float h = rewind_.r * 0.36f, w = rewind_.r * 0.4f;
        const ImU32 rc = held ? p.c(150, 210, 255, 1.0f) : icon;
        for (int i = 0; i < 2; i++) {
            const float x0 = rewind_.x + w - i * w;
            dl->AddTriangleFilled(ImVec2(x0, rewind_.y - h), ImVec2(x0, rewind_.y + h), ImVec2(x0 - w, rewind_.y), rc);
        }
    }

    // ---- Editor: show what can be dragged
    if (editing_) {
        auto mark_c = [&](const Circle& b, int e) {
            dl->AddCircle(ImVec2(b.x, b.y), b.r * 1.12f, IM_COL32(255, 255, 255, e == drag_ ? 230 : 90), 64, 2.0f);
        };
        auto mark_p = [&](const Pill& q, int e) {
            dl->AddRect(ImVec2(q.x - q.w * 0.5f - 6, q.y - q.h * 0.5f - 6), ImVec2(q.x + q.w * 0.5f + 6, q.y + q.h * 0.5f + 6),
                        IM_COL32(255, 255, 255, e == drag_ ? 230 : 90), q.h * 0.5f + 6, 2.0f);
        };
        mark_c(dpad_, TE_DPAD);
        dl->AddRect(ImVec2(ring_.x - act_w_ * 0.5f - 6, ring_.y - act_h_ * 0.5f - 6),
                    ImVec2(ring_.x + act_w_ * 0.5f + 6, ring_.y + act_h_ * 0.5f + 6),
                    IM_COL32(255, 255, 255, TE_ACTIONS == drag_ ? 230 : 90), act_h_ * 0.32f + 6, 2.0f);
        mark_c(menu_, TE_MENU);
        mark_c(display_, TE_DISPLAY);
        mark_c(fast_, TE_FAST);
        if (quick_) {
            mark_c(save_, TE_SAVE);
            mark_c(load_, TE_LOAD);
        }
        if (rewind_on_) mark_c(rewind_, TE_REWIND);
        if (map_on_) mark_c(map_, TE_MAP);
        mark_p(l_, TE_L);
        mark_p(r_, TE_R);
        mark_p(start_, TE_START);
    }
}

}  // namespace thunder
