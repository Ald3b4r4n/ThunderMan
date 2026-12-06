// ThunderMan - UTF-8 <-> std::filesystem::path helpers (std::string carries UTF-8)
#pragma once
#include <filesystem>
#include <string>

namespace thunder {

inline std::filesystem::path u8_to_path(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

inline std::string path_to_u8(const std::filesystem::path& p) {
    auto u = p.u8string();
    return std::string(u.begin(), u.end());
}

}  // namespace thunder
