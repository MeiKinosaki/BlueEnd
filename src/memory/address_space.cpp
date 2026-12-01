#include "address_space.hpp"
#include <algorithm>
#include <limits>
#include <utility>

namespace blueend::memory {
namespace {
constexpr std::uint32_t kShfWrite = 0x1;
constexpr std::uint32_t kShfExec = 0x4;
bool range_end(std::uint32_t base, std::size_t size, std::uint64_t& end) {
    end = static_cast<std::uint64_t>(base) + size;
    return end <= 0x100000000ull;
}
}
const Region* AddressSpace::find_region(std::uint32_t address, std::size_t size) const {
    std::uint64_t end{};
    if (!range_end(address, size, end)) return nullptr;
    for (const auto& region : regions_) {
        const std::uint64_t region_end = static_cast<std::uint64_t>(region.base) + region.bytes.size();
        if (address >= region.base && end <= region_end) return &region;
    }
    return nullptr;
}
Region* AddressSpace::find_region(std::uint32_t address, std::size_t size) {
    return const_cast<Region*>(static_cast<const AddressSpace*>(this)->find_region(address, size));
}
bool AddressSpace::map_image(const loader::RpxImage& image, std::string* error) {
    auto fail = [&](const char* message) { if (error) *error = message; return false; };
    if (!image.valid) return fail("Cannot map an invalid RPX image.");
    std::vector<Region> pending;
    pending.reserve(image.segments.size());
    for (const auto& segment : image.segments) {
        if (segment.bytes.empty()) continue;
        std::uint64_t end{};
        if (!range_end(segment.load_address, segment.bytes.size(), end))
            return fail("Segment exceeds the 32-bit guest address space.");
        pending.push_back({segment.load_address, segment.flags, segment.bytes});
    }
    std::sort(pending.begin(), pending.end(), [](const Region& a, const Region& b) { return a.base < b.base; });
    for (std::size_t i = 1; i < pending.size(); ++i) {
        const auto previous_end = static_cast<std::uint64_t>(pending[i - 1].base) + pending[i - 1].bytes.size();
        if (previous_end > pending[i].base) return fail("RPX segments overlap.");
    }
    for (const auto& candidate : pending) {
        const auto candidate_end = static_cast<std::uint64_t>(candidate.base) + candidate.bytes.size();
        for (const auto& existing : regions_) {
            const auto existing_end = static_cast<std::uint64_t>(existing.base) + existing.bytes.size();
            if (candidate.base < existing_end && existing.base < candidate_end)
                return fail("Guest memory mapping conflicts with an existing region.");
        }
    }
    regions_.insert(regions_.end(), std::make_move_iterator(pending.begin()), std::make_move_iterator(pending.end()));
    std::sort(regions_.begin(), regions_.end(), [](const Region& a, const Region& b) { return a.base < b.base; });
    if (error) error->clear();
    return true;
}
bool AddressSpace::read(std::uint32_t address, std::span<std::uint8_t> output) const {
    const auto* region = find_region(address, output.size());
    if (!region) return false;
    const auto offset = static_cast<std::size_t>(address - region->base);
    std::copy_n(region->bytes.begin() + static_cast<std::ptrdiff_t>(offset), output.size(), output.begin());
    return true;
}
bool AddressSpace::write(std::uint32_t address, std::span<const std::uint8_t> input) {
    auto* region = find_region(address, input.size());
    if (!region || (region->flags & kShfWrite) == 0) return false;
    const auto offset = static_cast<std::size_t>(address - region->base);
    std::copy(input.begin(), input.end(), region->bytes.begin() + static_cast<std::ptrdiff_t>(offset));
    return true;
}
bool AddressSpace::is_executable(std::uint32_t address) const {
    const auto* region = find_region(address, 1);
    return region && (region->flags & kShfExec) != 0;
}
bool AddressSpace::is_mapped(std::uint32_t address, std::size_t size) const {
    return find_region(address, size) != nullptr;
}
void AddressSpace::clear() { regions_.clear(); }
}
