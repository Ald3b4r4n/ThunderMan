// ThunderMan - CUE/BIN disc image access and ISO9660 reader
#include "core/disc.h"
#include "core/path_util.h"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace thunder {

namespace fs = std::filesystem;

static std::FILE* open_utf8(const std::string& path) {
#if defined(_WIN32)
    return _wfopen(u8_to_path(path).wstring().c_str(), L"rb");
#else
    return std::fopen(path.c_str(), "rb");
#endif
}

static u32 msf_to_frames(const std::string& msf) {
    int m = 0, s = 0, f = 0;
    std::sscanf(msf.c_str(), "%d:%d:%d", &m, &s, &f);
    return u32((m * 60 + s) * 75 + f);
}

bool Disc::open_cue(const std::string& cue_path, std::string& err) {
    tracks_.clear();
    files_.clear();
    std::ifstream in(u8_to_path(cue_path));
    if (!in) { err = "cannot open cue sheet: " + cue_path; return false; }
    fs::path base = u8_to_path(cue_path).parent_path();

    std::string line, cur_file;
    struct Pending { DiscTrack t; u32 idx0 = UINT32_MAX, idx1 = 0; };
    std::vector<Pending> pend;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string kw;
        ls >> kw;
        std::transform(kw.begin(), kw.end(), kw.begin(), ::toupper);
        if (kw == "FILE") {
            size_t q1 = line.find('"'), q2 = line.rfind('"');
            std::string name = (q1 != std::string::npos && q2 > q1) ? line.substr(q1 + 1, q2 - q1 - 1) : "";
            if (name.empty()) { std::string n2; ls >> n2; name = n2; }
            cur_file = path_to_u8(base / u8_to_path(name));
        } else if (kw == "TRACK") {
            Pending p;
            std::string mode;
            ls >> p.t.number >> mode;
            p.t.audio = (mode == "AUDIO");
            if (!p.t.audio && mode != "MODE1/2352") { err = "unsupported track mode " + mode; return false; }
            p.t.path = cur_file;
            pend.push_back(p);
        } else if (kw == "INDEX" && !pend.empty()) {
            int idx; std::string msf;
            ls >> idx >> msf;
            if (idx == 0) pend.back().idx0 = msf_to_frames(msf);
            if (idx == 1) pend.back().idx1 = msf_to_frames(msf);
        }
    }
    if (pend.empty() || pend[0].t.audio) { err = "cue sheet has no leading data track"; return false; }

    u32 fad = 150;
    std::string prev_path;
    for (auto& p : pend) {
        std::error_code ec;
        auto size = fs::file_size(u8_to_path(p.t.path), ec);
        if (ec) { err = "missing track file: " + p.t.path; return false; }
        if (p.t.path == prev_path) { err = "multi-track BIN files are not supported yet"; return false; }
        prev_path = p.t.path;
        p.t.length = u32(size / 2352);
        p.t.file_fad = fad;
        p.t.start_fad = fad + p.idx1;
        p.t.pregap_fad = fad + (p.idx0 == UINT32_MAX ? p.idx1 : p.idx0);
        fad += p.t.length;
        tracks_.push_back(p.t);
    }
    leadout_fad_ = fad;
    IsoEntry r;
    if (!root(r)) { err = "data track has no ISO9660 volume"; tracks_.clear(); return false; }
    return true;
}

std::FILE* Disc::file_for(const std::string& path) {
    for (auto& f : files_)
        if (f->path == path) return f->f;
    auto nf = std::make_unique<File>();
    nf->path = path;
    nf->f = open_utf8(path);
    std::FILE* r = nf->f;
    files_.push_back(std::move(nf));
    return r;
}

const DiscTrack* Disc::track_at(u32 fad) const {
    for (auto& t : tracks_)
        if (fad >= t.file_fad && fad < t.file_fad + t.length) return &t;
    return nullptr;
}

bool Disc::read_raw(u32 fad, u8* out) {
    const DiscTrack* t = track_at(fad);
    if (!t) return false;
    std::FILE* f = file_for(t->path);
    if (!f) return false;
#if defined(_WIN32)
    _fseeki64(f, s64(fad - t->file_fad) * 2352, SEEK_SET);
#else
    fseeko(f, off_t(fad - t->file_fad) * 2352, SEEK_SET);
#endif
    return std::fread(out, 1, 2352, f) == 2352;
}

bool Disc::read_user(u32 lba, u8* out) {
    u8 raw[2352];
    if (!read_raw(lba + 150, raw)) return false;
    std::memcpy(out, raw + 16, 2048);
    return true;
}

std::vector<u8> Disc::read_file(const IsoEntry& e) {
    std::vector<u8> out((e.size + 2047) & ~2047u);
    for (u32 i = 0; i < out.size() / 2048; i++)
        if (!read_user(e.lba + i, out.data() + i * 2048)) { out.clear(); return out; }
    out.resize(e.size);
    return out;
}

bool Disc::list_dir(u32 lba, u32 size, std::vector<IsoEntry>& out) {
    std::vector<u8> buf((size + 2047) & ~2047u);
    for (u32 i = 0; i < buf.size() / 2048; i++)
        if (!read_user(lba + i, buf.data() + i * 2048)) return false;
    u32 off = 0;
    while (off < size) {
        u8 len = buf[off];
        if (len == 0) { off = (off / 2048 + 1) * 2048; continue; }
        const u8* rec = &buf[off];
        IsoEntry e;
        std::memcpy(&e.lba, rec + 2, 4);
        std::memcpy(&e.size, rec + 10, 4);
        e.dir = (rec[25] & 2) != 0;
        u8 nlen = rec[32];
        if (nlen == 1 && rec[33] == 0) e.name = ".";
        else if (nlen == 1 && rec[33] == 1) e.name = "..";
        else {
            e.name.assign(reinterpret_cast<const char*>(rec + 33), nlen);
            size_t semi = e.name.find(';');
            if (semi != std::string::npos) e.name.resize(semi);
        }
        out.push_back(e);
        off += len;
    }
    return true;
}

bool Disc::root(IsoEntry& out) {
    u8 pvd[2048];
    if (!read_user(16, pvd) || std::memcmp(pvd + 1, "CD001", 5) != 0) return false;
    std::memcpy(&out.lba, pvd + 156 + 2, 4);
    std::memcpy(&out.size, pvd + 156 + 10, 4);
    out.dir = true;
    out.name = "/";
    return true;
}

static bool iequals(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (std::toupper(u8(a[i])) != std::toupper(u8(b[i]))) return false;
    return true;
}

bool Disc::find(const std::string& path, IsoEntry& out) {
    IsoEntry cur;
    if (!root(cur)) return false;
    std::stringstream ss(path);
    std::string part;
    while (std::getline(ss, part, '/')) {
        if (part.empty()) continue;
        std::vector<IsoEntry> ents;
        if (!list_dir(cur.lba, cur.size, ents)) return false;
        bool found = false;
        for (auto& e : ents)
            if (iequals(e.name, part)) { cur = e; found = true; break; }
        if (!found) return false;
    }
    out = cur;
    return true;
}

std::string Disc::file_at(u32 fad) {
    if (!spans_built_) {
        spans_built_ = true;
        IsoEntry r;
        if (root(r)) {
            std::vector<std::pair<IsoEntry, std::string>> todo{{r, ""}};
            while (!todo.empty() && spans_.size() < 10000) {
                auto [dir, prefix] = todo.back();
                todo.pop_back();
                std::vector<IsoEntry> ents;
                if (!list_dir(dir.lba, dir.size, ents)) continue;
                for (auto& e : ents) {
                    if (e.name == "." || e.name == "..") continue;
                    const std::string p = prefix + "/" + e.name;
                    if (e.dir) todo.push_back({e, p});
                    else spans_.push_back({e.lba, (e.size + 2047) / 2048, p});
                }
            }
        }
    }
    if (fad < 150) return "";
    const u32 lba = fad - 150;
    for (const Span& s : spans_)
        if (lba >= s.lba && lba < s.lba + std::max<u32>(s.sectors, 1)) return s.path;
    return "";
}

}  // namespace thunder
