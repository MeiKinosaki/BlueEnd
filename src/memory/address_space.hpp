#pragma once
#include "loader/rpx_inspector.hpp"
#include <cstdint>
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
    bool map_image(const loader::RpxImage& image, std::string* error = nullptr);
    bool read(std::uint32_t address, std::span<std::uint8_t> output) const;
    bool write(std::uint32_t address, std::span<const std::uint8_t> input);
    bool is_readable(std::uint32_t address, std::size_t size = 1) const;
    bool is_writable(std::uint32_t address, std::size_t size = 1) const;
    bool is_executable(std::uint32_t address) const;
    bool is_mapped(std::uint32_t address, std::size_t size = 1) const;
    void clear();
    std::size_t region_count() const noexcept { return regions_.size(); }
private:
    const Region* find_region(std::uint32_t address, std::size_t size) const;
    Region* find_region(std::uint32_t address, std::size_t size);
    std::vector<Region> regions_;
};
}
