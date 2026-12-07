// ThunderMan - automatic level maps
//
// While Rayman plays a level, the level's own background layer (VDP2 NBG0, the
// tiles Rayman walks on) is copied into a large canvas at the camera position,
// so the map fills in as the player explores. The world map is the set of all
// level maps, grouped by world. Maps are kept as PNG files in saves/maps.
#pragma once
#include "core/common.h"
#include <SDL3/SDL.h>
#include <map>
#include <string>
#include <vector>

namespace thunder {

struct Saturn;

struct LevelMap {
    static constexpr int kChunk = 256;

    std::string id;                  // "JUN01"
    std::map<std::pair<int, int>, std::vector<u32>> chunks;  // RGBA, alpha 0 = not seen
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // bounds of what was seen (x1/y1 exclusive)
    bool empty() const { return chunks.empty(); }
    u64 version = 0;                 // bumped on every change
    u64 saved_version = 0;

    void clear() { chunks.clear(); x0 = y0 = x1 = y1 = 0; version++; }
    void paint(int wx, int wy, const u32* rgba, int w, int h);
    // Whole map as one RGBA image (unseen parts transparent)
    std::vector<u32> flatten(int& w, int& h) const;
    bool save_png(const std::string& path);
    bool load_png(const std::string& path);
};

struct Mapper {
    // Level tracking from the disc reads: "/JUN/JUN01.DTA" -> "JUN01"
    std::string level;               // current level id, "" outside levels
    bool in_level = false;
    u64 level_since = 0;             // frame the current level started on (rewind checks it)
    LevelMap map;                    // the current level's map
    std::string dir;                 // folder for the PNG files

    // Camera and Rayman, in level pixels (valid while in_level)
    int cam_x = 0, cam_y = 0;
    bool cam_valid = false;
    int ray_x = 0, ray_y = 0;        // centre of Rayman

    // Called once per emulated frame.
    void frame(Saturn& s, u64 frame_no);
    // Saves the current map if it changed (level change, quit).
    void flush();
    void reset();  // new boot / state load: forget the camera, keep maps on disk
    void set_level(const std::string& id);
    std::string png_path(const std::string& id) const;

    // World map metadata
    struct World { const char* code; const char* name; int maps; };
    static const World kWorlds[6];
    static std::string level_title(const std::string& id);  // "The Dream Forest - map 1"

private:
    u32 last_fad_ = 0;
    u64 last_read_frame_ = 0;
    std::vector<u32> layer_;
    int last_scroll_x_ = -1, last_scroll_y_ = -1;
    int prev_sx_ = 0, prev_sy_ = 0;
    u64 last_capture_ = 0;
};

}  // namespace thunder
