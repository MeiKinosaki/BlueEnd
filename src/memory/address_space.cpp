#include "address_space.hpp"
#include <algorithm>
#include <iterator>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

namespace blueend::memory {
namespace {
constexpr std::uint32_t kShfWrite = 0x1;
constexpr std::uint32_t kShfExec = 0x4;

bool range_end(std::uint32_t base, std::size_t size, std::uint64_t& end) {
    if (size > 0x100000000ull) return false;
    end = static_cast<std::uint64_t>(base) + static_cast<std::uint64_t>(size);
    return end <= 0x100000000ull;
}
}

const Region* AddressSpace::find_region(std::uint32_t address, std::size_t size) const {
    std::uint64_t end{};
    if (!range_end(address, size, end)) return nullptr;
    for (const auto& region : regions_) {
        const auto region_end = static_cast<std::uint64_t>(region.base) + region.bytes.size();
        if (address >= region.base && end <= region_end) return &region;
    }
    return nullptr;
}

Region* AddressSpace::find_region(std::uint32_t address, std::size_t size) {
    return const_cast<Region*>(static_cast<const AddressSpace*>(this)->find_region(address, size));
}

bool AddressSpace::map_image(const loader::RpxImage& image, std::string* error) {
    auto fail = [&](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (!image.valid) return fail("Cannot map an invalid RPX image.");

    try {
        std::uint64_t requested_bytes = 0;
        for (const auto& segment : image.segments) {
            if (segment.bytes.empty()) continue;
            std::uint64_t end{};
            if (!range_end(segment.load_address, segment.bytes.size(), end))
                return fail("Segment exceeds the 32-bit guest address space.");
            if (segment.bytes.size() > max_mapped_bytes_ -
                    std::min(max_mapped_bytes_, requested_bytes))
                return fail("Image exceeds the configured guest memory budget.");
            requested_bytes += segment.bytes.size();
        }
        if (mapped_bytes_ > max_mapped_bytes_ ||
            requested_bytes > max_mapped_bytes_ - mapped_bytes_)
            return fail("Guest memory mapping exceeds the configured memory budget.");

        std::vector<Region> pending;
        pending.reserve(image.segments.size());
        for (const auto& segment : image.segments) {
            if (!segment.bytes.empty())
                pending.push_back({segment.load_address, segment.flags, segment.bytes});
        }
        std::sort(pending.begin(), pending.end(),
                  [](const Region& a, const Region& b) { return a.base < b.base; });
        for (std::size_t i = 1; i < pending.size(); ++i) {
            const auto previous_end =
                static_cast<std::uint64_t>(pending[i - 1].base) + pending[i - 1].bytes.size();
            if (previous_end > pending[i].base) return fail("RPX segments overlap.");
        }
        for (const auto& candidate : pending) {
            const auto candidate_end =
                static_cast<std::uint64_t>(candidate.base) + candidate.bytes.size();
            for (const auto& existing : regions_) {
                const auto existing_end =
                    static_cast<std::uint64_t>(existing.base) + existing.bytes.size();
                if (candidate.base < existing_end && existing.base < candidate_end)
                    return fail("Guest memory mapping conflicts with an existing region.");
            }
        }

        // Reserve before changing the live map: allocation failure leaves it intact.
        regions_.reserve(regions_.size() + pending.size());
        regions_.insert(regions_.end(), std::make_move_iterator(pending.begin()),
                        std::make_move_iterator(pending.end()));
        std::sort(regions_.begin(), regions_.end(),
                  [](const Region& a, const Region& b) { return a.base < b.base; });
        mapped_bytes_ += requested_bytes;
        if (error) error->clear();
        return true;
    } catch (const std::bad_alloc&) {
        return fail("Insufficient host memory while mapping RPX image.");
    } catch (const std::length_error&) {
        return fail("RPX mapping exceeds the host container size limit.");
    }
}

bool AddressSpace::map_image(loader::RpxImage&& image, std::string* error) {
    auto fail = [&](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (!image.valid) return fail("Cannot map an invalid RPX image.");

    try {
        std::vector<std::size_t> order;
        order.reserve(image.segments.size());
        std::uint64_t requested_bytes = 0;
        for (std::size_t i = 0; i < image.segments.size(); ++i) {
            const auto& segment = image.segments[i];
            if (segment.bytes.empty()) continue;
            std::uint64_t end{};
            if (!range_end(segment.load_address, segment.bytes.size(), end))
                return fail("Segment exceeds the 32-bit guest address space.");
            if (requested_bytes > max_mapped_bytes_ ||
                segment.bytes.size() > max_mapped_bytes_ - requested_bytes)
                return fail("Image exceeds the configured guest memory budget.");
            requested_bytes += segment.bytes.size();
            order.push_back(i);
        }
        if (mapped_bytes_ > max_mapped_bytes_ ||
            requested_bytes > max_mapped_bytes_ - mapped_bytes_)
            return fail("Guest memory mapping exceeds the configured memory budget.");

        std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            return image.segments[a].load_address < image.segments[b].load_address;
        });
        for (std::size_t i = 1; i < order.size(); ++i) {
            const auto& previous = image.segments[order[i - 1]];
            const auto& current = image.segments[order[i]];
            const auto previous_end = static_cast<std::uint64_t>(previous.load_address) +
                                      previous.bytes.size();
            if (previous_end > current.load_address) return fail("RPX segments overlap.");
        }
        for (const auto index : order) {
            const auto& segment = image.segments[index];
            const auto candidate_end = static_cast<std::uint64_t>(segment.load_address) +
                                       segment.bytes.size();
            for (const auto& existing : regions_) {
                const auto existing_end =
                    static_cast<std::uint64_t>(existing.base) + existing.bytes.size();
                if (segment.load_address < existing_end && existing.base < candidate_end)
                    return fail("Guest memory mapping conflicts with an existing region.");
            }
        }

        // Reserve all region-table capacity before moving payload ownership.
        regions_.reserve(regions_.size() + order.size());
        std::vector<Region> pending;
        pending.reserve(order.size());
        for (const auto index : order) {
            auto& segment = image.segments[index];
            pending.push_back({segment.load_address, segment.flags, std::move(segment.bytes)});
        }
        regions_.insert(regions_.end(), std::make_move_iterator(pending.begin()),
                        std::make_move_iterator(pending.end()));
        std::sort(regions_.begin(), regions_.end(),
                  [](const Region& a, const Region& b) { return a.base < b.base; });
        mapped_bytes_ += requested_bytes;
        if (error) error->clear();
        return true;
    } catch (const std::bad_alloc&) {
        return fail("Insufficient host memory while mapping RPX image.");
    } catch (const std::length_error&) {
        return fail("RPX mapping exceeds the host container size limit.");
    }
}

bool AddressSpace::is_mapped(std::uint32_t address, std::size_t size) const {
    std::uint64_t end{};
    if (!range_end(address, size, end)) return false;
    if (size == 0) return true;

    std::uint64_t cursor = address;
    while (cursor < end) {
        const Region* current = nullptr;
        for (const auto& region : regions_) {
            const auto region_end =
                static_cast<std::uint64_t>(region.base) + region.bytes.size();
            if (cursor >= region.base && cursor < region_end) {
                current = &region;
                break;
            }
        }
        if (!current) return false;
        cursor = std::min(end, static_cast<std::uint64_t>(current->base) +
                                  current->bytes.size());
    }
    return true;
}

bool AddressSpace::is_readable(std::uint32_t address, std::size_t size) const {
    // ELF loadable regions are readable by the guest unless a future MMU layer
    // applies a more restrictive page-level permission.
    return is_mapped(address, size);
}

bool AddressSpace::is_writable(std::uint32_t address, std::size_t size) const {
    std::uint64_t end{};
    if (!range_end(address, size, end)) return false;
    if (size == 0) return true;

    std::uint64_t cursor = address;
    while (cursor < end) {
        const Region* current = nullptr;
        for (const auto& region : regions_) {
            const auto region_end =
                static_cast<std::uint64_t>(region.base) + region.bytes.size();
            if (cursor >= region.base && cursor < region_end) {
                current = &region;
                break;
            }
        }
        if (!current || (current->flags & kShfWrite) == 0) return false;
        cursor = std::min(end, static_cast<std::uint64_t>(current->base) +
                                  current->bytes.size());
    }
    return true;
}

bool AddressSpace::read(std::uint32_t address, std::span<std::uint8_t> output) const {
    if (!is_readable(address, output.size())) return false;
    std::uint64_t cursor = address;
    std::size_t copied = 0;
    while (copied < output.size()) {
        const Region* current = nullptr;
        for (const auto& region : regions_) {
            const auto region_end =
                static_cast<std::uint64_t>(region.base) + region.bytes.size();
            if (cursor >= region.base && cursor < region_end) {
                current = &region;
                break;
            }
        }
        if (!current) return false;
        const auto offset = static_cast<std::size_t>(cursor - current->base);
        const auto amount = std::min(output.size() - copied, current->bytes.size() - offset);
        std::copy_n(current->bytes.begin() + static_cast<std::ptrdiff_t>(offset), amount,
                    output.begin() + static_cast<std::ptrdiff_t>(copied));
        copied += amount;
        cursor += amount;
    }
    return true;
}

bool AddressSpace::write(std::uint32_t address, std::span<const std::uint8_t> input) {
    // Validate the whole range first so a failed cross-region write is atomic.
    if (!is_writable(address, input.size())) return false;
    std::uint64_t cursor = address;
    std::size_t copied = 0;
    while (copied < input.size()) {
        Region* current = nullptr;
        for (auto& region : regions_) {
            const auto region_end =
                static_cast<std::uint64_t>(region.base) + region.bytes.size();
            if (cursor >= region.base && cursor < region_end) {
                current = &region;
                break;
            }
        }
        if (!current) return false;
        const auto offset = static_cast<std::size_t>(cursor - current->base);
        const auto amount = std::min(input.size() - copied, current->bytes.size() - offset);
        std::copy_n(input.begin() + static_cast<std::ptrdiff_t>(copied), amount,
                    current->bytes.begin() + static_cast<std::ptrdiff_t>(offset));
        copied += amount;
        cursor += amount;
    }
    return true;
}

bool AddressSpace::is_executable(std::uint32_t address) const {
    const auto* region = find_region(address, 1);
    return region && (region->flags & kShfExec) != 0;
}

void AddressSpace::clear() {
    regions_.clear();
    mapped_bytes_ = 0;
}
}
