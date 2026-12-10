// ThunderMan - launcher and in-game menu (Dear ImGui)
//
// The same menu is the pre-game launcher and, once the game runs, the pause menu
// (Esc / controller View button). Pages: Home, Save states, Map, Cheats, Saves,
// Controls, Settings.
#define IMGUI_DEFINE_MATH_OPERATORS
#include "frontend/app.h"
#include "core/path_util.h"
#include "imgui.h"
#include "imgui_internal.h"
#if defined(__ANDROID__)
#include "frontend/android.h"
#endif
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>

namespace thunder {

namespace {

void map_start_popup(App& app);
void ask_map_start(App& app, const std::string& id);
std::string map_stats_line(App& app, const std::string& id);

// ---------------------------------------------------------------- palette
// Night glass: near-black navy behind, translucent violet panels with lit
// violet-to-blue rims, white type, and a violet-to-blue gradient for what matters.
constexpr ImU32 rgba(int r, int g, int b, int a = 255) { return IM_COL32(r, g, b, a); }
const ImVec4 kText{0.95f, 0.95f, 1.00f, 1.0f};
const ImVec4 kMuted{0.60f, 0.62f, 0.80f, 1.0f};
const ImVec4 kAccent{0.74f, 0.65f, 1.00f, 1.0f};
const ImVec4 kCyan{0.47f, 0.76f, 1.00f, 1.0f};
const ImVec4 kDanger{1.00f, 0.46f, 0.52f, 1.0f};
const ImVec4 kGood{0.46f, 0.90f, 0.64f, 1.0f};
const ImU32 kSidebar = rgba(13, 12, 30, 240);
const ImU32 kContent = rgba(9, 9, 22);
const ImU32 kPanel = rgba(30, 27, 64, 215);
const ImU32 kPanelHi = rgba(46, 40, 98, 235);
const ImU32 kLine = rgba(70, 62, 130, 150);
const ImU32 kRim = rgba(126, 108, 255, 95);    // lit glass edge
const ImU32 kAccentU = rgba(176, 150, 255);     // violet
const ImU32 kViolet = rgba(138, 90, 255);       // gradient start
const ImU32 kBlue = rgba(62, 126, 255);         // gradient end
const ImU32 kSelCard = rgba(48, 36, 104, 235);  // a card that is on, or current

const char* const kPageNames[PAGE_COUNT] = {"Home", "Save states", "Map", "Cheats", "Saves", "Controls", "Settings", "About"};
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
ImU32 ui_col(ImU32 c) { return ImGui::GetColorU32(c); }  // with the style alpha (disabled items fade)

// Rounded rectangle filled with a gradient from c0 (at a) to c1, along `dir`
// ((1,0) across, (0,1) down, (1,1) diagonal). `alpha` scales the whole fill.
void fill_gradient(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 c0, ImU32 c1, float round, ImVec2 dir = ImVec2(1, 0),
                   float alpha = 1.0f) {
    const int v0 = dl->VtxBuffer.Size;
    dl->AddRectFilled(a, b, ui_col(IM_COL32(255, 255, 255, int(255 * std::clamp(alpha, 0.0f, 1.0f)))), round);
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, a,
                                                  ImVec2(a.x + (b.x - a.x) * dir.x, a.y + (b.y - a.y) * dir.y), c0, c1);
}

// Soft halo around a rounded rectangle.
void glow(ImDrawList* dl, ImVec2 a, ImVec2 b, float round, float spread, int r, int g, int bl, int alpha) {
    for (int i = 6; i >= 1; i--) {
        const float e = spread * i / 6.0f;
        dl->AddRectFilled(ImVec2(a.x - e, a.y - e), ImVec2(b.x + e, b.y + e), ui_col(rgba(r, g, bl, alpha / 6)), round + e);
    }
}

void apply_theme(float scale) {
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle();
    st.WindowRounding = 0;
    st.ChildRounding = 14;
    st.FrameRounding = 10;
    st.PopupRounding = 14;
    st.GrabRounding = 10;
    st.TabRounding = 8;
    st.ScrollbarRounding = 10;
    st.WindowBorderSize = 0;
    st.ChildBorderSize = 1;
    st.PopupBorderSize = 1;
    st.FrameBorderSize = 1;
    st.WindowPadding = ImVec2(0, 0);
    st.FramePadding = ImVec2(14, 9);
    st.ItemSpacing = ImVec2(10, 10);
    st.ItemInnerSpacing = ImVec2(8, 6);
    st.ScrollbarSize = 10;
    st.GrabMinSize = 18;
    ImVec4* c = st.Colors;
    c[ImGuiCol_Text] = kText;
    c[ImGuiCol_TextDisabled] = kMuted;
    c[ImGuiCol_WindowBg] = col4(kContent);
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = col4(rgba(20, 18, 46, 250));
    c[ImGuiCol_Border] = col4(kRim);
    c[ImGuiCol_FrameBg] = col4(rgba(24, 22, 54, 230));
    c[ImGuiCol_FrameBgHovered] = col4(rgba(38, 34, 82, 240));
    c[ImGuiCol_FrameBgActive] = col4(rgba(52, 44, 112, 250));
    c[ImGuiCol_Button] = col4(rgba(36, 32, 78, 235));
    c[ImGuiCol_ButtonHovered] = col4(rgba(54, 46, 116, 245));
    c[ImGuiCol_ButtonActive] = col4(rgba(92, 70, 190, 255));
    c[ImGuiCol_Header] = col4(rgba(36, 32, 78, 235));
    c[ImGuiCol_HeaderHovered] = col4(rgba(54, 46, 116, 245));
    c[ImGuiCol_HeaderActive] = col4(rgba(92, 70, 190, 255));
    c[ImGuiCol_CheckMark] = kAccent;
    c[ImGuiCol_SliderGrab] = col4(rgba(150, 122, 255));
    c[ImGuiCol_SliderGrabActive] = kCyan;
    c[ImGuiCol_Separator] = col4(kLine);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = col4(rgba(80, 70, 150, 200));
    c[ImGuiCol_ScrollbarGrabHovered] = col4(rgba(110, 96, 200, 220));
    c[ImGuiCol_ScrollbarGrabActive] = col4(rgba(140, 120, 240, 240));
    c[ImGuiCol_TableHeaderBg] = col4(rgba(30, 27, 64, 215));
    c[ImGuiCol_TableBorderLight] = col4(kLine);
    c[ImGuiCol_TableBorderStrong] = col4(kLine);
    c[ImGuiCol_TableRowBgAlt] = ImVec4(1, 1, 1, 0.03f);
    c[ImGuiCol_NavCursor] = kCyan;
    c[ImGuiCol_TextSelectedBg] = ImVec4(0.55f, 0.45f, 1.0f, 0.35f);
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.02f, 0.02f, 0.07f, 0.65f);
    st.ScaleAllSizes(scale);
    st.FontSizeBase = 17.0f;
    st.FontScaleMain = scale;
}

// ---------------------------------------------------------------- widgets

void section_title(App& app, const char* text, const char* sub = nullptr) {
    const float s = app.ui_scale;
    ImGui::Dummy(ImVec2(0, 8 * s));
    ImGui::PushFont(app.font_bold, 14.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    if (sub) {
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(sub);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = std::max(1.0f, 1.5f * s);
    ImGui::GetWindowDrawList()->AddRectFilledMultiColor(p, ImVec2(p.x + w, p.y + h), rgba(150, 118, 255, 200), rgba(70, 130, 255, 0),
                                                        rgba(70, 130, 255, 0), rgba(150, 118, 255, 200));
    ImGui::Dummy(ImVec2(0, 4 * s));
}

// Equal-width segmented control. Returns true when the value changed.
bool segmented(const char* id, const char* const* labels, int count, int* value, float width = 0) {
    ImGui::PushID(id);
    const float avail = width > 0 ? width : ImGui::GetContentRegionAvail().x;
    const float sp = 6.0f * ImGui::GetStyle().FontScaleMain;
    const float bw = (avail - sp * (count - 1)) / count, h = ImGui::GetFrameHeight();
    const float round = ImGui::GetStyle().FrameRounding;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool changed = false;
    for (int i = 0; i < count; i++) {
        if (i) ImGui::SameLine(0, sp);
        ImGui::PushID(i);
        const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + bw, p.y + h);
        const bool sel = *value == i;
        if (ImGui::InvisibleButton("seg", ImVec2(bw, h)) && !sel) { *value = i; changed = true; }
        const bool hov = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
        if (sel) {
            fill_gradient(dl, p, q, kViolet, kBlue, round);
            dl->AddRect(p, q, ui_col(rgba(206, 192, 255, 150)), round, 1.0f);
        } else {
            dl->AddRectFilled(p, q, ui_col(held ? rgba(62, 52, 134, 245) : hov ? kPanelHi : kPanel), round);
            dl->AddRect(p, q, ui_col(kRim), round, 1.0f);
        }
        const ImVec2 ts = ImGui::CalcTextSize(labels[i]);
        ImGui::PushClipRect(p, q, true);
        dl->AddText(ImVec2(p.x + std::max((bw - ts.x) * 0.5f, 4.0f), p.y + (h - ts.y) * 0.5f),
                    ui_col(sel ? rgba(255, 255, 255) : rgba(206, 208, 236)), labels[i]);
        ImGui::PopClipRect();
        ImGui::PopID();
    }
    ImGui::PopID();
    return changed;
}

// Pill-shaped on/off switch.
bool toggle(const char* id, bool* v) {
    const float h = ImGui::GetFrameHeight() * 0.78f, w = h * 1.9f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float yoff = (ImGui::GetFrameHeight() - h) * 0.5f;
    bool changed = false;
    if (ImGui::InvisibleButton(id, ImVec2(w, ImGui::GetFrameHeight()))) { *v = !*v; changed = true; }
    const bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a(p.x, p.y + yoff), b(p.x + w, p.y + yoff + h);
    if (*v) {
        glow(dl, a, b, h * 0.5f, h * 0.18f, 130, 100, 255, 90);
        fill_gradient(dl, a, b, kViolet, kBlue, h * 0.5f);
    } else {
        dl->AddRectFilled(a, b, ui_col(hov ? kPanelHi : rgba(26, 24, 58, 235)), h * 0.5f);
        dl->AddRect(a, b, ui_col(kRim), h * 0.5f, 1.0f);
    }
    const float r = h * 0.5f - 3.0f;
    const float cx = *v ? b.x - h * 0.5f : a.x + h * 0.5f;
    dl->AddCircleFilled(ImVec2(cx, a.y + h * 0.5f + 1.5f), r, ui_col(rgba(0, 0, 0, 90)));
    dl->AddCircleFilled(ImVec2(cx, a.y + h * 0.5f), r, ui_col(*v ? rgba(255, 255, 255) : rgba(160, 164, 200)));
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

// Small rounded status label with a coloured dot.
void chip(App& app, const char* text, ImU32 dot) {
    const float s = app.ui_scale;
    ImGui::PushFont(app.font_body, 14.0f);
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const float px = 11 * s, py = 5 * s, dr = 3.5f * s;
    const ImVec2 size(ts.x + px * 2 + dr * 3, ts.y + py * 2);
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + size.x, p.y + size.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, q, rgba(26, 24, 60, 215), size.y * 0.5f);
    dl->AddRect(p, q, kRim, size.y * 0.5f, 1.0f);
    dl->AddCircleFilled(ImVec2(p.x + px + dr, p.y + size.y * 0.5f), dr * 1.9f, (dot & ~IM_COL32_A_MASK) | (40u << IM_COL32_A_SHIFT));
    dl->AddCircleFilled(ImVec2(p.x + px + dr, p.y + size.y * 0.5f), dr, dot);
    dl->AddText(ImVec2(p.x + px + dr * 3.2f, p.y + py), rgba(222, 224, 246), text);
    ImGui::Dummy(size);
    ImGui::PopFont();
}

// Glass card: a translucent panel with a lit rim; its height follows the content.
void card_begin(App& app, const char* id, bool on = false) {
    const float s = app.ui_scale;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col4(on ? kSelCard : kPanel));
    ImGui::PushStyleColor(ImGuiCol_Border, col4(on ? rgba(170, 146, 255, 170) : kRim));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18 * s, 14 * s));
    ImGui::BeginChild(id, ImVec2(0, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Borders);
}
void card_end() {
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}
void card_label(App& app, const char* text) {
    ImGui::PushFont(app.font_bold, 13.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

// The ThunderMan mark: a white lightning bolt on a lit violet-to-blue tile.
void draw_logo(ImDrawList* dl, ImVec2 p, float s) {
    const ImVec2 q(p.x + s, p.y + s);
    const float round = s * 0.26f;
    glow(dl, p, q, round, s * 0.22f, 130, 96, 255, 110);
    fill_gradient(dl, p, q, rgba(156, 96, 255), rgba(52, 120, 255), round, ImVec2(1, 1));
    dl->AddRectFilled(ImVec2(p.x + s * 0.08f, p.y + s * 0.06f), ImVec2(q.x - s * 0.08f, p.y + s * 0.46f), rgba(255, 255, 255, 30), round * 0.8f);
    dl->AddRect(p, q, rgba(220, 210, 255, 120), round, 1.2f);
    const ImVec2 bolt[] = {{0.60f, 0.10f}, {0.27f, 0.56f}, {0.47f, 0.56f}, {0.39f, 0.91f}, {0.75f, 0.41f}, {0.54f, 0.41f}};
    ImVec2 pts[6];
    for (int i = 0; i < 6; i++) pts[i] = ImVec2(p.x + bolt[i].x * s, p.y + bolt[i].y * s);
    dl->AddConcavePolyFilled(pts, 6, rgba(255, 255, 255, 245));
}

// Page icons for the sidebar, drawn with lines so they stay sharp at any size.
void draw_page_icon(ImDrawList* dl, int page, ImVec2 c, float r, ImU32 col) {
    const float t = std::max(1.4f, r * 0.16f);
    auto P = [&](float x, float y) { return ImVec2(c.x + x * r, c.y + y * r); };
    switch (page) {
    case PAGE_HOME:
        dl->PathLineTo(P(-1.0f, -0.02f)); dl->PathLineTo(P(0.0f, -0.95f)); dl->PathLineTo(P(1.0f, -0.02f));
        dl->PathStroke(col, t);
        dl->PathLineTo(P(-0.68f, -0.32f)); dl->PathLineTo(P(-0.68f, 0.88f)); dl->PathLineTo(P(0.68f, 0.88f)); dl->PathLineTo(P(0.68f, -0.32f));
        dl->PathStroke(col, t);
        dl->AddRectFilled(P(-0.2f, 0.28f), P(0.2f, 0.88f), col, r * 0.06f);
        break;
    case PAGE_STATES:  // a clock: a moment kept
        dl->AddCircle(c, r * 0.92f, col, 32, t);
        dl->AddLine(c, P(0.0f, -0.58f), col, t);
        dl->AddLine(c, P(0.44f, 0.22f), col, t);
        dl->AddCircleFilled(c, t * 0.9f, col);
        break;
    case PAGE_MAP: {
        const ImVec2 pts[] = {P(-0.95f, -0.72f), P(-0.32f, -0.92f), P(0.32f, -0.72f), P(0.95f, -0.92f),
                              P(0.95f, 0.72f),   P(0.32f, 0.92f),   P(-0.32f, 0.72f), P(-0.95f, 0.92f)};
        dl->AddPolyline(pts, 8, col, t, ImDrawFlags_Closed);
        dl->AddLine(P(-0.32f, -0.92f), P(-0.32f, 0.72f), col, t * 0.8f);
        dl->AddLine(P(0.32f, -0.72f), P(0.32f, 0.92f), col, t * 0.8f);
        break;
    }
    case PAGE_CHEATS: {
        const ImVec2 star[] = {P(0.0f, -1.0f), P(0.22f, -0.22f), P(1.0f, 0.0f), P(0.22f, 0.22f),
                               P(0.0f, 1.0f),  P(-0.22f, 0.22f), P(-1.0f, 0.0f), P(-0.22f, -0.22f)};
        dl->AddConcavePolyFilled(star, 8, col);
        dl->AddCircleFilled(P(0.72f, -0.72f), r * 0.14f, col);
        break;
    }
    case PAGE_SAVES: {  // a memory card
        const ImVec2 pts[] = {P(-0.66f, -0.95f), P(0.34f, -0.95f), P(0.70f, -0.58f), P(0.70f, 0.95f), P(-0.66f, 0.95f)};
        dl->AddPolyline(pts, 5, col, t, ImDrawFlags_Closed);
        for (int i = 0; i < 3; i++) dl->AddLine(P(-0.36f + i * 0.3f, -0.72f), P(-0.36f + i * 0.3f, -0.36f), col, t);
        dl->AddRect(P(-0.38f, 0.12f), P(0.42f, 0.66f), col, r * 0.1f, t * 0.8f);
        break;
    }
    case PAGE_CONTROLS:  // a controller
        dl->AddRect(P(-1.0f, -0.52f), P(1.0f, 0.62f), col, r * 0.5f, t);
        dl->AddLine(P(-0.72f, 0.05f), P(-0.28f, 0.05f), col, t);
        dl->AddLine(P(-0.5f, -0.17f), P(-0.5f, 0.27f), col, t);
        dl->AddCircleFilled(P(0.42f, -0.04f), r * 0.12f, col);
        dl->AddCircleFilled(P(0.66f, 0.2f), r * 0.12f, col);
        break;
    case PAGE_SETTINGS:  // a gear
        for (int i = 0; i < 8; i++) {
            const float a = i * 3.14159265f / 4.0f;
            dl->AddLine(P(std::cos(a) * 0.55f, std::sin(a) * 0.55f), P(std::cos(a) * 0.98f, std::sin(a) * 0.98f), col, t * 2.0f);
        }
        dl->AddCircle(c, r * 0.6f, col, 32, t * 1.6f);
        dl->AddCircle(c, r * 0.22f, col, 16, t);
        break;
    case PAGE_ABOUT:  // "i" in a circle
        dl->AddCircle(c, r * 0.95f, col, 32, t);
        dl->AddCircleFilled(P(0.0f, -0.45f), t * 0.95f, col);
        dl->AddLine(P(0.0f, -0.12f), P(0.0f, 0.55f), col, t * 1.2f);
        break;
    default: break;
    }
}

// ---------------------------------------------------------------- backdrop
// Procedural launcher background: a night sky with two slow violet and blue
// glows, twinkling stars and a lit perspective grid running to the horizon.

u32 hash32(u32 x) {
    x ^= x >> 16; x *= 0x7FEB352Du;
    x ^= x >> 15; x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}
float frand(u32 seed) { return float(hash32(seed) & 0xFFFFFF) / float(0x1000000); }

void draw_backdrop(ImDrawList* dl, ImVec2 a, ImVec2 b, double t) {
    const float w = b.x - a.x, h = b.y - a.y, ft = float(t);
    dl->AddRectFilledMultiColor(a, b, rgba(8, 8, 22), rgba(10, 10, 30), rgba(26, 14, 56), rgba(12, 12, 38));
    auto halo = [&](float cx, float cy, float r, int cr, int cg, int cb, int alpha) {
        for (int i = 14; i >= 1; i--) dl->AddCircleFilled(ImVec2(cx, cy), r * i / 14.0f, rgba(cr, cg, cb, alpha), 64);
    };
    halo(a.x + w * (0.74f + 0.05f * std::sin(ft * 0.13f)), a.y + h * (0.30f + 0.05f * std::cos(ft * 0.10f)), h * 0.62f, 120, 70, 255, 7);
    halo(a.x + w * (0.28f + 0.06f * std::cos(ft * 0.09f)), a.y + h * (0.80f + 0.04f * std::sin(ft * 0.12f)), h * 0.55f, 40, 110, 255, 6);

    for (u32 i = 0; i < 80; i++) {
        const float x = a.x + frand(i * 3 + 1) * w, y = a.y + frand(i * 3 + 2) * h * 0.62f;
        const float tw = 0.5f + 0.5f * std::sin(ft * (0.6f + frand(i * 7) * 1.8f) + float(i));
        dl->AddCircleFilled(ImVec2(x, y), 0.6f + frand(i * 11) * 1.2f, rgba(220, 225, 255, int(40 + 150 * tw)));
    }

    // Grid floor
    const float hz = a.y + h * 0.68f;
    dl->PushClipRect(ImVec2(a.x, hz), b, true);
    dl->AddRectFilledMultiColor(ImVec2(a.x, hz), b, rgba(50, 24, 110, 0), rgba(50, 24, 110, 0), rgba(64, 32, 140, 110),
                                rgba(64, 32, 140, 110));
    const float vx = a.x + w * 0.5f;
    for (int i = -16; i <= 16; i++)
        dl->AddLine(ImVec2(vx + i * w * 0.006f, hz), ImVec2(vx + i * w * 0.085f, b.y), rgba(146, 108, 255, 55), 1.0f);
    const float scroll = std::fmod(ft * 0.22f, 1.0f);
    for (int k = 0; k < 14; k++) {
        const float z = float(k) + 1.0f - scroll;
        if (z < 0.08f) continue;
        const float y = hz + (b.y - hz) / z;
        dl->AddLine(ImVec2(a.x, y), ImVec2(b.x, y), rgba(150, 112, 255, std::clamp(int(140.0f / z), 8, 100)), 1.0f);
    }
    dl->PopClipRect();
    dl->AddRectFilledMultiColor(ImVec2(a.x, hz - h * 0.04f), ImVec2(b.x, hz), rgba(130, 90, 255, 0), rgba(130, 90, 255, 0),
                                rgba(150, 110, 255, 60), rgba(150, 110, 255, 60));
    dl->AddLine(ImVec2(a.x, hz), ImVec2(b.x, hz), rgba(180, 150, 255, 120), 1.5f);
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

// Large rounded button; the primary one is lit with the violet-to-blue gradient.
bool big_button(App& app, const char* label, bool primary, ImVec2 size, bool play_icon = false) {
    const float s = app.ui_scale;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(label, size);
    const bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused(), held = ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float round = std::min(size.y * 0.5f, 22 * s), sink = held ? 2 * s : 0.0f;
    const ImVec2 p(p0.x, p0.y + sink), q(p0.x + size.x, p0.y + size.y + sink);
    if (primary) {
        const float pulse = 0.5f + 0.5f * std::sin(float(ImGui::GetTime()) * 2.2f);
        glow(dl, ImVec2(p.x, p.y + 4 * s), ImVec2(q.x, q.y + 4 * s), round, 16 * s, 120, 90, 255, int((hov ? 120 : 80) + 30 * pulse));
        fill_gradient(dl, p, q, held ? rgba(112, 70, 230) : rgba(144, 94, 255), held ? rgba(46, 98, 230) : rgba(62, 128, 255), round);
        dl->AddRectFilled(ImVec2(p.x + round * 0.5f, p.y + size.y * 0.07f), ImVec2(q.x - round * 0.5f, p.y + size.y * 0.46f),
                          ui_col(rgba(255, 255, 255, hov ? 30 : 18)), round * 0.8f);
        dl->AddRect(p, q, ui_col(rgba(214, 200, 255, 150)), round, 1.2f * s);
    } else {
        dl->AddRectFilled(p, q, ui_col(held ? rgba(62, 52, 132, 245) : hov ? kPanelHi : kPanel), round);
        dl->AddRect(p, q, ui_col(hov ? rgba(150, 130, 255, 170) : kRim), round, 1.2f * s);
    }
    ImGui::PushFont(app.font_title, primary && size.y >= 60 * s ? 27.0f : 18.0f);
    const ImVec2 ts = ImGui::CalcTextSize(label);
    float tx = p.x + (size.x - ts.x) * 0.5f;
    const float ty = p.y + (size.y - ts.y) * 0.5f;
    if (play_icon) {
        const float ic = ts.y * 0.5f, cy = p.y + size.y * 0.5f;
        tx += ic * 0.75f;
        const float ix = tx - ic * 1.6f;
        dl->AddTriangleFilled(ImVec2(ix, cy - ic * 0.62f), ImVec2(ix + ic * 1.0f, cy), ImVec2(ix, cy + ic * 0.62f), ui_col(rgba(255, 255, 255)));
    }
    dl->AddText(ImVec2(tx + 1, ty + 2), ui_col(rgba(20, 10, 60, primary ? 90 : 0)), label);
    dl->AddText(ImVec2(tx, ty), ui_col(rgba(255, 255, 255)), label);
    ImGui::PopFont();
    return pressed;
}

// ---------------------------------------------------------------- updates
// In-app updates on Android (Updater.java finds, downloads and installs a newer
// APK from the GitHub releases). On the desktop, TM_UPDATE_FAKE stands in for the
// updater's status to look at these screens: "state|version|progress|message|notes",
// with \n in the notes written as \\n.

enum { UPD_IDLE, UPD_CHECKING, UPD_CURRENT, UPD_AVAILABLE, UPD_DOWNLOADING, UPD_INSTALLING, UPD_ERROR };

struct UpdateView {
    int state = UPD_IDLE;
    std::string version, message, notes;
    int progress = 0;  // download, 0..1000; -1 when the size is unknown
};

bool updates_supported() {
#if defined(__ANDROID__)
    return true;
#else
    return std::getenv("TM_UPDATE_FAKE") != nullptr;
#endif
}

// The updater's state, read a few times a second.
const UpdateView& update_view() {
    static UpdateView v;
    static double next = -1.0;
    const double now = ImGui::GetTime();
    if (now < next) return v;
    next = now + 0.2;
    std::string raw;
    char sep = '\n';
#if defined(__ANDROID__)
    raw = android::update_status();
#else
    if (const char* f = std::getenv("TM_UPDATE_FAKE")) raw = f;
    sep = '|';
#endif
    std::string field[5];
    size_t at = 0;
    for (int i = 0; i < 5; i++) {
        const size_t e = i < 4 ? raw.find(sep, at) : std::string::npos;
        field[i] = raw.substr(at, e == std::string::npos ? std::string::npos : e - at);
        if (e == std::string::npos) break;
        at = e + 1;
    }
    if (sep != '\n')
        for (size_t p; (p = field[4].find("\\n")) != std::string::npos;) field[4].replace(p, 2, "\n");
    v.state = std::atoi(field[0].c_str());
    v.version = field[1];
    v.progress = std::atoi(field[2].c_str());
    v.message = field[3];
    v.notes = field[4];
    return v;
}

void update_check(bool manual) {
#if defined(__ANDROID__)
    android::update_check(manual);
#else
    (void)manual;
#endif
}

void update_install() {
#if defined(__ANDROID__)
    android::update_install();
#endif
}

// Cuts a UTF-8 string to about n bytes, on a character boundary.
std::string clip(std::string t, size_t n) {
    if (t.size() <= n) return t;
    while (n > 0 && (static_cast<unsigned char>(t[n]) & 0xC0) == 0x80) n--;
    t.resize(n);
    while (!t.empty() && t.back() == ' ') t.pop_back();
    return t + "...";
}

// The release notes (a CHANGELOG section in Markdown), shortened: the summary
// line and the first few top-level points.
void update_notes(const std::string& body, std::string* lead, std::vector<std::string>* items, size_t max_items) {
    lead->clear();
    items->clear();
    bool in_sub = false;
    size_t at = 0;
    while (at <= body.size()) {
        size_t e = body.find('\n', at);
        if (e == std::string::npos) e = body.size();
        std::string line = body.substr(at, e - at);
        at = e + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        for (size_t p; (p = line.find("**")) != std::string::npos;) line.erase(p, 2);
        line.erase(std::remove(line.begin(), line.end(), '`'), line.end());
        size_t ind = 0;
        while (ind < line.size() && line[ind] == ' ') ind++;
        const std::string t = line.substr(ind);
        if (t.empty() || t[0] == '#') continue;
        const bool bullet = t.size() > 1 && (t[0] == '-' || t[0] == '*') && t[1] == ' ';
        if (bullet && ind == 0) {
            in_sub = false;
            if (items->size() >= max_items) break;
            items->push_back(t.substr(2));
        } else if (bullet) {
            in_sub = true;  // details of a point: left out
        } else if (ind > 0) {
            if (!in_sub && !items->empty()) items->back() += " " + t;
        } else if (items->empty()) {
            *lead += (lead->empty() ? "" : " ") + t;
        }
    }
    for (std::string& it : *items) it = clip(it, 150);
    *lead = clip(*lead, 200);
}

void update_notes_view(const UpdateView& u, size_t max_items) {
    std::string lead;
    std::vector<std::string> items;
    update_notes(u.notes, &lead, &items, max_items);
    ImGui::PushTextWrapPos(0.0f);
    if (!lead.empty()) ImGui::TextUnformatted(lead.c_str());
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    for (const std::string& it : items) {
        ImGui::Bullet();
        ImGui::TextUnformatted(it.c_str());
    }
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
}

// Download progress: a rounded track filled with the violet-to-blue gradient.
void update_progress(App& app, const UpdateView& u) {
    const float s = app.ui_scale;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 size(ImGui::GetContentRegionAvail().x, 12 * s);
    const ImVec2 q(p.x + size.x, p.y + size.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float r = size.y * 0.5f;
    dl->AddRectFilled(p, q, rgba(16, 14, 40, 230), r);
    float x0 = p.x, x1;
    if (u.progress >= 0) {
        x1 = p.x + size.x * std::clamp(u.progress / 1000.0f, 0.0f, 1.0f);
    } else {  // size unknown: a segment sweeping across
        const float t = float(std::fmod(ImGui::GetTime() * 0.7, 1.0));
        x0 = p.x + (size.x * 1.3f) * t - size.x * 0.3f;
        x1 = x0 + size.x * 0.3f;
        x0 = std::max(x0, p.x);
        x1 = std::min(x1, q.x);
    }
    if (x1 - x0 > 2 * r) fill_gradient(dl, ImVec2(x0, p.y), ImVec2(x1, q.y), rgba(144, 94, 255), rgba(62, 128, 255), r);
    dl->AddRect(p, q, kRim, r, 1.0f);
    ImGui::Dummy(size);
    char buf[64];
    if (u.progress >= 0) std::snprintf(buf, sizeof(buf), "Downloading  %d%%", u.progress / 10);
    else std::snprintf(buf, sizeof(buf), "Downloading...");
    muted("%s", buf);
}

// What can be done now: install, follow the download, or read why it failed.
void update_actions(App& app, const UpdateView& u, bool* later) {
    const float s = app.ui_scale;
    const bool fresh_msg = u.message.empty() || u.message == "Version " + u.version + " is available.";
    switch (u.state) {
    case UPD_DOWNLOADING:
        update_progress(app, u);
        break;
    case UPD_INSTALLING:
        ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
        ImGui::TextUnformatted("Waiting for the installer: confirm the update on the Android screen.");
        ImGui::PopStyleColor();
        break;
    case UPD_AVAILABLE:
    case UPD_ERROR: {
        if (!fresh_msg) {
            ImGui::PushStyleColor(ImGuiCol_Text, u.state == UPD_ERROR ? kDanger : kAccent);
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(u.message.c_str());
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
        }
        const float bw = std::min(300 * s, ImGui::GetContentRegionAvail().x);
        if (big_button(app, u.state == UPD_ERROR ? "Try again" : "Download and install", true,
                       ImVec2(bw, ImGui::GetFrameHeight() * 1.35f)))
            update_install();
        if (later) {
            ImGui::SameLine(0, 12 * s);
            if (big_button(app, "Later", false, ImVec2(std::min(130 * s, ImGui::GetContentRegionAvail().x), ImGui::GetFrameHeight() * 1.35f)))
                *later = true;
        }
        break;
    }
    default:
        break;
    }
}

// Home: a card when a newer version is out.
void update_banner(App& app) {
    if (!updates_supported()) return;
    const UpdateView& u = update_view();
    static std::string dismissed;  // "Later": hidden until the next start
    const bool show = !u.version.empty() && dismissed != u.version &&
                      (u.state == UPD_AVAILABLE || u.state == UPD_DOWNLOADING || u.state == UPD_INSTALLING || u.state == UPD_ERROR);
    if (!show) return;
    const float s = app.ui_scale;
    card_begin(app, "update", true);
    card_label(app, "UPDATE AVAILABLE");
    ImGui::PushFont(app.font_bold, 20.0f);
    ImGui::Text("ThunderMan %s", u.version.c_str());
    ImGui::PopFont();
    ImGui::SameLine(0, 10 * s);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3 * s);  // on the title's baseline
    muted("you have %s", TM_VERSION);
    update_notes_view(u, 3);
    ImGui::Dummy(ImVec2(0, 2 * s));
    bool later = false;
    update_actions(app, u, &later);
    if (later) dismissed = u.version;
    card_end();
    ImGui::Dummy(ImVec2(0, 2 * s));
}

// About: check by hand and see where things stand.
void update_panel(App& app) {
    if (!updates_supported()) return;
    const UpdateView& u = update_view();
    const float s = app.ui_scale;
    card_begin(app, "updates");
    card_label(app, "UPDATES");
    switch (u.state) {
    case UPD_IDLE: muted("ThunderMan %s. Looks for a new version on GitHub at start.", TM_VERSION); break;
    case UPD_CHECKING: muted("Checking for updates..."); break;
    case UPD_CURRENT:
        ImGui::PushStyleColor(ImGuiCol_Text, kGood);
        ImGui::Text("ThunderMan %s is the latest version.", TM_VERSION);
        ImGui::PopStyleColor();
        break;
    default:
        if (!u.version.empty()) {
            ImGui::PushFont(app.font_bold, 18.0f);
            ImGui::Text("Version %s is available", u.version.c_str());
            ImGui::PopFont();
            update_notes_view(u, 4);
        }
        break;
    }
    if (u.version.empty() && u.state == UPD_ERROR) {
        ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(u.message.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    } else {
        update_actions(app, u, nullptr);
    }
    ImGui::Dummy(ImVec2(0, 2 * s));
    const bool busy = u.state == UPD_CHECKING || u.state == UPD_DOWNLOADING || u.state == UPD_INSTALLING;
    ImGui::BeginDisabled(busy);
    if (ImGui::Button(u.state == UPD_CHECKING ? "Checking..." : "Check for updates")) update_check(true);
    ImGui::EndDisabled();
    card_end();
    ImGui::Dummy(ImVec2(0, 2 * s));
}

void page_home(App& app) {
    Config& c = app.cfg;
    const float s = app.ui_scale;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool have_disc = !c.disc.empty();

    // Title, white fading to lavender
    ImGui::PushFont(app.font_title, 58.0f);
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 ts = ImGui::CalcTextSize("Rayman");
        const int v0 = dl->VtxBuffer.Size;
        dl->AddText(p, IM_COL32_WHITE, "Rayman");
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, p, ImVec2(p.x, p.y + ts.y), rgba(255, 255, 255),
                                                      rgba(180, 156, 255));
        ImGui::Dummy(ts);
    }
    ImGui::PopFont();
    muted("Sega Saturn  ·  USA  ·  T-17701G");
    ImGui::Dummy(ImVec2(0, 2 * s));

    // Status chips
    const int cheats = int(c.cheat_lives) + int(c.cheat_health) + int(c.cheat_jump) + int(c.cheat_powers) + int(c.cheat_double_jump) +
                       int(c.cheat_heli) + int(c.cheat_gold_fist) + int(c.cheat_follow) + int(c.cheat_spikes) +
                       int(c.cheat_walls) + int(c.cheat_god);
    const char* pad = app.pad ? SDL_GetGamepadName(app.pad) : nullptr;
    char buf[96];
    chip(app, app.active_renderer.empty() ? "renderer" : app.active_renderer.c_str(), rgba(90, 150, 255));
    ImGui::SameLine(0, 8 * s);
    chip(app, pad ? pad : app.touch_ui ? "Touch controls" : "Keyboard", pad ? rgba(90, 222, 150) : rgba(176, 150, 255));
    ImGui::SameLine(0, 8 * s);
    std::snprintf(buf, sizeof(buf), "%d cheat%s on", cheats, cheats == 1 ? "" : "s");
    chip(app, buf, cheats ? rgba(255, 196, 80) : rgba(110, 112, 150));
    ImGui::SameLine(0, 8 * s);
    std::snprintf(buf, sizeof(buf), "ThunderMan %s", TM_VERSION);
    chip(app, buf, rgba(150, 120, 255));
    ImGui::Dummy(ImVec2(0, 6 * s));

    update_banner(app);

    // Disc
    card_begin(app, "disc");
    {
        const float x0 = ImGui::GetCursorPosX(), full = ImGui::GetContentRegionAvail().x;
        const float bw = std::min(210 * s, full * 0.4f);
        card_label(app, "DISC IMAGE");
        ImGui::PushFont(app.font_bold, 19.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, have_disc ? kText : kDanger);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(have_disc ? file_name(c.disc).c_str() : "No disc selected");
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::SameLine(x0 + full - bw);
        if (ImGui::Button(app.dialog_open ? "Choosing..." : "Choose disc...", ImVec2(bw, 0))) app.open_disc_dialog();
        ImGui::PushTextWrapPos(x0 + full - bw - 16 * s);
        ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
        ImGui::TextUnformatted(have_disc ? c.disc.c_str()
                                         : "Your own copy of Rayman (USA) for Sega Saturn, as a CUE/BIN image. It never leaves this device.");
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        if (!app.boot_error.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
            ImGui::TextWrapped("%s", app.boot_error.c_str());
            ImGui::PopStyleColor();
        }
    }
    card_end();
    ImGui::Dummy(ImVec2(0, 2 * s));

    // Last session
    card_begin(app, "last");
    card_label(app, "LAST SESSION");
    if (!c.last_played.empty()) {
        ImGui::TextUnformatted(c.last_played.c_str());
        ImGui::SameLine();
        muted("·  %s  ·  %lld frames  ·", fmt_duration(c.last_seconds).c_str(), c.last_frames);
        ImGui::SameLine(0, 6 * s);
        ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
        ImGui::Text("%.1f FPS average", c.last_fps);
        ImGui::PopStyleColor();
    } else {
        muted("First run: choose your disc image, then press Play.");
    }
    card_end();

    // The map being played: its runs, and back to its start
    if (app.booted && app.mapper.in_level && !app.mapper.level.empty()) {
        const std::string id = app.mapper.level;
        app.refresh_map_starts();
        section_title(app, "THIS MAP", Mapper::level_title(id).c_str());
        std::string line = map_stats_line(app, id);
        if (app.run_map == id) {
            const u32 t = app.s.frame_count > app.run_start ? u32(app.s.frame_count - app.run_start) : 0;
            const std::string now = "this run " + fmt_run_time(t) + ", " + std::to_string(app.run_deaths) +
                                    (app.run_deaths == 1 ? " death" : " deaths");
            line = line.empty() ? now : now + "  \xC2\xB7  " + line;
        }
        if (!line.empty()) muted("%s", line.c_str());
        const bool have = app.map_starts.count(id) > 0;
        char label[96];
        if (app.touch_ui) std::snprintf(label, sizeof(label), "Restart this map");
        else std::snprintf(label, sizeof(label), "Restart this map (%s)", key_label(c.keys[ACT_RESTART_MAP]).c_str());
        ImGui::BeginDisabled(!have);
        if (ImGui::Button(label)) ask_map_start(app, id);
        ImGui::EndDisabled();
        ImGui::SameLine(0, 12 * s);
        if (!have) muted("Its start is kept a moment after you enter a map.");
        else if (app.touch_ui) muted("While playing: hold the LOAD button.");
        else muted("While playing, %s goes back at once (rewind undoes it).", key_label(c.keys[ACT_RESTART_MAP]).c_str());
        map_start_popup(app);
    }

    section_title(app, "PICTURE", "Applied immediately. More options in Settings.");
    int fsel = c.filter;
    if (segmented("filter", kFilterShort, FILTER_COUNT, &fsel)) choose_filter(app, fsel);
    if (filter_needs_gpu(c.filter) && !app.gpu.ok()) muted("Shaders unavailable: %s", app.gpu_why.c_str());
    if (!app.touch_ui)
        muted("%s  save state  ·  %s  load  ·  %s  map  ·  %s  minimap  ·  %s  restart map  ·  %s  rewind  ·  %s  screenshot  ·  slot %d",
              key_label(c.keys[ACT_SAVE_STATE]).c_str(), key_label(c.keys[ACT_LOAD_STATE]).c_str(), key_label(c.keys[ACT_MAP]).c_str(),
              key_label(c.keys[ACT_MINIMAP]).c_str(), key_label(c.keys[ACT_RESTART_MAP]).c_str(), key_label(c.keys[ACT_REWIND]).c_str(),
              key_label(c.keys[ACT_SCREENSHOT]).c_str(), c.state_slot);

    // Action buttons, bottom right
    const ImVec2 play_size(270 * s, 74 * s);
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float bottom_y = ImGui::GetCursorPosY() + std::max(avail.y - play_size.y - 30 * s, 16 * s);
    ImGui::SetCursorPosY(bottom_y);
    const float gap = 14 * s, right = 18 * s;
    if (app.booted) {
        const ImVec2 small(160 * s, play_size.y);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail.x - play_size.x - 3 * (small.x + gap) - right);
        if (big_button(app, "Screenshot", false, small)) app.take_screenshot();
        ImGui::SameLine(0, gap);
        if (big_button(app, "Quit game", false, small)) app.req_quit_game = true;
        ImGui::SameLine(0, gap);
        if (big_button(app, "Reset", false, small)) app.req_boot = true;
        ImGui::SameLine(0, gap);
        const bool resume = big_button(app, "RESUME", true, play_size, true);
        if (ImGui::IsWindowAppearing()) ImGui::SetItemDefaultFocus();
        if (resume) {
            app.menu_open = false;
            app.touch.clear();
            app.touch_menu.cancel();
            if (app.audio) SDL_ResumeAudioStreamDevice(app.audio);
        }
    } else if (app.slots[0].exists && have_disc) {
        // A resume point exists: continue from it, or start over.
        const ImVec2 small(200 * s, play_size.y);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail.x - play_size.x - small.x - gap - right);
        if (big_button(app, "New game", false, small)) app.req_boot = true;
        ImGui::SameLine(0, gap);
        const bool cont = big_button(app, "CONTINUE", true, play_size, true);
        if (ImGui::IsWindowAppearing()) ImGui::SetItemDefaultFocus();
        if (cont) app.load_state_slot(0);
        const std::string where = app.slots[0].level.empty() ? "" : "  ·  " + Mapper::level_title(app.slots[0].level);
        const std::string line = "Resume point " + app.slots[0].when + where;
        const float tw = ImGui::CalcTextSize(line.c_str()).x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail.x - tw - right);
        muted("%s", line.c_str());
    } else {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail.x - play_size.x - right);
        ImGui::BeginDisabled(!have_disc);
        const bool play = big_button(app, "PLAY", true, play_size, true);
        ImGui::EndDisabled();
        if (ImGui::IsWindowAppearing()) ImGui::SetItemDefaultFocus();
        if (play) app.req_boot = true;
    }
}

// Settings > Touch controls (Android, or the desktop touch simulation).
void touch_settings(App& app) {
    Config& c = app.cfg;
    const float s = app.ui_scale;
    bool dirty = false;
    section_title(app, "TOUCH CONTROLS",
                  "D-pad on the left, the six buttons in two rows on the right, the picture in between. Saved for the next session.");
    if (begin_rows("touch")) {
        row("Show touch controls", "Off hides them for good, for a controller.");
        dirty |= toggle("##touch", &c.touch_controls);
        row("Hide with a controller", "Hidden while a controller is in use; back with the next touch.");
        dirty |= toggle("##tauto", &c.touch_autohide);
        row("Picture", "Between the controls, or full screen with the controls on top. The top-right button switches it too.");
        static const char* const kModes[] = {"Between controls", "Full screen"};
        dirty |= segmented("tmode", kModes, TOUCH_MODE_COUNT, &c.touch_mode);
        row("Size", "Everything at once; the three below fine-tune each group.");
        dirty |= ImGui::SliderInt("##tsize", &c.touch_size, 60, 140, "%d%%");
        row("Floating D-pad", "On: the D-pad goes where your thumb lands, anywhere in the left part of the screen, and "
            "follows it. Off: it stays in its place, and a thumb anywhere around it still steers it.");
        dirty |= toggle("##tfloat", &c.touch_float_dpad);
        row("D-pad size");
        dirty |= ImGui::SliderInt("##tsized", &c.touch_size_dpad, 60, 160, "%d%%");
        row("Buttons size", "The six action buttons.");
        dirty |= ImGui::SliderInt("##tsizea", &c.touch_size_actions, 60, 160, "%d%%");
        row("Small buttons size", "L, R, START and the round buttons in the corners.");
        dirty |= ImGui::SliderInt("##tsizes", &c.touch_size_small, 60, 160, "%d%%");
        row("Opacity");
        dirty |= ImGui::SliderInt("##topa", &c.touch_opacity, 20, 100, "%d%%");
        row("Lighting", "Glow of the violet and blue rims.");
        dirty |= ImGui::SliderInt("##tglow", &c.touch_glow, 0, 100, c.touch_glow ? "%d%%" : "Off");
        row("Height", "Moves the D-pad and the buttons up or down.");
        dirty |= ImGui::SliderInt("##tvpos", &c.touch_vpos, -20, 20, c.touch_vpos ? "%+d" : "Default");
        row("Vibration", "A short click on each press.");
        dirty |= toggle("##thap", &c.touch_haptics);
        row("Quick save / load", "Two buttons next to Menu: save a state, and load it back, in one tap.");
        dirty |= toggle("##tquick", &c.touch_quick_states);
        if (c.touch_quick_states) {
            row("Quick slot", "The save state slot the two buttons use (also in Save states).");
            static const char* const kSlotNames[kStateSlots] = {"1", "2", "3", "4", "5", "6", "7", "8"};
            int slot = std::clamp(c.state_slot, 1, kStateSlots) - 1;
            if (segmented("tslot", kSlotNames, kStateSlots, &slot)) {
                c.state_slot = slot + 1;
                dirty = true;
            }
        }
        row("Rewind button", "Top right: hold it to go back in time (Settings > Play > Rewind).");
        dirty |= toggle("##trew", &c.touch_rewind);
        row("Map button", "Top left, after quick load: opens the level map (where the cages are).");
        dirty |= toggle("##tmap", &c.touch_map);
        row("Layout", "Drag each control to where your thumbs want it.");
        const float bw = (ImGui::GetContentRegionAvail().x - 10 * s) * 0.5f;
        if (ImGui::Button("Edit layout", ImVec2(bw, 0))) {
            app.touch_edit = true;
            app.touch.edit_begin(c);
        }
        ImGui::SameLine(0, 10 * s);
        if (ImGui::Button("Restore default", ImVec2(bw, 0))) {
            c.reset_touch_layout();
            dirty = true;
            app.show_toast("Touch layout restored", 2.0);
        }
        ImGui::EndTable();
    }
    if (dirty) c.save(app.cfg_path);
}

void page_settings(App& app) {
    Config& c = app.cfg;
    bool dirty = false;

    if (app.touch_ui) touch_settings(app);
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
        row("Minimap", "The level map in the top right corner while playing: Rayman, the camera, the cages, the "
                       "photographers, the magician and the exit, live. A tap or a click on it opens the map page. "
                       "N (or the button bound in Controls) shows or hides it while playing; on the touch controls, "
                       "hold the MAP button.");
        dirty |= toggle("##minimap", &c.minimap);
        if (c.minimap) {
            row("Minimap size", "How much of the picture it takes.");
            static const char* const kSizes[] = {"Small", "Medium", "Large"};
            dirty |= segmented("minisize", kSizes, 3, &c.minimap_size);
        }
        row("1-ups on the maps", "Extra lives on the map page and the minimap. The ones already taken are left out.");
        dirty |= toggle("##mklives", &c.marks_lives);
        row("Power-ups on the maps", "The small \"P\" (one hit point back) and the big one (one more hit point).");
        dirty |= toggle("##mkpower", &c.marks_power);
        row("Golden fists on the maps", "Where the golden fist is (stronger punches).");
        dirty |= toggle("##mkfist", &c.marks_fist);
        row("Arrow to the nearest cage", "While playing, an arrow at the edge of the picture points to the nearest cage of the "
                                         "map still closed, with how many screens away it is. A cage on screen gets a ring.");
        dirty |= toggle("##cagearrow", &c.cage_arrow);
        row("Map timer", "The time spent in the map being played (game time: pauses do not count) and your best, at the top "
                         "of the picture; finishing a map shows its time. Times are kept either way (Map > Progress).");
        dirty |= toggle("##maptimer", &c.map_timer);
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

    section_title(app, "PLAY");
    if (begin_rows("play")) {
        row("Rewind", "Keeps the last seconds of play: hold the rewind key or button to go back.");
        if (toggle("##rewind", &c.rewind)) {
            if (!c.rewind) app.rewind.clear();
            dirty = true;
        }
        if (c.rewind) {
            row("Rewind length", "How far back you can go. Longer uses more memory.");
            static const char* const kLens[] = {"10 s", "20 s", "40 s", "60 s"};
            static const int kSecs[] = {10, 20, 40, 60};
            int li = c.rewind_seconds >= 60 ? 3 : c.rewind_seconds >= 40 ? 2 : c.rewind_seconds >= 20 ? 1 : 0;
            if (segmented("rewlen", kLens, 4, &li)) { c.rewind_seconds = kSecs[li]; dirty = true; }
        }
        row("Run-ahead", "One frame less input lag: shows the frame the game would draw next, then rolls back. "
                         "Each frame then costs about two and a half times as much to run; it turns itself off if "
                         "the device cannot keep up.");
        static const char* const kAhead[] = {"Off", "1 frame"};
        dirty |= segmented("runahead", kAhead, 2, &c.run_ahead);
        {
            char desc[320];
            const char* now = app.booted && app.skip_want >= 3 ? " Now: 1 picture in 3."
                              : app.booted && app.skip_want == 2 ? " Now: 1 picture in 2."
                                                                 : "";
            std::snprintf(desc, sizeof(desc),
                          "On a device too slow for 60 pictures a second, draw only 1 in 2 (or 1 in 3). The game keeps "
                          "its full speed and its sound stays smooth; without it both slow down and stutter.%s",
                          now);
            row("Frame skip", desc);
            static const char* const kSkip[] = {"Off", "Auto"};
            if (segmented("frameskip", kSkip, 2, &c.frame_skip)) {
                dirty = true;
                app.reset_frame_skip();
            }
        }
        row("Vibration on hits", "The phone or the controller shakes when Rayman is hit or loses a life.");
        dirty |= toggle("##rumble", &c.rumble);
#if defined(__ANDROID__)
        const bool phone = true;
#else
        const bool phone = app.battery_temp > -1000;  // tests stand in for a phone (TM_BATTERY_TEMP)
#endif
        if (phone) {
            char desc[400];
            char now[80] = "";
            if (app.battery_temp > -1000)
                std::snprintf(now, sizeof(now), " Now: %.1f\xC2\xB0" "C%s.", app.battery_temp / 10.0, app.saver_on ? ", saver on" : "");
            std::snprintf(desc, sizeof(desc),
                          "Turns run-ahead off and uses the light Sharp filter instead of the heavier ones, so the "
                          "phone works less and warms up less. When hot: from 43\xC2\xB0" "C (or when Android says it is "
                          "getting hot) until it is back under 40\xC2\xB0" "C. Your own settings are kept.%s", now);
            row("Power saver", desc);
            static const char* const kSaver[] = {"Off", "When hot", "Always"};
            if (segmented("saver", kSaver, 3, &c.power_saver)) {
                dirty = true;
                app.saver_check = 0;  // decide again now
            }
            row("Half frame rate", "While saving power, draw every other frame (30 a second); the game itself keeps its "
                                   "full speed. When very hot: from 46\xC2\xB0" "C, or when Android says the heat is "
                                   "severe, until it is back under 43\xC2\xB0" "C.");
            static const char* const kHalf[] = {"Never", "When very hot", "With the saver"};
            if (segmented("halfrate", kHalf, 3, &c.half_rate)) {
                dirty = true;
                app.saver_check = 0;
            }
        }
        ImGui::EndTable();
    }

    section_title(app, "SAVE STATES");
    if (begin_rows("states")) {
        row("Resume point", "Leaving a game keeps a save state of that moment (and every 5 minutes of play, in case "
                            "the app is closed); Home then offers Continue.");
        dirty |= toggle("##autostate", &c.auto_state);
        app.refresh_map_starts();
        u64 bytes = 0;
        for (const auto& [id, ms] : app.map_starts) bytes += ms.bytes;
        char desc[300];
        std::snprintf(desc, sizeof(desc),
                      "Entering a map keeps a state of its start; the Map page then takes you back there (to find a "
                      "missed cage, or practise a hard part). One per map, replaced each time. Now: %d map%s, %.1f MB.",
                      int(app.map_starts.size()), app.map_starts.size() == 1 ? "" : "s", bytes / 1048576.0);
        row("Start of each map", desc);
        dirty |= toggle("##mapstarts", &c.map_starts);
        if (!app.map_starts.empty()) {
            ImGui::SameLine(0, 16 * app.ui_scale);
            if (ImGui::Button("Delete them")) ImGui::OpenPopup("Delete map starts?");
            if (ImGui::BeginPopupModal("Delete map starts?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::Text("  Delete the saved start of all %d maps?  ", int(app.map_starts.size()));
                ImGui::Dummy(ImVec2(0, 4));
                if (ImGui::Button("Delete", ImVec2(120 * app.ui_scale, 0))) {
                    app.delete_map_starts();
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancel", ImVec2(120 * app.ui_scale, 0))) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
        }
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
    case ACT_REWIND: return "Hold to go back in time";
    case ACT_SCREENSHOT: return "Save the picture as a PNG";
    case ACT_MINIMAP: return "Show or hide the minimap";
    case ACT_RESTART_MAP: return "Back to the start of the map";
    default: return "";
    }
}

void page_controls(App& app) {
    Config& c = app.cfg;
    if (app.touch_ui) {
        muted("Touch controls: Settings > Touch controls. Bluetooth and USB controllers work too; bindings below.");
        ImGui::Dummy(ImVec2(0, 4 * app.ui_scale));
    }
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
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col4(*v ? kSelCard : kPanel));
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
    cheat_card(app, "god", "God mode",
               "Nothing hurts Rayman: enemies, their shots, thorns and spikes go through him, with no hit "
               "point lost and no knock back. Falling into a pit or into water, or leaving the screen, "
               "still costs a life.", &c.cheat_god);
    cheat_card(app, "health", "Infinite health", "Hits still knock Rayman back, but never take away a hit point.",
               &c.cheat_health);
    cheat_card(app, "powers", "All powers",
               "Betilla's powers from the start, kept for good: telescopic fist, hanging on ledges, "
               "swinging from rings, helicopter hair, running. Betilla still gives hers on her maps, "
               "which open the next part of the world map.", &c.cheat_powers);
    cheat_card(app, "gold", "Golden fist", "Every punch throws the golden fist.", &c.cheat_gold_fist);
    cheat_card(app, "follow", "Screen follows Rayman",
               "The screen moves with Rayman wherever he goes, so leaving it never costs a life: not when a fast "
               "flight or a super jump outruns the camera, and not when the screen scrolls on its own.",
               &c.cheat_follow);
    cheat_card(app, "spikes", "Safe spikes",
               "Spikes no longer kill and thorns no longer hurt: Rayman walks over spikes, jumps or flies up "
               "through them, and goes through thorns.", &c.cheat_spikes);
    cheat_card(app, "walls", "Walk through walls",
               "Walls open up in front of Rayman: he walks and jumps through them, and through ceilings. "
               "Floors still hold him, so he lands on the top of whatever he falls onto.", &c.cheat_walls);
    cheat_card(app, "heli", "Infinite helicopter",
               "The helicopter never runs out and holds its height: Up climbs, Down sinks. Started during a jump, "
               "it keeps the jump's rise. Needs the helicopter power. The speed below also applies to the "
               "Musician's super helicopter.",
               &c.cheat_heli);
    if (c.cheat_heli) {
        ImGui::Indent(16 * app.ui_scale);
        static const char* const kSpeed[] = {"1x", "1.5x", "2x", "3x"};
        static const int kHeliPct[] = {100, 150, 200, 300};
        int b = c.heli_pct >= 300 ? 3 : c.heli_pct >= 200 ? 2 : c.heli_pct >= 150 ? 1 : 0;
        const float w = std::min(560 * app.ui_scale, ImGui::GetContentRegionAvail().x);
        if (segmented("helispeed", kSpeed, 4, &b, w)) { c.heli_pct = kHeliPct[b]; c.save(app.cfg_path); }
        muted("Flying speed in every direction (sideways, climbing and sinking), with the helicopter and the "
              "super helicopter. 1x is the game's own speed.");
        ImGui::Unindent(16 * app.ui_scale);
    }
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
        ImGui::PushStyleColor(ImGuiCol_ChildBg, col4(cur ? kSelCard : kPanel));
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

    // The start of each map, kept on entering it
    app.refresh_map_starts();
    section_title(app, "START OF EACH MAP", "Kept when you enter a map. Click one to play it from there.");
    if (app.map_starts.empty()) {
        muted("%s", c.map_starts ? "None yet: entering a map keeps its start." : "Turned off in Settings > Save states.");
        return;
    }
    const float avail = ImGui::GetContentRegionAvail().x;
    const float mgap = 12 * s;
    const int mcols = std::max(2, int((avail + mgap) / (200 * s + mgap)));
    const float mw = (avail - mgap * (mcols - 1)) / mcols;
    const float line = ImGui::GetTextLineHeightWithSpacing();
    int k = 0;
    for (const Mapper::World& w : Mapper::kWorlds)
        for (int n = 1; n <= w.maps; n++) {
            char id[8];
            std::snprintf(id, sizeof(id), "%s%02d", w.code, n);
            const auto it = app.map_starts.find(id);
            if (it == app.map_starts.end()) continue;
            if (k++ % mcols) ImGui::SameLine(0, mgap);
            ImGui::PushID(id);
            const ImVec2 pp = ImGui::GetCursorScreenPos();
            const ImVec2 pic(mw - 16 * s, (mw - 16 * s) * 0.7f);
            const ImVec2 card(mw, pic.y + line * 2 + 22 * s);
            if (ImGui::InvisibleButton("ms", card)) ask_map_start(app, id);
            const bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(pp, ImVec2(pp.x + card.x, pp.y + card.y), hov ? kPanelHi : kPanel, 8 * s);
            const ImVec2 ip(pp.x + 8 * s, pp.y + 8 * s);
            dl->AddRectFilled(ip, ImVec2(ip.x + pic.x, ip.y + pic.y), rgba(10, 12, 24), 6 * s);
            if (it->second.thumb)
                dl->AddImageRounded(tex_id(it->second.thumb), ip, ImVec2(ip.x + pic.x, ip.y + pic.y), ImVec2(0, 0), ImVec2(1, 1),
                                    IM_COL32_WHITE, 6 * s);
            dl->PushClipRect(pp, ImVec2(pp.x + card.x - 6 * s, pp.y + card.y), true);
            dl->AddText(app.font_bold, ImGui::GetFontSize(), ImVec2(ip.x, ip.y + pic.y + 6 * s), ImGui::GetColorU32(ImGuiCol_Text),
                        Mapper::level_title(id).c_str());
            dl->AddText(ImVec2(ip.x, ip.y + pic.y + 6 * s + line), ImGui::GetColorU32(ImGuiCol_TextDisabled), it->second.when.c_str());
            dl->PopClipRect();
            ImGui::PopID();
        }
    map_start_popup(app);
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

// "far left, top": where a point lies in a map, in words. Without the map's size (a map
// not drawn yet) it counts screens from the top left corner instead.
std::string where_in_map(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) {
        const int sx = x / 320, sy = y / 224;
        std::string out = sx == 0 ? "first screen" : "about " + std::to_string(sx) + (sx == 1 ? " screen" : " screens") + " in";
        out += sy == 0 ? ", near the top" : ", " + std::to_string(sy) + (sy == 1 ? " screen" : " screens") + " down";
        return out;
    }
    const float fx = float(x) / float(w), fy = float(y) / float(h);
    const char* across = fx < 0.2f ? "far left" : fx < 0.4f ? "left" : fx < 0.6f ? "middle" : fx < 0.8f ? "right" : "far right";
    const char* up = fy < 0.34f ? "top" : fy < 0.67f ? "half way down" : "bottom";
    return std::string(across) + ", " + up;
}

// A small cage: a box with bars, `open` shows it broken (a tick instead)
void draw_cage_icon(ImDrawList* dl, ImVec2 c, float r, bool open, float alpha) {
    if (open) {
        dl->AddCircleFilled(c, r, rgba(40, 150, 90, int(220 * alpha)), 20);
        const ImVec2 pts[3] = {ImVec2(c.x - r * 0.45f, c.y), ImVec2(c.x - r * 0.1f, c.y + r * 0.38f), ImVec2(c.x + r * 0.5f, c.y - r * 0.38f)};
        dl->AddPolyline(pts, 3, rgba(235, 255, 240, int(255 * alpha)), std::max(1.5f, r * 0.24f));
        return;
    }
    dl->AddCircleFilled(c, r, rgba(70, 48, 8, int(230 * alpha)), 20);
    const ImU32 bar = rgba(255, 214, 90, int(255 * alpha));
    const float w = r * 0.62f, h = r * 0.66f, t = std::max(1.2f, r * 0.13f);
    dl->AddRect(ImVec2(c.x - w, c.y - h), ImVec2(c.x + w, c.y + h), bar, r * 0.12f, t);
    for (int i = -1; i <= 1; i++) dl->AddLine(ImVec2(c.x + i * w * 0.5f, c.y - h), ImVec2(c.x + i * w * 0.5f, c.y + h), bar, t * 0.8f);
}

// Photographer: a camera. Magician: a pointed hat. Exit: "!".
void draw_mark_icon(ImDrawList* dl, ImVec2 c, float r, int kind, float alpha) {
    const ImU32 white = rgba(250, 250, 255, int(255 * alpha));
    const float t = std::max(1.2f, r * 0.16f);
    if (kind == MARK_PHOTO) {
        dl->AddCircleFilled(c, r, rgba(40, 110, 200, int(230 * alpha)), 20);
        dl->AddRectFilled(ImVec2(c.x - r * 0.55f, c.y - r * 0.3f), ImVec2(c.x + r * 0.55f, c.y + r * 0.42f), white, r * 0.1f);
        dl->AddRectFilled(ImVec2(c.x - r * 0.2f, c.y - r * 0.5f), ImVec2(c.x + r * 0.2f, c.y - r * 0.28f), white);
        dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.06f), r * 0.22f, rgba(40, 110, 200, int(255 * alpha)), 12);
    } else if (kind == MARK_MAGICIAN) {
        dl->AddCircleFilled(c, r, rgba(130, 60, 200, int(230 * alpha)), 20);
        dl->AddTriangleFilled(ImVec2(c.x, c.y - r * 0.62f), ImVec2(c.x - r * 0.38f, c.y + r * 0.3f), ImVec2(c.x + r * 0.38f, c.y + r * 0.3f), white);
        dl->AddLine(ImVec2(c.x - r * 0.6f, c.y + r * 0.36f), ImVec2(c.x + r * 0.6f, c.y + r * 0.36f), white, t);
        dl->AddCircleFilled(ImVec2(c.x + r * 0.05f, c.y - r * 0.08f), r * 0.1f, rgba(255, 214, 90, int(255 * alpha)), 8);
    } else if (kind == MARK_ONEUP) {
        // A green disc with a heart
        dl->AddCircleFilled(c, r, rgba(40, 160, 90, int(230 * alpha)), 20);
        const float hr = r * 0.26f;
        dl->AddCircleFilled(ImVec2(c.x - hr * 0.95f, c.y - r * 0.12f), hr, white, 10);
        dl->AddCircleFilled(ImVec2(c.x + hr * 0.95f, c.y - r * 0.12f), hr, white, 10);
        dl->AddTriangleFilled(ImVec2(c.x - hr * 1.9f, c.y - r * 0.04f), ImVec2(c.x + hr * 1.9f, c.y - r * 0.04f), ImVec2(c.x, c.y + r * 0.55f), white);
    } else if (kind == MARK_POWER || kind == MARK_MAXHP) {
        // Red disc with a white cross; the big one has a ring around the cross
        dl->AddCircleFilled(c, r, rgba(215, 50, 80, int(230 * alpha)), 20);
        const float a = r * 0.5f, w = std::max(1.5f, r * 0.26f);
        dl->AddLine(ImVec2(c.x - a, c.y), ImVec2(c.x + a, c.y), white, w);
        dl->AddLine(ImVec2(c.x, c.y - a), ImVec2(c.x, c.y + a), white, w);
        if (kind == MARK_MAXHP) dl->AddCircle(c, r * 0.78f, rgba(255, 220, 120, int(255 * alpha)), 20, std::max(1.0f, r * 0.12f));
    } else if (kind == MARK_FIST) {
        // Gold disc with a fist: four knuckles over a palm
        dl->AddCircleFilled(c, r, rgba(225, 165, 30, int(235 * alpha)), 20);
        const float fw = r * 0.5f;
        dl->AddRectFilled(ImVec2(c.x - fw, c.y - r * 0.12f), ImVec2(c.x + fw, c.y + r * 0.5f), white, r * 0.12f);
        for (int i = 0; i < 4; i++) {
            const float kx = c.x - fw + fw * 0.25f + i * fw * 0.5f;
            dl->AddCircleFilled(ImVec2(kx, c.y - r * 0.18f), fw * 0.27f, white, 8);
        }
    } else {
        dl->AddCircleFilled(c, r, rgba(225, 90, 40, int(230 * alpha)), 20);
        dl->AddLine(ImVec2(c.x, c.y - r * 0.55f), ImVec2(c.x, c.y + r * 0.15f), white, std::max(1.5f, r * 0.24f));
        dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.45f), std::max(1.0f, r * 0.14f), white, 8);
    }
    dl->AddCircle(c, r, rgba(10, 8, 24, int(200 * alpha)), 20, std::max(1.0f, r * 0.1f));
}

// The switch for a kind of item marker (1-ups, power-ups, golden fists), or null
bool* mark_switch(App& app, int kind) {
    switch (mark_group(kind)) {
    case GROUP_LIVES: return &app.cfg.marks_lives;
    case GROUP_POWER: return &app.cfg.marks_power;
    case GROUP_FIST: return &app.cfg.marks_fist;
    default: return nullptr;
    }
}

// Whether a marker is drawn: its kind switched on, and not a 1-up already taken
bool mark_shown(App& app, const Landmark& lm) {
    if (lm.taken) return false;
    const bool* on = mark_switch(app, lm.kind);
    return !on || *on;
}

// What the map's landmarks are: one icon and name per kind found in it. The items
// (1-ups, power-ups, golden fists) are switches: a click or a tap shows or hides them.
void marks_legend(App& app, const LevelMap& m) {
    const CageTracker& ct = app.mapper.cages;
    int n[MARK_KINDS] = {}, taken[MARK_KINDS] = {};
    bool any = false;
    for (const Landmark& lm : ct.marks)
        if (lm.map == m.id) {
            n[lm.kind]++;
            taken[lm.kind] += lm.taken;
            any = true;
        }
    if (!any) return;
    const float s = app.ui_scale, r = 8 * s;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool first = true;
    for (int k = 0; k < MARK_KINDS; k++) {
        if (!n[k]) continue;
        char label[96];
        if (taken[k] && n[k] == 1) std::snprintf(label, sizeof(label), "%s (taken)", mark_name(k));
        else if (taken[k]) std::snprintf(label, sizeof(label), "%s x%d (%d taken)", mark_name(k), n[k], taken[k]);
        else if (n[k] > 1) std::snprintf(label, sizeof(label), "%s x%d", mark_name(k), n[k]);
        else std::snprintf(label, sizeof(label), "%s", mark_name(k));
        const float h = ImGui::GetTextLineHeight();
        const float w = r * 2 + 6 * s + ImGui::CalcTextSize(label).x;
        if (!first) {
            // Next to the last one if it fits, else on a new line
            ImGui::SameLine(0, 18 * s);
            if (ImGui::GetContentRegionAvail().x < w) ImGui::NewLine();
        }
        first = false;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        bool* sw = mark_switch(app, k);
        const bool on = !sw || *sw;
        ImGui::PushID(k);
        if (sw) {
            if (ImGui::InvisibleButton("mk", ImVec2(w, h))) {
                *sw = !*sw;
                app.cfg.save(app.cfg_path);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", on ? "Hide these on the maps" : "Show these on the maps");
        } else {
            ImGui::Dummy(ImVec2(w, h));
        }
        ImGui::PopID();
        const float alpha = on ? 1.0f : 0.35f;
        draw_mark_icon(dl, ImVec2(p.x + r, p.y + h * 0.5f), r, k, alpha);
        const ImVec2 tp(p.x + r * 2 + 6 * s, p.y);
        dl->AddText(tp, on ? ImGui::GetColorU32(ImGuiCol_TextDisabled) : rgba(110, 110, 130), label);
        if (!on) dl->AddLine(ImVec2(tp.x, p.y + h * 0.55f), ImVec2(p.x + w, p.y + h * 0.55f), rgba(150, 150, 170, 200), 1.0f * s);
    }
}

// The cages of the level shown: freed count, then one chip per cage. A chip opens the
// map it is in, centred on it.
void cage_panel(App& app, const LevelMap& m) {
    const float s = app.ui_scale;
    CageTracker& ct = app.mapper.cages;
    const CageLevel* lv = ct.level_of(m.id);
    if (!lv || lv->cages.empty()) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // Six cage icons, then the count
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float r = 9 * s;
    int open = 0;
    for (size_t i = 0; i < lv->cages.size(); i++) {
        draw_cage_icon(dl, ImVec2(p.x + r + i * (2 * r + 4 * s), p.y + r), r, lv->cages[i].open, 1.0f);
        open += lv->cages[i].open;
    }
    ImGui::Dummy(ImVec2(lv->cages.size() * (2 * r + 4 * s), 2 * r));
    ImGui::SameLine(0, 8 * s);
    char buf[160];
    open = std::max(open, lv->opened);  // the game's own count, if it is ahead
    if (ct.known) std::snprintf(buf, sizeof(buf), "%s: %d of %d cages opened", lv->name, open, int(lv->cages.size()));
    else std::snprintf(buf, sizeof(buf), "%s: %d cages", lv->name, int(lv->cages.size()));
    ImGui::PushFont(app.font_bold, 15.0f);
    ImGui::TextUnformatted(buf);
    ImGui::PopFont();
    if (ct.known && open < int(lv->cages.size())) {
        ImGui::SameLine(0, 10 * s);
        muted("%d still to find", int(lv->cages.size()) - open);
    }

    // One chip per cage, missing ones first
    std::vector<const Cage*> order;
    for (const Cage& c : lv->cages) if (!c.open) order.push_back(&c);
    for (const Cage& c : lv->cages) if (c.open) order.push_back(&c);
    const float avail = ImGui::GetContentRegionAvail().x;
    float line_x = 0;
    for (size_t i = 0; i < order.size(); i++) {
        const Cage& c = *order[i];
        int mw = 0, mh = 0;
        const bool drawn = app.mapper.map_size(c.map, mw, mh);
        std::string label = "Map " + std::to_string(lv->map_number(c.map)) + ": " + where_in_map(c.x, c.y, mw, mh);
        if (c.open) label += "  (opened)";
        ImGui::PushID(int(i));
        const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
        const ImVec2 chip(ts.x + 34 * s, ts.y + 10 * s);
        if (i > 0 && line_x + chip.x <= avail) ImGui::SameLine(0, 6 * s);
        else line_x = 0;
        line_x += chip.x + 6 * s;
        const ImVec2 a = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("cage", chip) && drawn) {
            app.view_id = (app.mapper.in_level && app.mapper.level == c.map) ? "" : c.map;
            app.viewed.id.clear();
            app.map_focus = true;
            app.map_focus_x = c.x;
            app.map_focus_y = c.y;
        }
        // Focus counts only for controller navigation: a tap also focuses, and the
        // tooltip would then stay on screen after the finger is gone.
        const bool hov = ImGui::IsItemHovered() || (ImGui::IsItemFocused() && GImGui->NavCursorVisible);
        if (hov && !drawn) ImGui::SetTooltip("This map has not been drawn yet: it is drawn whole the first time you enter it.");
        dl->AddRectFilled(a, ImVec2(a.x + chip.x, a.y + chip.y), hov && drawn ? kPanelHi : kPanel, chip.y * 0.5f);
        draw_cage_icon(dl, ImVec2(a.x + 13 * s, a.y + chip.y * 0.5f), 7 * s, c.open, drawn ? 1.0f : 0.5f);
        dl->AddText(ImVec2(a.x + 26 * s, a.y + 5 * s), c.open ? rgba(150, 200, 170) : drawn ? rgba(255, 226, 140) : rgba(140, 140, 170),
                    label.c_str());
        ImGui::PopID();
    }
}

// "Play this map from its start?" for app.map_start_ask. ask_map_start() asks for it;
// it opens here, at the caller's level (a button deep in a table has its own IDs).
bool g_ask_map_start = false;

void map_start_popup(App& app) {
    const float s = app.ui_scale;
    if (g_ask_map_start) {
        g_ask_map_start = false;
        ImGui::OpenPopup("Go to the map start?");
    }
    if (!ImGui::BeginPopupModal("Go to the map start?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const std::string id = app.map_start_ask;
    const auto it = app.map_starts.find(id);
    ImGui::Text("Play %s from its start?", Mapper::level_title(id).c_str());
    if (it != app.map_starts.end()) muted("Saved %s, when you last entered it.", it->second.when.c_str());
    muted("What you did since your last save state is lost (the resume point keeps the moment you left).");
    ImGui::Dummy(ImVec2(0, 4));
    if (ImGui::Button("Go there", ImVec2(140 * s, 0))) {
        if (app.booted && app.cfg.auto_state && app.session_frames > 120 && app.s.msh2.enabled) app.save_state_slot(0, true);
        ImGui::CloseCurrentPopup();
        if (app.load_map_start(id)) app.view_id.clear();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(140 * s, 0))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void ask_map_start(App& app, const std::string& id) {
    app.map_start_ask = id;
    g_ask_map_start = true;
}

// "best 0:42.3 · last 0:50.1 · 3 deaths" for a map, "" if it has no record yet
std::string map_stats_line(App& app, const std::string& id) {
    app.ensure_stats();
    const auto it = app.stats.find(id);
    if (it == app.stats.end()) return {};
    const App::MapStats& st = it->second;
    std::string out;
    auto add = [&](const std::string& part) { out += (out.empty() ? "" : "  Â·  ") + part; };
    if (st.best) add("best " + fmt_run_time(st.best));
    if (st.last && st.last != st.best) add("last " + fmt_run_time(st.last));
    if (st.finishes) add(std::to_string(st.finishes) + (st.finishes == 1 ? " time finished" : " times finished"));
    add(std::to_string(st.deaths) + (st.deaths == 1 ? " death" : " deaths"));
    return out;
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

    // Header. It scrolls on its own (finger swipe or wheel) when it is taller than
    // two fifths of the page: on a phone the cage chips alone can fill the screen,
    // and the map below keeps the rest of the page either way.
    const bool whole = !m.id.empty() && app.mapper.is_full(m.id);
    const float info_max = std::max(ImGui::GetContentRegionAvail().y * 0.4f, 60 * s);
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, info_max));
    ImGui::BeginChild("mapinfo", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY);
    ImGui::PushFont(app.font_bold, 18.0f);
    ImGui::TextUnformatted(m.id.empty() ? "Not in a level" : Mapper::level_title(m.id).c_str());
    ImGui::PopFont();
    if (!live) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Back to the current level")) app.view_id.clear();
    }
    // The state kept when this map was last entered: play from there
    app.refresh_map_starts();
    const auto start = m.id.empty() ? app.map_starts.end() : app.map_starts.find(m.id);
    if (start != app.map_starts.end()) {
        ImGui::SameLine(0, 12 * s);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.45f, 0.28f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.56f, 0.34f, 1.0f));
        const bool go = app.touch_ui ? ImGui::Button("Play from the start of this map") : ImGui::SmallButton("Play from the start of this map");
        ImGui::PopStyleColor(2);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Saved %s, when you last entered this map", start->second.when.c_str());
        if (go) ask_map_start(app, m.id);
    }
    map_start_popup(app);
    if (m.empty()) {
        muted("%s", live ? "The whole map appears a few seconds after a level starts." : "This map has not been drawn yet.");
    } else {
        const char* how = app.touch_ui ? "drag to move, + and - to zoom" : "mouse wheel, triggers or + - zoom, drag or right stick moves";
        if (whole) muted("Whole map, %d x %d pixels  ·  %s", m.x1, m.y1, how);
        const std::string rec = map_stats_line(app, m.id);
        if (!rec.empty()) muted("Your runs: %s", rec.c_str());
        else muted("Explored area %d x %d pixels (drawn by an older version: the whole map replaces it next time you enter "
                   "this level)", m.x1, m.y1);
        cage_panel(app, m);
        if (whole) marks_legend(app, m);
    }
    ImGui::EndChild();
    if (m.empty()) return;

    // Canvas
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 a = ImGui::GetCursorScreenPos();
    // Leaves room for the space the page adds at its end, so nothing overflows
    const float tail = 20 * s + ImGui::GetStyle().ItemSpacing.y * 2 + 8 * s;
    const ImVec2 size(avail.x, std::max(avail.y - tail, 60.0f));
    ImGui::SetNextItemAllowOverlap();  // the zoom buttons sit on it
    ImGui::InvisibleButton("canvas", size);
    const ImVec2 after = ImGui::GetCursorScreenPos();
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
    if (app.map_focus) {
        // Centre on a cage picked in the panel, close enough to see it
        app.map_focus = false;
        app.map_zoom = std::max(fit, std::min(1.5f, 8.0f));
        app.map_pan_x = (mw * 0.5f - float(app.map_focus_x)) * app.map_zoom;
        app.map_pan_y = (mh * 0.5f - float(app.map_focus_y)) * app.map_zoom;
    }
    const float z = app.map_zoom;
    const ImVec2 o(a.x + size.x * 0.5f + app.map_pan_x - mw * z * 0.5f, a.y + size.y * 0.5f + app.map_pan_y - mh * z * 0.5f);
    dl->PushClipRect(a, ImVec2(a.x + size.x, a.y + size.y), true);
    dl->AddImage(tex_id(app.map_tex), o, ImVec2(o.x + mw * z, o.y + mh * z));
    if (whole) {
        // Photographers, magicians and exit signs
        for (const Landmark& lm : app.mapper.cages.marks) {
            if (lm.map != m.id || !mark_shown(app, lm)) continue;
            const ImVec2 cp(o.x + lm.x * z, o.y + lm.y * z);
            const float r = 10 * s;
            draw_mark_icon(dl, cp, r, lm.kind, 1.0f);
            if (ImGui::IsMouseHoveringRect(ImVec2(cp.x - r, cp.y - r), ImVec2(cp.x + r, cp.y + r)))
                ImGui::SetTooltip("%s", mark_name(lm.kind));
        }
        // Cages in this map: closed ones pulse
        if (const CageLevel* lv = app.mapper.cages.level_of(m.id)) {
            const float pulse = 0.5f + 0.5f * std::sin(float(ImGui::GetTime()) * 5.0f);
            int n = 0;
            for (const Cage& c : lv->cages) {
                n++;
                if (c.map != m.id) continue;
                const ImVec2 cp(o.x + c.x * z, o.y + c.y * z);
                const float r = 11 * s;
                if (!c.open) dl->AddCircle(cp, r + (3 + 5 * pulse) * s, rgba(255, 210, 63, int(200 - 120 * pulse)), 24, 2.5f * s);
                draw_cage_icon(dl, cp, r, c.open, 1.0f);
                if (ImGui::IsMouseHoveringRect(ImVec2(cp.x - r, cp.y - r), ImVec2(cp.x + r, cp.y + r)))
                    ImGui::SetTooltip("Cage %d of %d%s", n, int(lv->cages.size()), c.open ? " (opened)" : "");
            }
        }
    }
    if (live && whole && app.mapper.in_level && app.mapper.cam_valid) {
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

    // Buttons in the top right corner of the map: zoom in and out (about the middle),
    // the whole map, and Rayman. They are what a touch screen has for zooming.
    {
        const float bs = std::max(ImGui::GetFrameHeight() * 1.15f, 34 * s), gap = 6 * s;
        const bool show_ray = live && whole && app.mapper.in_level && app.mapper.cam_valid;
        const int n = show_ray ? 4 : 3;
        const float wfit = bs * 1.6f, wray = bs * 2.3f;
        float total = bs * 2 + wfit + gap * 2 + (show_ray ? wray + gap : 0);
        ImVec2 p(a.x + size.x - total - 8 * s, a.y + 8 * s);
        auto zoom_by = [&](float k) {
            const float old = app.map_zoom;
            app.map_zoom = std::clamp(old * k, fit * 0.5f, 8.0f);
            app.map_pan_x *= app.map_zoom / old;
            app.map_pan_y *= app.map_zoom / old;
        };
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8 * s);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.08f, 0.07f, 0.18f, 0.88f));
        for (int i = 0; i < n; i++) {
            ImGui::SetCursorScreenPos(p);
            const float w = i < 2 ? bs : i == 2 ? wfit : wray;
            const char* label = i == 0 ? "-##mz" : i == 1 ? "+##mz" : i == 2 ? "Fit##mz" : "Rayman##mz";
            if (ImGui::Button(label, ImVec2(w, bs))) {
                if (i == 0) zoom_by(0.8f);
                else if (i == 1) zoom_by(1.25f);
                else if (i == 2) { app.map_zoom = fit; app.map_pan_x = app.map_pan_y = 0; }
                else {
                    app.map_focus = true;
                    app.map_focus_x = app.mapper.ray_x;
                    app.map_focus_y = app.mapper.ray_y;
                }
            }
            p.x += w + gap;
        }
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        ImGui::SetCursorScreenPos(after);
        ImGui::Dummy(ImVec2(0, 0));
    }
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
    muted("%d of %d level maps drawn (each is drawn whole the first time you enter it). Pick one to open it.", explored, total);
    CageTracker& ct = app.mapper.cages;
    if (ct.known && ct.total_cages() > 0) {
        ImGui::PushFont(app.font_bold, 15.0f);
        ImGui::Text("Electoon cages opened: %d of %d", ct.total_opened(), ct.total_cages());
        ImGui::PopFont();
    }

    const float box_w = 128 * s, box_h = 76 * s, gap = 8 * s;
    for (const Mapper::World& w : Mapper::kWorlds) {
        section_title(app, w.name);
        // The world's levels and their cages
        if (ct.scanned) {
            std::string line;
            for (const CageLevel& lv : ct.levels) {
                if (std::strcmp(lv.world, w.code) != 0 || lv.cages.empty()) continue;
                if (!line.empty()) line += "   ·   ";
                line += lv.name;
                if (ct.known) line += " " + std::to_string(lv.opened) + "/" + std::to_string(int(lv.cages.size()));
            }
            if (!line.empty()) muted("%s", line.c_str());
        }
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
            // Cages in this map: opened / there
            if (const CageLevel* lv = ct.level_of(id)) {
                int here = 0, open = 0;
                for (const Cage& c : lv->cages)
                    if (c.map == id) { here++; open += c.open; }
                if (here > 0) {
                    char cb[16];
                    if (ct.known) std::snprintf(cb, sizeof(cb), "%d/%d", open, here);
                    else std::snprintf(cb, sizeof(cb), "%d", here);
                    const ImVec2 cs = ImGui::CalcTextSize(cb);
                    const ImVec2 b0(p.x + 4 * s, p.y + box_h - 22 * s), b1(b0.x + cs.x + 28 * s, p.y + box_h - 4 * s);
                    dl->AddRectFilled(b0, b1, rgba(0, 0, 0, 170), 4 * s);
                    draw_cage_icon(dl, ImVec2(b0.x + 10 * s, (b0.y + b1.y) * 0.5f), 7 * s, ct.known && open == here, 1.0f);
                    dl->AddText(ImVec2(b0.x + 21 * s, b0.y + 1 * s), ct.known && open == here ? rgba(150, 220, 170) : rgba(255, 226, 140), cb);
                }
            }
            if (app.map_starts.count(id)) {
                // Its start is kept: a green "play" badge in the top right corner
                const ImVec2 bc(p.x + box_w - 13 * s, p.y + 13 * s);
                dl->AddCircleFilled(bc, 9 * s, rgba(40, 150, 90, 235), 16);
                dl->AddTriangleFilled(ImVec2(bc.x - 3 * s, bc.y - 5 * s), ImVec2(bc.x - 3 * s, bc.y + 5 * s), ImVec2(bc.x + 5.5f * s, bc.y),
                                      rgba(255, 255, 255));
            }
            if (app.mapper.in_level && app.mapper.level == id) {
                dl->AddRect(p, ImVec2(p.x + box_w, p.y + box_h), kAccentU, 6 * s, 2.5f * s);
                dl->AddText(ImVec2(p.x + box_w - 62 * s, p.y + box_h - 20 * s), kAccentU, "you are here");
            }
            ImGui::PopID();
        }
    }
}

// Progress: the whole game at a glance (cages, 1-ups, maps visited and finished,
// deaths), then one row per level; a row opens to show its maps, their times and a
// button to play each from its start.
void progress_view(App& app) {
    const float s = app.ui_scale;
    app.ensure_stats();
    CageTracker& ct = app.mapper.cages;
    if (app.booted) ct.scan(app.s.disc);

    struct Group { const char* name; const char* world; int first, last; const CageLevel* lv; };
    std::vector<Group> groups;
    for (const CageLevel& lv : ct.levels) groups.push_back({lv.name, lv.world, lv.first, lv.last, &lv});
    groups.push_back({"Candy Chateau", "CAK", 1, 4, nullptr});

    auto map_id = [](const char* w, int n) {
        char id[8];
        std::snprintf(id, sizeof(id), "%s%02d", w, n);
        return std::string(id);
    };
    auto visited = [&](const std::string& id) {
        const auto it = app.stats.find(id);
        return (it != app.stats.end() && it->second.visits > 0) || app.mapper.is_full(id);
    };
    auto finished = [&](const std::string& id) {
        const auto it = app.stats.find(id);
        return it != app.stats.end() && it->second.finishes > 0;
    };
    auto oneups = [&](const std::string& id, int& total, int& taken) {
        for (const Landmark& lm : ct.marks)
            if (lm.map == id && lm.kind == MARK_ONEUP) {
                total++;
                taken += lm.taken;
            }
    };

    // Totals
    int maps = 0, seen = 0, done = 0, deaths = 0, ups = 0, ups_taken = 0;
    for (const Group& g : groups)
        for (int n = g.first; n <= g.last; n++) {
            const std::string id = map_id(g.world, n);
            maps++;
            seen += visited(id);
            done += finished(id);
            oneups(id, ups, ups_taken);
            const auto it = app.stats.find(id);
            if (it != app.stats.end()) deaths += it->second.deaths;
        }
    const int cages = ct.total_cages(), opened = ct.total_opened();
    {
        struct Box { const char* label; std::string value; std::string sub; };
        char pct[32];
        std::snprintf(pct, sizeof(pct), "%d%%", cages ? opened * 100 / cages : 0);
        const Box boxes[] = {
            {"Electoon cages", ct.known ? std::to_string(opened) + " / " + std::to_string(cages) : "-", ct.known ? pct : "start the game"},
            {"1-ups taken", ct.known ? std::to_string(ups_taken) + " / " + std::to_string(ups) : "-", ""},
            {"Maps visited", std::to_string(seen) + " / " + std::to_string(maps), ""},
            {"Maps finished", std::to_string(done) + " / " + std::to_string(maps), "timed"},
            {"Deaths", std::to_string(deaths), ""},
        };
        const int n = 5;
        const float gap = 10 * s;
        const float avail = ImGui::GetContentRegionAvail().x;
        const int per_row = std::max(2, std::min(n, int((avail + gap) / (130 * s + gap))));
        const float bw = (avail - gap * (per_row - 1)) / per_row, bh = 64 * s;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        for (int i = 0; i < n; i++) {
            if (i % per_row) ImGui::SameLine(0, gap);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            dl->AddRectFilled(p, ImVec2(p.x + bw, p.y + bh), kPanel, 8 * s);
            dl->AddText(ImVec2(p.x + 10 * s, p.y + 6 * s), ImGui::GetColorU32(ImGuiCol_TextDisabled), boxes[i].label);
            dl->AddText(app.font_bold, 22.0f * s, ImVec2(p.x + 10 * s, p.y + 24 * s), kAccentU, boxes[i].value.c_str());
            if (!boxes[i].sub.empty()) {
                const ImVec2 ts = ImGui::CalcTextSize(boxes[i].sub.c_str());
                dl->AddText(ImVec2(p.x + bw - ts.x - 10 * s, p.y + bh - ts.y - 8 * s), ImGui::GetColorU32(ImGuiCol_TextDisabled),
                            boxes[i].sub.c_str());
            }
            ImGui::Dummy(ImVec2(bw, bh));
        }
    }
    ImGui::PushTextWrapPos(0.0f);
    muted("A map counts as finished when you go on to the next one, or leave it at its exit sign. Times are game time "
          "(pauses do not count); a run that used rewind or a save state is not a best time.");
    ImGui::PopTextWrapPos();

    // One row per level
    static std::string open_level;
    const ImGuiTableFlags tf = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp;
    if (!ImGui::BeginTable("progress", 6, tf)) return;
    ImGui::TableSetupColumn("Level", ImGuiTableColumnFlags_WidthStretch, 3.0f);
    ImGui::TableSetupColumn("Cages", ImGuiTableColumnFlags_WidthStretch, 1.4f);
    ImGui::TableSetupColumn("1-ups", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("Maps", ImGuiTableColumnFlags_WidthStretch, 1.6f);
    ImGui::TableSetupColumn("Best time", ImGuiTableColumnFlags_WidthStretch, 1.6f);
    ImGui::TableSetupColumn("Deaths", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableHeadersRow();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (const Group& g : groups) {
        const int nmaps = g.last - g.first + 1;
        int g_seen = 0, g_done = 0, g_deaths = 0, g_ups = 0, g_taken = 0, g_best_n = 0;
        u32 g_best = 0;
        for (int n = g.first; n <= g.last; n++) {
            const std::string id = map_id(g.world, n);
            g_seen += visited(id);
            g_done += finished(id);
            oneups(id, g_ups, g_taken);
            const auto it = app.stats.find(id);
            if (it != app.stats.end()) {
                g_deaths += it->second.deaths;
                if (it->second.best) {
                    g_best += it->second.best;
                    g_best_n++;
                }
            }
        }
        const int lc = g.lv ? int(g.lv->cages.size()) : 0, lo = g.lv ? g.lv->opened : 0;
        const bool complete = g.lv && ct.known && lc > 0 && lo >= lc;
        const bool is_open = open_level == g.name;
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::PushID(g.name);
        if (ImGui::Selectable("##lvl", is_open, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap,
                              ImVec2(0, ImGui::GetFrameHeight())))
            open_level = is_open ? std::string() : std::string(g.name);
        ImGui::SameLine(0, 0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(is_open ? "v " : "> ");
        ImGui::SameLine(0, 2 * s);
        ImGui::PushFont(app.font_bold, 15.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, complete ? kGood : kText);
        ImGui::TextUnformatted(g.name);
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::TableSetColumnIndex(1);
        ImGui::AlignTextToFramePadding();
        if (g.lv && lc > 0) {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float h = ImGui::GetTextLineHeight();
            draw_cage_icon(dl, ImVec2(p.x + h * 0.45f, p.y + h * 0.5f), h * 0.42f, complete, 1.0f);
            ImGui::Dummy(ImVec2(h * 1.1f, h));
            ImGui::SameLine(0, 0);
            if (ct.known) ImGui::Text("%d / %d", lo, lc);
            else ImGui::Text("%d", lc);
        } else {
            muted("-");
        }
        ImGui::TableSetColumnIndex(2);
        ImGui::AlignTextToFramePadding();
        if (g_ups) ImGui::Text("%d / %d", g_taken, g_ups);
        else muted("-");
        ImGui::TableSetColumnIndex(3);
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%d / %d", g_seen, nmaps);
        if (g_done) {
            ImGui::SameLine();
            muted("(%d finished)", g_done);
        }
        ImGui::TableSetColumnIndex(4);
        ImGui::AlignTextToFramePadding();
        if (g_best_n == nmaps) ImGui::TextUnformatted(fmt_run_time(g_best).c_str());
        else if (g_best_n) muted("%d of %d maps", g_best_n, nmaps);
        else muted("-");
        ImGui::TableSetColumnIndex(5);
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%d", g_deaths);
        ImGui::PopID();

        if (!is_open) continue;
        for (int n = g.first; n <= g.last; n++) {
            const std::string id = map_id(g.world, n);
            const auto it = app.stats.find(id);
            const App::MapStats st = it != app.stats.end() ? it->second : App::MapStats{};
            ImGui::TableNextRow();
            ImGui::PushID(id.c_str());
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::Indent(22 * s);
            ImGui::Text("Map %d", n - g.first + 1);
            if (app.map_starts.count(id)) {
                ImGui::SameLine(0, 10 * s);
                if (ImGui::SmallButton("Play from its start")) ask_map_start(app, id);
            }
            ImGui::Unindent(22 * s);
            ImGui::TableSetColumnIndex(1);
            ImGui::AlignTextToFramePadding();
            if (g.lv) {
                int here = 0, op = 0;
                for (const Cage& c : g.lv->cages)
                    if (c.map == id) {
                        here++;
                        op += c.open;
                    }
                if (here && ct.known) muted("%d / %d", op, here);
                else if (here) muted("%d", here);
            }
            ImGui::TableSetColumnIndex(2);
            ImGui::AlignTextToFramePadding();
            {
                int t = 0, k = 0;
                oneups(id, t, k);
                if (t) muted("%d / %d", k, t);
            }
            ImGui::TableSetColumnIndex(3);
            ImGui::AlignTextToFramePadding();
            muted("%s", finished(id) ? "finished" : visited(id) ? "visited" : "not yet");
            ImGui::TableSetColumnIndex(4);
            ImGui::AlignTextToFramePadding();
            if (st.best) muted("%s", fmt_run_time(st.best).c_str());
            else if (st.last) muted("last %s", fmt_run_time(st.last).c_str());
            ImGui::TableSetColumnIndex(5);
            ImGui::AlignTextToFramePadding();
            if (st.deaths) muted("%d", st.deaths);
            ImGui::PopID();
        }
    }
    ImGui::EndTable();
    map_start_popup(app);
}

void page_map(App& app) {
    // The page itself never scrolls: its parts (the information above the map, the
    // map, the world list) scroll on their own. ImGui would otherwise scroll it to
    // show an item a finger just tapped, out of reach of the tabs.
    ImGui::SetScrollY(0.0f);
    app.refresh_map_starts();
    if (app.booted) {
        app.mapper.try_full(app.s);
        app.refresh_cages(true);
    }
    static int tab = 0;
    static const char* const kTabs[] = {"Level map", "World map", "Progress"};
    if (!app.view_id.empty()) tab = 0;
    const int before = tab;
    segmented("maptab", kTabs, 3, &tab, 480 * app.ui_scale);
    // The live minimap, switched here too (also: N, or hold the touch MAP button)
    ImGui::SameLine(0, 24 * app.ui_scale);
    if (toggle("##mapmini", &app.cfg.minimap)) app.cfg.save(app.cfg_path);
    ImGui::SameLine(0, 8 * app.ui_scale);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Minimap while playing");
    if (tab == 1 && before != 1) app.map_thumbs_dirty = true;
    if (tab == 1 && before == 1 && ImGui::IsWindowAppearing()) app.map_thumbs_dirty = true;
    ImGui::Dummy(ImVec2(0, 4 * app.ui_scale));
    if (tab == 0) {
        level_map_view(app);
    } else if (tab == 1) {
        const float tail = 20 * app.ui_scale + ImGui::GetStyle().ItemSpacing.y * 2;
        ImGui::BeginChild("worlds", ImVec2(0, std::max(ImGui::GetContentRegionAvail().y - tail, 60.0f)));
        world_map_view(app);
        if (!app.view_id.empty()) tab = 0;
        ImGui::EndChild();
    } else {
        const float tail = 20 * app.ui_scale + ImGui::GetStyle().ItemSpacing.y * 2;
        ImGui::BeginChild("progress", ImVec2(0, std::max(ImGui::GetContentRegionAvail().y - tail, 60.0f)));
        progress_view(app);
        if (!app.view_id.empty()) tab = 0;
        ImGui::EndChild();
    }
}

// ---------------------------------------------------------------- frame

// ---------------------------------------------------------------- about

constexpr const char* kRepoUrl = "https://github.com/Ald3b4r4n/ThunderMan";
constexpr const char* kReleasesUrl = "https://github.com/Ald3b4r4n/ThunderMan/releases";
constexpr const char* kPortfolioUrl = "https://www.antoniorafael.com.br/";
constexpr const char* kCompanyUrl = "https://www.arsoftwaredevelopment.com.br/";

// A link line: label on the left, host on the right, the whole row taps.
void link_row(App& app, const char* label, const char* host, const char* url) {
    const float s = app.ui_scale;
    ImGui::PushID(url);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 size(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight() * 1.25f);
    if (ImGui::InvisibleButton("link", size)) SDL_OpenURL(url);
    const bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q(p.x + size.x, p.y + size.y);
    dl->AddRectFilled(p, q, hov ? rgba(50, 44, 108, 220) : rgba(24, 22, 54, 200), 10 * s);
    dl->AddRect(p, q, kRim, 10 * s, 1.0f);
    const float ty = p.y + (size.y - ImGui::GetTextLineHeight()) * 0.5f;
    dl->AddText(ImVec2(p.x + 14 * s, ty), rgba(240, 240, 255), label);
    const ImVec2 hs = ImGui::CalcTextSize(host);
    const float ax = q.x - 16 * s, ay = p.y + size.y * 0.5f, a = 4.5f * s;
    dl->AddText(ImVec2(ax - 12 * s - hs.x, ty), hov ? rgba(190, 172, 255) : rgba(150, 154, 198), host);
    dl->AddLine(ImVec2(ax - a, ay - a), ImVec2(ax, ay), rgba(190, 172, 255), 1.6f * s);
    dl->AddLine(ImVec2(ax, ay), ImVec2(ax - a, ay + a), rgba(190, 172, 255), 1.6f * s);
    ImGui::PopID();
}

void page_about(App& app) {
    const float s = app.ui_scale;
    const float full = ImGui::GetContentRegionAvail().x;

    // App: a lit gradient card with the mark, version and links
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float h = 178 * s, round = 18 * s;
        const ImVec2 q(p.x + full, p.y + h);
        glow(dl, p, q, round, 12 * s, 120, 90, 255, 60);
        fill_gradient(dl, p, q, rgba(110, 64, 230), rgba(40, 96, 220), round, ImVec2(1, 1));
        dl->AddRect(p, q, rgba(214, 200, 255, 110), round, 1.0f);
        draw_logo(dl, ImVec2(p.x + 22 * s, p.y + 22 * s), 56 * s);
        ImGui::PushFont(app.font_title, 26.0f);
        dl->AddText(ImVec2(p.x + 94 * s, p.y + 22 * s), rgba(255, 255, 255), "ThunderMan");
        ImGui::PopFont();
        char ver[64];
        std::snprintf(ver, sizeof(ver), "version %s  ·  Rayman (Sega Saturn) native port", TM_VERSION);
        ImGui::PushFont(app.font_body, 14.0f);
        dl->AddText(ImVec2(p.x + 94 * s, p.y + 56 * s), rgba(230, 226, 255, 220), ver);
        ImGui::PopFont();
        ImGui::SetCursorScreenPos(ImVec2(p.x + 22 * s, p.y + 92 * s));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + full - 44 * s);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 0.94f));
        ImGui::TextUnformatted("Free and open source. Runs Rayman natively on Windows and Android from your own disc image; "
                               "everything stays on your device.");
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        ImGui::SetCursorScreenPos(ImVec2(p.x + 22 * s, q.y - ImGui::GetFrameHeight() - 16 * s));
        ImGui::PushStyleColor(ImGuiCol_Button, col4(rgba(255, 255, 255, 40)));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, col4(rgba(255, 255, 255, 70)));
        ImGui::PushStyleColor(ImGuiCol_Border, col4(rgba(255, 255, 255, 90)));
        if (ImGui::Button("Source code")) SDL_OpenURL(kRepoUrl);
        ImGui::SameLine(0, 10 * s);
        if (ImGui::Button("All versions")) SDL_OpenURL(kReleasesUrl);
        ImGui::PopStyleColor(3);
        ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 12 * s));
        ImGui::Dummy(ImVec2(full, 0));
    }

    update_panel(app);

    // Developer
    card_begin(app, "dev");
    {
        card_label(app, "DEVELOPER");
        ImGui::Dummy(ImVec2(0, 2 * s));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float d = 56 * s;
        const ImVec2 c(p.x + d * 0.5f, p.y + d * 0.5f);
        for (int i = 5; i >= 1; i--) dl->AddCircleFilled(c, d * 0.5f + i * 2.0f * s, rgba(130, 96, 255, 14), 48);
        const int v0 = dl->VtxBuffer.Size;
        dl->AddCircleFilled(c, d * 0.5f, IM_COL32_WHITE, 48);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, v0, dl->VtxBuffer.Size, p, ImVec2(p.x + d, p.y + d), rgba(156, 96, 255),
                                                      rgba(52, 120, 255));
        ImGui::PushFont(app.font_title, 22.0f);
        const ImVec2 ts = ImGui::CalcTextSize("AR");
        dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), rgba(255, 255, 255), "AR");
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(d, d));
        ImGui::SameLine(0, 14 * s);
        ImGui::BeginGroup();
        ImGui::Dummy(ImVec2(0, 4 * s));
        ImGui::PushFont(app.font_bold, 20.0f);
        ImGui::TextUnformatted("Ant\xC3\xB4nio Rafael");
        ImGui::PopFont();
        muted("Full Stack Developer");
        ImGui::EndGroup();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted("Full Stack developer focused on React, Node, Kotlin and SQL/NoSQL databases. Founder of "
                               "AR Software Development, a software house that builds polished web systems, mobile apps, "
                               "automations and MVPs.");
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0, 2 * s));
        link_row(app, "Portfolio", "antoniorafael.com.br", kPortfolioUrl);
        link_row(app, "AR Software Development", "arsoftwaredevelopment.com.br", kCompanyUrl);
        ImGui::Dummy(ImVec2(0, 2 * s));
        if (big_button(app, "I want an app like this", true, ImVec2(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight() * 1.35f)))
            SDL_OpenURL(kCompanyUrl);
        ImGui::Dummy(ImVec2(0, 4 * s));
    }
    card_end();
    ImGui::Dummy(ImVec2(0, 2 * s));

    // Responsible use
    card_begin(app, "legal");
    card_label(app, "RESPONSIBLE USE");
    ImGui::PushTextWrapPos(0.0f);
    muted("ThunderMan is an independent project, not affiliated with Ubisoft or Sega. It contains no game data: "
          "play only your own copy of the disc. Rayman is a trademark of its owners.");
    ImGui::PopTextWrapPos();
    card_end();

    // Footer: Made with a heart in Brazil
    {
        ImGui::Dummy(ImVec2(0, 8 * s));
        const char* a = "Made with";
        const char* b = "in Brazil";
        const ImVec2 sa = ImGui::CalcTextSize(a), sb = ImGui::CalcTextSize(b);
        const float hw = sa.y * 0.8f, gap = 6 * s, total = sa.x + gap + hw + gap + sb.x;
        const ImVec2 p(ImGui::GetCursorScreenPos().x + (full - total) * 0.5f, ImGui::GetCursorScreenPos().y);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImU32 mc = ImGui::GetColorU32(kMuted);
        dl->AddText(p, mc, a);
        const float hx = p.x + sa.x + gap, hy = p.y + sa.y * 0.18f, r = hw * 0.27f;
        const ImU32 heart = rgba(255, 92, 140);
        dl->AddCircleFilled(ImVec2(hx + r, hy + r), r, heart, 16);
        dl->AddCircleFilled(ImVec2(hx + hw - r, hy + r), r, heart, 16);
        dl->AddTriangleFilled(ImVec2(hx + 0.02f * hw, hy + r * 1.25f), ImVec2(hx + hw * 0.98f, hy + r * 1.25f), ImVec2(hx + hw * 0.5f, hy + hw * 0.92f), heart);
        dl->AddText(ImVec2(hx + hw + gap, p.y), mc, b);
        ImGui::Dummy(ImVec2(full, sa.y));
    }
}

void nav_item(App& app, int page) {
    const float s = app.ui_scale;
    const bool sel = app.page == page;
    ImGui::PushID(page);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 size(ImGui::GetContentRegionAvail().x, 41 * s);
    if (ImGui::InvisibleButton("nav", size)) {
        app.page = page;
        app.browser_open = false;
    }
    const bool hov = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q(p.x + size.x, p.y + size.y);
    const float round = 12 * s;
    if (sel) {
        glow(dl, p, q, round, 8 * s, 120, 90, 255, 50);
        fill_gradient(dl, p, q, kViolet, kBlue, round, ImVec2(1, 0), 0.38f);
        dl->AddRect(p, q, rgba(170, 146, 255, 130), round, 1.0f);
        dl->AddRectFilled(ImVec2(p.x + 5 * s, p.y + 12 * s), ImVec2(p.x + 8 * s, q.y - 12 * s), rgba(225, 216, 255), 2 * s);
    } else if (hov) {
        dl->AddRectFilled(p, q, rgba(40, 36, 86, 170), round);
    }
    const ImU32 col = sel ? rgba(255, 255, 255) : hov ? rgba(226, 228, 250) : rgba(150, 154, 198);
    draw_page_icon(dl, page, ImVec2(p.x + 31 * s, p.y + size.y * 0.5f), 9.0f * s, col);
    ImGui::PushFont(app.font_bold, 15.5f);
    const ImVec2 ts = ImGui::CalcTextSize(kPageNames[page]);
    dl->AddText(ImVec2(p.x + 54 * s, p.y + (size.y - ts.y) * 0.5f), col, kPageNames[page]);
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
    ImGui::EndChild();
}
#endif

void draw_menu(App& app) {
    const float s = app.ui_scale;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    // Keep the menu clear of display cutouts; the background still fills the screen.
    ImVec2 wp = vp->Pos, ws = vp->Size;
    if (app.touch_ui && app.safe.w > 0 && app.safe.h > 0) {
        wp = ImVec2(vp->Pos.x + app.safe.x, vp->Pos.y + app.safe.y);
        ws = ImVec2(app.safe.w, app.safe.h);
    }
    const ImVec2 va = vp->Pos, vb(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y);
    const double t = ImGui::GetTime();
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    const float side_w = 236 * s;

    // Background: the backdrop in the launcher, the dimmed game in game
    if (app.booted) {
        bg->AddRectFilled(va, vb, rgba(6, 6, 18, 212));
    } else {
        draw_backdrop(bg, ImVec2(wp.x + side_w, va.y), vb, t);
        if (app.page != PAGE_HOME) bg->AddRectFilled(ImVec2(wp.x + side_w, va.y), vb, rgba(9, 9, 22, 200));
        else
            bg->AddRectFilledMultiColor(ImVec2(wp.x + side_w, va.y), ImVec2(vb.x, va.y + vp->Size.y * 0.6f), rgba(9, 9, 22, 225),
                                        rgba(9, 9, 22, 150), rgba(9, 9, 22, 0), rgba(9, 9, 22, 0));
    }
    // Sidebar glass, from the screen edge, with a lit right rim
    bg->AddRectFilled(va, ImVec2(wp.x + side_w, vb.y), app.booted ? rgba(12, 11, 28, 236) : kSidebar);
    bg->AddRectFilledMultiColor(ImVec2(wp.x + side_w - 1, va.y), ImVec2(wp.x + side_w + 1, vb.y), rgba(150, 120, 255, 30),
                                rgba(150, 120, 255, 30), rgba(80, 130, 255, 150), rgba(80, 130, 255, 150));

    ImGui::SetNextWindowPos(wp);
    ImGui::SetNextWindowSize(ws);
    ImGui::SetNextWindowBgAlpha(0.0f);
    ImGui::Begin("##menu", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoBringToFrontOnFocus);

    // Sidebar
    ImGui::SetCursorPos(ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14 * s, 18 * s));
    ImGui::BeginChild("sidebar", ImVec2(side_w, ws.y), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        draw_logo(dl, ImVec2(p.x + 4 * s, p.y), 42 * s);
        ImGui::PushFont(app.font_title, 20.0f);
        dl->AddText(ImVec2(p.x + 58 * s, p.y + 1 * s), rgba(255, 255, 255), "ThunderMan");
        ImGui::PopFont();
        ImGui::PushFont(app.font_body, 13.0f);
        dl->AddText(ImVec2(p.x + 58 * s, p.y + 25 * s), rgba(160, 156, 214), "Rayman  ·  Sega Saturn");
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, 58 * s));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 4 * s));
        for (int pg = 0; pg < PAGE_COUNT; pg++) nav_item(app, pg);
        ImGui::PopStyleVar();

        // Footer
        const float fy = ImGui::GetWindowHeight() - 78 * s;
        if (ImGui::GetCursorPosY() < fy) ImGui::SetCursorPosY(fy);
        const char* pn = app.pad ? SDL_GetGamepadName(app.pad) : nullptr;
        const ImVec2 f = ImGui::GetCursorScreenPos();
        dl->AddCircleFilled(ImVec2(f.x + 6 * s, f.y + 11 * s), 4 * s, pn ? rgba(90, 222, 150) : rgba(176, 150, 255));
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 18 * s);
        ImGui::PushFont(app.font_bold, 14.5f);
        ImGui::TextUnformatted(pn ? "Controller ready" : app.touch_ui ? "Touch controls" : "Keyboard");
        ImGui::PopFont();
        ImGui::PushFont(app.font_body, 12.5f);
        if (app.touch_ui) {
            muted("%s", pn ? pn : "Pair a Bluetooth controller any time");
            muted("v%s  ·  %s", TM_VERSION, app.booted ? "Back: return to game" : "Back / Menu: menu in game");
        } else {
            muted("%s", pn ? pn : "Connect an Xbox controller any time");
            muted("v%s  ·  %s", TM_VERSION, app.booted ? "Esc / View: back to game" : "Esc / View: menu in game");
        }
        ImGui::PopFont();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    // Header + page
    ImGui::SetCursorPos(ImVec2(side_w, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(36 * s, 0));
    ImGui::BeginChild("content", ImVec2(ws.x - side_w, ws.y), ImGuiChildFlags_AlwaysUseWindowPadding);
    {
        ImGui::Dummy(ImVec2(0, 12 * s));
        ImGui::PushFont(app.font_title, 22.0f);
        ImGui::TextUnformatted(app.browser_open ? "Choose disc" : kPageNames[app.page]);
        ImGui::PopFont();
        ImGui::SameLine(0, 18 * s);
        ImGui::PushFont(app.font_body, 13.0f);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 9 * s);
        muted("%s", app.cfg.disc.empty() ? "no disc" : file_name(app.cfg.disc).c_str());
        ImGui::PopFont();
        const ImVec2 lp = ImGui::GetCursorScreenPos();
        const float lw = ImGui::GetContentRegionAvail().x + 36 * s;
        ImGui::GetWindowDrawList()->AddRectFilledMultiColor(ImVec2(lp.x - 36 * s, lp.y), ImVec2(lp.x + lw, lp.y + 1), rgba(150, 118, 255, 150),
                                                            rgba(70, 130, 255, 20), rgba(70, 130, 255, 20), rgba(150, 118, 255, 150));
        ImGui::Dummy(ImVec2(0, 12 * s));

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        const bool fixed = app.page == PAGE_MAP && !app.browser_open;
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
        case PAGE_ABOUT: page_about(app); break;
        }
        ImGui::Dummy(ImVec2(0, 20 * s));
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

// Layout editor for the touch controls: the controls are dragged directly; a
// small panel in the picture area holds the size and height and Done / Reset /
// Cancel.
void touch_editor(App& app) {
    Config& c = app.cfg;
    const float s = app.ui_scale;
    static int last_frame = -10;
    static int b_size = 100, b_vpos = 0;
    static float b_off[TE_COUNT][2];
    if (ImGui::GetFrameCount() - last_frame > 1) {  // just opened: keep what to go back to
        b_size = c.touch_size;
        b_vpos = c.touch_vpos;
        std::memcpy(b_off, c.touch_off, sizeof(b_off));
    }
    last_frame = ImGui::GetFrameCount();

    const SDL_FRect pa = app.touch.picture_area();
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    if (!app.booted) {  // no game yet: show where the picture goes
        const ImVec2 a(pa.x, pa.y), b(pa.x + pa.w, pa.y + pa.h);
        bg->AddRectFilledMultiColor(a, b, rgba(20, 16, 46), rgba(14, 18, 50), rgba(26, 18, 60), rgba(16, 14, 40));
        for (int i = 1; i < 8; i++) {
            bg->AddLine(ImVec2(a.x + pa.w * i / 8, a.y), ImVec2(a.x + pa.w * i / 8, b.y), rgba(120, 100, 220, 26));
            bg->AddLine(ImVec2(a.x, a.y + pa.h * i / 8), ImVec2(b.x, a.y + pa.h * i / 8), rgba(120, 100, 220, 26));
        }
        bg->AddRect(a, b, rgba(150, 126, 255, 90), 0, 1.0f);
        ImGui::PushFont(app.font_bold, 15.0f);
        const ImVec2 ts = ImGui::CalcTextSize("GAME PICTURE");
        bg->AddText(ImVec2(a.x + (pa.w - ts.x) * 0.5f, a.y + 14 * s), rgba(170, 160, 230, 160), "GAME PICTURE");
        ImGui::PopFont();
    } else {
        bg->AddRectFilled(ImVec2(0, 0), ImGui::GetMainViewport()->Size, rgba(0, 0, 0, 90));
    }

    const float w = std::min(pa.w * 0.94f, 520 * s);
    ImGui::SetNextWindowPos(ImVec2(pa.x + pa.w * 0.5f, pa.y + pa.h * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(w, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18 * s, 16 * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16 * s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, col4(rgba(18, 16, 42, 236)));
    ImGui::PushStyleColor(ImGuiCol_Border, col4(rgba(150, 126, 255, 140)));
    ImGui::Begin("##touchedit", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PushFont(app.font_bold, 18.0f);
    ImGui::TextUnformatted("Touch layout");
    ImGui::PopFont();
    ImGui::PushTextWrapPos(0.0f);
    muted("Drag a control to move it.");
    ImGui::PopTextWrapPos();
    const float lw = 90 * s;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Size");
    ImGui::SameLine(lw);
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::SliderInt("##esize", &c.touch_size, 60, 140, "%d%%");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Height");
    ImGui::SameLine(lw);
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::SliderInt("##evpos", &c.touch_vpos, -20, 20, c.touch_vpos ? "%+d" : "Default");
    ImGui::Dummy(ImVec2(0, 4 * s));
    const float bw = (ImGui::GetContentRegionAvail().x - 2 * 10 * s) / 3;
    bool close = false;
    if (big_button(app, "Done", true, ImVec2(bw, ImGui::GetFrameHeight() * 1.2f))) {
        std::memcpy(c.touch_off, app.touch.edited(), sizeof(c.touch_off));
        c.save(app.cfg_path);
        app.show_toast("Touch layout saved", 2.0);
        close = true;
    }
    ImGui::SameLine(0, 10 * s);
    if (big_button(app, "Reset", false, ImVec2(bw, ImGui::GetFrameHeight() * 1.2f))) {
        app.touch.edit_reset();
        c.touch_size = 100;
        c.touch_vpos = 0;
    }
    ImGui::SameLine(0, 10 * s);
    if (big_button(app, "Cancel", false, ImVec2(bw, ImGui::GetFrameHeight() * 1.2f))) {
        c.touch_size = b_size;
        c.touch_vpos = b_vpos;
        std::memcpy(c.touch_off, b_off, sizeof(b_off));
        close = true;
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
    if (close) {
        app.touch.edit_end();
        app.touch_edit = false;
    }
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

// The live minimap: the whole map of the level being played in the top right corner of
// the picture, with Rayman, the camera frame and the level's cages as they are right
// now. A long level shows the part around Rayman. A tap or a click opens the map page.
// The time spent in the map being played, and the best, top centre of the picture
void draw_map_timer(App& app, ImDrawList* fg, bool hud, float ww) {
    if (!app.cfg.map_timer || app.run_map.empty() || !app.mapper.in_level || app.mapper.level != app.run_map || app.rewinding)
        return;
    const float s = app.ui_scale;
    const u32 t = app.s.frame_count > app.run_start ? u32(app.s.frame_count - app.run_start) : 0;
    std::string txt = fmt_run_time(t);
    const auto it = app.stats.find(app.run_map);
    if (it != app.stats.end() && it->second.best) txt += "   best " + fmt_run_time(it->second.best);
    const float fs = 18.0f * s;
    const ImVec2 ts = app.font_bold->CalcTextSizeA(fs, FLT_MAX, 0.0f, txt.c_str());
    const float y = (hud ? (app.cfg.show_fps ? 34 : 8) : 10) * s;
    const ImVec2 pad(12 * s, 4 * s);
    const ImVec2 a((ww - ts.x) * 0.5f - pad.x, y), b(a.x + ts.x + pad.x * 2, y + ts.y + pad.y * 2);
    fg->AddRectFilled(a, b, IM_COL32(10, 8, 24, 150), (b.y - a.y) * 0.5f);
    fg->AddText(app.font_bold, fs, ImVec2(a.x + pad.x, a.y + pad.y), app.run_clean ? IM_COL32(245, 245, 255, 235) : IM_COL32(170, 170, 190, 220),
                txt.c_str());
}

// An arrow at the edge of the picture to the nearest cage of this map still closed,
// with how far it is; a cage already on screen gets a pulsing ring instead.
void draw_cage_arrow(App& app, ImDrawList* fg, bool hud) {
    Mapper& mp = app.mapper;
    if (!app.cfg.cage_arrow || !mp.in_level || !mp.cam_valid || !app.s.vdp2.display_on() || app.rewinding) return;
    CageTracker& ct = mp.cages;
    if (!ct.known) return;
    const CageLevel* lv = ct.level_of(mp.level);
    if (!lv) return;
    const Cage* best = nullptr;
    float bd = 1e9f;
    static const bool all = std::getenv("TM_CAGE_ARROW_ALL") != nullptr;  // tests: opened cages count too
    for (const Cage& c : lv->cages) {
        if (c.map != mp.level || (c.open && !all)) continue;
        const float d = std::hypot(float(c.x - mp.ray_x), float(c.y - mp.ray_y));
        if (d < bd) {
            bd = d;
            best = &c;
        }
    }
    if (!best) return;
    const SDL_FRect pic = app.game_rect;
    if (pic.w < 96 || pic.h < 96) return;
    const float s = app.ui_scale;
    const float sw = float(std::max(app.s.vdp2.frame_w, 1)), sh = float(std::max(app.s.vdp2.frame_h, 1));
    const float kx = pic.w / sw, ky = pic.h / sh;
    const ImVec2 cp(pic.x + (best->x - mp.cam_x) * kx, pic.y + (best->y - mp.cam_y) * ky);
    const float t = float(ImGui::GetTime());
    const float pulse = 0.5f + 0.5f * std::sin(t * 5.0f);
    if (best->x >= mp.cam_x && best->x < mp.cam_x + sw && best->y >= mp.cam_y && best->y < mp.cam_y + sh) {
        fg->AddCircle(cp, (34 + 8 * pulse) * kx, IM_COL32(255, 210, 63, int(220 - 120 * pulse)), 32, 3.0f * s);
        return;
    }
    // From the middle of the picture towards the cage: stopped at an inner frame, or
    // with the touch controls on screen (they cover the edges) on an ellipse around
    // the middle
    const ImVec2 c0(pic.x + pic.w * 0.5f, pic.y + pic.h * 0.5f);
    const float dx = cp.x - c0.x, dy = cp.y - c0.y;
    ImVec2 p;
    if (hud) {
        const float rx = pic.w * 0.20f, ry = pic.h * 0.28f, l = std::hypot(dx, dy);
        const float ex = dx / l, ey = dy / l;
        const float k = 1.0f / std::sqrt((ex / rx) * (ex / rx) + (ey / ry) * (ey / ry));
        p = ImVec2(c0.x + ex * k, c0.y + ey * k);
    } else {
        const float inset = 40 * s;
        const float hw = std::max(pic.w * 0.5f - inset, 10.0f), hh = std::max(pic.h * 0.5f - inset, 10.0f);
        const float k = std::min(std::abs(dx) > 0.01f ? hw / std::abs(dx) : 1e9f, std::abs(dy) > 0.01f ? hh / std::abs(dy) : 1e9f);
        p = ImVec2(c0.x + dx * k, c0.y + dy * k);
    }
    if (app.mini_rect.w > 0 && p.x >= app.mini_rect.x - 24 * s && p.y <= app.mini_rect.y + app.mini_rect.h + 24 * s)
        p.y = app.mini_rect.y + app.mini_rect.h + 30 * s;  // not under the minimap
    const float len = std::hypot(dx, dy), ux = dx / len, uy = dy / len;
    const float r = 15 * s;
    const ImU32 gold = IM_COL32(255, 210, 63, int(200 + 55 * pulse));
    fg->AddCircleFilled(p, r + 3 * s, IM_COL32(12, 10, 28, 190), 24);
    draw_cage_icon(fg, p, r, false, 0.95f);
    // the point, outside the disc
    const float tip = r + (9 + 3 * pulse) * s, base = r + 2 * s, wide = 7 * s;
    fg->AddTriangleFilled(ImVec2(p.x + ux * tip, p.y + uy * tip), ImVec2(p.x + ux * base - uy * wide, p.y + uy * base + ux * wide),
                          ImVec2(p.x + ux * base + uy * wide, p.y + uy * base - ux * wide), gold);
    // how far: in screens
    const int screens = std::max(1, int(std::lround(bd / sw)));
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%d %s", screens, screens == 1 ? "screen" : "screens");
    const float fs = 13.0f * s;
    const ImVec2 ts = app.font_bold->CalcTextSizeA(fs, FLT_MAX, 0.0f, buf);
    const ImVec2 tp(p.x - ts.x * 0.5f, p.y + r + 6 * s);
    fg->AddText(app.font_bold, fs, ImVec2(tp.x + 1, tp.y + 1), IM_COL32(0, 0, 0, 200), buf);
    fg->AddText(app.font_bold, fs, tp, gold, buf);
}

void draw_minimap(App& app, ImDrawList* fg, bool hud) {
    Mapper& mp = app.mapper;
    LevelMap& m = mp.map;
    // The explored map stands in for a map that cannot be drawn whole (a boss arena)
    if (!app.cfg.minimap || !mp.in_level || !mp.cam_valid || !(mp.full || mp.exploring) || m.empty() || m.id != mp.level) return;
    if (!app.s.vdp2.display_on()) return;  // loading: the picture is blank
    const SDL_FRect pic = app.game_rect;
    if (pic.w < 96 || pic.h < 96) return;
    const float mw = float(m.x1 - m.x0), mh = float(m.y1 - m.y0);
    if (mw <= 0 || mh <= 0) return;

    // The map as a texture, made again only when the map changes
    if (app.mini_id != m.id || app.mini_version != m.version) {
        if (app.mini_tex) SDL_DestroyTexture(app.mini_tex);
        app.mini_tex = nullptr;
        int w = 0, h = 0;
        std::vector<u32> img = m.flatten(w, h);
        if (w > 0 && h > 0) {
            app.mini_tex = make_texture(app, std::move(img), w, h, app.mini_tex_w, app.mini_tex_h);
            if (app.mini_tex) SDL_SetTextureScaleMode(app.mini_tex, SDL_SCALEMODE_LINEAR);
        }
        app.mini_id = m.id;
        app.mini_version = m.version;
    }
    if (!app.mini_tex) return;

    // Which cages are open (read twice a second while playing)
    CageTracker& ct = mp.cages;
    app.refresh_cages();

    // Size: a share of the picture's width, at most 45% of its height. A map too long
    // for that shows about five screens around Rayman instead of all of it.
    const float s = app.ui_scale;
    static const float kShare[3] = {0.20f, 0.28f, 0.36f};
    const float box_w = pic.w * kShare[std::clamp(app.cfg.minimap_size, 0, 2)], box_h = pic.h * 0.45f;
    const float sw = float(std::max(app.s.vdp2.frame_w, 1)), sh = float(std::max(app.s.vdp2.frame_h, 1));
    static const float kScreens = [] {  // TM_MINIMAP_SCREENS: test hook for the follow mode
        const char* e = std::getenv("TM_MINIMAP_SCREENS");
        return e ? std::clamp(float(std::atof(e)), 1.0f, 20.0f) : 5.0f;
    }();
    const float zmin = std::min(box_w / (kScreens * sw), box_h / (kScreens * sh));
    float z = std::max(std::min(box_w / mw, box_h / mh), zmin);
    // A long, low map (the Bzzit flights are 9600 x 256) would be a thin strip, too
    // small to read on a phone: at least 16% of the picture's height, showing fewer
    // screens around Rayman (but at least one).
    const float min_h = std::min(box_h, pic.h * 0.16f);
    if (mh * z < min_h) z = std::min(min_h / mh, box_w / sw);
    const float vw = std::min(box_w, mw * z), vh = std::min(box_h, mh * z);
    float vx = float(mp.ray_x) - vw / z * 0.5f, vy = float(mp.ray_y) - vh / z * 0.5f;
    vx = std::clamp(vx, float(m.x0), std::max(float(m.x0), float(m.x1) - vw / z));
    vy = std::clamp(vy, float(m.y0), std::max(float(m.y0), float(m.y1) - vh / z));

    // Right of the picture, under the game's own counters (lives, tings) and, when the
    // touch controls lie over the picture, under their row of buttons along the top
    const float pad = 3 * s, mgn = 10 * s;
    float top = pic.y + pic.h * 0.15f;
    if (hud && !app.touch.split()) top = std::max(top, app.touch.top_row_bottom());
    const ImVec2 a(pic.x + pic.w - mgn - vw - 2 * pad, top);
    const ImVec2 b(a.x + vw + 2 * pad, a.y + vh + 2 * pad);
    app.mini_rect = {a.x, a.y, b.x - a.x, b.y - a.y};
    fg->AddRectFilled(a, b, rgba(14, 12, 34, 228), 6 * s);
    const ImVec2 o(a.x + pad, a.y + pad);
    const ImVec2 uv0((vx - m.x0) / mw, (vy - m.y0) / mh), uv1((vx + vw / z - m.x0) / mw, (vy + vh / z - m.y0) / mh);
    fg->PushClipRect(o, ImVec2(o.x + vw, o.y + vh), true);
    fg->AddImage(tex_id(app.mini_tex), o, ImVec2(o.x + vw, o.y + vh), uv0, uv1, rgba(255, 255, 255, 225));
    auto at = [&](float x, float y) { return ImVec2(o.x + (x - vx) * z, o.y + (y - vy) * z); };

    // Camera frame
    fg->AddRect(at(float(mp.cam_x), float(mp.cam_y)), at(float(mp.cam_x) + sw, float(mp.cam_y) + sh),
                rgba(255, 255, 255, 140), 0, 1.2f * s);
    // Photographers, magicians and exit signs
    const float mr = std::clamp(6 * s * std::sqrt(z / 0.3f), 3.5f * s, 8 * s);
    for (const Landmark& lm : ct.marks)
        if (lm.map == m.id && mark_shown(app, lm)) draw_mark_icon(fg, at(float(lm.x), float(lm.y)), mr * (lm.kind >= MARK_ONEUP ? 0.8f : 1.0f), lm.kind, 0.95f);
    // Cages of this map: closed ones pulse
    const CageLevel* lv = ct.scanned ? ct.level_of(m.id) : nullptr;
    const float t = float(ImGui::GetTime());
    if (lv) {
        const float pulse = 0.5f + 0.5f * std::sin(t * 5.0f);
        const float r = std::clamp(7 * s * std::sqrt(z / 0.3f), 4 * s, 9 * s);
        for (const Cage& c : lv->cages) {
            if (c.map != m.id) continue;
            const ImVec2 cp = at(float(c.x), float(c.y));
            const bool open = ct.known && c.open;
            if (!open) fg->AddCircle(cp, r + (2 + 3 * pulse) * s, rgba(255, 210, 63, int(200 - 120 * pulse)), 20, 2.0f * s);
            draw_cage_icon(fg, cp, r, open, 0.95f);
        }
    }
    // Rayman
    const ImVec2 rp = at(float(mp.ray_x), float(mp.ray_y));
    const float pulse = 0.5f + 0.5f * std::sin(t * 6.0f);
    fg->AddCircleFilled(rp, (5 + 3 * pulse) * s, rgba(255, 210, 63, int(90 + 80 * pulse)));
    fg->AddCircleFilled(rp, 3.8f * s, kAccentU);
    fg->AddCircle(rp, 3.8f * s, rgba(26, 22, 8), 0, 1.6f * s);
    fg->PopClipRect();
    fg->AddRect(a, b, rgba(150, 126, 255, 150), 6 * s, 1.5f * s);

    // The level's cage count under it
    if (lv && ct.known && !lv->cages.empty()) {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "Cages %d / %d", lv->opened, int(lv->cages.size()));
        const float fs = 13.0f * s;
        const ImVec2 ts = app.font_bold->CalcTextSizeA(fs, FLT_MAX, 0.0f, buf);
        const ImVec2 p(b.x - ts.x - 2 * s, b.y + 3 * s);
        fg->AddText(app.font_bold, fs, ImVec2(p.x + 1, p.y + 1), rgba(0, 0, 0, 200), buf);
        fg->AddText(app.font_bold, fs, p, lv->opened >= int(lv->cages.size()) ? rgba(120, 230, 160) : rgba(255, 214, 90), buf);
    }

    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsMouseHoveringRect(a, b, false)) app.mini_tap = true;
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
    // A newer version was found (Android checks at start): say so once.
    if (updates_supported()) {
        static std::string announced;
        const UpdateView& u = update_view();
        if (u.state == UPD_AVAILABLE && !u.version.empty() && u.version != announced) {
            announced = u.version;
            show_toast("ThunderMan " + u.version + " is available: Home > Download and install", 6.0);
        }
    }
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    if (touch_edit) touch_editor(*this);
    else if (menu_open || !booted) draw_menu(*this);
    const bool hud = touch_ui && (touch_edit || (booted && !menu_open && touch_visible()));
    mini_rect = {0, 0, 0, 0};
    if (booted && !menu_open && !touch_edit) {
        draw_minimap(*this, fg, hud);
        draw_cage_arrow(*this, fg, hud);
        draw_map_timer(*this, fg, hud, ww);
    }
    if (hud) touch.draw(fg, font_bold, cfg, fast, ImGui::GetIO().DeltaTime);
    if (booted && !menu_open && cfg.show_fps) {
        char buf[64];
        if (battery_temp > -1000)  // a phone: how hot it is, and the power saver when it is on
            std::snprintf(buf, sizeof(buf), "%.0f FPS%s  %.0f\xC2\xB0" "C%s", fps, fast ? "  >>" : "", battery_temp / 10.0,
                          saver_on ? (saver_half ? "  ECO \xC2\xBD" : "  ECO") : "");
        else
            std::snprintf(buf, sizeof(buf), "%.0f FPS%s", fps, fast ? "  >>" : "");
        const float fs = 18.0f * ui_scale;
        const ImVec2 ts = font_bold->CalcTextSizeA(fs, FLT_MAX, 0.0f, buf);
        // Top left, or top centre when the touch Menu button has the corner
        const ImVec2 p = hud ? ImVec2((ww - ts.x) * 0.5f, 8 * ui_scale) : ImVec2(12 * ui_scale, 10 * ui_scale);
        fg->AddText(font_bold, fs, ImVec2(p.x + 1, p.y + 1), rgba(0, 0, 0, 200), buf);
        fg->AddText(font_bold, fs, p, kAccentU, buf);
    }
    if (booted && !menu_open && rewinding) {
        // "<< REWIND" and how much is left to go back to, top centre
        char buf[48];
        std::snprintf(buf, sizeof(buf), "<<  REWIND  %.1f s", rewind_left_frames() / 60.0);
        const float fs = 20.0f * ui_scale;
        const ImVec2 ts = font_bold->CalcTextSizeA(fs, FLT_MAX, 0.0f, buf);
        const ImVec2 pad(16 * ui_scale, 7 * ui_scale);
        const ImVec2 a((ww - ts.x) * 0.5f - pad.x, (hud ? 44 : 14) * ui_scale);
        const ImVec2 b(a.x + ts.x + 2 * pad.x, a.y + ts.y + 2 * pad.y);
        fg->AddRectFilled(a, b, rgba(16, 30, 60, 225), (b.y - a.y) * 0.5f);
        fg->AddRect(a, b, rgba(120, 190, 255, 170), (b.y - a.y) * 0.5f, 1.5f);
        fg->AddText(font_bold, fs, ImVec2(a.x + pad.x, a.y + pad.y), rgba(170, 220, 255), buf);
    }
    if (!toast.empty() && SDL_GetTicksNS() < toast_until) {
        const float fs = 16.0f * ui_scale;
        const ImVec2 ts = font_body->CalcTextSizeA(fs, FLT_MAX, 0.0f, toast.c_str());
        const ImVec2 pad(18 * ui_scale, 10 * ui_scale);
        // Bottom centre, or near the top while the touch controls hold the bottom
        const float y = hud ? 40 * ui_scale : wh - ts.y - 2 * pad.y - 24 * ui_scale;
        const ImVec2 a((ww - ts.x) * 0.5f - pad.x, y);
        const ImVec2 b(a.x + ts.x + 2 * pad.x, a.y + ts.y + 2 * pad.y);
        fg->AddRectFilled(a, b, rgba(20, 18, 46, 240), (b.y - a.y) * 0.5f);
        fg->AddRect(a, b, rgba(150, 126, 255, 140), (b.y - a.y) * 0.5f, 1.0f);
        fg->AddText(font_body, fs, ImVec2(a.x + pad.x, a.y + pad.y), rgba(236, 236, 252), toast.c_str());
    }
}

}  // namespace thunder
