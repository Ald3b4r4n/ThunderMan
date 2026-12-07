// ThunderMan - finger input for the menu (Dear ImGui)
#include "frontend/touch_menu.h"
#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cmath>

namespace thunder {

namespace {

constexpr Uint64 kLongPressNs = 350000000ull;

// The window a vertical swipe should scroll: the one under the finger, or the
// nearest parent that can scroll.
ImGuiWindow* scrollable_under_mouse() {
    ImGuiContext& g = *GImGui;
    for (ImGuiWindow* w = g.HoveredWindow; w; w = w->ParentWindow) {
        if (w->ScrollMax.y > 0.0f && !(w->Flags & ImGuiWindowFlags_NoScrollWithMouse)) return w;
        if (!(w->Flags & ImGuiWindowFlags_ChildWindow)) break;
    }
    return nullptr;
}

}  // namespace

void TouchMenu::press_at_start() {
    ImGuiIO& io = ImGui::GetIO();
    io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    io.AddMousePosEvent(sx_, sy_);
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (x_ != sx_ || y_ != sy_) io.AddMousePosEvent(x_, y_);
    mode_ = kDrag;
}

// Called once ImGui knows which window is under the finger (it is hovered from
// the moment the finger comes down): a vertical move over something that
// scrolls scrolls it, anything else drags the item under the finger.
void TouchMenu::decide() {
    ImGuiWindow* w = std::fabs(y_ - sy_) >= std::fabs(x_ - sx_) ? scrollable_under_mouse() : nullptr;
    if (w) {
        mode_ = kScroll;
        target_ = w->ID;
        scroll_ += y_ - sy_;  // catch up with the slop
    } else {
        press_at_start();
    }
}

void TouchMenu::finger(const SDL_TouchFingerEvent& f, Uint32 type, float ww, float wh, float density) {
    ImGuiIO& io = ImGui::GetIO();
    const float x = f.x * ww, y = f.y * wh;
    const Uint64 now = SDL_GetTicksNS();
    if (type == SDL_EVENT_FINGER_DOWN) {
        if (down_) return;  // one finger drives the menu; the others are ignored
        down_ = true;
        id_ = f.fingerID;
        mode_ = kPending;
        moved_ = false;
        sx_ = x_ = x;
        sy_ = y_ = y;
        t0_ = last_t_ = now;
        velocity_ = 0;
        scroll_ = 0;
        target_ = 0;
        slop_ = 10.0f * std::max(1.0f, density);
        // Hover first, so the item under the finger is known when the press comes
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
        io.AddMousePosEvent(x, y);
        return;
    }
    if (!down_ || f.fingerID != id_) return;

    if (type == SDL_EVENT_FINGER_MOTION) {
        const float dy = y - y_;
        const double dt = double(now - last_t_) / 1e9;
        x_ = x;
        y_ = y;
        last_t_ = now;
        if (mode_ == kPending) {
            if (std::hypot(x - sx_, y - sy_) > slop_) moved_ = true;  // decided in frame()
            return;
        }
        if (mode_ == kScroll) {
            scroll_ += dy;
            if (dt > 0.0) velocity_ = velocity_ * 0.6f + float(dy / dt) * 0.4f;
        } else if (mode_ == kDrag) {
            io.AddMousePosEvent(x, y);
        }
        return;
    }

    // Up or cancelled
    const bool cancelled = type == SDL_EVENT_FINGER_CANCELED;
    if (mode_ == kPending && moved_ && !cancelled) {
        // A flick faster than a frame: decide now
        decide();
        if (mode_ == kScroll) velocity_ = (y_ - sy_) / std::max(float(double(now - t0_) / 1e9), 0.016f);
    }
    if (mode_ == kPending && !cancelled) {
        // A tap: press and release where the finger came down
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
        io.AddMousePosEvent(sx_, sy_);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    } else if (mode_ == kDrag) {
        if (cancelled) io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);  // release away from the item
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    } else if (mode_ == kScroll && (now - last_t_) > 80000000ull) {
        velocity_ = 0;  // the finger stopped before lifting: no momentum
    }
    if (mode_ != kScroll) velocity_ = 0;
    // No hover highlight left behind after the finger is gone
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    down_ = false;
}

void TouchMenu::frame(float dt) {
    if (down_ && mode_ == kPending) {
        if (moved_) decide();
        else if (SDL_GetTicksNS() - t0_ > kLongPressNs) press_at_start();  // long press: drag in place
    }
    if (!target_) return;
    if (!down_ && mode_ == kScroll) {
        scroll_ += velocity_ * dt;  // momentum
        velocity_ *= std::exp(-dt * 4.0f);
        if (std::fabs(velocity_) < 30.0f) { velocity_ = 0; mode_ = kPending; }
    }
    if (scroll_ != 0.0f) {
        if (ImGuiWindow* w = ImGui::FindWindowByID(target_)) {
            const float y = std::clamp(w->Scroll.y - scroll_, 0.0f, w->ScrollMax.y);
            if (y == w->Scroll.y) velocity_ = 0;  // hit the end
            ImGui::SetScrollY(w, y);
        }
        scroll_ = 0;
    }
    if (!down_ && velocity_ == 0.0f) target_ = 0;
}

void TouchMenu::cancel() {
    if (down_ && mode_ == kDrag) ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    down_ = false;
    target_ = 0;
    velocity_ = 0;
    scroll_ = 0;
}

}  // namespace thunder
