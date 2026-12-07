// ThunderMan - progress: time and deaths in each map, best times, cages done,
// and going back to the start of the map being played.
//
// A "run" is one visit to a map, timed in game frames (so pauses, the menu and fast
// forward do not count). It is finished when the game goes straight on to the next
// map, or leaves the map with Rayman next to its exit sign; the last map of a level
// ends at the sign too. A run that used rewind or started from a save state is not
// clean: its time is shown, but it cannot be a best time. Starting from the map's
// own start (Restart map) makes a clean run.
//
// saves/stats.txt, one map a line: "JUN01 best last deaths visits finishes" (frames).
#include "frontend/app.h"
#include "core/path_util.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace thunder {

namespace {

constexpr double kFps = 59.94;
constexpr int kExitReach = 160;  // level pixels from the exit sign that count as leaving by it

std::string stats_path(const App& app) { return path_to_u8(u8_to_path(app.saves_dir()) / "stats.txt"); }

}  // namespace

std::string fmt_run_time(u32 frames) {
    const double t = frames / kFps;
    const int m = int(t / 60);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d:%04.1f", m, t - m * 60.0);
    return buf;
}

void App::ensure_stats() {
    if (stats_loaded) return;
    stats_loaded = true;
    stats.clear();
    std::ifstream f(u8_to_path(stats_path(*this)));
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream ls(line);
        std::string id;
        MapStats st;
        if (ls >> id >> st.best >> st.last >> st.deaths >> st.visits >> st.finishes && id.size() == 5) stats[id] = st;
    }
}

void App::save_stats() {
    if (!stats_dirty) return;
    stats_dirty = false;
    std::ofstream f(u8_to_path(stats_path(*this)), std::ios::trunc);
    for (const auto& [id, st] : stats)
        f << id << ' ' << st.best << ' ' << st.last << ' ' << st.deaths << ' ' << st.visits << ' ' << st.finishes << '\n';
}

void App::start_run(const std::string& id, u64 frame) {
    ensure_stats();
    run_map = id;
    run_start = frame;
    run_clean = true;
    run_deaths = 0;
    run_entries = mapper.entries;
    stats[id].visits++;
    stats_dirty = true;
}

bool App::run_near_exit() const {
    for (const Landmark& lm : mapper.cages.marks)
        if (lm.map == run_map && lm.kind == MARK_EXIT && std::abs(lm.x - run_last_x) <= kExitReach &&
            std::abs(lm.y - run_last_y) <= kExitReach)
            return true;
    return false;
}

void App::end_run(bool finished, u64 frame) {
    if (run_map.empty()) return;
    MapStats& st = stats[run_map];
    const u32 t = frame > run_start ? u32(frame - run_start) : 0;
    if (finished && t > 0) {
        st.finishes++;
        st.last = t;
        const bool best = run_clean && (st.best == 0 || t < st.best);
        if (best) st.best = t;
        if (cfg.map_timer) {
            std::string msg = Mapper::level_title(run_map) + ": " + fmt_run_time(t);
            if (best) msg += st.finishes > 1 ? "  -  new best!" : "  -  first time";
            else if (!run_clean) msg += "  (rewind or a state used: not a best time)";
            else msg += "  (best " + fmt_run_time(st.best) + ")";
            show_toast(msg, 4.0);
        }
    }
    stats_dirty = true;
    save_stats();
    run_map.clear();
}

// Every emulated frame, after the mapper: map entries start and end runs.
void App::track_run() {
    if (mapper.entries != run_entries) {
        if (!run_map.empty()) end_run(mapper.entry_direct || run_near_exit(), mapper.entry_frame);
        start_run(mapper.level, mapper.entry_frame);
    } else if (!mapper.in_level && !run_map.empty()) {
        end_run(run_near_exit(), s.frame_count);
    }
    if (!run_map.empty() && mapper.in_level && mapper.cam_valid && mapper.level == run_map) {
        run_last_x = mapper.ray_x;
        run_last_y = mapper.ray_y;
    }
}

void App::count_death() {
    if (run_map.empty()) return;
    run_deaths++;
    stats[run_map].deaths++;
    stats_dirty = true;
}

// Which cages are open, at most twice a second; says so when a level's last cage opens.
void App::refresh_cages(bool force) {
    if (!booted) return;
    if (!force && s.frame_count < cage_frame + 30 && s.frame_count >= cage_frame) return;
    cage_frame = s.frame_count;
    CageTracker& ct = mapper.cages;
    ct.scan(s.disc);
    ct.update(s, mapper.in_level ? mapper.level : std::string());
    if (!ct.known) {
        cage_prev.clear();
        return;
    }
    if (cage_prev.size() != ct.levels.size()) {
        cage_prev.clear();
        for (const CageLevel& lv : ct.levels) cage_prev.push_back(lv.opened);
        return;
    }
    for (size_t i = 0; i < ct.levels.size(); i++) {
        const CageLevel& lv = ct.levels[i];
        const int n = int(lv.cages.size());
        if (n > 0 && cage_prev[i] < n && lv.opened >= n)
            show_toast(std::string(lv.name) + ": all " + std::to_string(n) + " cages opened!", 5.0);
        cage_prev[i] = lv.opened;
    }
}

bool App::restart_map() {
    if (!booted || !mapper.in_level || mapper.level.empty()) {
        show_toast("Not in a level map");
        return false;
    }
    refresh_map_starts();
    if (!map_starts.count(mapper.level)) {
        show_toast(cfg.map_starts ? "This map's start is not kept yet: it is saved a moment after a map is entered"
                                  : "Start of each map is off (Settings > Save states)",
                   4.0);
        return false;
    }
    return load_map_start(mapper.level);
}

}  // namespace thunder
