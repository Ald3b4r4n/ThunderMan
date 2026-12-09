// ThunderMan - on-screen touch controls (Android)
//
// Three regions in landscape: the D-pad on the left, the picture in the middle
// and the six action buttons (two rows like the Saturn pad: X Y Z over A B C) on
// the right. The D-pad can float: a thumb put down anywhere in the left part of
// the screen brings it under the thumb, and it follows a thumb that slides away. L and R sit above the two clusters, START in a strip
// under the picture, Menu with quick save and quick load in the top-left corner,
// rewind (hold), display mode and fast forward in the top-right corner. Everything is sized from the screen height, so the
// layout follows any resolution, aspect ratio or display cutout.
#pragma once
#include "core/common.h"
#include "frontend/config.h"
#include <SDL3/SDL.h>
#include <map>

struct ImDrawList;
struct ImFont;

namespace thunder {

class TouchHud {
public:
    // Places everything for a window of `win` (safe area `safe`, both in window
    // coordinates). `aspect` is the picture's width / height, 0 to fill the area.
    void layout(const SDL_FRect& win, const SDL_FRect& safe, float aspect, const Config& c);
    // Where the picture goes: between the controls (split layout) or the whole window.
    SDL_FRect picture_area() const { return picture_; }
    bool split() const { return split_; }
    // Below the row of small buttons along the top (Menu, quick save ..., fast forward)
    float top_row_bottom() const { return top_row_bottom_; }

    // Finger events while playing. `active`: the controls are on screen.
    void finger(const SDL_TouchFingerEvent& f, Uint32 type, bool active);
    void clear();                       // lift every finger (menu opened, app paused)
    u16 buttons();                      // Saturn pad bits held right now
    bool take_menu() { return take(menu_tap_); }
    bool take_display() { return take(display_tap_); }
    bool take_fast() { return take(fast_tap_); }
    bool take_save() { return take(save_tap_); }   // quick save to the current slot
    bool take_load() { return take(load_tap_); }   // quick load of the current slot
    bool take_map() { return take(map_tap_); }     // open the level map (a tap on MAP)
    bool take_minimap() { return take(minimap_tap_); }  // minimap on / off (MAP held)
    bool take_restart() { return take(restart_tap_); }  // back to the map's start (LOAD held)
    bool take_haptic() { return take(haptic_); }  // something was just pressed
    bool rewind_held() const;                      // a finger is on the rewind button
    // Outcome of a quick save (`save`) or quick load, shown on its button for a
    // moment: green or blue with a tick, red with a cross when it failed.
    void confirm(bool save, bool ok);
    void set_load_ready(bool ready) { load_ready_ = ready; }  // the quick slot holds a state

    void draw(ImDrawList* dl, ImFont* font, const Config& c, bool fast, float dt);

    // Layout editor: drag whole controls around; offsets are kept in `off`.
    void edit_begin(const Config& c);
    bool edit_finger(const SDL_TouchFingerEvent& f, Uint32 type);  // false: not on a control
    bool edit_dragging() const { return drag_ >= 0; }
    void edit_mouse(float x, float y, bool down);  // the same with a mouse (desktop)
    const float (*edited() const)[2] { return off_; }
    bool editing() const { return editing_; }
    void edit_end() { editing_ = false; drag_ = -1; }
    void edit_reset();

    bool used = false;                  // touched since the last controller button press

private:
    struct Circle { float x, y, r; };
    struct Pill { float x, y, w, h; };
    enum Owner { kNone, kDpad, kActions, kPills, kRewind, kMap, kLoad };
    struct Finger {
        float x, y;
        Owner owner;
        float ox = 0, oy = 0;  // D-pad centre under this finger
        u16 dir = 0;           // D-pad direction it gave last
    };

    static bool take(bool& f) { const bool t = f; f = false; return t; }
    bool in_pill(const Pill& p, float x, float y, float grow) const;
    bool in_circle(const Circle& c, float x, float y, float grow) const;
    // From the D-pad centre cx, cy; prev: the direction given until now (kept
    // a little past its edges, so that a thumb on a border does not flicker).
    u16 dpad_bits(float cx, float cy, float x, float y, u16 prev) const;
    int action_at(float x, float y) const;  // 0..5 (X Y Z A B C), -1 for none
    bool in_dpad_zone(float x, float y) const;
    const Finger* dpad_finger() const;
    int element_at(float x, float y) const;
    void anchor(int e, float& x, float& y);  // element centre, with the editor offset applied

    // Layout (window coordinates)
    float ww_ = 1, wh_ = 1;
    SDL_FRect picture_{0, 0, 1, 1};
    bool split_ = false;
    Circle dpad_{}, ring_{}, menu_{}, display_{}, fast_{}, save_{}, load_{}, rewind_{}, map_{};
    float top_row_bottom_ = 0;
    bool float_dpad_ = true;   // the D-pad goes where the thumb lands
    SDL_FRect dpad_zone_{};    // ... in this part of the screen
    float act_w_ = 0, act_h_ = 0;  // the action buttons' base, around ring_
    bool map_on_ = true;  // map button shown
    bool quick_ = true;  // quick save / load buttons shown
    bool rewind_on_ = true;  // rewind button shown
    Pill l_{}, r_{}, start_{};
    Circle act_[6]{};
    float off_[TE_COUNT][2] = {};

    // Input
    std::map<SDL_FingerID, Finger> fingers_;
    bool menu_tap_ = false, display_tap_ = false, fast_tap_ = false, save_tap_ = false, load_tap_ = false, map_tap_ = false,
         haptic_ = false, minimap_tap_ = false, restart_tap_ = false;
    float load_hold_ = 0;            // seconds the LOAD button has been held
    bool load_hold_done_ = false;    // the hold already restarted the map
    float map_hold_ = 0;             // seconds the MAP button has been held
    bool map_hold_done_ = false;     // the hold already toggled the minimap
    u16 held_ = 0, prev_held_ = 0;

    // Editor
    bool editing_ = false;
    int drag_ = -1;
    SDL_FingerID drag_finger_ = 0;
    float drag_x_ = 0, drag_y_ = 0;

    // Press animation, 0..1, per pad bit / tap button
    float anim_[16] = {};
    float anim_tap_[6] = {};  // Menu, display, fast, save, load, map
    float anim_rewind_ = 0;
    float confirm_[2] = {};          // seconds of confirmation left: save, load
    bool confirm_ok_[2] = {true, true};
    bool load_ready_ = true;
};

}  // namespace thunder
