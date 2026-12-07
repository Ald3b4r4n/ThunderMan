// ThunderMan - launcher and in-game menu (Dear ImGui)
//
// The same menu is the pre-game launcher and, once the game runs, the pause menu
// (Esc / controller View button). Pages: Home, Save states, Map, Cheats, Saves,
// Controls, Settings.
#include "frontend/app.h"
#include "core/path_util.h"
#include "imgui.h"
#if defined(__ANDROID__)
#include "frontend/android.h"
#endif
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdlib>
#include <ctime>
#include <filesystem>

namespace thunder {

namespace {

// ---------------------------------------------------------------- palette
// Storm-at-night palette: deep navy panels, electric-yellow accent, cyan glow.
constexpr ImU32 rgba(int r, int g, int b, int a = 255) { return IM_COL32(r, g, b, a); }
const ImVec4 kText{0.91f, 0.93f, 0.97f, 1.0f};
const ImVec4 kMuted{0.55f, 0.59f, 0.72f, 1.0f};
const ImVec4 kAccent{1.00f, 0.82f, 0.25f, 1.0f};
const ImVec4 kCyan{0.35f, 0.78f, 0.98f, 1.0f};
const ImVec4 kDanger{0.98f, 0.42f, 0.42f, 1.0f};
const ImVec4 kGood{0.45f, 0.86f, 0.55f, 1.0f};
const ImU32 kSidebar = rgba(13, 16, 30);
const ImU32 kContent = rgba(18, 22, 40);
const ImU32 kPanel = rgba(28, 34, 62);
const ImU32 kPanelHi = rgba(38, 46, 82);
const ImU32 kLine = rgba(46, 55, 94);
const ImU32 kAccentU = rgba(255, 210, 63);
const ImU32 kAccentDark = rgba(26, 22, 8);

const char* const kPageNames[PAGE_COUNT] = {"Home", "Save states", "Map", "Cheats", "Saves", "Controls", "Settings"};
const char* const kFilterShort[FILTER_COUNT] = {"Pixel", "Smooth", "Sharp", "Scale2x", "Scale3x", "Scale4x", "xBR", "FSR", "CRT"};
const char* const kFilterNames[FILTER_COUNT] = {"Pixel (nearest)", "Smooth (bilinear)", "Sharp bilinear", "Scale2x", "Scale3x",
                                                "Scale4x", "xBR (GPU shader)", "AMD FSR 1 (GPU shader)", "CRT (GPU shader)"};

ImTextureID tex_id(SDL_Texture* t) { return ImTextureID(reinterpret_cast<intptr_t>(t)); }

// Picks a picture filter; the shader ones switch to the GPU renderer if needed.
void choose_filter(App& app, int f) {
    app.cfg.filter = f;
    if (filter_needs_gpu(f) && !app.gpu.ok() && app.cfg.renderer != "gpu") {
        app.cfg.renderer = "gpu";
        app.req_renderer = true;
        app.show_toast("Switched the renderer to gpu (Vulkan) for the shader filters");
    }
    app.gpu_warned = false;
    app.cfg.save(app.cfg_path);
}

ImVec4 col4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

void apply_theme(float scale) {
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle();
    st.WindowRounding = 0;
    st.ChildRounding = 8;
    st.FrameRounding = 7;
    st.PopupRounding = 8;
    st.GrabRounding = 7;
    st.TabRounding = 6;
    st.ScrollbarRounding = 8;
    st.WindowBorderSize = 0;
    st.ChildBorderSize = 0;
    st.PopupBorderSize = 1;
    st.FrameBorderSize = 0;
    st.WindowPadding = ImVec2(0, 0);
    st.FramePadding = ImVec2(12, 8);
    st.ItemSpacing = ImVec2(10, 10);
    st.ItemInnerSpacing = ImVec2(8, 6);
    st.ScrollbarSize = 12;
    st.GrabMinSize = 14;
    ImVec4* c = st.Colors;
    c[ImGuiCol_Text] = kText;
    c[ImGuiCol_TextDisabled] = kMuted;
    c[ImGuiCol_WindowBg] = col4(kContent);
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = col4(rgba(22, 27, 50, 250));
    c[ImGuiCol_Border] = col4(kLine);
    c[ImGuiCol_FrameBg] = col4(kPanel);
    c[ImGuiCol_FrameBgHovered] = col4(kPanelHi);
    c[ImGuiCol_FrameBgActive] = col4(rgba(48, 58, 100));
    c[ImGuiCol_Button] = col4(kPanel);
    c[ImGuiCol_ButtonHovered] = col4(kPanelHi);
    c[ImGuiCol_ButtonActive] = col4(rgba(52, 62, 108));
    c[ImGuiCol_Header] = col4(kPanel);
    c[ImGuiCol_HeaderHovered] = col4(kPanelHi);
    c[ImGuiCol_HeaderActive] = col4(rgba(52, 62, 108));
    c[ImGuiCol_CheckMark] = kAccent;
    c[ImGuiCol_SliderGrab] = kAccent;
    c[ImGuiCol_SliderGrabActive] = ImVec4(1.0f, 0.9f, 0.5f, 1.0f);
    c[ImGuiCol_Separator] = col4(kLine);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = col4(kPanelHi);
    c[ImGuiCol_TableHeaderBg] = col4(kPanel);
    c[ImGuiCol_TableBorderLight] = col4(kLine);
    c[ImGuiCol_TableBorderStrong] = col4(kLine);
    c[ImGuiCol_TableRowBgAlt] = ImVec4(1, 1, 1, 0.025f);
    c[ImGuiCol_NavCursor] = kAccent;
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.02f, 0.03f, 0.08f, 0.6f);
    st.ScaleAllSizes(scale);
    st.FontSizeBase = 17.0f;
    st.FontScaleMain = scale;
}

// ---------------------------------------------------------------- widgets

void section_title(App& app, const char* text, const char* sub = nullptr) {
    ImGui::Dummy(ImVec2(0, 6 * app.ui_scale));
    ImGui::PushFont(app.font_bold, 15.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    if (sub) {
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        ImGui::TextUnformatted(sub);
        ImGui::PopStyleColor();
    }
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddLine(p, ImVec2(p.x + ImGui::GetContentRegionAvail().x, p.y), kLine, 1.0f);
    ImGui::Dummy(ImVec2(0, 4 * app.ui_scale));
}

// Equal-width segmented control. Returns true when the value changed.
bool segmented(const char* id, const char* const* labels, int count, int* value, float width = 0) {
    ImGui::PushID(id);
    const float avail = width > 0 ? width : ImGui::GetContentRegionAvail().x;
    const float sp = 4.0f * ImGui::GetStyle().FontScaleMain;
    const float bw = (avail - sp * (count - 1)) / count;
    bool changed = false;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(sp, 0));
    for (int i = 0; i < count; i++) {
        if (i) ImGui::SameLine();
        const bool sel = *value == i;
        ImGui::PushStyleColor(ImGuiCol_Button, sel ? kAccent : col4(kPanel));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, sel ? ImVec4(1.0f, 0.87f, 0.4f, 1.0f) : col4(kPanelHi));
        ImGui::PushStyleColor(ImGuiCol_Text, sel ? col4(kAccentDark) : kText);
        if (ImGui::Button(labels[i], ImVec2(bw, 0)) && !sel) { *value = i; changed = true; }
        ImGui::PopStyleColor(3);
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
    return changed;
}

// Pill-shaped on/off switch.
bool toggle(const char* id, bool* v) {
    const float h = ImGui::GetFrameHeight() * 0.8f, w = h * 1.9f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float yoff = (ImGui::GetFrameHeight() - h) * 0.5f;
    bool changed = false;
    if (ImGui::InvisibleButton(id, ImVec2(w, ImGui::GetFrameHeight()))) { *v = !*v; changed = true; }
    const bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a(p.x, p.y + yoff), b(p.x + w, p.y + yoff + h);
    dl->AddRectFilled(a, b, *v ? kAccentU : (hov ? kPanelHi : kPanel), h * 0.5f);
    const float r = h * 0.5f - 3.0f;
    const float cx = *v ? b.x - h * 0.5f : a.x + h * 0.5f;
    dl->AddCircleFilled(ImVec2(cx, a.y + h * 0.5f), r, *v ? kAccentDark : rgba(170, 178, 210));
    return changed;
}

// Two-column "label / description ... control" settings row.
bool begin_rows(const char* id) {
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_PadOuterX)) return false;
    ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("control", ImGuiTableColumnFlags_WidthStretch, 1.15f);
    return true;
}
void row(const char* label, const char* desc = nullptr) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    if (desc) {
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(desc);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }
    ImGui::TableSetColumnIndex(1);
    ImGui::SetNextItemWidth(-FLT_MIN);
}

void muted(const char* fmt, ...) IM_FMTARGS(1);
void muted(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    ImGui::TextV(fmt, ap);
    ImGui::PopStyleColor();
    va_end(ap);
}

// The ThunderMan mark: a lightning bolt on an amber tile.
void draw_logo(ImDrawList* dl, ImVec2 p, float s) {
    dl->AddRectFilledMultiColor(p, ImVec2(p.x + s, p.y + s), rgba(255, 214, 84), rgba(255, 176, 40), rgba(230, 120, 30), rgba(255, 196, 60));
    dl->AddRect(p, ImVec2(p.x + s, p.y + s), rgba(255, 240, 190, 140), 0.0f, 1.5f);
    const ImVec2 bolt[] = {
        {0.60f, 0.08f}, {0.26f, 0.56f}, {0.47f, 0.56f}, {0.38f, 0.93f}, {0.76f, 0.40f}, {0.54f, 0.40f}};
    ImVec2 pts[6];
    for (int i = 0; i < 6; i++) pts[i] = ImVec2(p.x + bolt[i].x * s, p.y + bolt[i].y * s);
    dl->AddConcavePolyFilled(pts, 6, rgba(22, 20, 40));
}

// ---------------------------------------------------------------- storm art
// Procedural backdrop for the launcher: night sky, drifting clouds, rolling
// hills, rain and the occasional lightning strike.

u32 hash32(u32 x) {
    x ^= x >> 16; x *= 0x7FEB352Du;
    x ^= x >> 15; x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}
float frand(u32 seed) { return float(hash32(seed) & 0xFFFFFF) / float(0x1000000); }

void draw_storm(ImDrawList* dl, ImVec2 a, ImVec2 b, double t) {
    const float w = b.x - a.x, h = b.y - a.y;
    dl->AddRectFilledMultiColor(a, b, rgba(12, 16, 40), rgba(16, 18, 46), rgba(44, 28, 70), rgba(30, 26, 64));

    // Stars
    for (u32 i = 0; i < 90; i++) {
        const float x = a.x + frand(i * 3 + 1) * w, y = a.y + frand(i * 3 + 2) * h * 0.55f;
        const float tw = 0.5f + 0.5f * std::sin(float(t) * (0.8f + frand(i * 7) * 2.0f) + i);
        dl->AddCircleFilled(ImVec2(x, y), 0.7f + frand(i * 11) * 1.3f, rgba(220, 230, 255, int(60 + 140 * tw)));
    }

    // Lightning: one strike every few seconds, from the cloud bank to the hills
    const double period = 5.5;
    const u32 strike = u32(t / period);
    const double into = t - strike * period;
    float flash = 0.0f;
    if (into < 0.45) {
        const float k = float(into / 0.45);
        flash = (1.0f - k) * (into < 0.08 || (into > 0.14 && into < 0.2) ? 1.0f : 0.55f);
        ImVec2 pts[24];
        int n = 0;
        float x = a.x + w * (0.15f + 0.7f * frand(strike * 13 + 5)), y = a.y + h * 0.12f;
        const float ground = a.y + h * (0.62f + 0.08f * frand(strike * 17));
        pts[n++] = ImVec2(x, y);
        while (y < ground && n < 24) {
            y += h * (0.03f + 0.04f * frand(strike * 31 + n));
            x += w * (frand(strike * 37 + n) - 0.5f) * 0.06f;
            pts[n++] = ImVec2(x, std::min(y, ground));
        }
        const int alpha = int(255 * flash);
        dl->AddPolyline(pts, n, rgba(90, 200, 255, alpha / 5), 14.0f);
        dl->AddPolyline(pts, n, rgba(140, 220, 255, alpha / 2), 5.0f);
        dl->AddPolyline(pts, n, rgba(255, 250, 220, alpha), 2.0f);
        // a side branch
        if (n > 6) {
            ImVec2 br[8];
            int m = 0;
            ImVec2 q = pts[n / 3];
            br[m++] = q;
            for (int i = 0; i < 6; i++) {
                q.x += w * 0.02f * (frand(strike * 41 + i) > 0.3f ? 1.0f : -0.5f);
                q.y += h * 0.03f;
                br[m++] = q;
            }
            dl->AddPolyline(br, m, rgba(140, 220, 255, alpha / 3), 3.0f);
            dl->AddPolyline(br, m, rgba(255, 250, 220, alpha * 2 / 3), 1.2f);
        }
    }

    // Clouds: overlapping discs drifting slowly
    for (int layer = 0; layer < 2; layer++) {
        const ImU32 c = layer == 0 ? rgba(32, 36, 72, 235) : rgba(24, 27, 56, 245);
        const float speed = layer == 0 ? 6.0f : 11.0f;
        for (u32 i = 0; i < 14; i++) {
            const float base = frand(i * 5 + layer * 100) * (w + 200) - 100;
            const float x = a.x + std::fmod(base + float(t) * speed, w + 200) - 100;
            const float y = a.y + h * (0.06f + 0.10f * layer + 0.06f * frand(i * 9 + layer));
            const float r = h * (0.07f + 0.06f * frand(i * 19 + layer));
            dl->AddCircleFilled(ImVec2(x, y), r, c, 32);
            dl->AddCircleFilled(ImVec2(x + r * 0.9f, y + r * 0.2f), r * 0.75f, c, 32);
            dl->AddCircleFilled(ImVec2(x - r * 0.8f, y + r * 0.25f), r * 0.65f, c, 32);
        }
    }

    // Hills, back to front
    const ImU32 hill[3] = {rgba(30, 30, 66), rgba(22, 24, 52), rgba(14, 16, 34)};
    for (int l = 0; l < 3; l++) {
        const float base = a.y + h * (0.66f + 0.1f * l);
        const float step = 4.0f;
        for (float x = 0; x < w; x += step) {
            const float u = x / w;
            const float y = base - h * (0.05f + 0.02f * l) *
                (std::sin(u * (5.0f + 2.0f * l) + l * 1.7f) * 0.6f + std::sin(u * (13.0f + l * 3) + l) * 0.25f + 0.6f);
            dl->AddRectFilled(ImVec2(a.x + x, y), ImVec2(a.x + x + step + 1, b.y), hill[l]);
        }
    }

    // Rain
    for (u32 i = 0; i < 120; i++) {
        const float sp = 0.9f + frand(i * 23) * 0.6f;
        const float x0 = frand(i * 29) * (w + h * 0.3f);
        const float y = std::fmod(frand(i * 31) * h + float(t) * h * sp, h);
        const float x = std::fmod(x0 - y * 0.25f + w, w + h * 0.3f);
        dl->AddLine(ImVec2(a.x + x, a.y + y), ImVec2(a.x + x - 4, a.y + y + 14), rgba(150, 170, 230, 40), 1.0f);
    }

    if (flash > 0) dl->AddRectFilled(a, b, rgba(180, 210, 255, int(40 * flash)));
}

// ---------------------------------------------------------------- helpers

std::string file_name(const std::string& path) {
    return path_to_u8(u8_to_path(path).filename());
}

std::string fmt_duration(int secs) {
    char buf[32];
    if (secs >= 3600) std::snprintf(buf, sizeof(buf), "%d h %02d min", secs / 3600, (secs / 60) % 60);
    else if (secs >= 60) std::snprintf(buf, sizeof(buf), "%d min", secs / 60);
    else std::snprintf(buf, sizeof(buf), "%d s", secs);
    return buf;
}

// Saturn backup dates count minutes from 1980-01-01 00:00.
std::string fmt_bup_date(u32 minutes) {
    if (!minutes) return "-";
    long days = long(minutes / 1440) + 3652;  // days since 1970-01-01
    // civil_from_days (H. Hinnant)
    days += 719468;
    const long era = days / 146097;
    const unsigned doe = unsigned(days - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long y = long(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) y++;
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%04ld-%02u-%02u %02u:%02u", y, m, d, (minutes / 60) % 24, minutes % 60);
    return buf;
}

std::string now_stamp() {
    std::time_t t = std::time(nullptr);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y%m%d-%H%M%S", std::localtime(&t));
    return buf;
}

// ---------------------------------------------------------------- pages

void big_button(App& app, const char* label, bool primary, ImVec2 size, bool* pressed) {
    ImGui::PushStyleColor(ImGuiCol_Button, primary ? kAccent : col4(kPanel));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, primary ? ImVec4(1.0f, 0.88f, 0.42f, 1) : col4(kPanelHi));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, primary ? ImVec4(0.95f, 0.74f, 0.15f, 1) : col4(rgba(52, 62, 108)));
    ImGui::PushStyleColor(ImGuiCol_Text, primary ? col4(kAccentDark) : kText);
    ImGui::PushFont(app.font_title, primary ? 30.0f : 18.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 12.0f * app.ui_scale);
    *pressed = ImGui::Button(label, size);
    ImGui::PopStyleVar();
    ImGui::PopFont();
    ImGui::PopStyleColor(4);
}

#if defined(__ANDROID__)
constexpr const char* kNoPadName = "touch";
#else
constexpr const char* kNoPadName = "keyboard";
#endif

void page_home(App& app) {
    Config& c = app.cfg;
    ImGui::PushFont(app.font_title, 50.0f);
    ImGui::TextUnformatted("Rayman");
    ImGui::PopFont();

    // Status line
    const bool have_disc = !c.disc.empty();
    if (have_disc) {
        ImGui::PushStyleColor(ImGuiCol_Text, kGood);
        ImGui::TextUnformatted(file_name(c.disc).c_str());
        ImGui::PopStyleColor();
    } else {
        ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
        ImGui::TextUnformatted("No disc selected");
        ImGui::PopStyleColor();
    }
    int cheats = int(c.cheat_lives) + int(c.cheat_health) + int(c.cheat_jump) + int(c.cheat_powers) + int(c.cheat_double_jump) +
                 int(c.cheat_heli) + int(c.cheat_gold_fist);
    const char* pad = app.pad ? SDL_GetGamepadName(app.pad) : nullptr;
    ImGui::SameLine();
    muted("·  ThunderMan %s  ·  %s  ·  %s  ·  cheats: %d on", TM_VERSION, app.active_renderer.c_str(),
          pad ? pad : kNoPadName, cheats);
    if (!c.last_played.empty()) {
        ImGui::TextUnformatted("Last session");
        ImGui::SameLine();
        muted("·  %s  ·  %s  ·  %lld frames  ·  average", c.last_played.c_str(), fmt_duration(c.last_seconds).c_str(),
              c.last_frames);
        ImGui::SameLine(0, 4);
        ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
        ImGui::Text("%.1f FPS", c.last_fps);
        ImGui::PopStyleColor();
    } else {
        muted("First run: choose your disc image, then press Play.");
    }

    section_title(app, "DISC IMAGE", "Your own copy of Rayman (USA) for Sega Saturn, as a CUE/BIN image. It never leaves this device.");
    ImGui::PushStyleColor(ImGuiCol_Text, have_disc ? kText : kMuted);
    ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x * 0.72f);
    ImGui::TextUnformatted(have_disc ? c.disc.c_str() : "(none)");
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.76f);
    if (ImGui::Button(app.dialog_open ? "Choosing..." : "Choose disc...", ImVec2(-FLT_MIN, 0))) app.open_disc_dialog();
    if (!app.boot_error.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
        ImGui::TextWrapped("%s", app.boot_error.c_str());
        ImGui::PopStyleColor();
    }

    section_title(app, "PICTURE", "Applied immediately. More options in Settings.");
    int fsel = c.filter;
    if (segmented("filter", kFilterShort, FILTER_COUNT, &fsel)) choose_filter(app, fsel);
    if (filter_needs_gpu(c.filter) && !app.gpu.ok()) muted("Shaders unavailable: %s", app.gpu_why.c_str());
#if !defined(__ANDROID__)
    muted("%s  save state  ·  %s  load  ·  %s  map  ·  slot %d", key_label(c.keys[ACT_SAVE_STATE]).c_str(),
          key_label(c.keys[ACT_LOAD_STATE]).c_str(), key_label(c.keys[ACT_MAP]).c_str(), c.state_slot);
#endif

    // Action buttons, bottom right
    const float s = app.ui_scale;
    const ImVec2 play_size(260 * s, 78 * s);
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float bottom_y = ImGui::GetCursorPosY() + std::max(avail.y - play_size.y - 24 * s, 16 * s);
    ImGui::SetCursorPosY(bottom_y);
    bool pressed = false;
    if (app.booted) {
        const ImVec2 small(150 * s, play_size.y);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail.x - play_size.x - 2 * (small.x + 12 * s) - 24 * s);
        big_button(app, "Quit game", false, small, &pressed);
        if (pressed) app.req_quit_game = true;
        ImGui::SameLine(0, 12 * s);
        big_button(app, "Reset", false, small, &pressed);
        if (pressed) app.req_boot = true;
        ImGui::SameLine(0, 12 * s);
        big_button(app, "RESUME", true, play_size, &pressed);
        if (ImGui::IsWindowAppearing()) ImGui::SetItemDefaultFocus();
        if (pressed) {
            app.menu_open = false;
            if (app.audio) SDL_ResumeAudioStreamDevice(app.audio);
        }
    } else if (app.slots[0].exists && have_disc) {
        // A resume point exists: continue from it, or start over.
        const ImVec2 small(190 * s, play_size.y);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail.x - play_size.x - small.x - 12 * s - 24 * s);
        big_button(app, "New game", false, small, &pressed);
        if (pressed) app.req_boot = true;
        ImGui::SameLine(0, 12 * s);
        big_button(app, "CONTINUE", true, play_size, &pressed);
        if (ImGui::IsWindowAppearing()) ImGui::SetItemDefaultFocus();
        if (pressed) app.load_state_slot(0);
        const std::string where = app.slots[0].level.empty() ? "" : "  ·  " + Mapper::level_title(app.slots[0].level);
        const float tw = ImGui::CalcTextSize(("Resume point " + app.slots[0].when + where).c_str()).x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail.x - tw - 24 * s);
        muted("Resume point %s%s", app.slots[0].when.c_str(), where.c_str());
    } else {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail.x - play_size.x - 24 * s);
        ImGui::BeginDisabled(!have_disc);
        big_button(app, "PLAY", true, play_size, &pressed);
        ImGui::EndDisabled();
        if (ImGui::IsWindowAppearing()) ImGui::SetItemDefaultFocus();
        if (pressed) app.req_boot = true;
    }
}

void page_settings(App& app) {
    Config& c = app.cfg;
    bool dirty = false;

    section_title(app, "DISPLAY");
    if (begin_rows("display")) {
#if !defined(__ANDROID__)
        row("Window size", "320x224 times this factor. F11 or Alt+Enter toggles fullscreen.");
        static const char* const kScales[] = {"1x", "2x", "3x", "4x", "5x", "6x"};
        int sc = std::clamp(c.scale, 1, 6) - 1;
        ImGui::BeginDisabled(c.fullscreen);
        if (segmented("scale", kScales, 6, &sc)) { c.scale = sc + 1; app.req_window_size = true; }
        ImGui::EndDisabled();
        row("Fullscreen", "Borderless, at the desktop resolution.");
        if (toggle("##fs", &c.fullscreen)) app.req_window_size = true;
#endif
        row("Renderer", "Graphics API used to draw the picture and this menu.");
        {
            const char* cur = c.renderer.empty() ? "Automatic" : c.renderer.c_str();
            if (ImGui::BeginCombo("##renderer", cur)) {
                if (ImGui::Selectable("Automatic", c.renderer.empty())) { c.renderer.clear(); app.req_renderer = true; }
                const int n = SDL_GetNumRenderDrivers();
                for (int i = 0; i < n; i++) {
                    const char* d = SDL_GetRenderDriver(i);
                    if (!d || std::string(d) == "software") continue;
                    const std::string label = std::string(d) == "gpu" ? "gpu (Vulkan, shader filters)" : d;
                    if (ImGui::Selectable(label.c_str(), c.renderer == d)) { c.renderer = d; app.req_renderer = true; }
                }
                ImGui::EndCombo();
            }
            muted("Active: %s", app.active_renderer.c_str());
            if (app.gpu.ok()) { ImGui::SameLine(); ImGui::PushStyleColor(ImGuiCol_Text, kGood); ImGui::TextUnformatted("· shaders ready"); ImGui::PopStyleColor(); }
        }
        row("VSync", "Waits for the monitor refresh: no tearing, slightly more latency.");
        if (toggle("##vsync", &c.vsync)) { SDL_SetRenderVSync(app.ren, c.vsync ? 1 : SDL_RENDERER_VSYNC_DISABLED); dirty = true; }
        row("Show FPS", "Frame counter in the corner while playing.");
        dirty |= toggle("##fps", &c.show_fps);
        ImGui::EndTable();
    }

    section_title(app, "GRAPHICS");
    if (begin_rows("graphics")) {
        row("Upscaling filter",
            "Pixel: hard edges. Smooth: bilinear. Sharp: crisp pixels without uneven widths. "
            "Scale2x/3x/4x: pixel-art upscalers that round off diagonal edges. "
            "GPU shaders (gpu renderer, Vulkan): xBR smooths pixel-art edges at full screen resolution, "
            "AMD FSR 1 upscales with edge-aware sampling and sharpening, CRT imitates a tube TV.");
        if (ImGui::BeginCombo("##filter", kFilterNames[c.filter])) {
            for (int i = 0; i < FILTER_COUNT; i++)
                if (ImGui::Selectable(kFilterNames[i], c.filter == i)) choose_filter(app, i);
            ImGui::EndCombo();
        }
        if (filter_needs_gpu(c.filter) && !app.gpu.ok()) {
            ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
            ImGui::TextWrapped("Not available: %s", app.gpu_why.c_str());
            ImGui::PopStyleColor();
        }
        if (c.filter == FILTER_FSR) {
            row("FSR sharpness", "Strength of the RCAS sharpening pass.");
            dirty |= ImGui::SliderInt("##fsrsharp", &c.fsr_sharpness, 0, 100, "%d%%");
        }
        if (c.filter == FILTER_CRT) {
            row("CRT mask", "Strength of the RGB phosphor pattern.");
            dirty |= ImGui::SliderInt("##crtmask", &c.crt_mask, 0, 100, "%d%%");
        }
        row("Aspect ratio", "4:3 is how a TV showed the Saturn picture.");
        static const char* const kAspects[] = {"4:3", "Square pixels", "Stretch"};
        dirty |= segmented("aspect", kAspects, ASPECT_COUNT, &c.aspect);
        row("Integer scaling", "Only whole-number zoom levels, for perfectly even pixels.");
        dirty |= toggle("##int", &c.integer_scale);
        row("Scanlines", "Darkens every other line, like a CRT.");
        dirty |= ImGui::SliderInt("##scan", &c.scanlines, 0, 100, c.scanlines ? "%d%%" : "Off");
        ImGui::EndTable();
    }

    section_title(app, "AUDIO");
    if (begin_rows("audio")) {
        row("Volume");
        if (ImGui::SliderInt("##vol", &c.volume, 0, 100, "%d%%")) { app.apply_audio_settings(); dirty = true; }
        row("Music", "CD audio tracks.");
        if (ImGui::SliderInt("##mus", &c.music_volume, 0, 100, "%d%%")) { app.apply_audio_settings(); dirty = true; }
        ImGui::EndTable();
    }

    section_title(app, "SAVE STATES");
    if (begin_rows("states")) {
        row("Resume point", "Leaving a game keeps a save state of that moment; Home then offers Continue.");
        dirty |= toggle("##autostate", &c.auto_state);
        ImGui::EndTable();
    }

    section_title(app, "EMULATION");
    if (begin_rows("emu")) {
        row("CD speed", "Faster loading. 1x matches the real drive.");
        static const char* const kSpeeds[] = {"1x (real)", "2x", "4x"};
        int sp = c.cd_speed >= 4 ? 2 : c.cd_speed >= 2 ? 1 : 0;
        if (segmented("cdspeed", kSpeeds, 3, &sp)) {
            c.cd_speed = sp == 2 ? 4.0 : sp == 1 ? 2.0 : 1.0;
            app.apply_audio_settings();
            dirty = true;
        }
        ImGui::EndTable();
    }
    if (dirty) c.save(app.cfg_path);
}

const char* rayman_hint(int a) {
    switch (a) {
    case ACT_UP: case ACT_DOWN: case ACT_LEFT: case ACT_RIGHT: return "Move";
    case ACT_START: return "Pause";
    case ACT_A: return "Action (plant a seed)";
    case ACT_B: return "Punch (hold to charge)";
    case ACT_C: return "Jump";
    case ACT_MENU: return "Open this menu";
    case ACT_FAST_FORWARD: return "Hold to run faster";
    case ACT_SAVE_STATE: return "Save a state in the current slot";
    case ACT_LOAD_STATE: return "Load the current slot";
    case ACT_MAP: return "Level map";
    default: return "";
    }
}

void page_controls(App& app) {
    Config& c = app.cfg;
#if defined(__ANDROID__)
    section_title(app, "TOUCH CONTROLS", "On-screen pad while playing. It hides while a controller is in use and comes back on a touch.");
    if (begin_rows("touch")) {
        row("Show touch controls");
        if (toggle("##touch", &c.touch_controls)) c.save(app.cfg_path);
        row("Size");
        if (ImGui::SliderInt("##tsize", &c.touch_size, 50, 160, "%d%%")) c.save(app.cfg_path);
        row("Opacity");
        if (ImGui::SliderInt("##topa", &c.touch_opacity, 10, 100, "%d%%")) c.save(app.cfg_path);
        ImGui::EndTable();
    }
    muted("Bluetooth and USB controllers work too; bindings below.");
    ImGui::Dummy(ImVec2(0, 8 * app.ui_scale));
#endif
    static int device = 0;
    const char* const kDevices[] = {"Keyboard", "Controller"};
    segmented("device", kDevices, 2, &device, 420 * app.ui_scale);
    const bool padmode = device == 1;

    if (padmode) {
        if (app.pad) {
            const SDL_GamepadType t = SDL_GetGamepadType(app.pad);
            const bool xbox = t == SDL_GAMEPAD_TYPE_XBOX360 || t == SDL_GAMEPAD_TYPE_XBOXONE;
            ImGui::PushStyleColor(ImGuiCol_Text, kGood);
            ImGui::Text("Connected: %s", SDL_GetGamepadName(app.pad));
            ImGui::PopStyleColor();
            if (!xbox) { ImGui::SameLine(); muted("(buttons are shown with Xbox names)"); }
        } else {
            ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
            ImGui::TextWrapped("No controller connected. Plug in an Xbox controller (USB, Bluetooth or the wireless adapter); "
                               "it is picked up automatically.");
            ImGui::PopStyleColor();
        }
        muted("In this menu: D-pad/stick to move, A to select, B to go back, LB/RB to switch pages.");
    } else {
        muted("Click a binding, then press the new key. Waits 5 seconds.");
    }

    const Uint64 now = SDL_GetTicksNS();
    if (app.capture_action >= 0 && now > app.capture_deadline) app.capture_action = -1;

    if (ImGui::BeginTable("binds", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_PadOuterX)) {
        ImGui::TableSetupColumn("Saturn", ImGuiTableColumnFlags_WidthStretch, 0.9f);
        ImGui::TableSetupColumn("In Rayman", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn(padmode ? "Controller" : "Key", ImGuiTableColumnFlags_WidthStretch, 1.3f);
        ImGui::TableHeadersRow();
        for (int a = 0; a < ACT_COUNT; a++) {
            ImGui::PushID(a);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            if (a < kSaturnActions) ImGui::Text("%s", action_name(a));
            else { ImGui::PushStyleColor(ImGuiCol_Text, kCyan); ImGui::Text("%s", action_name(a)); ImGui::PopStyleColor(); }
            ImGui::TableSetColumnIndex(1);
            ImGui::AlignTextToFramePadding();
            muted("%s", rayman_hint(a));
            ImGui::TableSetColumnIndex(2);
            const bool capturing = app.capture_action == a && app.capture_pad == padmode;
            std::string label;
            if (capturing) label = padmode ? "Press a button..." : "Press a key...";
            else label = padmode ? pad_button_label(c.pad[a]) : key_label(c.keys[a]);
            const float clear_w = ImGui::GetFrameHeight();
            if (capturing) ImGui::PushStyleColor(ImGuiCol_Button, col4(rgba(90, 76, 20)));
            if (ImGui::Button(label.c_str(), ImVec2(ImGui::GetContentRegionAvail().x - clear_w - 6, 0))) {
                if (capturing) app.capture_action = -1;
                else {
                    app.capture_action = a;
                    app.capture_pad = padmode;
                    app.capture_deadline = now + 5000000000ull;
                }
            }
            if (capturing) ImGui::PopStyleColor();
            ImGui::SameLine(0, 6);
            if (ImGui::Button("x", ImVec2(clear_w, 0))) {
                if (padmode) c.pad[a] = kPadNone;
                else c.keys[a] = SDL_SCANCODE_UNKNOWN;
                c.save(app.cfg_path);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Clear");
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    if (padmode) {
        section_title(app, "STICK");
        if (begin_rows("stick")) {
            row("Left stick moves", "Use the left stick as the Saturn D-pad.");
            if (toggle("##stick", &c.stick_as_dpad)) c.save(app.cfg_path);
            row("Dead zone", "How far the stick must move before it counts.");
            if (ImGui::SliderInt("##dz", &c.deadzone, 10, 80, "%d%%")) c.save(app.cfg_path);
            ImGui::EndTable();
        }
    }
    ImGui::Dummy(ImVec2(0, 4));
    if (ImGui::Button(padmode ? "Reset controller to defaults" : "Reset keyboard to defaults")) {
        if (padmode) c.default_pad();
        else c.default_keys();
        c.save(app.cfg_path);
    }
}

void page_saves(App& app) {
    namespace fs = std::filesystem;
    BackupLib& bup = app.s.backup_lib;
    const fs::path save_file = u8_to_path(bup.path());
    const fs::path backups = u8_to_path(app.saves_dir()) / "backups";
    static std::string pending_delete, pending_restore;

    auto make_backup = [&](const char* why) -> bool {
        std::error_code ec;
        if (!fs::exists(save_file, ec)) return false;
        fs::create_directories(backups, ec);
        const fs::path dst = backups / ("backup_internal-" + now_stamp() + (why ? std::string("-") + why : "") + ".tmbk");
        fs::copy_file(save_file, dst, fs::copy_options::overwrite_existing, ec);
        return !ec;
    };

    const auto& entries = bup.entries();
    ImGui::Text("Internal backup memory");
    ImGui::SameLine();
    muted("·  %zu save%s  ·  %u of %u blocks used", entries.size(), entries.size() == 1 ? "" : "s", bup.blocks_used(),
          BackupLib::kTotalBlocks);
    muted("%s", bup.path().c_str());
    if (app.booted) muted("The game reads its saves when it starts: after a change here, use Reset on Home.");

    section_title(app, "SAVES");
    if (entries.empty()) {
        muted("No saves yet. Rayman saves to the Saturn's internal memory from its save screen.");
    } else if (ImGui::BeginTable("saves", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_PadOuterX)) {
        ImGui::TableSetupColumn("File", ImGuiTableColumnFlags_WidthStretch, 1.1f);
        ImGui::TableSetupColumn("Comment", ImGuiTableColumnFlags_WidthStretch, 1.1f);
        ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthStretch, 0.6f);
        ImGui::TableSetupColumn("Saved", ImGuiTableColumnFlags_WidthStretch, 1.1f);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthStretch, 0.6f);
        ImGui::TableHeadersRow();
        for (const auto& e : entries) {
            ImGui::PushID(e.name.c_str());
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(e.name.c_str());
            ImGui::TableSetColumnIndex(1);
            std::string cm;
            for (u8 ch : e.comment) if (ch >= 0x20 && ch < 0x7F) cm.push_back(char(ch)); else if (!ch) break;
            ImGui::AlignTextToFramePadding();
            muted("%s", cm.c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::AlignTextToFramePadding();
            muted("%zu bytes", e.data.size());
            ImGui::TableSetColumnIndex(3);
            ImGui::AlignTextToFramePadding();
            muted("%s", fmt_bup_date(e.date).c_str());
            ImGui::TableSetColumnIndex(4);
            if (ImGui::Button("Delete", ImVec2(-FLT_MIN, 0))) {
                pending_delete = e.name;
                ImGui::OpenPopup("Delete save?");
            }
            if (ImGui::BeginPopupModal("Delete save?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::Dummy(ImVec2(0, 4));
                ImGui::Text("  Delete \"%s\"?  ", pending_delete.c_str());
                muted("  A copy of all saves is kept in saves/backups first.  ");
                ImGui::Dummy(ImVec2(0, 4));
                if (ImGui::Button("Delete", ImVec2(140 * app.ui_scale, 0))) {
                    make_backup("before-delete");
                    if (bup.remove(pending_delete)) app.show_toast("Deleted " + pending_delete);
                    pending_delete.clear();
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancel", ImVec2(140 * app.ui_scale, 0))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    ImGui::Dummy(ImVec2(0, 2));
    if (ImGui::Button("Back up now")) app.show_toast(make_backup(nullptr) ? "Backup created" : "Nothing to back up yet");
    ImGui::SameLine();
    if (ImGui::Button("Open saves folder")) {
        std::error_code ec;
        fs::create_directories(u8_to_path(app.saves_dir()), ec);
        std::string url = "file:///" + path_to_u8(fs::absolute(u8_to_path(app.saves_dir()), ec));
        std::replace(url.begin(), url.end(), '\\', '/');
        SDL_OpenURL(url.c_str());
    }

    section_title(app, "BACKUPS", "Copies of the whole backup memory. Restoring one replaces the current saves.");
    std::vector<fs::path> list;
    {
        std::error_code ec;
        for (auto it = fs::directory_iterator(backups, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            if (it->path().extension() == ".tmbk") list.push_back(it->path());
    }
    std::sort(list.rbegin(), list.rend());
    if (list.empty()) muted("No backups yet.");
    int shown = 0;
    for (const auto& p : list) {
        if (++shown > 12) { muted("... and %zu older", list.size() - 12); break; }
        ImGui::PushID(path_to_u8(p).c_str());
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(path_to_u8(p.filename()).c_str());
        ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.75f);
        if (ImGui::Button("Restore", ImVec2(-FLT_MIN, 0))) {
            pending_restore = path_to_u8(p);
            ImGui::OpenPopup("Restore backup?");
        }
        if (ImGui::BeginPopupModal("Restore backup?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::Dummy(ImVec2(0, 4));
            ImGui::Text("  Replace the current saves with this backup?  ");
            muted("  The current saves are backed up first.  ");
            ImGui::Dummy(ImVec2(0, 4));
            if (ImGui::Button("Restore", ImVec2(140 * app.ui_scale, 0))) {
                make_backup("before-restore");
                std::error_code ec;
                fs::create_directories(save_file.parent_path(), ec);
                fs::copy_file(u8_to_path(pending_restore), save_file, fs::copy_options::overwrite_existing, ec);
                bup.reload();
                app.show_toast(ec ? "Restore failed: " + ec.message() : std::string("Backup restored"));
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(140 * app.ui_scale, 0))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
}

void cheat_card(App& app, const char* id, const char* title, const char* desc, bool* v) {
    const float s = app.ui_scale;
    ImGui::PushID(id);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col4(*v ? rgba(44, 40, 30) : kPanel));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16 * s, 12 * s));
    ImGui::BeginChild("card", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PushFont(app.font_bold, 19.0f);
    ImGui::TextUnformatted(title);
    ImGui::PopFont();
    ImGui::SameLine(ImGui::GetWindowWidth() - 16 * s - ImGui::GetFrameHeight() * 1.52f);
    if (toggle("##on", v)) app.cfg.save(app.cfg_path);
    muted("%s", desc);
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImGui::PopID();
}

void page_cheats(App& app) {
    Config& c = app.cfg;
    muted("For Rayman (USA) T-17701G. Changes apply at once, also in the middle of a level.");
    if (app.booted && !app.s.cheats.active) {
        ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
        ImGui::TextWrapped("The running disc is %s, not T-17701G: cheats are disabled for it.", app.s.game_id.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(0, 4));
    cheat_card(app, "lives", "Infinite lives", "Losing a life gives it straight back: the counter never goes down.", &c.cheat_lives);
    cheat_card(app, "health", "Infinite health", "Hits still knock Rayman back, but never take away a hit point.",
               &c.cheat_health);
    cheat_card(app, "powers", "All powers",
               "Betilla's powers from the start, kept for good: telescopic fist, hanging on ledges, "
               "swinging from rings, helicopter hair, running.", &c.cheat_powers);
    cheat_card(app, "gold", "Golden fist", "Every punch throws the golden fist.", &c.cheat_gold_fist);
    cheat_card(app, "heli", "Infinite helicopter",
               "The helicopter never runs out and holds its height: Up climbs, Down sinks. Needs the helicopter power.",
               &c.cheat_heli);
    cheat_card(app, "double", "Double jump",
               "Press jump again in the air to jump once more. With the helicopter power, the press after that "
               "starts the helicopter.", &c.cheat_double_jump);
    cheat_card(app, "jump", "Super jump", "Every jump launches Rayman higher.", &c.cheat_jump);
    if (c.cheat_jump) {
        ImGui::Indent(16 * app.ui_scale);
        static const char* const kBoost[] = {"1.2x", "1.5x", "2x", "3x"};
        static const int kPct[] = {120, 150, 200, 300};
        int b = c.jump_pct >= 300 ? 3 : c.jump_pct >= 200 ? 2 : c.jump_pct >= 150 ? 1 : 0;
        const float w = std::min(560 * app.ui_scale, ImGui::GetContentRegionAvail().x);
        if (segmented("boost", kBoost, 4, &b, w)) { c.jump_pct = kPct[b]; c.save(app.cfg_path); }
        muted("How much faster Rayman leaves the ground. 2x jumps about 2.5 times as high; "
              "no jump goes past the top of the level.");
        ImGui::Unindent(16 * app.ui_scale);
    }
}

// ---------------------------------------------------------------- save states

// Thumbnail (or an empty frame) fitted into `size`, keeping 4:3.
void slot_picture(App& app, const App::SlotInfo& si, ImVec2 size) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), rgba(10, 12, 24), 6 * app.ui_scale);
    if (si.thumb) {
        dl->AddImageRounded(tex_id(si.thumb), p, ImVec2(p.x + size.x, p.y + size.y), ImVec2(0, 0), ImVec2(1, 1),
                            IM_COL32_WHITE, 6 * app.ui_scale);
    } else {
        const char* t = si.exists ? "(no picture)" : "Empty";
        const ImVec2 ts = ImGui::CalcTextSize(t);
        dl->AddText(ImVec2(p.x + (size.x - ts.x) * 0.5f, p.y + (size.y - ts.y) * 0.5f), rgba(90, 98, 130), t);
    }
    ImGui::Dummy(size);
}

void page_states(App& app) {
    Config& c = app.cfg;
    const float s = app.ui_scale;
    static int pending_delete = -1;
    muted("A save state keeps the exact moment of play, anywhere in a level. %s saves and %s loads slot %d.",
          key_label(c.keys[ACT_SAVE_STATE]).c_str(), key_label(c.keys[ACT_LOAD_STATE]).c_str(), c.state_slot);
    if (!app.booted) muted("Loading a state starts the game first.");

    // Resume point (automatic)
    const App::SlotInfo& r = app.slots[0];
    section_title(app, "RESUME POINT", "Saved automatically when you leave a game (Settings > Save states).");
    {
        slot_picture(app, r, ImVec2(160 * s, 112 * s));
        ImGui::SameLine(0, 16 * s);
        ImGui::BeginGroup();
        ImGui::PushFont(app.font_bold, 17.0f);
        ImGui::TextUnformatted(r.exists ? r.when.c_str() : "None yet");
        ImGui::PopFont();
        if (r.exists) muted("%s", r.level.empty() ? "Outside a level" : Mapper::level_title(r.level).c_str());
        ImGui::BeginDisabled(!r.exists);
        if (ImGui::Button("Load##r", ImVec2(120 * s, 0))) app.load_state_slot(0);
        ImGui::EndDisabled();
        ImGui::EndGroup();
    }

    section_title(app, "SLOTS", "Click a slot to make it the one the keys use.");
    const int cols = 4;
    const float gap = 14 * s;
    const float cw = (ImGui::GetContentRegionAvail().x - gap * (cols - 1)) / cols;
    for (int i = 1; i <= kStateSlots; i++) {
        App::SlotInfo& si = app.slots[i];
        if ((i - 1) % cols) ImGui::SameLine(0, gap);
        ImGui::PushID(i);
        const bool cur = c.state_slot == i;
        ImGui::PushStyleColor(ImGuiCol_ChildBg, col4(cur ? rgba(44, 40, 30) : kPanel));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10 * s, 10 * s));
        ImGui::BeginChild("slot", ImVec2(cw, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
        const float iw = ImGui::GetContentRegionAvail().x;
        const ImVec2 pic(iw, iw * 0.7f);
        const ImVec2 pp = ImGui::GetCursorScreenPos();
        slot_picture(app, si, pic);
        ImGui::SetCursorScreenPos(pp);
        if (ImGui::InvisibleButton("pick", pic)) { c.state_slot = i; c.save(app.cfg_path); }
        if (cur) ImGui::GetWindowDrawList()->AddRect(pp, ImVec2(pp.x + pic.x, pp.y + pic.y), kAccentU, 6 * s, 2.0f * s);
        ImGui::PushFont(app.font_bold, 16.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, cur ? kAccent : kText);
        ImGui::Text("Slot %d", i);
        ImGui::PopStyleColor();
        ImGui::PopFont();
        if (si.exists) {
            muted("%s", si.when.c_str());
            muted("%s", si.level.empty() ? "-" : Mapper::level_title(si.level).c_str());
        } else {
            muted(" ");
            muted(" ");
        }
        const float bw = (ImGui::GetContentRegionAvail().x - 6 * s * 2) / 3;
        // narrow cards: keep the three labels whole
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2 * s, ImGui::GetStyle().FramePadding.y));
        ImGui::BeginDisabled(!app.booted);
        if (ImGui::Button("Save", ImVec2(bw, 0))) { c.state_slot = i; app.save_state_slot(i); c.save(app.cfg_path); }
        ImGui::EndDisabled();
        ImGui::SameLine(0, 6 * s);
        ImGui::BeginDisabled(!si.exists);
        if (ImGui::Button("Load", ImVec2(bw, 0))) { c.state_slot = i; c.save(app.cfg_path); app.load_state_slot(i); }
        ImGui::SameLine(0, 6 * s);
        const bool wide = ImGui::CalcTextSize("Delete").x + 4 * s <= bw;
        if (ImGui::Button(wide ? "Delete" : "Del", ImVec2(bw, 0))) { pending_delete = i; ImGui::OpenPopup("Delete state?"); }
        ImGui::EndDisabled();
        ImGui::PopStyleVar();
        if (ImGui::BeginPopupModal("Delete state?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::Text("  Delete the state in slot %d?  ", pending_delete);
            ImGui::Dummy(ImVec2(0, 4));
            if (ImGui::Button("Delete", ImVec2(120 * s, 0))) {
                app.delete_state_slot(pending_delete);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(120 * s, 0))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        ImGui::PopID();
    }
}

// ---------------------------------------------------------------- maps

// Uploads an RGBA image as a texture, halving it until it fits the renderer.
SDL_Texture* make_texture(App& app, std::vector<u32> img, int w, int h, int& out_w, int& out_h) {
    const int max = int(SDL_GetNumberProperty(SDL_GetRendererProperties(app.ren), SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 4096));
    while ((w > max || h > max) && w > 1 && h > 1) {
        const int nw = w / 2, nh = h / 2;
        std::vector<u32> half(size_t(nw) * nh);
        for (int y = 0; y < nh; y++)
            for (int x = 0; x < nw; x++) half[size_t(y) * nw + x] = img[size_t(y * 2) * w + x * 2];
        img.swap(half);
        w = nw;
        h = nh;
    }
    out_w = w;
    out_h = h;
    if (w <= 0 || h <= 0) return nullptr;
    SDL_Texture* t = SDL_CreateTexture(app.ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (!t) return nullptr;
    SDL_UpdateTexture(t, nullptr, img.data(), w * 4);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST);
    return t;
}

void level_map_view(App& app) {
    const float s = app.ui_scale;
    const bool live = app.view_id.empty();
    LevelMap& m = live ? app.mapper.map : app.viewed;
    if (!live && app.viewed.id != app.view_id) {
        if (!app.viewed.load_png(app.mapper.png_path(app.view_id))) app.viewed.clear();
        app.viewed.id = app.view_id;
    }

    // Texture follows the map (re-uploaded only when it changed)
    const std::string key = (live ? "live:" : "view:") + m.id;
    if (app.map_tex_id != key || app.map_tex_version != m.version) {
        if (app.map_tex) SDL_DestroyTexture(app.map_tex);
        app.map_tex = nullptr;
        int w = 0, h = 0;
        std::vector<u32> img = m.flatten(w, h);
        if (w > 0 && h > 0) app.map_tex = make_texture(app, std::move(img), w, h, app.map_tex_w, app.map_tex_h);
        if (app.map_tex_id != key) { app.map_zoom = 0; app.map_pan_x = app.map_pan_y = 0; }
        app.map_tex_id = key;
        app.map_tex_version = m.version;
    }

    // Header
    ImGui::PushFont(app.font_bold, 18.0f);
    ImGui::TextUnformatted(m.id.empty() ? "Not in a level" : Mapper::level_title(m.id).c_str());
    ImGui::PopFont();
    if (!live) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Back to the current level")) app.view_id.clear();
    }
    if (m.empty()) {
        muted("%s", live ? "The map draws itself as you explore a level. Play for a moment, then open it again."
                         : "This map has not been explored yet.");
        return;
    }
    muted("Explored area %d x %d pixels  ·  mouse wheel zooms, drag to move, right stick pans", m.x1, m.y1);

    // Canvas
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const ImVec2 size(avail.x, std::max(avail.y - 8 * s, 100.0f));
    ImGui::InvisibleButton("canvas", size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, ImVec2(a.x + size.x, a.y + size.y), rgba(8, 10, 20), 8 * s);
    if (!app.map_tex) return;
    const float mw = float(m.x1), mh = float(m.y1);  // level pixels (texture may be halved)
    const float fit = std::min(size.x / mw, size.y / mh);
    if (app.map_zoom <= 0) app.map_zoom = fit;
    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsItemHovered() && io.MouseWheel != 0) {
        const float old = app.map_zoom;
        app.map_zoom = std::clamp(app.map_zoom * (io.MouseWheel > 0 ? 1.25f : 0.8f), fit * 0.5f, 8.0f);
        // keep the point under the mouse in place
        const float mx = io.MousePos.x - a.x - size.x * 0.5f - app.map_pan_x, my = io.MousePos.y - a.y - size.y * 0.5f - app.map_pan_y;
        app.map_pan_x -= mx * (app.map_zoom / old - 1.0f);
        app.map_pan_y -= my * (app.map_zoom / old - 1.0f);
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        app.map_pan_x += io.MouseDelta.x;
        app.map_pan_y += io.MouseDelta.y;
    }
    if (app.pad) {
        const float rx = SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_RIGHTX) / 32767.0f;
        const float ry = SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_RIGHTY) / 32767.0f;
        if (std::fabs(rx) > 0.2f) app.map_pan_x -= rx * 14 * s;
        if (std::fabs(ry) > 0.2f) app.map_pan_y -= ry * 14 * s;
        const float lt = SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) / 32767.0f;
        const float rt = SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) / 32767.0f;
        if (rt > 0.3f) app.map_zoom = std::min(app.map_zoom * 1.03f, 8.0f);
        if (lt > 0.3f) app.map_zoom = std::max(app.map_zoom / 1.03f, fit * 0.5f);
    }
    const float z = app.map_zoom;
    const ImVec2 o(a.x + size.x * 0.5f + app.map_pan_x - mw * z * 0.5f, a.y + size.y * 0.5f + app.map_pan_y - mh * z * 0.5f);
    dl->PushClipRect(a, ImVec2(a.x + size.x, a.y + size.y), true);
    dl->AddImage(tex_id(app.map_tex), o, ImVec2(o.x + mw * z, o.y + mh * z));
    if (live && app.mapper.in_level && app.mapper.cam_valid) {
        // Camera frame and a pulsing marker on Rayman
        const Mapper& mp = app.mapper;
        dl->AddRect(ImVec2(o.x + mp.cam_x * z, o.y + mp.cam_y * z),
                    ImVec2(o.x + (mp.cam_x + app.s.vdp2.frame_w) * z, o.y + (mp.cam_y + app.s.vdp2.frame_h) * z),
                    rgba(255, 255, 255, 90), 0, 1.5f * s);
        const ImVec2 rp(o.x + mp.ray_x * z, o.y + mp.ray_y * z);
        const float pulse = 0.5f + 0.5f * std::sin(float(ImGui::GetTime()) * 6.0f);
        dl->AddCircleFilled(rp, (7 + 4 * pulse) * s, rgba(255, 210, 63, int(90 + 80 * pulse)));
        dl->AddCircleFilled(rp, 5 * s, kAccentU);
        dl->AddCircle(rp, 5 * s, rgba(26, 22, 8), 0, 2 * s);
    }
    dl->PopClipRect();
}

void world_map_view(App& app) {
    namespace fs = std::filesystem;
    const float s = app.ui_scale;
    if (app.map_thumbs_dirty) {
        app.map_thumbs_dirty = false;
        app.mapper.flush();
        for (auto& [k, t] : app.map_thumbs)
            if (t) SDL_DestroyTexture(t);
        app.map_thumbs.clear();
        for (const Mapper::World& w : Mapper::kWorlds)
            for (int i = 1; i <= w.maps; i++) {
                char id[8];
                std::snprintf(id, sizeof(id), "%s%02d", w.code, i);
                std::error_code ec;
                if (!fs::exists(u8_to_path(app.mapper.png_path(id)), ec)) continue;
                LevelMap lm;
                if (!lm.load_png(app.mapper.png_path(id))) continue;
                int mw = 0, mh = 0;
                std::vector<u32> img = lm.flatten(mw, mh);
                // shrink to about 240 px wide for the overview
                const int step = std::max(1, mw / 240);
                const int tw = std::max(1, mw / step), th = std::max(1, mh / step);
                std::vector<u32> small(size_t(tw) * th);
                for (int y = 0; y < th; y++)
                    for (int x = 0; x < tw; x++) small[size_t(y) * tw + x] = img[size_t(y * step) * mw + x * step];
                int ow, oh;
                app.map_thumbs[id] = make_texture(app, std::move(small), tw, th, ow, oh);
                if (app.map_thumbs[id]) SDL_SetTextureScaleMode(app.map_thumbs[id], SDL_SCALEMODE_LINEAR);
            }
    }
    int explored = 0, total = 0;
    for (const Mapper::World& w : Mapper::kWorlds) total += w.maps;
    explored = int(app.map_thumbs.size());
    muted("%d of %d level maps explored. Pick one to open it.", explored, total);

    const float box_w = 128 * s, box_h = 76 * s, gap = 8 * s;
    for (const Mapper::World& w : Mapper::kWorlds) {
        section_title(app, w.name);
        const float avail = ImGui::GetContentRegionAvail().x;
        const int per_row = std::max(1, int((avail + gap) / (box_w + gap)));
        for (int i = 1; i <= w.maps; i++) {
            char id[8];
            std::snprintf(id, sizeof(id), "%s%02d", w.code, i);
            if ((i - 1) % per_row) ImGui::SameLine(0, gap);
            ImGui::PushID(id);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            auto it = app.map_thumbs.find(id);
            const bool have = it != app.map_thumbs.end() && it->second;
            if (ImGui::InvisibleButton("lvl", ImVec2(box_w, box_h)) && have) {
                app.view_id = (app.mapper.in_level && app.mapper.level == id) ? "" : id;
                app.viewed.id.clear();
            }
            const bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p, ImVec2(p.x + box_w, p.y + box_h), hov ? kPanelHi : kPanel, 6 * s);
            if (have) {
                float tw = 0, th = 0;
                SDL_GetTextureSize(it->second, &tw, &th);
                const float k = std::min((box_w - 8 * s) / tw, (box_h - 8 * s) / th);
                const ImVec2 c(p.x + box_w * 0.5f, p.y + box_h * 0.5f);
                dl->AddImage(tex_id(it->second), ImVec2(c.x - tw * k * 0.5f, c.y - th * k * 0.5f), ImVec2(c.x + tw * k * 0.5f, c.y + th * k * 0.5f));
            } else {
                dl->AddText(ImVec2(p.x + box_w * 0.5f - 4 * s, p.y + box_h * 0.5f - 9 * s), rgba(80, 88, 120), "?");
            }
            char num[8];
            std::snprintf(num, sizeof(num), "%d", i);
            dl->AddRectFilled(ImVec2(p.x + 4 * s, p.y + 4 * s), ImVec2(p.x + 26 * s, p.y + 22 * s), rgba(0, 0, 0, 160), 4 * s);
            dl->AddText(ImVec2(p.x + 9 * s, p.y + 5 * s), rgba(230, 234, 248), num);
            if (app.mapper.in_level && app.mapper.level == id) {
                dl->AddRect(p, ImVec2(p.x + box_w, p.y + box_h), kAccentU, 6 * s, 2.5f * s);
                dl->AddText(ImVec2(p.x + box_w - 62 * s, p.y + box_h - 20 * s), kAccentU, "you are here");
            }
            ImGui::PopID();
        }
    }
}

void page_map(App& app) {
    static int tab = 0;
    static const char* const kTabs[] = {"Level map", "World map"};
    if (!app.view_id.empty()) tab = 0;
    const int before = tab;
    segmented("maptab", kTabs, 2, &tab, 360 * app.ui_scale);
    if (tab == 1 && before != 1) app.map_thumbs_dirty = true;
    if (tab == 1 && before == 1 && ImGui::IsWindowAppearing()) app.map_thumbs_dirty = true;
    ImGui::Dummy(ImVec2(0, 4 * app.ui_scale));
    if (tab == 0) {
        level_map_view(app);
    } else {
        ImGui::BeginChild("worlds", ImVec2(0, 0));
        world_map_view(app);
        if (!app.view_id.empty()) tab = 0;
        ImGui::EndChild();
    }
}

// ---------------------------------------------------------------- frame

void nav_item(App& app, int page) {
    const float s = app.ui_scale;
    const bool sel = app.page == page;
    ImGui::PushID(page);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 size(ImGui::GetContentRegionAvail().x, 44 * s);
    if (ImGui::InvisibleButton("nav", size)) app.page = page;
    const bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (sel || hov) dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), sel ? kPanel : rgba(24, 29, 52), 8 * s);
    if (sel) dl->AddRectFilled(ImVec2(p.x, p.y + 10 * s), ImVec2(p.x + 3 * s, p.y + size.y - 10 * s), kAccentU, 2 * s);
    ImGui::PushFont(app.font_bold, 16.0f);
    std::string label = kPageNames[page];
    std::transform(label.begin(), label.end(), label.begin(), [](unsigned char ch) { return char(std::toupper(ch)); });
    const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
    dl->AddText(ImVec2(p.x + 16 * s, p.y + (size.y - ts.y) * 0.5f), sel ? kAccentU : (hov ? rgba(230, 234, 248) : rgba(150, 158, 190)),
                label.c_str());
    ImGui::PopFont();
    ImGui::PopID();
}

#if defined(__ANDROID__)
// Built-in browser for the disc image: Android has no desktop file dialog that
// returns a real path, and the .cue needs its .bin files next to it.
void disc_browser(App& app) {
    namespace fs = std::filesystem;
    const float s = app.ui_scale;
    static Uint64 access_checked = 0;
    static bool access = false;
    static std::string listed;
    static std::vector<std::pair<std::string, bool>> entries;  // name, is folder
    const Uint64 now = SDL_GetTicksNS();
    if (now - access_checked > 1000000000ull || access_checked == 0) {
        const bool before = access;
        access = android::has_file_access();
        access_checked = now;
        if (access != before) listed.clear();
    }

    section_title(app, "CHOOSE YOUR DISC IMAGE", "Pick the .cue file of your Rayman (USA) disc; its .bin files must be in the same folder.");
    if (!access) {
        ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
        ImGui::TextWrapped("ThunderMan needs permission to read files to open a disc image from your storage.");
        ImGui::PopStyleColor();
        if (ImGui::Button("Allow access to files", ImVec2(360 * s, 0))) android::request_file_access();
        muted("Turn on \"Allow access to manage all files\" for ThunderMan, then come back.");
        ImGui::Dummy(ImVec2(0, 8 * s));
    }

    const std::string root = android::storage_root();
    if (ImGui::Button("Up", ImVec2(110 * s, 0))) {
        const fs::path parent = u8_to_path(app.browse_dir).parent_path();
        if (!parent.empty()) app.browse_dir = path_to_u8(parent);
    }
    ImGui::SameLine();
    if (ImGui::Button("Storage", ImVec2(150 * s, 0))) app.browse_dir = root;
    ImGui::SameLine();
    if (ImGui::Button("Download", ImVec2(160 * s, 0))) app.browse_dir = root + "/Download";
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(140 * s, 0))) app.browser_open = false;
    muted("%s", app.browse_dir.c_str());

    if (listed != app.browse_dir) {
        listed = app.browse_dir;
        entries.clear();
        std::error_code ec;
        for (fs::directory_iterator it(u8_to_path(listed), fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
             it.increment(ec)) {
            const std::string name = path_to_u8(it->path().filename());
            if (name.empty() || name[0] == '.') continue;
            std::error_code e2;
            if (it->is_directory(e2)) { entries.push_back({name, true}); continue; }
            std::string ext = path_to_u8(it->path().extension());
            for (char& ch : ext) ch = char(std::tolower(u8(ch)));
            if (ext == ".cue") entries.push_back({name, false});
        }
        std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
            if (a.second != b.second) return a.second;  // folders first
            std::string x = a.first, y = b.first;
            for (char& ch : x) ch = char(std::tolower(u8(ch)));
            for (char& ch : y) ch = char(std::tolower(u8(ch)));
            return x < y;
        });
    }

    ImGui::BeginChild("files", ImVec2(0, 0), ImGuiChildFlags_Borders);
    if (entries.empty()) muted(access ? "No folders or .cue files here." : "Nothing to show yet.");
    const float row_h = ImGui::GetFrameHeight() * 1.5f;
    for (const auto& [name, dir] : entries) {
        ImGui::PushStyleColor(ImGuiCol_Text, dir ? kText : kAccent);
        const std::string label = dir ? "[ ]  " + name : "(o)  " + name;
        if (ImGui::Selectable(label.c_str(), false, 0, ImVec2(0, row_h))) {
            const std::string full = path_to_u8(u8_to_path(app.browse_dir) / u8_to_path(name));
            if (dir) {
                app.browse_dir = full;
            } else {
                std::lock_guard<std::mutex> lk(app.dialog_mtx);
                app.dialog_result = full;
                app.dialog_done = true;
                app.browser_open = false;
            }
        }
        ImGui::PopStyleColor();
    }
    // Drag to scroll with a finger
    if (ImGui::IsWindowHovered() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 6.0f * s))
        ImGui::SetScrollY(ImGui::GetScrollY() - ImGui::GetIO().MouseDelta.y);
    ImGui::EndChild();
}
#endif

void draw_menu(App& app) {
    const float s = app.ui_scale;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::SetNextWindowBgAlpha(app.booted ? 0.0f : 1.0f);
    ImGui::Begin("##menu", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoBringToFrontOnFocus);
    const double t = ImGui::GetTime();
    ImDrawList* bg = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
    const float side_w = 250 * s;

    // Content background: storm art in the launcher, the dimmed game in-game
    const ImVec2 ca(wp.x + side_w, wp.y), cb(wp.x + ws.x, wp.y + ws.y);
    if (app.booted) {
        bg->AddRectFilled(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), rgba(8, 10, 22, 205));
    } else if (app.page == PAGE_HOME) {
        draw_storm(bg, ca, cb, t);
        bg->AddRectFilledMultiColor(ca, ImVec2(cb.x, ca.y + ws.y * 0.55f), rgba(18, 22, 40, 250), rgba(18, 22, 40, 250),
                                    rgba(18, 22, 40, 0), rgba(18, 22, 40, 0));
    } else {
        bg->AddRectFilled(ca, cb, kContent);
    }

    // Sidebar
    bg->AddRectFilled(wp, ImVec2(wp.x + side_w, wp.y + ws.y), app.booted ? rgba(13, 16, 30, 235) : kSidebar);
    bg->AddLine(ImVec2(wp.x + side_w, wp.y), ImVec2(wp.x + side_w, wp.y + ws.y), kLine);
    ImGui::SetCursorPos(ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16 * s, 18 * s));
    ImGui::BeginChild("sidebar", ImVec2(side_w, ws.y), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        draw_logo(dl, p, 46 * s);
        ImGui::PushFont(app.font_title, 21.0f);
        dl->AddText(ImVec2(p.x + 58 * s, p.y + 2 * s), kAccentU, "THUNDERMAN");
        ImGui::PopFont();
        ImGui::PushFont(app.font_body, 13.5f);
        dl->AddText(ImVec2(p.x + 58 * s, p.y + 27 * s), rgba(150, 158, 190), "Rayman  ·  Sega Saturn");
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, 66 * s));
        for (int pg = 0; pg < PAGE_COUNT; pg++) nav_item(app, pg);

        // Footer
        const float fy = ImGui::GetWindowHeight() - 86 * s;
        if (ImGui::GetCursorPosY() < fy) ImGui::SetCursorPosY(fy);
        const ImVec2 f = ImGui::GetCursorScreenPos();
        dl->AddLine(ImVec2(f.x, f.y), ImVec2(f.x + ImGui::GetContentRegionAvail().x, f.y), kLine);
        ImGui::Dummy(ImVec2(0, 6 * s));
        const char* pn = app.pad ? SDL_GetGamepadName(app.pad) : nullptr;
        ImGui::PushStyleColor(ImGuiCol_Text, pn ? kGood : kMuted);
#if defined(__ANDROID__)
        ImGui::TextUnformatted(pn ? "Controller ready" : "Touch controls");
        ImGui::PopStyleColor();
        ImGui::PushFont(app.font_body, 13.0f);
        muted("%s", pn ? pn : "Pair a Bluetooth controller any time");
        muted("v%s  ·  %s", TM_VERSION, app.booted ? "Back: return to game" : "Back / MENU: menu in game");
#else
        ImGui::TextUnformatted(pn ? "Controller ready" : "Keyboard");
        ImGui::PopStyleColor();
        ImGui::PushFont(app.font_body, 13.0f);
        muted("%s", pn ? pn : "Connect an Xbox controller any time");
        muted("v%s  ·  %s", TM_VERSION, app.booted ? "Esc / View: back to game" : "Esc / View: menu in game");
#endif
        ImGui::PopFont();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    // Header + page
    ImGui::SetCursorPos(ImVec2(side_w, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(40 * s, 0));
    ImGui::BeginChild("content", ImVec2(ws.x - side_w, ws.y), ImGuiChildFlags_AlwaysUseWindowPadding);
    {
        ImGui::Dummy(ImVec2(0, 14 * s));
        ImGui::PushFont(app.font_bold, 16.0f);
        ImGui::TextUnformatted(kPageNames[app.page]);
        ImGui::PopFont();
        ImGui::SameLine(0, 18 * s);
        ImGui::PushFont(app.font_body, 13.0f);
        ImGui::AlignTextToFramePadding();
        muted("%s", app.cfg.disc.empty() ? "no disc" : app.cfg.disc.c_str());
        ImGui::PopFont();
        const ImVec2 lp = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddLine(ImVec2(lp.x - 40 * s, lp.y), ImVec2(lp.x + ImGui::GetContentRegionAvail().x + 40 * s, lp.y), kLine);
        ImGui::Dummy(ImVec2(0, 14 * s));

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        const bool fixed = app.page == PAGE_HOME || app.page == PAGE_MAP;
        ImGui::BeginChild("page", ImVec2(0, 0), 0, fixed ? ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse : 0);
#if defined(__ANDROID__)
        if (app.browser_open) { disc_browser(app); } else
#endif
        switch (app.page) {
        case PAGE_HOME: page_home(app); break;
        case PAGE_SETTINGS: page_settings(app); break;
        case PAGE_CONTROLS: page_controls(app); break;
        case PAGE_SAVES: page_saves(app); break;
        case PAGE_CHEATS: page_cheats(app); break;
        case PAGE_STATES: page_states(app); break;
        case PAGE_MAP: page_map(app); break;
        }
        ImGui::Dummy(ImVec2(0, 20 * s));
#if defined(__ANDROID__)
        // Drag to scroll with a finger (not while a control is being used)
        if (!fixed && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && !ImGui::IsAnyItemActive() &&
            ImGui::IsMouseDragging(ImGuiMouseButton_Left, 6.0f * s))
            ImGui::SetScrollY(ImGui::GetScrollY() - ImGui::GetIO().MouseDelta.y);
#endif
        ImGui::EndChild();
        ImGui::PopStyleVar();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    // LB / RB switch pages
    if (app.capture_action < 0) {
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) app.page = (app.page + PAGE_COUNT - 1) % PAGE_COUNT;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) app.page = (app.page + 1) % PAGE_COUNT;
    }
    ImGui::End();
}

}  // namespace

// ---------------------------------------------------------------- labels

std::string key_label(int sc) {
    if (sc <= SDL_SCANCODE_UNKNOWN) return "-";
    const char* n = SDL_GetScancodeName(SDL_Scancode(sc));
    return n && *n ? n : "?";
}

std::string pad_button_label(int b) {
    switch (b) {
    case kPadNone: return "-";
    case kPadLeftTrigger: return "LT";
    case kPadRightTrigger: return "RT";
    case SDL_GAMEPAD_BUTTON_SOUTH: return "A";
    case SDL_GAMEPAD_BUTTON_EAST: return "B";
    case SDL_GAMEPAD_BUTTON_WEST: return "X";
    case SDL_GAMEPAD_BUTTON_NORTH: return "Y";
    case SDL_GAMEPAD_BUTTON_BACK: return "View";
    case SDL_GAMEPAD_BUTTON_GUIDE: return "Xbox";
    case SDL_GAMEPAD_BUTTON_START: return "Menu";
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return "Left stick (press)";
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return "Right stick (press)";
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return "LB";
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return "RB";
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return "D-pad up";
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return "D-pad down";
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return "D-pad left";
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return "D-pad right";
    case SDL_GAMEPAD_BUTTON_MISC1: return "Share";
    default: {
        const char* s = SDL_GetGamepadStringForButton(SDL_GamepadButton(b));
        return s ? s : "?";
    }
    }
}

// ---------------------------------------------------------------- App UI entry points

void App::ui_init() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;

    // System fonts, loaded from the system, not bundled: Segoe UI on Windows,
    // Roboto (or Noto / Droid Sans) on Android.
    std::string fonts;
#if defined(__ANDROID__)
    fonts = "/system/fonts/";
#else
    if (const char* windir = std::getenv("WINDIR")) fonts = std::string(windir) + "\\Fonts\\";
#endif
    auto load_one = [&](const char* file, float size) -> ImFont* {
        if (fonts.empty()) return nullptr;
        std::error_code ec;
        const std::string p = fonts + file;
        if (!std::filesystem::exists(p, ec)) return nullptr;
        return io.Fonts->AddFontFromFileTTF(p.c_str(), size);
    };
    auto load = [&](std::initializer_list<const char*> files, float size) -> ImFont* {
        for (const char* f : files)
            if (ImFont* font = load_one(f, size)) return font;
        return nullptr;
    };
#if defined(__ANDROID__)
    font_body = load({"Roboto-Regular.ttf", "NotoSans-Regular.ttf", "DroidSans.ttf"}, 17.0f);
    font_bold = load({"Roboto-Medium.ttf", "Roboto-Bold.ttf", "NotoSans-Bold.ttf", "DroidSans-Bold.ttf"}, 17.0f);
    font_title = load({"Roboto-Black.ttf", "Roboto-Bold.ttf", "NotoSans-Bold.ttf", "DroidSans-Bold.ttf"}, 40.0f);
#else
    font_body = load({"segoeui.ttf"}, 17.0f);
    font_bold = load({"seguisb.ttf", "segoeuib.ttf"}, 17.0f);
    font_title = load({"seguibl.ttf", "segoeuib.ttf"}, 40.0f);
#endif
    if (!font_body) font_body = io.Fonts->AddFontDefault();
    if (!font_bold) font_bold = font_body;
    if (!font_title) font_title = font_bold;
    io.FontDefault = font_body;
    ImGui::GetStyle().FontSizeBase = 17.0f;
}

void App::ui_shutdown() {
    ImGui::DestroyContext();
}

bool App::ui_capture_event(const SDL_Event& e) {
    if (capture_action < 0) return false;
    if (SDL_GetTicksNS() > capture_deadline) { capture_action = -1; return false; }
    auto unbind_dupes = [&](bool padmode, int value) {
        for (int a = 0; a < ACT_COUNT; a++) {
            if (a == capture_action) continue;
            if (padmode && cfg.pad[a] == value) cfg.pad[a] = kPadNone;
            if (!padmode && cfg.keys[a] == value) cfg.keys[a] = SDL_SCANCODE_UNKNOWN;
        }
    };
    if (!capture_pad) {
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
            unbind_dupes(false, int(e.key.scancode));
            cfg.keys[capture_action] = int(e.key.scancode);
            capture_action = -1;
            cfg.save(cfg_path);
            return true;
        }
        return e.type == SDL_EVENT_KEY_UP;
    }
    int bound = kPadNone - 1;
    if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) bound = e.gbutton.button;
    else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && e.gaxis.value > 20000) {
        if (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER) bound = kPadLeftTrigger;
        if (e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) bound = kPadRightTrigger;
    } else if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE) {
        capture_action = -1;  // keyboard Esc cancels a controller capture
        return true;
    }
    if (bound >= kPadNone) {
        unbind_dupes(true, bound);
        cfg.pad[capture_action] = bound;
        capture_action = -1;
        cfg.save(cfg_path);
        return true;
    }
    return e.type == SDL_EVENT_GAMEPAD_BUTTON_UP || e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION;
}

void App::ui_frame() {
    int ww = 0, wh = 0;
    SDL_GetWindowSize(win, &ww, &wh);
#if defined(__ANDROID__)
    // A phone is held at arm's length: a bigger menu, made for fingers.
    ui_scale = std::clamp(std::min(ww / 860.0f, wh / 560.0f), 0.7f, 3.2f);
#else
    ui_scale = std::clamp(std::min(ww / 1000.0f, wh / 680.0f), 0.7f, 2.6f);
#endif
    if (std::fabs(ui_scale - ui_scale_applied) > 0.01f) {
        apply_theme(ui_scale);
        ui_scale_applied = ui_scale;
    }

    // Hide the mouse pointer while playing
    static bool cursor_shown = true;
    const bool want_cursor = menu_open || !booted;
    if (want_cursor != cursor_shown) {
        if (want_cursor) SDL_ShowCursor(); else SDL_HideCursor();
        cursor_shown = want_cursor;
    }

    refresh_slots();
    if (menu_open || !booted) draw_menu(*this);
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    touch.layout(float(ww), float(wh), cfg.touch_size);
    if (booted && !menu_open && touch_visible()) touch.draw(fg, font_bold, cfg.touch_opacity, fast);
    if (booted && !menu_open && cfg.show_fps) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.0f FPS%s", fps, fast ? "  >>" : "");
        const ImVec2 p(12 * ui_scale, 10 * ui_scale);
        fg->AddText(font_bold, 18.0f * ui_scale, ImVec2(p.x + 1, p.y + 1), rgba(0, 0, 0, 200), buf);
        fg->AddText(font_bold, 18.0f * ui_scale, p, kAccentU, buf);
    }
    if (!toast.empty() && SDL_GetTicksNS() < toast_until) {
        const float fs = 16.0f * ui_scale;
        const ImVec2 ts = font_body->CalcTextSizeA(fs, FLT_MAX, 0.0f, toast.c_str());
        const ImVec2 pad(16 * ui_scale, 10 * ui_scale);
        const ImVec2 a((ww - ts.x) * 0.5f - pad.x, wh - ts.y - 2 * pad.y - 24 * ui_scale);
        const ImVec2 b(a.x + ts.x + 2 * pad.x, a.y + ts.y + 2 * pad.y);
        fg->AddRectFilled(a, b, rgba(22, 27, 50, 240), 10 * ui_scale);
        fg->AddRect(a, b, kLine, 10 * ui_scale);
        fg->AddText(font_body, fs, ImVec2(a.x + pad.x, a.y + pad.y), rgba(232, 236, 248), toast.c_str());
    }
}

}  // namespace thunder
