// ThunderMan - BUP library HLE
#include "core/backup.h"
#include "core/path_util.h"
#include "core/sh2.h"
#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace thunder {

namespace {
enum : u32 { BUP_OK = 0, BUP_NON = 1, BUP_UNFORMAT = 2, BUP_WRITE_PROTECT = 3, BUP_NOT_ENOUGH_MEMORY = 4,
             BUP_NOT_FOUND = 5, BUP_FOUND = 6, BUP_NO_MATCH = 7, BUP_BROKEN = 8 };

std::string read_name(Sh2& cpu, u32 a, int max) {
    std::string s;
    for (int i = 0; i < max; i++) {
        char c = char(cpu.read8(a + u32(i)));
        if (!c) break;
        s.push_back(c);
    }
    return s;
}
}  // namespace

void BackupLib::load() {
    entries_.clear();
    std::ifstream f(u8_to_path(path_), std::ios::binary);
    if (!f) return;
    char magic[4];
    u32 count = 0;
    f.read(magic, 4);
    f.read(reinterpret_cast<char*>(&count), 4);
    if (std::memcmp(magic, "TMBK", 4) != 0) return;
    for (u32 i = 0; i < count && f; i++) {
        Entry e;
        char name[12]{};
        u32 size = 0;
        f.read(name, 12);
        f.read(reinterpret_cast<char*>(e.comment), 11);
        f.read(reinterpret_cast<char*>(&e.language), 1);
        f.read(reinterpret_cast<char*>(&e.date), 4);
        f.read(reinterpret_cast<char*>(&size), 4);
        e.name.assign(name, strnlen(name, 11));
        e.data.resize(size);
        f.read(reinterpret_cast<char*>(e.data.data()), size);
        entries_.push_back(std::move(e));
    }
}

bool BackupLib::remove(const std::string& name) {
    auto it = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& e) { return e.name == name; });
    if (it == entries_.end()) return false;
    entries_.erase(it);
    save();
    return true;
}

void BackupLib::save() const {
    if (path_.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(u8_to_path(path_).parent_path(), ec);
    std::ofstream f(u8_to_path(path_), std::ios::binary | std::ios::trunc);
    u32 count = u32(entries_.size());
    f.write("TMBK", 4);
    f.write(reinterpret_cast<const char*>(&count), 4);
    for (auto& e : entries_) {
        char name[12]{};
        std::memcpy(name, e.name.data(), std::min<size_t>(e.name.size(), 11));
        u32 size = u32(e.data.size());
        f.write(name, 12);
        f.write(reinterpret_cast<const char*>(e.comment), 11);
        f.write(reinterpret_cast<const char*>(&e.language), 1);
        f.write(reinterpret_cast<const char*>(&e.date), 4);
        f.write(reinterpret_cast<const char*>(&size), 4);
        f.write(reinterpret_cast<const char*>(e.data.data()), size);
    }
}

u32 BackupLib::used_blocks() const {
    u32 n = 2;  // header blocks
    for (auto& e : entries_) n += blocks_for(u32(e.data.size()));
    return n;
}

BackupLib::Entry* BackupLib::find(const std::string& name) {
    for (auto& e : entries_)
        if (e.name == name) return &e;
    return nullptr;
}

void BackupLib::init(Sh2& cpu, u32 first_stub) {
    const u32 lib = cpu.r[4], cfg = cpu.r[6];
    cpu.write32(0x06000354, lib);
    for (int i = 0; i < 10; i++) cpu.write32(lib + 4 + u32(i) * 4, first_stub + u32(i) * 8);
    // BupConfig[3] = {unit_id, partition} : internal memory present, nothing else
    if (cfg) {
        cpu.write16(cfg + 0, 1); cpu.write16(cfg + 2, 1);
        cpu.write16(cfg + 4, 0); cpu.write16(cfg + 6, 0);
        cpu.write16(cfg + 8, 0); cpu.write16(cfg + 10, 0);
    }
    TM_LOG(Hle, "BUP_Init(lib=%08X, work=%08X, cfg=%08X)", lib, cpu.r[5], cfg);
}

void BackupLib::call(Sh2& cpu, int fn) {
    const u32 dev = cpu.r[4];
    auto r = [&](u32 v) { cpu.r[0] = v; };
    if (fn < 8 && dev != 0) { r(BUP_NON); return; }
    switch (fn) {
    case 0: r(BUP_OK); break;                                          // SelPart
    case 1: entries_.clear(); save(); r(BUP_OK); break;                 // Format
    case 2: {                                                           // Stat(dev, datasize, BupStat*)
        const u32 size = cpu.r[5], st = cpu.r[6];
        const u32 free_blocks = kTotalBlocks - std::min(kTotalBlocks, used_blocks());
        cpu.write32(st + 0, kTotalBlocks * kBlockSize);
        cpu.write32(st + 4, kTotalBlocks);
        cpu.write32(st + 8, kBlockSize);
        cpu.write32(st + 12, free_blocks * kBlockSize);
        cpu.write32(st + 16, free_blocks);
        cpu.write32(st + 20, size ? free_blocks / blocks_for(size) : 0);
        r(BUP_OK);
        break;
    }
    case 3: {                                                           // Write(dev, BupDir*, data, wmode)
        const u32 dir = cpu.r[5], data = cpu.r[6], wmode = cpu.r[7] & 0xFF;
        Entry e;
        e.name = read_name(cpu, dir, 11);
        for (int i = 0; i < 11; i++) e.comment[i] = cpu.read8(dir + 12 + u32(i));
        e.language = cpu.read8(dir + 23);
        e.date = cpu.read32(dir + 24);
        const u32 size = cpu.read32(dir + 28);
        Entry* old = find(e.name);
        if (old && wmode) { r(BUP_FOUND); break; }
        u32 need = blocks_for(size);
        u32 used = used_blocks() - (old ? blocks_for(u32(old->data.size())) : 0);
        if (used + need > kTotalBlocks) { r(BUP_NOT_ENOUGH_MEMORY); break; }
        e.data.resize(size);
        for (u32 i = 0; i < size; i++) e.data[i] = cpu.read8(data + i);
        if (old) *old = std::move(e);
        else entries_.push_back(std::move(e));
        save();
        r(BUP_OK);
        break;
    }
    case 4: {                                                           // Read(dev, name, data)
        Entry* e = find(read_name(cpu, cpu.r[5], 11));
        if (!e) { r(BUP_NOT_FOUND); break; }
        for (u32 i = 0; i < e->data.size(); i++) cpu.write8(cpu.r[6] + i, e->data[i]);
        r(BUP_OK);
        break;
    }
    case 5: {                                                           // Delete(dev, name)
        std::string n = read_name(cpu, cpu.r[5], 11);
        auto it = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& e) { return e.name == n; });
        if (it == entries_.end()) { r(BUP_NOT_FOUND); break; }
        entries_.erase(it);
        save();
        r(BUP_OK);
        break;
    }
    case 6: {                                                           // Dir(dev, name, tbsize, BupDir*)
        const std::string prefix = read_name(cpu, cpu.r[5], 11);
        const u32 tbsize = cpu.r[6] & 0xFFFF, tb = cpu.r[7];
        u32 found = 0;
        for (auto& e : entries_) {
            if (e.name.compare(0, prefix.size(), prefix) != 0) continue;
            if (found < tbsize) {
                const u32 a = tb + found * 36;
                for (int i = 0; i < 12; i++) cpu.write8(a + u32(i), i < int(e.name.size()) ? u8(e.name[size_t(i)]) : 0);
                for (int i = 0; i < 11; i++) cpu.write8(a + 12 + u32(i), e.comment[i]);
                cpu.write8(a + 23, e.language);
                cpu.write32(a + 24, e.date);
                cpu.write32(a + 28, u32(e.data.size()));
                cpu.write16(a + 32, u16(blocks_for(u32(e.data.size()))));
            }
            found++;
        }
        r(found);
        break;
    }
    case 7: {                                                           // Verify(dev, name, data)
        Entry* e = find(read_name(cpu, cpu.r[5], 11));
        if (!e) { r(BUP_NOT_FOUND); break; }
        bool same = true;
        for (u32 i = 0; i < e->data.size() && same; i++) same = cpu.read8(cpu.r[6] + i) == e->data[i];
        r(same ? BUP_OK : BUP_NO_MATCH);
        break;
    }
    case 8: {                                                           // GetDate(date, BupDate*)
        u32 d = cpu.r[4], tb = cpu.r[5];
        // date = minutes since 1980-01-01
        std::time_t t = std::time_t(315532800) + std::time_t(d) * 60;
        std::tm g{};
#if defined(_WIN32)
        gmtime_s(&g, &t);
#else
        gmtime_r(&t, &g);
#endif
        cpu.write8(tb + 0, u8(g.tm_year + 1900 - 1980));
        cpu.write8(tb + 1, u8(g.tm_mon + 1));
        cpu.write8(tb + 2, u8(g.tm_mday));
        cpu.write8(tb + 3, u8(g.tm_hour));
        cpu.write8(tb + 4, u8(g.tm_min));
        cpu.write8(tb + 5, u8(g.tm_wday));
        break;
    }
    case 9: {                                                           // SetDate(BupDate*) -> date
        u32 tb = cpu.r[4];
        std::tm g{};
        g.tm_year = cpu.read8(tb + 0) + 80;
        g.tm_mon = cpu.read8(tb + 1) - 1;
        g.tm_mday = cpu.read8(tb + 2);
        g.tm_hour = cpu.read8(tb + 3);
        g.tm_min = cpu.read8(tb + 4);
#if defined(_WIN32)
        std::time_t t = _mkgmtime(&g);
#else
        std::time_t t = timegm(&g);
#endif
        r(u32((t - 315532800) / 60));
        break;
    }
    default:
        r(0);
        break;
    }
}

}  // namespace thunder
