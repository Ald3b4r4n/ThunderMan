// ThunderMan - Electoon cages
//
// Each level of Rayman hides six cages. Where they are comes from the disc: every
// level map file (/JUN/JUN02.DTA ...) starts with the map's object list. Which ones the
// player has opened comes from the game's memory: its per-level counters and the bit
// it keeps for every bonus taken in a map.
#pragma once
#include "core/common.h"
#include <string>
#include <vector>

namespace thunder {

class Disc;
struct Saturn;

struct Cage {
    std::string map;     // "JUN02"
    int index = 0;       // the cage's object number in that map
    int x = 0, y = 0;    // middle of the cage, in level pixels
    bool open = false;   // the player has broken it
};

// Other things worth finding on a map, also read from the level files. The first
// three are always shown; the items after them each have a switch (MarkGroup).
enum MarkKind : int { MARK_PHOTO, MARK_MAGICIAN, MARK_EXIT, MARK_ONEUP, MARK_POWER, MARK_MAXHP, MARK_FIST, MARK_KINDS };
enum MarkGroup : int { GROUP_ALWAYS, GROUP_LIVES, GROUP_POWER, GROUP_FIST };
struct Landmark {
    std::string map;     // "JUN02"
    int kind = MARK_EXIT;
    int index = 0;       // its object number in that map
    int x = 0, y = 0;    // middle of it, in level pixels
    bool taken = false;  // a 1-up the player has already picked up
};
const char* mark_name(int kind);  // "Photographer (checkpoint)", ...
int mark_group(int kind);

struct CageLevel {
    const char* name;    // "Pink Plant Woods"
    const char* world;   // "JUN"
    int first, last;     // its maps, first..last
    std::vector<Cage> cages;
    int opened = 0;      // the game's own count
    bool contains(const std::string& map_id) const;
    int map_number(const std::string& map_id) const;  // 1-based within the level, 0 if not in it
};

struct CageTracker {
    std::vector<CageLevel> levels;  // the 17 levels with cages, in game order
    bool scanned = false;           // cage positions read from the disc
    bool known = false;             // progress read from the game's memory
    std::vector<Landmark> marks;    // photographers, magicians and exit signs of every map

    CageTracker();
    void scan(Disc& disc);          // once per disc
    // Refresh which cages are open. `live_map`: the map being played ("" outside
    // levels), whose cages are also read from the game's objects, so a cage broken
    // a moment ago shows at once.
    void update(Saturn& s, const std::string& live_map);
    void clear_progress();
    const CageLevel* level_of(const std::string& map_id) const;
    int total_cages() const;
    int total_opened() const;
};

}  // namespace thunder
