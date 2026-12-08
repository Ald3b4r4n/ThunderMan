// ThunderMan - automatic level maps
//
// When Rayman enters a level map, the whole map is drawn at once from the game's own
// block map (every 16x16 block of the level) with the tiles the VDP2 already holds
// for it, so the map is complete before the player explores it. If that ever fails
// the older way takes over: the level's background layer (VDP2 NBG0) is copied into
// a large canvas at the camera position as the player explores. The world map is the
// set of all level maps, grouped by world. Maps are kept as PNG files in saves/maps.
#pragma once
#include "core/common.h"
#include "frontend/cages.h"
#include <SDL3/SDL.h>
#include <map>
#include <set>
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
    // Maps entered from elsewhere (the world map, a menu or another map); not a
    // reload of the same map after a lost life, nor a state load. The frame it happened.
    u64 entries = 0;
    u64 entry_frame = 0;
    bool entry_direct = false;       // the last one came straight from another map
    u64 last_read() const { return last_read_frame_; }  // frame of the last disc read
    LevelMap map;                    // the current level's map
    std::string dir;                 // folder for the PNG files

    // Camera and Rayman, in level pixels (valid while in_level)
    int cam_x = 0, cam_y = 0;
    bool cam_valid = false;
    int ray_x = 0, ray_y = 0;        // centre of Rayman
    bool full = false;               // the current map was drawn whole from the level data
    bool exploring = false;          // not drawn whole: drawn from what the player sees

    // Electoon cages: positions from the disc, progress from the game
    CageTracker cages;
    // Maps drawn whole are in level coordinates (cage markers line up with them).
    // Maps saved by older versions were explored and drawn at a camera estimate.
    bool is_full(const std::string& id);
    bool map_size(const std::string& id, int& w, int& h);  // a whole map's size, if drawn

    // Called once per emulated frame.
    void frame(Saturn& s, u64 frame_no);
    // Saves the current map if it changed (level change, quit).
    void flush();
    void reset();  // new boot / state load: forget the camera, keep maps on disk
    void set_level(const std::string& id);
    // Reads the list of whole maps once `dir` is set (and drops whole maps saved by 1.5.2 and older).
    void open() { load_full_list(); }
    // The level entered has finished loading: no disc read for two seconds and its
    // block map in memory is no longer the one of the map before.
    bool level_loaded(Saturn& s, u64 frame_no);
    // Try to draw the whole map now (the map page calls it when it opens on a level
    // whose map is not drawn yet). Waits for the level to finish loading, and is
    // checked against the screen.
    void try_full(Saturn& s);
    std::string png_path(const std::string& id) const;

    // World map metadata
    struct World { const char* code; const char* name; int maps; };
    static const World kWorlds[6];
    static std::string level_title(const std::string& id);  // "The Dream Forest - map 1"

private:
    bool build_full(Saturn& s);
    bool build_full_near(Saturn& s, int est_x, int est_y, int range_x, int range_y);
    void load_full_list();
    void save_full_list();
    void drop_old_whole_maps(bool marked);
    u64 block_map_sig(Saturn& s);
    bool stale_ = false;             // entered a map whose blocks are not loaded yet
    u64 stale_sig_ = 0, stale_since_ = 0;
    std::map<std::string, std::pair<int, int>> full_maps_;  // id -> size
    bool full_list_loaded_ = false;
    int cam_dx_ = 0, cam_dy_ = 0;     // screen minus the game's camera, measured on the screen
    int base_ = 0;                   // first pattern of the level's tiles (whole maps)
    u64 last_track_ = 0;
    bool had_png_ = false;           // the map had a PNG when the level started
    u64 next_try_ = 0;
    u64 ui_try_frame_ = ~0ull;
    int tries_ = 0;
    u32 last_fad_ = 0;
    u64 last_read_frame_ = 0;
    std::vector<u32> layer_;
    int last_scroll_x_ = -1, last_scroll_y_ = -1;
    int prev_sx_ = 0, prev_sy_ = 0;
    u64 last_capture_ = 0;
};

}  // namespace thunder
