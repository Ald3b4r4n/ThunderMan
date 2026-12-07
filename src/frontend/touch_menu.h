// ThunderMan - finger input for the menu (Dear ImGui)
//
// ImGui is made for a mouse. This turns one finger into what a touch screen
// user expects: a tap is a click, a vertical swipe scrolls the list under the
// finger (with a little momentum), and a sideways drag or a long press drags
// what is under the finger (sliders, the map). SDL's own touch-to-mouse events
// are turned off; this is the only path from fingers to the menu.
#pragma once
#include <SDL3/SDL.h>

namespace thunder {

class TouchMenu {
public:
    // A finger event while the menu is on screen; `ww`, `wh`: window size.
    void finger(const SDL_TouchFingerEvent& f, Uint32 type, float ww, float wh, float density);
    // Once per frame, after ImGui::NewFrame(): long press, scrolling and momentum.
    void frame(float dt);
    void cancel();               // forget the finger (menu closed, app paused)
    bool active() const { return down_; }

private:
    enum Mode { kPending, kScroll, kDrag };
    void press_at_start();
    void decide();               // the finger moved: scroll or drag?

    bool down_ = false;
    SDL_FingerID id_ = 0;
    Mode mode_ = kPending;
    bool moved_ = false;         // went past the tap slop while pending
    float sx_ = 0, sy_ = 0;      // where the finger came down
    float x_ = 0, y_ = 0;        // where it is now
    float slop_ = 12;            // movement that still counts as a tap
    Uint64 t0_ = 0, last_t_ = 0;
    unsigned target_ = 0;        // ImGuiID of the window being scrolled
    float scroll_ = 0;           // pixels to scroll at the next frame
    float velocity_ = 0;         // px/s, for momentum after the finger lifts
};

}  // namespace thunder
