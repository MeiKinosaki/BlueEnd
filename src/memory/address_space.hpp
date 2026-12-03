#pragma once
#include "loader/rpx_inspector.hpp"
#include <cstdint>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace blueend::memory {
struct Region {
    std::uint32_t base{};
    std::uint32_t flags{};
    std::vector<std::uint8_t> bytes;
};
class AddressSpace {
public:
    explicit AddressSpace(std::uint64_t max_mapped_bytes = 512ull * 1024ull * 1024ull) noexcept
        : max_mapped_bytes_(max_mapped_bytes) {}
    bool map_image(const loader::RpxImage& image, std::string* error = nullptr);
    bool map_image(loader::RpxImage&& image, std::string* error = nullptr);
    bool read(std::uint32_t address, std::span<std::uint8_t> output) const;
    bool write(std::uint32_t address, std::span<const std::uint8_t> input);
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
    std::vector<Region> regions_;
    std::uint64_t max_mapped_bytes_{};
    std::uint64_t mapped_bytes_{};
};
}
