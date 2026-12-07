// ThunderMan - automatic level maps
#include "frontend/mapper.h"
#include "core/path_util.h"
#include "core/saturn.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>

namespace thunder {

namespace {

// Rayman (USA) work RAM: Rayman's sprite position in level pixels.
constexpr u32 kRayX = 0x060A6D4C;
constexpr u32 kRayY = 0x060A6D4E;
// From the sprite position to the middle of Rayman's body on screen.
constexpr int kRayCentreX = 83, kRayCentreY = -188;
// Where the camera sits relative to that point on average (the game keeps
// Rayman a little left of centre and above the middle).
constexpr int kCamFromCentreX = -100, kCamFromCentreY = -150;
// NBG0 is a 512x512 plane: its scroll registers hold the camera modulo 512.
constexpr int kPlane = 512;
// Frames to wait after the last disc file read before copying the layer.
constexpr u64 kSettleFrames = 120;

int unwrap(int reg, int estimate) {
    const int k = int(std::lround(double(estimate - reg) / kPlane));
    return reg + k * kPlane;
}

}  // namespace

const Mapper::World Mapper::kWorlds[6] = {
    {"JUN", "The Dream Forest", 21}, {"MUS", "Band Land", 15},      {"MON", "Blue Mountains", 13},
    {"IMG", "Picture City", 13},     {"CAV", "The Caves of Skops", 12}, {"CAK", "Candy Chateau", 4},
};

std::string Mapper::level_title(const std::string& id) {
    if (id.size() != 5) return id;
    for (const World& w : kWorlds)
        if (id.compare(0, 3, w.code) == 0) return std::string(w.name) + " - map " + std::to_string(std::atoi(id.c_str() + 3));
    return id;
}

// ---------------------------------------------------------------- LevelMap

void LevelMap::paint(int wx, int wy, const u32* rgba, int w, int h) {
    bool any = false;
    for (int y = 0; y < h; y++) {
        const int gy = wy + y;
        if (gy < 0) continue;
        const u32* src = rgba + size_t(y) * w;
        for (int x = 0; x < w;) {
            const int gx = wx + x;
            if (gx < 0) { x++; continue; }
            const int cx = gx / kChunk, cy = gy / kChunk;
            const int run = std::min(w - x, (cx + 1) * kChunk - gx);  // pixels left in this chunk row
            std::vector<u32>* chunk = nullptr;
            u32* row = nullptr;
            for (int k = 0; k < run; k++) {
                const u32 p = src[x + k];
                if (!(p >> 24)) continue;
                if (!chunk) {
                    chunk = &chunks[{cx, cy}];
                    if (chunk->empty()) chunk->assign(size_t(kChunk) * kChunk, 0);
                    row = chunk->data() + size_t(gy - cy * kChunk) * kChunk;
                }
                row[gx - cx * kChunk + k] = p;
                any = true;
            }
            x += run;
        }
    }
    if (!any) return;
    if (x1 == 0 && y1 == 0) { x0 = std::max(wx, 0); y0 = std::max(wy, 0); }
    x0 = std::min(x0, std::max(wx, 0));
    y0 = std::min(y0, std::max(wy, 0));
    x1 = std::max(x1, wx + w);
    y1 = std::max(y1, wy + h);
    version++;
}

std::vector<u32> LevelMap::flatten(int& w, int& h) const {
    // Origin stays at level (0,0) so saved maps line up when they grow later.
    w = x1;
    h = y1;
    std::vector<u32> out(size_t(std::max(w, 0)) * std::max(h, 0), 0);
    for (const auto& [key, px] : chunks) {
        const int bx = key.first * kChunk, by = key.second * kChunk;
        for (int y = 0; y < kChunk && by + y < h; y++) {
            const int n = std::min(kChunk, w - bx);
            if (n <= 0) break;
            std::copy_n(px.data() + size_t(y) * kChunk, n, out.data() + size_t(by + y) * w + bx);
        }
    }
    return out;
}

bool LevelMap::save_png(const std::string& path) {
    int w = 0, h = 0;
    std::vector<u32> img = flatten(w, h);
    if (w <= 0 || h <= 0) return false;
    std::error_code ec;
    std::filesystem::create_directories(u8_to_path(path).parent_path(), ec);
    SDL_Surface* sf = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_ABGR8888, img.data(), w * 4);
    if (!sf) return false;
    const bool ok = SDL_SavePNG(sf, path.c_str());
    SDL_DestroySurface(sf);
    if (ok) saved_version = version;
    return ok;
}

bool LevelMap::load_png(const std::string& path) {
    SDL_Surface* sf = SDL_LoadPNG(path.c_str());
    if (!sf) return false;
    SDL_Surface* cv = SDL_ConvertSurface(sf, SDL_PIXELFORMAT_ABGR8888);
    SDL_DestroySurface(sf);
    if (!cv) return false;
    std::vector<u32> rows(size_t(cv->w) * cv->h);
    for (int y = 0; y < cv->h; y++)
        std::memcpy(&rows[size_t(y) * cv->w], static_cast<const u8*>(cv->pixels) + size_t(y) * cv->pitch, size_t(cv->w) * 4);
    clear();
    paint(0, 0, rows.data(), cv->w, cv->h);
    SDL_DestroySurface(cv);
    saved_version = version;
    return true;
}

// ---------------------------------------------------------------- Mapper

std::string Mapper::png_path(const std::string& id) const {
    return path_to_u8(u8_to_path(dir) / (id + ".png"));
}

void Mapper::flush() {
    if (!map.id.empty() && !map.empty() && map.version != map.saved_version) map.save_png(png_path(map.id));
}

void Mapper::reset() {
    flush();
    last_fad_ = 0;
    last_read_frame_ = 0;
    in_level = false;
    cam_valid = false;
}

void Mapper::set_level(const std::string& id) {
    if (id == map.id) return;
    flush();
    map.clear();
    map.id = id;
    map.saved_version = map.version;
    if (!id.empty()) {
        std::error_code ec;
        if (std::filesystem::exists(u8_to_path(png_path(id)), ec)) map.load_png(png_path(id));
    }
    level = id;
}

void Mapper::frame(Saturn& s, u64 frame_no) {
    // Which level is loaded: the game reads /XXX/XXXnn.DTA when a level map starts.
    const u32 fad = s.cd.last_play_start();
    if (fad != last_fad_) {
        last_fad_ = fad;
        const std::string f = s.disc.file_at(fad);
        // Any read, music included (a lost life restarts the level music), means the
        // game is between screens: wait for the layer to settle before copying it.
        last_read_frame_ = frame_no;
        // "/JUN/JUN01.DTA"
        if (f.size() == 14 && f[0] == '/' && f[4] == '/' && f.compare(10, 4, ".DTA") == 0 && f.compare(1, 3, f, 5, 3) == 0 &&
            std::isdigit(u8(f[8])) && std::isdigit(u8(f[9]))) {
            set_level(f.substr(5, 5));
            in_level = true;
            level_since = frame_no;
            cam_valid = false;
        } else if (!level.empty() && f.size() > 5 && f.compare(1, 3, level, 0, 3) == 0) {
            // more files from the same world (graphics, sounds): still the same level
        } else if (f.compare(0, 5, "/CDDA") == 0) {
            // music tracks play everywhere, in and out of levels
        } else if (!f.empty()) {
            in_level = false;  // world map, menus, cut scenes
            cam_valid = false;
        }
    }
    if (!in_level || !s.vdp2.display_on() || !s.vdp2.layer_on(0)) return;

    const int rx = s16(s.bus.read16(kRayX)), ry = s16(s.bus.read16(kRayY));
    ray_x = rx + kRayCentreX;
    ray_y = ry + kRayCentreY;
    cam_x = unwrap(s.vdp2.scroll_x(0) % kPlane, ray_x + kCamFromCentreX);
    cam_y = unwrap(s.vdp2.scroll_y(0) % kPlane, ray_y + kCamFromCentreY);
    cam_valid = true;

    // While the game still loads files the layer holds half-written tiles.
    if (frame_no - last_read_frame_ < kSettleFrames) return;

    // The picture on screen was drawn with the scroll of the frame before.
    const int sx = s.vdp2.scroll_x(0), sy = s.vdp2.scroll_y(0);
    auto wrap = [](int d) { d %= kPlane; return d >= kPlane / 2 ? d - kPlane : d < -kPlane / 2 ? d + kPlane : d; };
    const int step_x = wrap(sx - prev_sx_), step_y = wrap(sy - prev_sy_);
    prev_sx_ = sx;
    prev_sy_ = sy;

    // Copy the layer a few times a second, more often while the camera moves fast,
    // but never on back-to-back frames (it costs about as much as drawing one).
    const bool moved = std::abs(wrap(sx - last_scroll_x_)) >= 32 || std::abs(wrap(sy - last_scroll_y_)) >= 32;
    if (frame_no - last_capture_ < 3 || (!moved && frame_no % 8 != 0)) return;
    last_capture_ = frame_no;
    last_scroll_x_ = sx;
    last_scroll_y_ = sy;
    s.vdp2.render_layer(0, layer_);

    // Only copy what the player really sees. During fades (a lost life, the end of
    // a level) the screen goes dark while the layer still holds stale tiles: then
    // the layer no longer matches the picture on screen. Compare a sparse grid,
    // allowing for the camera step since the picture was drawn (and a pixel more).
    const int fw = s.vdp2.frame_w, fh = s.vdp2.frame_h;
    constexpr int kMargin = 12, kStep = 6;
    auto matches = [&](int dx, int dy) {
        size_t n = 0, same = 0;
        for (int y = kMargin; y < fh - kMargin; y += kStep)
            for (int x = kMargin; x < fw - kMargin; x += kStep) {
                const u32 p = layer_[size_t(y) * fw + x];
                if (!(p >> 24)) continue;
                n++;
                if (((p ^ s.vdp2.frame[size_t(y + dy) * Vdp2::kMaxW + x + dx]) & 0xFFFFFF) == 0) same++;
            }
        return n > 0 && same * 10 >= n * 6;
    };
    bool ok = false;
    for (const auto& [bx, by] : {std::pair<int, int>{step_x, step_y}, {0, 0}}) {
        if (std::abs(bx) > kMargin - 1 || std::abs(by) > kMargin - 1) continue;
        for (int dy = -1; dy <= 1 && !ok; dy++)
            for (int dx = -1; dx <= 1 && !ok; dx++) ok = matches(bx + dx, by + dy);
        if (ok) break;
    }
    if (!ok) return;

    map.paint(cam_x, cam_y, layer_.data(), s.vdp2.frame_w, s.vdp2.frame_h);
}

}  // namespace thunder
