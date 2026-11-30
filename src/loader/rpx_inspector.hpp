#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace blueend::loader {
struct RpxInfo {
    std::uint32_t entry_point{};
    std::uint16_t section_count{};
    std::vector<std::string> section_names;
};
struct RpxResult {
    bool valid{false};
    std::string error;
    RpxInfo info;
};
RpxResult inspect_rpx(const std::filesystem::path& file);
}
