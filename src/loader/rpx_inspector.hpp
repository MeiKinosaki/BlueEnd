#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace blueend::loader {
struct RpxSection {
    std::string name;
    std::uint32_t type{};
    std::uint32_t flags{};
    std::uint32_t address{};
    std::uint32_t file_offset{};
    std::uint32_t size{};
    std::uint32_t alignment{};
};
struct RpxInfo {
    std::uint32_t entry_point{};
    std::uint16_t section_count{};
    std::vector<std::string> section_names;
    std::vector<RpxSection> sections;
};
struct RpxResult {
    bool valid{false};
    std::string error;
    RpxInfo info;
};
struct RpxLoadSegment {
    std::uint16_t section_index{};
    std::string name;
    std::uint32_t load_address{};
    std::uint32_t file_offset{};
    std::uint32_t file_size{};
    std::uint32_t memory_size{};
    std::uint32_t flags{};
    std::uint32_t alignment{};
    bool zero_fill{};
};
struct RpxLoadPlan {
    bool valid{false};
    std::string error;
    std::uint32_t entry_point{};
    std::uint64_t total_memory_size{};
    std::vector<RpxLoadSegment> segments;
};
struct RpxLoadedSegment {
    std::uint16_t section_index{};
    std::string name;
    std::uint32_t load_address{};
    std::uint32_t flags{};
    std::uint32_t alignment{};
    std::vector<std::uint8_t> bytes;
};
struct RpxImage {
    bool valid{false};
    std::string error;
    std::uint32_t entry_point{};
    std::uint64_t total_memory_size{};
    std::vector<RpxLoadedSegment> segments;
};
RpxResult inspect_rpx(const std::filesystem::path& file);
RpxLoadPlan build_rpx_load_plan(
    const std::filesystem::path& file,
    std::uint64_t max_memory_bytes = 1024ull * 1024ull * 1024ull);
RpxImage load_rpx_segments(
    const std::filesystem::path& file,
    std::uint64_t max_memory_bytes = 256ull * 1024ull * 1024ull);
}
