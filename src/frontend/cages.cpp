// ThunderMan - Electoon cages
#include "frontend/cages.h"
#include "core/disc.h"
#include "core/saturn.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace thunder {

namespace {

// Rayman (USA) memory
constexpr u32 kWorldInfo = 0x0608F900;    // t_world_info[24], 20 bytes each
constexpr u32 kWorldInfoSize = 20;
constexpr u32 kMapsPerWorld = 0x0608F234; // nb_levels_in_world[8]
constexpr u32 kBonusBits = 0x060AC2C0;    // save_zone: 32 bytes (256 object bits) per map
constexpr u32 kLevelObjects = 0x060A4C20; // the map's object list: pointer, then the count (byte)
constexpr u32 kLevelCount = 0x060A4C24;

constexpr int kTypeCage = 58;             // object type of a cage
constexpr int kTypePhoto = 21;            // the photographer: touching him sets the checkpoint
constexpr int kTypeMagician = 5;          // the magician: he opens a bonus level
constexpr int kTypeSign = 42;             // the "!" sign at the end of a map
constexpr int kTypeOneUp = 142;           // an extra life (the bonus bit is set when taken)
constexpr int kTypePowerUp = 2;           // a small "P": one hit point back
constexpr int kTypeMaxUp = 82;            // the big "P": one more hit point for good
constexpr int kTypeFist = 95;             // the golden fist
constexpr int kObjSize = 0x70;
// An object's position is the top left of its sprite box; the box is centred on
// offset_bx and stands on offset_by. The cage itself is about 60 dots tall.
constexpr int kCageHalfHeight = 30;
constexpr int kMarkHalfHeight = 26;
constexpr int kItemHalfHeight = 16;       // the items are about 32 dots tall
// The photographer's file entry has no offset_by: his box is the usual size
constexpr int kDefaultFeet = 96;

// Maps per world as the game counts them for its bonus bits
constexpr int kWorldMaps[6] = {21, 18, 13, 13, 12, 4};

struct LevelDef { const char* name; const char* world; int first, last; };
// The 17 levels with cages: the world map's own order (t_world_info 0..16)
constexpr LevelDef kLevels[] = {
    {"Pink Plant Woods", "JUN", 1, 4},           {"Anguish Lagoon", "JUN", 5, 8},
    {"The Swamps of Forgetfulness", "JUN", 9, 11}, {"Moskito's Nest", "JUN", 12, 21},
    {"Bongo Hills", "MUS", 1, 6},                {"Allegro Presto", "MUS", 7, 11},
    {"Gong Heights", "MUS", 12, 13},             {"Mr Sax's Hullaballoo", "MUS", 14, 15},
    {"Twilight Gulch", "MON", 1, 2},             {"The Hard Rocks", "MON", 3, 5},
    {"Mr Stone's Peaks", "MON", 6, 13},          {"Eraser Plains", "IMG", 1, 4},
    {"Pencil Pentathlon", "IMG", 5, 7},          {"Space Mama's Crater", "IMG", 8, 13},
    {"Crystal Palace", "CAV", 1, 2},             {"Eat at Joe's", "CAV", 3, 8},
    {"Mr Skops' Stalactites", "CAV", 9, 12},
};
constexpr const char* kWorldCodes[6] = {"JUN", "MUS", "MON", "IMG", "CAV", "CAK"};

int world_number(const char* code) {
    for (int i = 0; i < 6; i++)
        if (std::strcmp(kWorldCodes[i], code) == 0) return i + 1;
    return 0;
}

std::string map_id(const char* world, int n) {
    char id[8];
    std::snprintf(id, sizeof(id), "%s%02d", world, n);
    return id;
}

}  // namespace

const char* mark_name(int kind) {
    switch (kind) {
    case MARK_PHOTO: return "Photographer (checkpoint)";
    case MARK_MAGICIAN: return "Magician (bonus level)";
    case MARK_EXIT: return "Exit sign (end of the map)";
    case MARK_ONEUP: return "Extra life (1-up)";
    case MARK_POWER: return "Power-up (one hit point back)";
    case MARK_MAXHP: return "Big power-up (one more hit point)";
    case MARK_FIST: return "Golden fist";
    default: return "";
    }
}

int mark_group(int kind) {
    switch (kind) {
    case MARK_ONEUP: return GROUP_LIVES;
    case MARK_POWER:
    case MARK_MAXHP: return GROUP_POWER;
    case MARK_FIST: return GROUP_FIST;
    default: return GROUP_ALWAYS;
    }
}

bool CageLevel::contains(const std::string& id) const { return map_number(id) > 0; }

int CageLevel::map_number(const std::string& id) const {
    if (id.size() != 5 || id.compare(0, 3, world) != 0) return 0;
    const int n = std::atoi(id.c_str() + 3);
    return n >= first && n <= last ? n - first + 1 : 0;
}

CageTracker::CageTracker() {
    for (const LevelDef& d : kLevels) levels.push_back(CageLevel{d.name, d.world, d.first, d.last, {}, 0});
}

void CageTracker::scan(Disc& disc) {
    if (scanned || !disc.is_open()) return;
    scanned = true;
    IsoEntry root;
    if (!disc.root(root)) return;
    std::vector<IsoEntry> top;
    if (!disc.list_dir(root.lba, root.size, top)) return;
    marks.clear();
    std::vector<u8> buf;
    std::string dir_name;
    std::vector<IsoEntry> files;
    // Reads one map's object list: cages go to `lv`, the rest to the landmarks.
    auto scan_map = [&](const char* world, int m, CageLevel* lv) {
        if (dir_name != world) {
            dir_name = world;
            files.clear();
            auto dir = std::find_if(top.begin(), top.end(), [&](const IsoEntry& e) { return e.dir && e.name == world; });
            if (dir == top.end() || !disc.list_dir(dir->lba, dir->size, files)) files.clear();
        }
        const std::string id = map_id(world, m);
        auto f = std::find_if(files.begin(), files.end(), [&](const IsoEntry& e) {
            return e.name.size() >= 9 && e.name.compare(0, 9, id + ".DTA") == 0;
        });
        if (f == files.end() || f->size < 16) return;
        // The file is a memory image: object list pointer, object count, then the
        // objects. Only the sectors holding the list are read.
        buf.assign(2048, 0);
        if (!disc.read_user(f->lba, buf.data())) return;
        const u32 ptr = (u32(buf[0]) << 24) | (u32(buf[1]) << 16) | (u32(buf[2]) << 8) | buf[3];
        const int count = buf[4];
        if ((ptr & 0xF) != 0 || (ptr >> 24) != 0) return;
        const size_t need = std::min<size_t>(0x10 + size_t(count) * kObjSize, f->size);
        const size_t sectors = (need + 2047) / 2048;
        buf.resize(sectors * 2048);
        bool ok = true;
        for (size_t i = 1; i < sectors && ok; i++) ok = disc.read_user(u32(f->lba + i), buf.data() + i * 2048);
        if (!ok) return;
        for (int i = 0; i < count; i++) {
            const size_t o = 0x10 + size_t(i) * kObjSize;
            if (o + kObjSize > need) break;
            const u8* r = &buf[o];
            const int type = r[0x63];
            const int x = s16((r[0x1C] << 8) | r[0x1D]) + r[0x52];
            const int feet = s16((r[0x1E] << 8) | r[0x1F]) + (r[0x53] ? r[0x53] : kDefaultFeet);
            if (type == kTypeCage && lv) {
                Cage c;
                c.map = id;
                c.index = i;
                c.x = x;
                c.y = s16((r[0x1E] << 8) | r[0x1F]) + r[0x53] - kCageHalfHeight;
                lv->cages.push_back(c);
            } else if (type == kTypePhoto || type == kTypeMagician || type == kTypeSign) {
                Landmark lm;
                lm.map = id;
                lm.kind = type == kTypePhoto ? MARK_PHOTO : type == kTypeMagician ? MARK_MAGICIAN : MARK_EXIT;
                lm.index = i;
                lm.x = x;
                lm.y = feet - kMarkHalfHeight;
                marks.push_back(lm);
            } else if (type == kTypeOneUp || type == kTypePowerUp || type == kTypeMaxUp || type == kTypeFist) {
                const int y = s16((r[0x1E] << 8) | r[0x1F]);
                if (y < -1000) continue;  // kept off the map until something makes it appear
                Landmark lm;
                lm.map = id;
                lm.kind = type == kTypeOneUp ? MARK_ONEUP : type == kTypePowerUp ? MARK_POWER : type == kTypeMaxUp ? MARK_MAXHP : MARK_FIST;
                lm.index = i;
                lm.x = x;
                lm.y = feet - kItemHalfHeight;
                marks.push_back(lm);
            }
        }
    };
    for (CageLevel& lv : levels) {
        lv.cages.clear();
        for (int m = lv.first; m <= lv.last; m++) scan_map(lv.world, m, &lv);
    }
    for (int m = 1; m <= kWorldMaps[5]; m++) scan_map("CAK", m, nullptr);  // Candy Chateau: no cages
}

void CageTracker::clear_progress() {
    known = false;
    for (Landmark& lm : marks) lm.taken = false;
    for (CageLevel& lv : levels) {
        lv.opened = 0;
        for (Cage& c : lv.cages) c.open = false;
    }
}

void CageTracker::update(Saturn& s, const std::string& live_map) {
    // The tables are the game's own: check they look right before trusting them.
    int world_maps[7] = {};
    for (int w = 1; w <= 6; w++) {
        world_maps[w] = s.bus.read8(kMapsPerWorld + u32(w));
        if (world_maps[w] != kWorldMaps[w - 1]) { clear_progress(); return; }
    }
    for (size_t i = 0; i < levels.size(); i++) {
        const u32 wi = kWorldInfo + u32(i) * kWorldInfoSize;
        CageLevel& lv = levels[i];
        if (s.bus.read8(wi + 10) != world_number(lv.world) || s.bus.read8(wi + 11) != lv.first) { clear_progress(); return; }
    }
    known = true;
    for (size_t i = 0; i < levels.size(); i++) {
        CageLevel& lv = levels[i];
        lv.opened = std::min<int>(s.bus.read8(kWorldInfo + u32(i) * kWorldInfoSize + 9), 6);
        const int w = world_number(lv.world);
        u32 world_off = 0;
        for (int k = 1; k < w; k++) world_off += u32(world_maps[k]) * 32;
        for (Cage& c : lv.cages) {
            const int m = std::atoi(c.map.c_str() + 3);
            const u32 a = kBonusBits + world_off + u32(m - 1) * 32 + u32(c.index >> 3);
            c.open = (s.bus.read8(a) & (0x80 >> (c.index & 7))) != 0;
        }
    }
    // 1-ups taken: the same bits
    for (Landmark& lm : marks) {
        if (lm.kind != MARK_ONEUP || lm.index >= 256) continue;
        const int w = world_number(lm.map.substr(0, 3).c_str());
        const int m = std::atoi(lm.map.c_str() + 3);
        if (!w || m < 1) continue;
        u32 world_off = 0;
        for (int k = 1; k < w; k++) world_off += u32(world_maps[k]) * 32;
        const u32 a = kBonusBits + world_off + u32(m - 1) * 32 + u32(lm.index >> 3);
        lm.taken = (s.bus.read8(a) & (0x80 >> (lm.index & 7))) != 0;
    }

    // The map being played: its object list holds the cages themselves (same order
    // as the file, id = place in the list). A broken one has no hit points left and
    // the "broken" state as the one it comes back in (init_sub_etat 8).
    if (!live_map.empty()) {
        const u32 ptr = (u32(s.bus.read8(kLevelObjects)) << 24) | (u32(s.bus.read8(kLevelObjects + 1)) << 16) |
                        (u32(s.bus.read8(kLevelObjects + 2)) << 8) | s.bus.read8(kLevelObjects + 3);
        const int count = s.bus.read8(kLevelCount);
        const bool ptr_ok = (ptr >= 0x00200000 && ptr < 0x00300000) || (ptr >= 0x06000000 && ptr < 0x06100000);
        for (CageLevel& lv : levels) {
            if (!ptr_ok || !lv.contains(live_map)) continue;
            for (Cage& c : lv.cages) {
                if (c.map != live_map || c.index >= count) continue;
                const u32 o = ptr + u32(c.index) * kObjSize;
                const int id = s16((s.bus.read8(o + 0x20) << 8) | s.bus.read8(o + 0x21));
                if (s.bus.read8(o + 0x63) != kTypeCage || id != c.index) continue;
                if (s.bus.read8(o + 0x60) == 0 || s.bus.read8(o + 0x59) == 8) c.open = true;
            }
        }
    }
    // The count shown is the larger of the game's own counter and the cages seen open
    for (CageLevel& lv : levels) {
        int n = 0;
        for (const Cage& c : lv.cages) n += c.open;
        lv.opened = std::max(lv.opened, n);
    }
}

const CageLevel* CageTracker::level_of(const std::string& id) const {
    for (const CageLevel& lv : levels)
        if (lv.contains(id)) return &lv;
    return nullptr;
}

int CageTracker::total_cages() const {
    int n = 0;
    for (const CageLevel& lv : levels) n += int(lv.cages.size());
    return n;
}

int CageTracker::total_opened() const {
    int n = 0;
    for (const CageLevel& lv : levels) n += lv.opened;
    return n;
}

}  // namespace thunder
