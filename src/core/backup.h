// ThunderMan - HLE of the BIOS backup-memory library (BUP_*), backed by a host file
#pragma once
#include "core/common.h"
#include <string>
#include <vector>

namespace thunder {

class Sh2;

class BackupLib {
public:
    void set_path(const std::string& path) { path_ = path; load(); }
    // BUP_Init(lib, work, config[3]): publishes the function table at lib+4.
    void init(Sh2& cpu, u32 first_stub);
    // fn: 0 SelPart, 1 Format, 2 Stat, 3 Write, 4 Read, 5 Delete, 6 Dir, 7 Verify, 8 GetDate, 9 SetDate
    void call(Sh2& cpu, int fn);

    struct Entry {
        std::string name;     // up to 11 chars
        u8 comment[11]{};
        u8 language = 0;
        u32 date = 0;
        std::vector<u8> data;
    };
    static constexpr u32 kTotalBlocks = 512, kBlockSize = 64;

    // Frontend access (Saves page)
    const std::vector<Entry>& entries() const { return entries_; }
    const std::string& path() const { return path_; }
    u32 blocks_used() const { return used_blocks(); }
    bool remove(const std::string& name);
    void reload() { load(); }

private:

    void load();
    void save() const;
    u32 used_blocks() const;
    static u32 blocks_for(u32 size) { return (size + 34 + kBlockSize - 5) / (kBlockSize - 4) + 1; }
    Entry* find(const std::string& name);

    std::string path_;
    std::vector<Entry> entries_;
};

}  // namespace thunder
