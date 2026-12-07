// ThunderMan - on-screen touch controls (Android)
#pragma once
#include "core/common.h"
#include <SDL3/SDL.h>
#include <map>
#include <vector>

struct ImDrawList;
struct ImFont;

namespace thunder {

class TouchControls {
public:
    // Places the controls for a window of ww x wh pixels; size_pct scales them.
    void layout(float ww, float wh, int size_pct);
    // Finger events. `active`: the controls are on screen (new touches count).
    void finger(const SDL_TouchFingerEvent& f, Uint32 type, bool active);
    void clear() { fingers_.clear(); }
    u16 buttons();              // Saturn pad bits held right now
    bool take_menu();           // the Menu button was tapped (reported once)
    bool take_fast();           // the fast forward button was tapped (reported once)
    void draw(ImDrawList* dl, ImFont* font, int opacity_pct, bool fast) const;

    bool used = false;          // touched since the last controller button press

private:
    enum Kind { kPadButton, kMenu, kFast };
    struct Button {
        Kind kind;
        u16 bit;
        const char* label;
        float x, y;             // centre
        float w, h;             // round when w == 0 (h = radius)
    };
    struct Finger {
        float x, y;             // pixels
        bool dpad;              // started on the D-pad: steers it until lifted
    };
    bool hit(const Button& b, float x, float y, float grow) const;
    u16 dpad_bits(float x, float y) const;

    std::map<SDL_FingerID, Finger> fingers_;
    std::vector<Button> buttons_;
    float ww_ = 1, wh_ = 1;
    float dpad_x_ = 0, dpad_y_ = 0, dpad_r_ = 1;
    bool menu_tap_ = false, fast_tap_ = false;
    u16 held_ = 0;              // last result of buttons(), for drawing
};

}  // namespace thunder
