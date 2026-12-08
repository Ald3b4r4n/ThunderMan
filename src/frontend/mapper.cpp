// ThunderMan - automatic level maps
#include "frontend/mapper.h"
#include "core/path_util.h"
#include "core/saturn.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unordered_map>

namespace thunder {

namespace {

// Rayman (USA) work RAM
constexpr u32 kRayObj = 0x060A6D30;     // Rayman's object: position at +0x1C/+0x1E,
constexpr u32 kRayX = kRayObj + 0x1C;   // sprite box centre at +0x52, feet at +0x53
constexpr u32 kRayY = kRayObj + 0x1E;
constexpr int kRayHalfHeight = 24;
constexpr u32 kXMap = 0x060A544A;       // camera, level pixels
constexpr u32 kYMap = 0x060A5444;
constexpr u32 kMapData = 0x060A89B0;    // block map: width, height (s16), count (s32), pointer
constexpr u32 kTilePalette = 0x060A85A0;  // one byte per tile: which colour bank it uses
constexpr int kBlock = 16;
constexpr int kMaxTries = 8;
// NBG0 is a 512x512 plane
constexpr int kPlane = 512;
// Frames to wait after the last disc file read before copying the layer.
constexpr u64 kSettleFrames = 120;
// Second line of saves/maps/full_maps.txt from 1.5.3 on (whole maps drawn only once
// the level has loaded)
constexpr const char* kFullListMark = "# drawn after loading";

bool in_work_ram(u32 a, u32 len) {
    a &= 0x07FFFFFF;
    return (a >= 0x06000000 && a + len <= 0x06100000) || (a >= 0x00200000 && a + len <= 0x00300000);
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

bool Mapper::is_full(const std::string& id) {
    load_full_list();
    return full_maps_.count(id) != 0;
}

bool Mapper::map_size(const std::string& id, int& w, int& h) {
    load_full_list();
    auto it = full_maps_.find(id);
    if (it == full_maps_.end() || it->second.first <= 0) return false;
    w = it->second.first;
    h = it->second.second;
    return true;
}

void Mapper::load_full_list() {
    if (full_list_loaded_ || dir.empty()) return;
    full_list_loaded_ = true;
    std::ifstream in(u8_to_path(dir) / "full_maps.txt");
    std::string line;
    bool marked = !in;  // no list yet: nothing old to drop
    while (std::getline(in, line)) {
        if (line.rfind(kFullListMark, 0) == 0) marked = true;
        if (line.size() < 5 || line[0] == '#') continue;
        int w = 0, h = 0;
        std::sscanf(line.c_str() + 5, "%d %d", &w, &h);
        full_maps_[line.substr(0, 5)] = {w, h};
    }
    in.close();
    drop_old_whole_maps(marked);
}

// Up to 1.5.2 a map could be drawn whole while the game was still loading it, from
// the map before it, still in memory and on screen: the Bzzit flight (JUN07) was
// saved as Betilla's map (JUN08), the first Swamps map as the second. Any map entered
// straight from another could be such a copy, and nothing on disk tells which. A list
// without the current marker comes from those versions: its whole maps go, and each
// is drawn again from the level data on the next visit. Explored maps stay.
void Mapper::drop_old_whole_maps(bool marked) {
    if (marked) return;
    std::error_code ec;
    for (const auto& [id, size] : full_maps_) std::filesystem::remove(u8_to_path(png_path(id)), ec);
    const bool had = !full_maps_.empty();
    full_maps_.clear();
    if (had) save_full_list();
}

void Mapper::save_full_list() {
    std::error_code ec;
    std::filesystem::create_directories(u8_to_path(dir), ec);
    std::ofstream out(u8_to_path(dir) / "full_maps.txt");
    out << "# Level maps drawn whole from the level data (the others were explored)\n";
    out << kFullListMark << "\n";
    for (const auto& [id, size] : full_maps_) out << id << " " << size.first << " " << size.second << "\n";
}

// The whole map from the game's block map. Each block is a tile number; the VDP2 holds
// every tile of the level as a pattern, at a fixed distance from the tile number, in the
// colour bank the game's tile table gives. That distance and the banks are measured on
// the blocks on screen right now, and the result has to match the screen.
bool Mapper::build_full(Saturn& s) {
    Vdp2& v = s.vdp2;
    const int w = s16(s.bus.read16(kMapData)), h = s16(s.bus.read16(kMapData + 2));
    const u32 count = s.bus.read32(kMapData + 4), ptr = s.bus.read32(kMapData + 8) & 0x07FFFFFF;
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || count != u32(w) * u32(h) || !in_work_ram(ptr, count * 4)) return false;
    auto tile = [&](int bx, int by) -> u32 { return s.bus.read16(ptr + (u32(by) * u32(w) + u32(bx)) * 4) & 0x7FF; };

    const int sx = v.scroll_x(0), sy = v.scroll_y(0);
    const int fw = v.frame_w, fh = v.frame_h;
    const int units = v.pattern_units(0);
    std::unordered_map<int, int> base_votes;
    std::map<std::pair<int, u32>, int> bank_votes;  // (tile table value, palette) -> votes
    struct Sample { u32 t; Vdp2::PatternName pn; };
    std::vector<Sample> samples;
    for (int by = std::max(0, cam_y / kBlock); by <= std::min(h - 1, (cam_y + fh) / kBlock); by++)
        for (int bx = std::max(0, cam_x / kBlock); bx <= std::min(w - 1, (cam_x + fw) / kBlock); bx++) {
            const int x = bx * kBlock + kBlock / 2 - cam_x, y = by * kBlock + kBlock / 2 - cam_y;
            if (x < 0 || y < 0 || x >= fw || y >= fh) continue;
            Vdp2::PatternName pn;
            if (v.pattern_at(0, sx + x, sy + y, pn) != kBlock) return false;
            const u32 t = tile(bx, by);
            samples.push_back({t, pn});
            base_votes[int(pn.charnum) - int(t) * units]++;
        }
    if (samples.size() < 20) return false;
    int base = 0, best = 0;
    for (const auto& [b, n] : base_votes)
        if (n > best) { best = n; base = b; }
    if (best * 10 < int(samples.size()) * 7) return false;
    for (const Sample& sm : samples)
        if (int(sm.pn.charnum) - int(sm.t) * units == base)
            bank_votes[{s.bus.read8(kTilePalette + sm.t), sm.pn.palette}]++;
    std::map<int, std::pair<u32, int>> bank;  // tile table value -> palette, votes
    for (const auto& [k, n] : bank_votes)
        if (n > bank[k.first].second) bank[k.first] = {k.second, n};
    if (bank.empty()) return false;
    auto palette_of = [&](int tv) -> u32 {
        auto it = bank.find(tv);
        if (it != bank.end()) return it->second.first;
        // Not on screen: the banks seen go down by one for each step of the table value
        const auto& [k, p] = *bank.begin();
        return u32(std::clamp(int(p.first) - (tv - k) * 0x10, 0, 0x7F));
    };

    // Every tile once
    std::unordered_map<u32, std::vector<u32>> tiles;
    auto pixels = [&](u32 t) -> const std::vector<u32>& {
        auto it = tiles.find(t);
        if (it != tiles.end()) return it->second;
        std::vector<u32>& px = tiles[t];
        px.resize(kBlock * kBlock);
        Vdp2::PatternName pn;
        pn.charnum = u32(base + int(t) * units) & 0x7FFF;
        pn.palette = palette_of(s.bus.read8(kTilePalette + t));
        v.draw_pattern(0, pn, px.data(), kBlock);
        return px;
    };

    // Check against the layer on screen before keeping it
    std::vector<u32> screen;
    v.render_layer(0, screen);
    auto at = [&](int x, int y) -> u32 {
        if (x < 0 || y < 0 || x >= w * kBlock || y >= h * kBlock) return 0;
        return pixels(tile(x / kBlock, y / kBlock))[size_t(y % kBlock) * kBlock + x % kBlock];
    };
    bool ok = false;
    for (int dy = -4; dy <= 4 && !ok; dy++)
        for (int dx = -4; dx <= 4 && !ok; dx++) {
            size_t n = 0, same = 0;
            for (int y = 12; y < fh - 12; y += 6)
                for (int x = 12; x < fw - 12; x += 6) {
                    const u32 p = screen[size_t(y) * fw + x];
                    if (!(p >> 24)) continue;
                    n++;
                    if (((p ^ at(cam_x + x + dx, cam_y + y + dy)) & 0xFFFFFF) == 0) same++;
                }
            ok = n >= 40 && same * 10 >= n * 8;
        }
    if (!ok) return false;

    map.clear();
    std::vector<u32> strip(size_t(w) * kBlock * kBlock);
    for (int by = 0; by < h; by++) {
        for (int bx = 0; bx < w; bx++) {
            const std::vector<u32>& px = pixels(tile(bx, by));
            for (int y = 0; y < kBlock; y++)
                std::memcpy(&strip[size_t(y) * w * kBlock + size_t(bx) * kBlock], &px[size_t(y) * kBlock], kBlock * 4);
        }
        map.paint(0, by * kBlock, strip.data(), w * kBlock, kBlock);
    }
    // The map's size is the level's, even where its edges are empty
    map.x0 = map.y0 = 0;
    map.x1 = w * kBlock;
    map.y1 = h * kBlock;
    map.version++;
    load_full_list();
    full_maps_[map.id] = {map.x1, map.y1};
    save_full_list();
    return true;
}

// A fingerprint of the game's block map: its header and (most of) its blocks.
u64 Mapper::block_map_sig(Saturn& s) {
    u64 h = 1469598103934665603ull;
    auto mix = [&](u32 v) { h = (h ^ v) * 1099511628211ull; };
    for (u32 i = 0; i < 12; i += 4) mix(s.bus.read32(kMapData + i));
    const u32 count = s.bus.read32(kMapData + 4), ptr = s.bus.read32(kMapData + 8) & 0x07FFFFFF;
    const u32 n = std::min<u32>(count, 16384);
    if (count && in_work_ram(ptr, n * 4))
        for (u32 i = 0; i < n; i++) mix(s.bus.read32(ptr + i * 4));
    return h;
}

// The whole map is drawn only once the level has finished loading. The game reads
// the level's .DTA well before it replaces the map before it (125 frames without a
// disc read for Betilla's map in Anguish Lagoon), and until then its memory and the
// screen still hold that map: drawn then, it would be saved under the new name. So
// wait for the block map to change from the one there on entry; a map just like the
// one before it never changes, so after 10 s it is taken as it is.
bool Mapper::level_loaded(Saturn& s, u64 frame_no) {
    if (frame_no - last_read_frame_ < kSettleFrames) return false;
    if (stale_ && (frame_no - stale_since_ >= 600 || block_map_sig(s) != stale_sig_)) stale_ = false;
    return !stale_;
}

void Mapper::try_full(Saturn& s) {
    if (full || !in_level || !cam_valid || s.frame_count == ui_try_frame_) return;
    if (!level_loaded(s, s.frame_count)) return;
    ui_try_frame_ = s.frame_count;
    if (s.vdp2.display_on() && s.vdp2.layer_on(0) && build_full(s)) full = true;
}

void Mapper::reset() {
    flush();
    last_fad_ = 0;
    last_read_frame_ = 0;
    stale_ = false;
    in_level = false;
    cam_valid = false;
}

void Mapper::set_level(const std::string& id) {
    if (id == map.id) return;
    flush();
    map.clear();
    map.id = id;
    map.saved_version = map.version;
    had_png_ = false;
    full = false;
    tries_ = 0;
    next_try_ = 0;
    if (!id.empty()) {
        std::error_code ec;
        if (std::filesystem::exists(u8_to_path(png_path(id)), ec)) had_png_ = map.load_png(png_path(id));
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
            const std::string id = f.substr(5, 5);
            if (!in_level || id != level) {
                entry_direct = in_level && !level.empty();
                entries++;
                entry_frame = frame_no;
                stale_ = true;  // the block map in memory is still the one before
                stale_sig_ = block_map_sig(s);
                stale_since_ = frame_no;
            }
            set_level(id);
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

    // Rayman and the camera, from the game's own variables
    ray_x = s16(s.bus.read16(kRayX)) + s.bus.read8(kRayObj + 0x52);
    ray_y = s16(s.bus.read16(kRayY)) + s.bus.read8(kRayObj + 0x53) - kRayHalfHeight;
    cam_x = s16(s.bus.read16(kXMap));
    cam_y = s16(s.bus.read16(kYMap));
    cam_valid = true;

    // The whole map at once, once the level has finished loading (see level_loaded).
    if (full) return;
    const bool settled = frame_no - last_read_frame_ >= kSettleFrames;
    if (frame_no >= next_try_ && level_loaded(s, frame_no)) {
        next_try_ = frame_no + 20;
        if (build_full(s)) { full = true; return; }
        if (settled) tries_++;
    }
    // While the game still loads files the layer holds half-written tiles.
    if (!settled || tries_ < kMaxTries) return;
    // It did not work: draw what the player sees instead, unless an older explored map
    // is there (it was drawn at a camera estimate and would not line up).
    if (had_png_ && !is_full(map.id)) return;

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
