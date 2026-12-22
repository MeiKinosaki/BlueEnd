#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>
#include "memory/host_memory_budget.hpp"

namespace blueend::loader {
struct RpxSection {
    std::string name;
    std::uint32_t type{};
    std::uint32_t flags{};
    std::uint32_t address{};
    std::uint32_t file_offset{};
    std::uint32_t size{};
    std::uint32_t alignment{};
    std::uint32_t link{};
    std::uint32_t info{};
    std::uint32_t entry_size{};
};
struct RplSymbol {
    std::uint16_t table_section{};
    std::uint32_t index{};
    std::uint32_t name_offset{};
    std::uint8_t info{};
    std::uint8_t other{};
    std::uint16_t section_index{};
    std::uint32_t value{};
    std::uint32_t size{};
    std::string name;
};
struct RplRelocation {
    std::uint16_t section_index{};
    std::uint16_t target_section{};
    std::uint32_t offset{};
    std::uint32_t symbol_index{};
    std::uint8_t type{};
    std::int32_t addend{};
    bool has_addend{};
};
struct RpxInfo {
    std::uint32_t entry_point{};
    std::uint16_t section_count{};
    std::vector<std::string> section_names;
    std::vector<RpxSection> sections;
    std::vector<RplSymbol> symbols;
    std::vector<RplRelocation> relocations;
};
struct RpxResult {
    bool valid{false};
    std::string error;
    RpxInfo info;
};
struct RplResult {
    bool valid{false};
    std::string error;
    RpxInfo info;
};
struct RplModuleLinkUnit {
    RplResult module;
    std::vector<std::vector<std::uint8_t>> section_data;
    std::vector<std::uint32_t> section_addresses;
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

// Owns the host-memory reservation for the lifetime of the loaded RPX image.
struct BudgetedRpxImage {
    RpxImage image;
    blueend::memory::HostMemoryReservation reservation;

    bool valid() const noexcept { return image.valid && reservation.valid(); }
};
RpxResult inspect_rpx(const std::filesystem::path& file);
// Inspects ELF32 big-endian PowerPC metadata; does not load or execute the module.
RplResult inspect_rpl(const std::filesystem::path& file);
// Applies a deliberately limited, checked subset of PowerPC ELF relocations.
// section_data and section_addresses are indexed by ELF section index.
// Collects defined global/weak symbols into an export table for cross-module linking.
bool collect_rpl_exports(const RplResult& module,
                         const std::vector<std::uint32_t>& section_addresses,
                         std::unordered_map<std::string, std::uint32_t>& exports,
                         std::string* error = nullptr);
// Applies relocations to a group of modules as one transaction. If any module
// fails, none of the caller-owned section buffers are modified.
bool link_rpl_module_group(
    std::vector<RplModuleLinkUnit>& modules,
    const std::unordered_map<std::string, std::uint32_t>& imports = {},
    std::string* error = nullptr);
bool apply_rpl_relocations(const RplResult& module,
                           std::vector<std::vector<std::uint8_t>>& section_data,
                           const std::vector<std::uint32_t>& section_addresses,
                           std::string* error = nullptr,
                           const std::unordered_map<std::string, std::uint32_t>& imports = {});
RpxLoadPlan build_rpx_load_plan(
    const std::filesystem::path& file,
    std::uint64_t max_memory_bytes = 1024ull * 1024ull * 1024ull);
RpxImage load_rpx_segments(
    const std::filesystem::path& file,
    std::uint64_t max_memory_bytes = 256ull * 1024ull * 1024ull);
BudgetedRpxImage load_rpx_segments(
    const std::filesystem::path& file,
    blueend::memory::HostMemoryBudget& host_budget,
    std::uint64_t max_memory_bytes = 256ull * 1024ull * 1024ull);
}
