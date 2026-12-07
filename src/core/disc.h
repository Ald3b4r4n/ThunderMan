// ThunderMan - CUE/BIN disc image access and ISO9660 reader
#pragma once
#include "core/common.h"
#include <memory>
#include <string>
#include <vector>

namespace thunder {

struct DiscTrack {
    int number = 0;
    bool audio = false;
    std::string path;
    u32 start_fad = 0;   // FAD of INDEX 01 (absolute disc address, 150 = 00:02:00)
    u32 pregap_fad = 0;  // FAD of INDEX 00 (or start_fad)
    u32 length = 0;      // sectors in the file
    u32 file_fad = 0;    // FAD of the first sector stored in the file
};

struct IsoEntry {
    std::string name;
    u32 lba = 0;
    u32 size = 0;
    bool dir = false;
};

class Disc {
public:
    bool open_cue(const std::string& cue_path, std::string& err);
    bool is_open() const { return !tracks_.empty(); }

    // Reads one raw 2352-byte sector at absolute FAD. Returns false past the end of the disc.
    bool read_raw(u32 fad, u8* out2352);
    // Reads the 2048-byte user data of a MODE1 sector at LBA (FAD - 150).
    bool read_user(u32 lba, u8* out2048);
    std::vector<u8> read_file(const IsoEntry& e);

    const std::vector<DiscTrack>& tracks() const { return tracks_; }
    const DiscTrack* track_at(u32 fad) const;
    u32 leadout_fad() const { return leadout_fad_; }

    // ISO9660 helpers (root directory / path lookup, case-insensitive)
    bool list_dir(u32 lba, u32 size, std::vector<IsoEntry>& out);
    bool root(IsoEntry& out);
    bool find(const std::string& path, IsoEntry& out);
    // Path of the file ("/JUN/JUN01.DTA") holding the sector at `fad`, "" if none.
    std::string file_at(u32 fad);

private:
    struct File {
        std::string path;
        std::FILE* f = nullptr;
        ~File() { if (f) std::fclose(f); }
    };
    std::vector<DiscTrack> tracks_;
    std::vector<std::unique_ptr<File>> files_;
    u32 leadout_fad_ = 0;
    struct Span { u32 lba, sectors; std::string path; };
    std::vector<Span> spans_;  // every file on the disc, built on first file_at()
    bool spans_built_ = false;
    std::FILE* file_for(const std::string& path);
};

}  // namespace thunder
