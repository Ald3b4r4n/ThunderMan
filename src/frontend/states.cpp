// ThunderMan - save state slots and map starts
//
// File layout (little-endian):
//   "TMSS" u32 version, s64 unix time, char level[8], u16 thumb w, u16 thumb h,
//   thumb pixels (RGBA), then the state (Saturn::save_state()):
//   version 1: u32 size, the state as it is
//   version 2: u32 size, u32 packed size, u32 Adler-32 of the state, the state packed (core/lz.h)
#include "frontend/app.h"
#include "core/lz.h"
#include "core/path_util.h"
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <thread>

namespace thunder {

namespace {

constexpr u32 kFileMagic = 0x53534D54;  // "TMSS"
constexpr u32 kFileVersion = 2;

// Set by a background save when it is done: the map starts list is read again
std::atomic<bool> g_map_starts_dirty{true};

u32 adler32(const u8* p, size_t n) {
    u32 a = 1, b = 0;
    while (n) {
        const size_t k = n < 5552 ? n : 5552;
        for (size_t i = 0; i < k; i++) {
            a += p[i];
            b += a;
        }
        a %= 65521;
        b %= 65521;
        p += k;
        n -= k;
    }
    return b << 16 | a;
}

struct Header {
    s64 time = 0;
    char level[8]{};
    u16 tw = 0, th = 0;
};

template <class T> void put(std::vector<u8>& o, const T& v) {
    const u8* p = reinterpret_cast<const u8*>(&v);
    o.insert(o.end(), p, p + sizeof(T));
}
template <class T> bool get(const std::vector<u8>& in, size_t& pos, T& v) {
    if (pos + sizeof(T) > in.size()) return false;
    std::memcpy(&v, in.data() + pos, sizeof(T));
    pos += sizeof(T);
    return true;
}

bool read_file(const std::string& path, std::vector<u8>& out) {
    std::ifstream f(u8_to_path(path), std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

// Parses a slot file. `thumb` and `blob` are optional.
bool parse(const std::vector<u8>& d, Header& h, std::vector<u32>* thumb, std::vector<u8>* blob) {
    size_t pos = 0;
    u32 magic = 0, version = 0;
    if (!get(d, pos, magic) || !get(d, pos, version) || magic != kFileMagic || version < 1 || version > kFileVersion) return false;
    if (!get(d, pos, h.time) || !get(d, pos, h.level) || !get(d, pos, h.tw) || !get(d, pos, h.th)) return false;
    h.level[7] = 0;
    const size_t tbytes = size_t(h.tw) * h.th * 4;
    if (pos + tbytes > d.size()) return false;
    if (thumb) {
        thumb->resize(size_t(h.tw) * h.th);
        std::memcpy(thumb->data(), d.data() + pos, tbytes);
    }
    pos += tbytes;
    u32 size = 0;
    if (!get(d, pos, size)) return false;
    if (version == 1) {
        if (pos + size > d.size()) return false;
        if (blob) blob->assign(d.begin() + std::ptrdiff_t(pos), d.begin() + std::ptrdiff_t(pos + size));
        return true;
    }
    u32 packed = 0, sum = 0;
    if (!get(d, pos, packed) || !get(d, pos, sum) || pos + packed > d.size()) return false;
    if (blob) {
        blob->resize(size);
        if (!lz::decompress(d.data() + pos, packed, blob->data(), size) || adler32(blob->data(), size) != sum) return false;
    }
    return true;
}

// The time, the level and the picture, from the start of a file
bool read_thumb(const std::string& path, Header& h, std::vector<u32>& thumb) {
    std::ifstream f(u8_to_path(path), std::ios::binary);
    u8 b[28];
    if (!f.read(reinterpret_cast<char*>(b), sizeof(b))) return false;
    u32 magic, version;
    std::memcpy(&magic, b, 4);
    std::memcpy(&version, b + 4, 4);
    if (magic != kFileMagic || version < 1 || version > kFileVersion) return false;
    std::memcpy(&h.time, b + 8, 8);
    std::memcpy(h.level, b + 16, 8);
    h.level[7] = 0;
    std::memcpy(&h.tw, b + 24, 2);
    std::memcpy(&h.th, b + 26, 2);
    if (h.tw > 1024 || h.th > 1024) return false;
    thumb.resize(size_t(h.tw) * h.th);
    return thumb.empty() || bool(f.read(reinterpret_cast<char*>(thumb.data()), std::streamsize(thumb.size() * 4)));
}

// Half-size thumbnail of the last picture (box filter)
std::vector<u32> make_thumb(const Saturn& s, int& tw, int& th) {
    const int fw = s.vdp2.frame_w, fh = s.vdp2.frame_h;
    tw = fw / 2;
    th = fh / 2;
    std::vector<u32> out(size_t(tw) * th);
    for (int y = 0; y < th; y++)
        for (int x = 0; x < tw; x++) {
            const u32* a = &s.vdp2.frame[size_t(y * 2) * Vdp2::kMaxW + x * 2];
            const u32* b = a + Vdp2::kMaxW;
            u32 px = 0xFF000000u;
            for (int sh = 0; sh < 24; sh += 8)
                px |= ((((a[0] >> sh) & 0xFF) + ((a[1] >> sh) & 0xFF) + ((b[0] >> sh) & 0xFF) + ((b[1] >> sh) & 0xFF)) / 4) << sh;
            out[size_t(y) * tw + x] = px;
        }
    return out;
}

// Packs a state and writes it (through a temporary file, so a crash never leaves
// half a file). Runs on any thread: it only uses what it is given.
bool write_state_file(const std::string& path, const std::vector<u8>& blob, const std::string& level, s64 time,
                      const std::vector<u32>& thumb, int tw, int th, std::string& err) {
    std::vector<u8> out;
    put(out, kFileMagic);
    put(out, kFileVersion);
    Header h;
    h.time = time;
    std::snprintf(h.level, sizeof(h.level), "%s", level.c_str());
    h.tw = u16(tw);
    h.th = u16(th);
    put(out, h.time);
    put(out, h.level);
    put(out, h.tw);
    put(out, h.th);
    const u8* tp = reinterpret_cast<const u8*>(thumb.data());
    out.insert(out.end(), tp, tp + thumb.size() * 4);
    const std::vector<u8> packed = lz::compress(blob.data(), blob.size());
    put(out, u32(blob.size()));
    put(out, u32(packed.size()));
    put(out, adler32(blob.data(), blob.size()));
    out.insert(out.end(), packed.begin(), packed.end());

    namespace fs = std::filesystem;
    const fs::path p = u8_to_path(path);
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    fs::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()))) {
            err = "could not write the file";
            return false;
        }
    }
    fs::rename(tmp, p, ec);
    if (ec) {
        err = ec.message();
        return false;
    }
    return true;
}

// Loads a state file into the running game; `what` names it in messages.
bool load_state_file(App& app, const std::string& path, const std::string& missing, const std::string& done) {
    std::vector<u8> data, blob;
    Header h;
    if (!read_file(path, data)) {
        app.show_toast(missing);
        return false;
    }
    if (!parse(data, h, nullptr, &blob)) {
        app.show_toast("This save state is damaged and cannot be loaded", 5.0);
        return false;
    }
    std::string err;
    if (!app.s.load_state(blob, err)) {
        app.show_toast("Could not load the state: " + err, 5.0);
        return false;
    }
    app.mapper.reset();
    app.mapper.set_level(h.level);
    app.mapper.in_level = h.level[0] != 0;
    app.map_start_seen = app.mapper.entries;  // not a map entered: nothing to keep
    app.run_map.clear();                      // the timer starts again at the next map
    app.run_entries = app.mapper.entries;
    app.cage_prev.clear();                    // another moment of play: no "level done" from it
    app.last_hp = app.last_lives = -1;
    if (app.audio) SDL_ClearAudioStream(app.audio);
    app.audio_fed = false;
    if (app.menu_open) {
        app.menu_open = false;
        if (app.audio) SDL_ResumeAudioStreamDevice(app.audio);
    }
    app.show_toast(done);
    return true;
}

std::string fmt_time(s64 t) {
    std::time_t tt = std::time_t(t);
    char buf[40];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", std::localtime(&tt));
    return buf;
}

}  // namespace

std::string App::slot_path(int slot) const {
    const std::string name = slot == 0 ? "resume.tms" : "slot" + std::to_string(slot) + ".tms";
    return path_to_u8(u8_to_path(saves_dir()) / "states" / name);
}

bool App::save_state_slot(int slot, bool quiet) {
    if (!booted) return false;
    const std::vector<u8> blob = s.save_state();
    int tw = 0, th = 0;
    const std::vector<u32> thumb = make_thumb(s, tw, th);
    std::string err;
    if (!write_state_file(slot_path(slot), blob, mapper.in_level ? mapper.level : std::string(), s64(std::time(nullptr)), thumb,
                          tw, th, err)) {
        show_toast("Could not write the save state: " + err);
        return false;
    }
    slots_dirty = true;
    mapper.flush();
    if (!quiet) show_toast(slot == 0 ? std::string("Resume point saved") : "State saved to slot " + std::to_string(slot));
    return true;
}

bool App::load_state_slot(int slot) {
    const std::string missing = slot == 0 ? std::string("No resume point yet") : "Slot " + std::to_string(slot) + " is empty";
    if (!booted) {
        // Boot the disc first; the main loop loads the state right after.
        std::error_code ec;
        if (!std::filesystem::exists(u8_to_path(slot_path(slot)), ec)) {
            show_toast(missing);
            return false;
        }
        load_after_boot = slot;
        req_boot = true;
        return true;
    }
    return load_state_file(*this, slot_path(slot), missing,
                           slot == 0 ? std::string("Resumed where you left off") : "State loaded from slot " + std::to_string(slot));
}

// ---------------------------------------------------------------- map starts

std::string App::map_start_path(const std::string& id) const {
    return path_to_u8(u8_to_path(saves_dir()) / "states" / "maps" / (id + ".tms"));
}

void App::save_map_start() {
    if (!booted || !mapper.in_level || mapper.level.empty()) return;
    // The state and the picture are taken now; packing and writing (a few tens of
    // milliseconds) happen on another thread.
    std::vector<u8> blob = s.save_state();
    int tw = 0, th = 0;
    std::vector<u32> thumb = make_thumb(s, tw, th);
    std::thread([path = map_start_path(mapper.level), level = mapper.level, blob = std::move(blob), thumb = std::move(thumb), tw,
                 th]() {
        std::string err;
        if (!write_state_file(path, blob, level, s64(std::time(nullptr)), thumb, tw, th, err))
            std::fprintf(stderr, "map start %s: %s\n", level.c_str(), err.c_str());
        g_map_starts_dirty = true;
    }).detach();
}

bool App::load_map_start(const std::string& id) {
    if (!booted) {
        std::error_code ec;
        if (!std::filesystem::exists(u8_to_path(map_start_path(id)), ec)) return false;
        load_map_after_boot = id;
        req_boot = true;
        return true;
    }
    if (!load_state_file(*this, map_start_path(id), "This map has no saved start yet",
                         "Back at the start of " + Mapper::level_title(id)))
        return false;
    start_run(id, s.frame_count);  // a clean run from the map's own start
    return true;
}

void App::delete_map_starts() {
    std::error_code ec;
    std::filesystem::remove_all(u8_to_path(saves_dir()) / "states" / "maps", ec);
    g_map_starts_dirty = true;
}

void App::refresh_map_starts() {
    if (!g_map_starts_dirty.exchange(false)) return;
    for (auto& [id, ms] : map_starts)
        if (ms.thumb) SDL_DestroyTexture(ms.thumb);
    map_starts.clear();
    namespace fs = std::filesystem;
    std::error_code ec;
    for (fs::directory_iterator it(u8_to_path(saves_dir()) / "states" / "maps", ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().extension() != ".tms") continue;
        Header h;
        std::vector<u32> thumb;
        if (!read_thumb(path_to_u8(it->path()), h, thumb)) continue;
        MapStart ms;
        ms.when = fmt_time(h.time);
        if (ren && h.tw && h.th) {
            ms.thumb = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, h.tw, h.th);
            if (ms.thumb) {
                SDL_UpdateTexture(ms.thumb, nullptr, thumb.data(), h.tw * 4);
                SDL_SetTextureScaleMode(ms.thumb, SDL_SCALEMODE_LINEAR);
            }
            ms.thumb_w = h.tw;
            ms.thumb_h = h.th;
        }
        std::error_code size_ec;
        ms.bytes = it->file_size(size_ec);
        map_starts[path_to_u8(it->path().stem())] = ms;
    }
}

void App::delete_state_slot(int slot) {
    std::error_code ec;
    std::filesystem::remove(u8_to_path(slot_path(slot)), ec);
    slots_dirty = true;
}

void App::refresh_slots() {
    if (!slots_dirty || !ren) return;
    slots_dirty = false;
    for (int i = 0; i <= kStateSlots; i++) {
        SlotInfo& si = slots[i];
        if (si.thumb) SDL_DestroyTexture(si.thumb);
        si = SlotInfo{};
        std::vector<u8> data;
        std::vector<u32> thumb;
        Header h;
        if (!read_file(slot_path(i), data) || !parse(data, h, &thumb, nullptr)) continue;
        si.exists = true;
        si.when = fmt_time(h.time);
        si.level = h.level;
        if (h.tw && h.th) {
            si.thumb = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, h.tw, h.th);
            if (si.thumb) {
                SDL_UpdateTexture(si.thumb, nullptr, thumb.data(), h.tw * 4);
                SDL_SetTextureScaleMode(si.thumb, SDL_SCALEMODE_LINEAR);
            }
            si.thumb_w = h.tw;
            si.thumb_h = h.th;
        }
    }
}

void App::free_textures() {
    for (auto& si : slots) {
        if (si.thumb) SDL_DestroyTexture(si.thumb);
        si.thumb = nullptr;
    }
    slots_dirty = true;
    if (map_tex) SDL_DestroyTexture(map_tex);
    map_tex = nullptr;
    map_tex_version = ~0ull;
    if (mini_tex) SDL_DestroyTexture(mini_tex);
    mini_tex = nullptr;
    mini_version = ~0ull;
    for (auto& [id, ms] : map_starts)
        if (ms.thumb) SDL_DestroyTexture(ms.thumb);
    map_starts.clear();
    g_map_starts_dirty = true;
    for (auto& [k, t] : map_thumbs)
        if (t) SDL_DestroyTexture(t);
    map_thumbs.clear();
    map_thumbs_dirty = true;
}

}  // namespace thunder
