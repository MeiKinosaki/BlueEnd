#pragma once
#include "loader/rpx_inspector.hpp"
#include "memory/host_memory_budget.hpp"
#include <array>
#include <cstdint>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace blueend::memory {
enum class VirtualAccessFault : std::uint8_t {
    None,
    UnmappedPage,
    PermissionDenied,
    UnbackedPhysicalPage,
    AddressOverflow
};

enum PagePermission : std::uint8_t {
    PageRead = 1u << 0,
    PageWrite = 1u << 1,
    PageExecute = 1u << 2
};
inline constexpr std::uint32_t kGuestPageSize = 4096;

struct Region {
    std::uint32_t base{};
    std::uint32_t flags{};
    std::vector<std::uint8_t> bytes;
};
class AddressSpace {
public:
    struct PageMapping {
        std::uint32_t virtual_base{};
        std::uint32_t physical_base{};
        std::uint8_t permissions{};
    };
    explicit AddressSpace(std::uint64_t max_mapped_bytes = 512ull * 1024ull * 1024ull) noexcept
        : max_mapped_bytes_(max_mapped_bytes) {}
    bool map_image(const loader::RpxImage& image, std::string* error = nullptr);
    bool map_image(loader::RpxImage&& image, std::string* error = nullptr);
    bool map_image(loader::BudgetedRpxImage&& image, std::string* error = nullptr);
    bool read(std::uint32_t address, std::span<std::uint8_t> output) const;
    bool write(std::uint32_t address, std::span<const std::uint8_t> input);
    bool map_virtual_page(std::uint32_t virtual_base, std::uint32_t physical_base,
                          std::uint8_t permissions, std::string* error = nullptr);
    bool unmap_virtual_page(std::uint32_t virtual_base) noexcept;
    std::size_t page_mapping_count() const noexcept { return page_mappings_.size(); }
    std::uint64_t tlb_hits() const noexcept { return tlb_hits_; }
    std::uint64_t tlb_misses() const noexcept { return tlb_misses_; }
    bool read_virtual(std::uint32_t address, std::span<std::uint8_t> output) const;
    bool read_virtual_checked(std::uint32_t address, std::span<std::uint8_t> output,
                              VirtualAccessFault* fault) const;
    bool read_virtual_executable(std::uint32_t address, std::span<std::uint8_t> output,
                                 VirtualAccessFault* fault = nullptr) const;
    bool write_virtual(std::uint32_t address, std::span<const std::uint8_t> input);
    bool write_virtual_checked(std::uint32_t address, std::span<const std::uint8_t> input,
                               VirtualAccessFault* fault);
    bool is_readable(std::uint32_t address, std::size_t size = 1) const;
    bool is_writable(std::uint32_t address, std::size_t size = 1) const;
    bool is_executable(std::uint32_t address) const;
    bool is_mapped(std::uint32_t address, std::size_t size = 1) const;
    void clear();
    std::size_t region_count() const noexcept { return regions_.size(); }
    std::uint64_t mapped_bytes() const noexcept { return mapped_bytes_; }
    std::uint64_t max_mapped_bytes() const noexcept { return max_mapped_bytes_; }
private:
    const Region* find_region(std::uint32_t address, std::size_t size) const;
    Region* find_region(std::uint32_t address, std::size_t size);
    struct TlbEntry {
        std::uint32_t virtual_base{};
        std::uint32_t physical_base{};
        std::uint8_t permissions{};
        bool valid{};
    };
    static constexpr std::size_t kTlbEntries = 64;
    void invalidate_tlb() const noexcept;
    const PageMapping* find_page_mapping(std::uint32_t virtual_address) const;
    bool translate(std::uint32_t virtual_address, std::uint32_t& physical_address,
                   std::uint8_t& permissions) const;
    // Declared before regions_ so regions are destroyed before their budget is released.
    std::vector<HostMemoryReservation> host_reservations_;
    std::vector<Region> regions_;
    std::vector<PageMapping> page_mappings_;
    mutable std::array<TlbEntry, kTlbEntries> tlb_{};
    mutable std::uint64_t tlb_hits_{};
    mutable std::uint64_t tlb_misses_{};
    std::uint64_t max_mapped_bytes_{};
    std::uint64_t mapped_bytes_{};
};
}
