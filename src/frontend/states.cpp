// ThunderMan - save state slots
//
// File layout (little-endian):
//   "TMSS" u32 version, s64 unix time, char level[8], u16 thumb w, u16 thumb h,
//   thumb pixels (RGBA), u32 state size, state blob (Saturn::save_state()).
#include "frontend/app.h"
#include "core/path_util.h"
#include <ctime>
#include <filesystem>
#include <fstream>

namespace thunder {

namespace {

constexpr u32 kFileMagic = 0x53534D54;  // "TMSS"
constexpr u32 kFileVersion = 1;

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
    if (!get(d, pos, magic) || !get(d, pos, version) || magic != kFileMagic || version != kFileVersion) return false;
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
    if (!get(d, pos, size) || pos + size > d.size()) return false;
    if (blob) blob->assign(d.begin() + std::ptrdiff_t(pos), d.begin() + std::ptrdiff_t(pos + size));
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

    // Half-size thumbnail of the last picture (box filter)
    const int fw = s.vdp2.frame_w, fh = s.vdp2.frame_h;
    const int tw = fw / 2, th = fh / 2;
    std::vector<u8> out;
    put(out, kFileMagic);
    put(out, kFileVersion);
    Header h;
    h.time = s64(std::time(nullptr));
    std::snprintf(h.level, sizeof(h.level), "%s", mapper.in_level ? mapper.level.c_str() : "");
    h.tw = u16(tw);
    h.th = u16(th);
    put(out, h.time);
    put(out, h.level);
    put(out, h.tw);
    put(out, h.th);
    for (int y = 0; y < th; y++)
        for (int x = 0; x < tw; x++) {
            const u32* a = &s.vdp2.frame[size_t(y * 2) * Vdp2::kMaxW + x * 2];
            const u32* b = a + Vdp2::kMaxW;
            u32 px = 0xFF000000u;
            for (int sh = 0; sh < 24; sh += 8)
                px |= ((((a[0] >> sh) & 0xFF) + ((a[1] >> sh) & 0xFF) + ((b[0] >> sh) & 0xFF) + ((b[1] >> sh) & 0xFF)) / 4) << sh;
            put(out, px);
        }
    put(out, u32(blob.size()));
    out.insert(out.end(), blob.begin(), blob.end());

    namespace fs = std::filesystem;
    const fs::path p = u8_to_path(slot_path(slot));
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    fs::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()))) {
            show_toast("Could not write the save state");
            return false;
        }
    }
    fs::rename(tmp, p, ec);
    if (ec) { show_toast("Could not write the save state: " + ec.message()); return false; }
    slots_dirty = true;
    mapper.flush();
    if (!quiet) show_toast(slot == 0 ? std::string("Resume point saved") : "State saved to slot " + std::to_string(slot));
    return true;
}

bool App::load_state_slot(int slot) {
    std::vector<u8> data, blob;
    Header h;
    if (!read_file(slot_path(slot), data) || !parse(data, h, nullptr, &blob)) {
        show_toast(slot == 0 ? std::string("No resume point yet") : "Slot " + std::to_string(slot) + " is empty");
        return false;
    }
    if (!booted) {
        // Boot the disc first; the main loop loads the state right after.
        load_after_boot = slot;
        req_boot = true;
        return true;
    }
    std::string err;
    if (!s.load_state(blob, err)) {
        show_toast("Could not load the state: " + err, 5.0);
        return false;
    }
    mapper.reset();
    mapper.set_level(h.level);
    mapper.in_level = h.level[0] != 0;
    last_hp = last_lives = -1;
    if (audio) SDL_ClearAudioStream(audio);
    if (menu_open) {
        menu_open = false;
        if (audio) SDL_ResumeAudioStreamDevice(audio);
    }
    show_toast(slot == 0 ? std::string("Resumed where you left off") : "State loaded from slot " + std::to_string(slot));
    return true;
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
    for (auto& [k, t] : map_thumbs)
        if (t) SDL_DestroyTexture(t);
    map_thumbs.clear();
    map_thumbs_dirty = true;
}

}  // namespace thunder
