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
    const auto it = std::upper_bound(regions_.begin(), regions_.end(), address,
        [](std::uint32_t value, const Region& region) { return value < region.base; });
    if (it == regions_.begin()) return nullptr;
    const auto& region = *std::prev(it);
    const auto region_end = static_cast<std::uint64_t>(region.base) + region.bytes.size();
    return address >= region.base && end <= region_end ? &region : nullptr;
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


bool AddressSpace::map_image(loader::BudgetedRpxImage&& image, std::string* error) {
    auto fail = [&](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (!image.valid())
        return fail("Cannot map an invalid or unreserved RPX image.");

    try {
        // Allocate reservation bookkeeping before moving any guest payload.
        host_reservations_.reserve(host_reservations_.size() + 1);
        if (!map_image(std::move(image.image), error)) return false;
        host_reservations_.push_back(std::move(image.reservation));
        if (error) error->clear();
        return true;
    } catch (const std::bad_alloc&) {
        return fail("Insufficient host memory while retaining RPX budget ownership.");
    } catch (const std::length_error&) {
        return fail("RPX reservation table exceeds the host container size limit.");
    }
}

const AddressSpace::PageMapping* AddressSpace::find_page_mapping(
    std::uint32_t virtual_address) const {
    const auto page_base = virtual_address & ~(kGuestPageSize - 1u);
    const auto it = std::lower_bound(page_mappings_.begin(), page_mappings_.end(), page_base,
        [](const PageMapping& mapping, std::uint32_t value) {
            return mapping.virtual_base < value;
        });
    return it != page_mappings_.end() && it->virtual_base == page_base ? &*it : nullptr;
}

void AddressSpace::invalidate_tlb() const noexcept {
    for (auto& entry : tlb_) entry.valid = false;
}

bool AddressSpace::translate(std::uint32_t virtual_address,
                             std::uint32_t& physical_address,
                             std::uint8_t& permissions) const {
    const auto page_base = virtual_address & ~(kGuestPageSize - 1u);
    const auto offset = virtual_address & (kGuestPageSize - 1u);
    const auto slot = static_cast<std::size_t>((page_base / kGuestPageSize) % kTlbEntries);
    auto& cached = tlb_[slot];
    if (cached.valid && cached.virtual_base == page_base) {
        ++tlb_hits_;
        physical_address = cached.physical_base + offset;
        permissions = cached.permissions;
        return true;
    }

    ++tlb_misses_;
    const auto* mapping = find_page_mapping(virtual_address);
    if (!mapping) return false;
    cached.virtual_base = mapping->virtual_base;
    cached.physical_base = mapping->physical_base;
    cached.permissions = mapping->permissions;
    cached.valid = true;
    const auto translated = static_cast<std::uint64_t>(mapping->physical_base) + offset;
    if (translated > 0xFFFFFFFFull) {
        cached.valid = false;
        return false;
    }
    physical_address = static_cast<std::uint32_t>(translated);
    permissions = mapping->permissions;
    return true;
}

bool AddressSpace::map_virtual_page(std::uint32_t virtual_base,
                                    std::uint32_t physical_base,
                                    std::uint8_t permissions,
                                    std::string* error) {
    auto fail = [&](const char* message) {
        if (error) *error = message;
        return false;
    };
    constexpr std::uint8_t allowed = PageRead | PageWrite | PageExecute;
    if ((virtual_base & (kGuestPageSize - 1u)) != 0 ||
        (physical_base & (kGuestPageSize - 1u)) != 0)
        return fail("Virtual and physical page addresses must be 4 KiB aligned.");
    if (permissions == 0 || (permissions & ~allowed) != 0)
        return fail("Invalid virtual page permissions.");
    if (!is_mapped(physical_base, kGuestPageSize))
        return fail("Physical page is not fully backed by guest memory.");
    const auto it = std::lower_bound(page_mappings_.begin(), page_mappings_.end(), virtual_base,
        [](const PageMapping& mapping, std::uint32_t value) {
            return mapping.virtual_base < value;
        });
    if (it != page_mappings_.end() && it->virtual_base == virtual_base)
        return fail("Virtual page is already mapped.");
    try {
        page_mappings_.insert(it, PageMapping{virtual_base, physical_base, permissions});
    } catch (const std::bad_alloc&) {
        return fail("Insufficient host memory while creating virtual page mapping.");
    } catch (const std::length_error&) {
        return fail("Virtual page table exceeds the host container size limit.");
    }
    invalidate_tlb();
    if (error) error->clear();
    return true;
}

bool AddressSpace::unmap_virtual_page(std::uint32_t virtual_base) noexcept {
    if ((virtual_base & (kGuestPageSize - 1u)) != 0) return false;
    const auto it = std::lower_bound(page_mappings_.begin(), page_mappings_.end(), virtual_base,
        [](const PageMapping& mapping, std::uint32_t value) {
            return mapping.virtual_base < value;
        });
    if (it == page_mappings_.end() || it->virtual_base != virtual_base) return false;
    page_mappings_.erase(it);
    invalidate_tlb();
    return true;
}

bool AddressSpace::read_virtual(std::uint32_t address,
                                std::span<std::uint8_t> output) const {
    return read_virtual_checked(address, output, nullptr);
}

bool AddressSpace::read_virtual_checked(
    std::uint32_t address, std::span<std::uint8_t> output,
    VirtualAccessFault* fault) const {
    auto fail = [&](VirtualAccessFault reason) {
        if (fault) *fault = reason;
        return false;
    };
    std::uint64_t end{};
    if (!range_end(address, output.size(), end))
        return fail(VirtualAccessFault::AddressOverflow);

    std::uint64_t cursor = address;
    std::size_t copied = 0;
    while (copied < output.size()) {
        std::uint32_t physical{};
        std::uint8_t permissions{};
        if (!translate(static_cast<std::uint32_t>(cursor), physical, permissions))
            return fail(VirtualAccessFault::UnmappedPage);
        if ((permissions & PageRead) == 0)
            return fail(VirtualAccessFault::PermissionDenied);
        const auto amount = std::min<std::size_t>(
            output.size() - copied,
            kGuestPageSize - (static_cast<std::uint32_t>(cursor) & (kGuestPageSize - 1u)));
        if (!is_mapped(physical, amount))
            return fail(VirtualAccessFault::UnbackedPhysicalPage);
        copied += amount;
        cursor += amount;
    }

    cursor = address;
    copied = 0;
    while (copied < output.size()) {
        std::uint32_t physical{};
        std::uint8_t permissions{};
        if (!translate(static_cast<std::uint32_t>(cursor), physical, permissions))
            return fail(VirtualAccessFault::UnmappedPage);
        const auto amount = std::min<std::size_t>(
            output.size() - copied,
            kGuestPageSize - (static_cast<std::uint32_t>(cursor) & (kGuestPageSize - 1u)));
        if (!read(physical, output.subspan(copied, amount)))
            return fail(VirtualAccessFault::UnbackedPhysicalPage);
        copied += amount;
        cursor += amount;
    }
    if (fault) *fault = VirtualAccessFault::None;
    return true;
}

bool AddressSpace::read_virtual_executable(
    std::uint32_t address, std::span<std::uint8_t> output,
    VirtualAccessFault* fault) const {
    auto fail = [&](VirtualAccessFault reason) {
        if (fault) *fault = reason;
        return false;
    };
    std::uint64_t end{};
    if (!range_end(address, output.size(), end))
        return fail(VirtualAccessFault::AddressOverflow);

    std::uint64_t cursor = address;
    std::size_t copied = 0;
    while (copied < output.size()) {
        std::uint32_t physical{};
        std::uint8_t permissions{};
        if (!translate(static_cast<std::uint32_t>(cursor), physical, permissions))
            return fail(VirtualAccessFault::UnmappedPage);
        if ((permissions & PageExecute) == 0)
            return fail(VirtualAccessFault::PermissionDenied);
        const auto amount = std::min<std::size_t>(
            output.size() - copied,
            kGuestPageSize - (static_cast<std::uint32_t>(cursor) & (kGuestPageSize - 1u)));
        if (!is_mapped(physical, amount) || !is_executable(physical))
            return fail(VirtualAccessFault::UnbackedPhysicalPage);
        copied += amount;
        cursor += amount;
    }

    cursor = address;
    copied = 0;
    while (copied < output.size()) {
        std::uint32_t physical{};
        std::uint8_t permissions{};
        if (!translate(static_cast<std::uint32_t>(cursor), physical, permissions))
            return fail(VirtualAccessFault::UnmappedPage);
        const auto amount = std::min<std::size_t>(
            output.size() - copied,
            kGuestPageSize - (static_cast<std::uint32_t>(cursor) & (kGuestPageSize - 1u)));
        if (!read(physical, output.subspan(copied, amount)))
            return fail(VirtualAccessFault::UnbackedPhysicalPage);
        copied += amount;
        cursor += amount;
    }
    if (fault) *fault = VirtualAccessFault::None;
    return true;
}

bool AddressSpace::write_virtual(std::uint32_t address,
                                 std::span<const std::uint8_t> input) {
    return write_virtual_checked(address, input, nullptr);
}

bool AddressSpace::write_virtual_checked(
    std::uint32_t address, std::span<const std::uint8_t> input,
    VirtualAccessFault* fault) {
    auto fail = [&](VirtualAccessFault reason) {
        if (fault) *fault = reason;
        return false;
    };
    std::uint64_t end{};
    if (!range_end(address, input.size(), end))
        return fail(VirtualAccessFault::AddressOverflow);

    std::uint64_t cursor = address;
    std::size_t copied = 0;
    while (copied < input.size()) {
        std::uint32_t physical{};
        std::uint8_t permissions{};
        if (!translate(static_cast<std::uint32_t>(cursor), physical, permissions))
            return fail(VirtualAccessFault::UnmappedPage);
        if ((permissions & PageWrite) == 0)
            return fail(VirtualAccessFault::PermissionDenied);
        const auto amount = std::min<std::size_t>(
            input.size() - copied,
            kGuestPageSize - (static_cast<std::uint32_t>(cursor) & (kGuestPageSize - 1u)));
        if (!is_mapped(physical, amount))
            return fail(VirtualAccessFault::UnbackedPhysicalPage);
        if (!is_writable(physical, amount))
            return fail(VirtualAccessFault::PermissionDenied);
        copied += amount;
        cursor += amount;
    }

    cursor = address;
    copied = 0;
    while (copied < input.size()) {
        std::uint32_t physical{};
        std::uint8_t permissions{};
        if (!translate(static_cast<std::uint32_t>(cursor), physical, permissions))
            return fail(VirtualAccessFault::UnmappedPage);
        const auto amount = std::min<std::size_t>(
            input.size() - copied,
            kGuestPageSize - (static_cast<std::uint32_t>(cursor) & (kGuestPageSize - 1u)));
        if (!write(physical, input.subspan(copied, amount)))
            return fail(VirtualAccessFault::UnbackedPhysicalPage);
        copied += amount;
        cursor += amount;
    }
    if (fault) *fault = VirtualAccessFault::None;
    return true;
}

bool AddressSpace::is_mapped(std::uint32_t address, std::size_t size) const {
    std::uint64_t end{};
    if (!range_end(address, size, end)) return false;
    if (size == 0) return true;

    std::uint64_t cursor = address;
    while (cursor < end) {
        const Region* current = find_region(static_cast<std::uint32_t>(cursor), 1);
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
        const Region* current = find_region(static_cast<std::uint32_t>(cursor), 1);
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
        const Region* current = find_region(static_cast<std::uint32_t>(cursor), 1);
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
        Region* current = find_region(static_cast<std::uint32_t>(cursor), 1);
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
    invalidate_tlb();
    page_mappings_.clear();
    regions_.clear();
    host_reservations_.clear();
    mapped_bytes_ = 0;
}
}
