#include "rpx_inspector.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <limits>
#include <utility>

namespace blueend::loader {
namespace {
constexpr std::uint32_t kElfHeaderSize = 52;
constexpr std::uint32_t kSectionHeaderSize = 40;
constexpr std::uint32_t kShtStrtab = 3;
constexpr std::uint32_t kShtNobits = 8;
constexpr std::uint32_t kShtSymtab = 2;
constexpr std::uint32_t kShtRela = 4;
constexpr std::uint32_t kShtRel = 9;
constexpr std::uint32_t kShfAlloc = 0x2;
constexpr std::uint32_t kShfExecInstr = 0x4;
std::uint16_t be16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(p[0]) << 8) | p[1]);
}
std::uint32_t be32(const std::uint8_t* p) {
    return (static_cast<std::uint32_t>(p[0]) << 24) |
           (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) |
            static_cast<std::uint32_t>(p[3]);
}
bool range_ok(std::uint64_t offset, std::uint64_t size, std::uint64_t file_size) {
    return offset <= file_size && size <= file_size - offset;
}
bool is_power_of_two(std::uint32_t value) {
    return value <= 1 || (value & (value - 1)) == 0;
}
RpxResult fail(const char* message) { RpxResult r; r.error = message; return r; }
RpxLoadPlan plan_fail(const char* message) { RpxLoadPlan r; r.error = message; return r; }
}
RpxResult inspect_rpx(const std::filesystem::path& file) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(file, ec);
    if (ec || size < kElfHeaderSize) return fail("File is missing, unreadable, or shorter than an ELF32 header.");
    std::ifstream in(file, std::ios::binary);
    if (!in) return fail("Could not open RPX file.");
    std::array<std::uint8_t, kElfHeaderSize> header{};
    in.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size()));
    if (!in) return fail("Could not read ELF32 header.");
    if (header[0] != 0x7f || header[1] != 'E' || header[2] != 'L' || header[3] != 'F')
        return fail("Invalid ELF magic.");
    if (header[4] != 1) return fail("RPX must use ELF32 class.");
    if (header[5] != 2) return fail("RPX must use big-endian byte order.");
    if (header[6] != 1 || be32(header.data() + 20) != 1)
        return fail("Unsupported ELF version.");
    if (be16(header.data() + 16) != 0xFE01)
        return fail("ELF type is not the Cafe OS RPX executable type (0xFE01).");
    if (be16(header.data() + 18) != 20)
        return fail("ELF machine is not PowerPC.");
    if (be16(header.data() + 40) != kElfHeaderSize)
        return fail("Unexpected ELF32 header size.");
    const auto phoff = be32(header.data() + 28);
    const auto phentsize = be16(header.data() + 42);
    const auto phnum = be16(header.data() + 44);
    if (phoff != 0 || phnum != 0 || phentsize != 0)
        return fail("RPX uses section headers; program headers are not expected.");
    const auto shoff = be32(header.data() + 32);
    const auto shentsize = be16(header.data() + 46);
    const auto shnum = be16(header.data() + 48);
    const auto shstrndx = be16(header.data() + 50);
    if (shnum == 0 || shentsize != kSectionHeaderSize || shstrndx >= shnum)
        return fail("Invalid or unsupported section-header table.");
    const std::uint64_t table_size = static_cast<std::uint64_t>(shnum) * shentsize;
    if (!range_ok(shoff, table_size, size)) return fail("Section-header table exceeds file bounds.");
    std::vector<std::uint8_t> sections(static_cast<std::size_t>(table_size));
    in.seekg(static_cast<std::streamoff>(shoff), std::ios::beg);
    in.read(reinterpret_cast<char*>(sections.data()), static_cast<std::streamsize>(sections.size()));
    if (!in) return fail("Could not read section-header table.");
    const auto* names_header = sections.data() + static_cast<std::size_t>(shstrndx) * shentsize;
    const auto names_offset = be32(names_header + 16);
    const auto names_size = be32(names_header + 20);
    const auto names_type = be32(names_header + 4);
    constexpr std::uint32_t kMaxSectionNameTable = 16u * 1024u * 1024u;
    if (names_type != kShtStrtab || !range_ok(names_offset, names_size, size) ||
        names_size == 0 || names_size > kMaxSectionNameTable)
        return fail("Invalid or oversized section-name string table.");
    std::vector<char> names(names_size);
    in.seekg(static_cast<std::streamoff>(names_offset), std::ios::beg);
    in.read(names.data(), static_cast<std::streamsize>(names.size()));
    if (!in) return fail("Could not read section-name string table.");
    if (names.front() != static_cast<char>(0) || names.back() != static_cast<char>(0))
        return fail("Section-name string table must begin and end with null bytes.");
    RpxInfo info;
    info.entry_point = be32(header.data() + 24);
    info.section_count = shnum;
    info.sections.reserve(shnum);
    for (std::uint16_t i = 0; i < shnum; ++i) {
        const auto* section = sections.data() + static_cast<std::size_t>(i) * shentsize;
        const auto name_offset = be32(section);
        const auto type = be32(section + 4);
        const auto flags = be32(section + 8);
        const auto address = be32(section + 12);
        const auto offset = be32(section + 16);
        const auto section_size = be32(section + 20);
        const auto alignment = be32(section + 32);
        if (name_offset >= names.size()) return fail("Section name offset is outside the string table.");
        if (type != kShtNobits && !range_ok(offset, section_size, size))
            return fail("A section exceeds file bounds.");
        const auto begin = names.begin() + name_offset;
        const auto end = std::find(begin, names.end(), '\0');
        if (end == names.end()) return fail("Section name is not null-terminated.");
        const auto name = std::string(begin, end);
        info.section_names.push_back(name);
        info.sections.push_back({name, type, flags, address, offset, section_size, alignment,
                                 be32(section + 24), be32(section + 28), be32(section + 36)});
    }
    RpxResult result;
    result.valid = true;
    result.info = std::move(info);
    return result;
}
RplResult inspect_rpl(const std::filesystem::path& file) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(file, ec);
    auto fail_rpl = [](const char* message) {
        RplResult result;
        result.error = message;
        return result;
    };
    if (ec || size < kElfHeaderSize)
        return fail_rpl("RPL file is missing, unreadable, or shorter than an ELF32 header.");
    std::ifstream in(file, std::ios::binary);
    if (!in) return fail_rpl("Could not open RPL file.");
    std::array<std::uint8_t, kElfHeaderSize> header{};
    in.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size()));
    if (!in) return fail_rpl("Could not read RPL ELF32 header.");
    if (header[0] != 0x7f || header[1] != 'E' || header[2] != 'L' || header[3] != 'F')
        return fail_rpl("Invalid RPL ELF magic.");
    if (header[4] != 1 || header[5] != 2 || header[6] != 1 ||
        be32(header.data() + 20) != 1)
        return fail_rpl("RPL must be ELF32, big-endian, and version 1.");
    if (be16(header.data() + 16) != 1)
        return fail_rpl("RPL must be an ELF relocatable object (ET_REL).");
    if (be16(header.data() + 18) != 20)
        return fail_rpl("RPL machine is not PowerPC.");
    if (be16(header.data() + 40) != kElfHeaderSize)
        return fail_rpl("Unexpected RPL ELF32 header size.");
    const auto phoff = be32(header.data() + 28);
    const auto phentsize = be16(header.data() + 42);
    const auto phnum = be16(header.data() + 44);
    if (phoff != 0 || phentsize != 0 || phnum != 0)
        return fail_rpl("RPL relocatable modules must not contain program headers.");
    const auto shoff = be32(header.data() + 32);
    const auto shentsize = be16(header.data() + 46);
    const auto shnum = be16(header.data() + 48);
    const auto shstrndx = be16(header.data() + 50);
    if (shnum == 0 || shentsize != kSectionHeaderSize || shstrndx >= shnum)
        return fail_rpl("Invalid or unsupported RPL section-header table.");
    const std::uint64_t table_size = static_cast<std::uint64_t>(shnum) * shentsize;
    if (!range_ok(shoff, table_size, size))
        return fail_rpl("RPL section-header table exceeds file bounds.");
    std::vector<std::uint8_t> sections(static_cast<std::size_t>(table_size));
    in.seekg(static_cast<std::streamoff>(shoff), std::ios::beg);
    in.read(reinterpret_cast<char*>(sections.data()), static_cast<std::streamsize>(sections.size()));
    if (!in) return fail_rpl("Could not read RPL section-header table.");
    const auto* names_header = sections.data() + static_cast<std::size_t>(shstrndx) * shentsize;
    const auto names_offset = be32(names_header + 16);
    const auto names_size = be32(names_header + 20);
    if (be32(names_header + 4) != kShtStrtab ||
        !range_ok(names_offset, names_size, size) || names_size == 0 ||
        names_size > 16u * 1024u * 1024u)
        return fail_rpl("Invalid or oversized RPL section-name string table.");
    std::vector<char> names(names_size);
    in.seekg(static_cast<std::streamoff>(names_offset), std::ios::beg);
    in.read(names.data(), static_cast<std::streamsize>(names.size()));
    if (!in) return fail_rpl("Could not read RPL section-name string table.");
    if (names.front() != '\0' || names.back() != '\0')
        return fail_rpl("RPL section-name string table must begin and end with null bytes.");
    RplResult result;
    result.info.section_count = shnum;
    result.info.sections.reserve(shnum);
    result.info.section_names.reserve(shnum);
    for (std::uint16_t i = 0; i < shnum; ++i) {
        const auto* section = sections.data() + static_cast<std::size_t>(i) * shentsize;
        const auto name_offset = be32(section);
        const auto type = be32(section + 4);
        const auto flags = be32(section + 8);
        const auto address = be32(section + 12);
        const auto offset = be32(section + 16);
        const auto section_size = be32(section + 20);
        const auto alignment = be32(section + 32);
        if (name_offset >= names.size())
            return fail_rpl("RPL section name offset is outside the string table.");
        if (type != kShtNobits && !range_ok(offset, section_size, size))
            return fail_rpl("An RPL section exceeds file bounds.");
        if (alignment > 1 && !is_power_of_two(alignment))
            return fail_rpl("An RPL section has invalid alignment.");
        const auto begin = names.begin() + name_offset;
        const auto end = std::find(begin, names.end(), '\0');
        if (end == names.end()) return fail_rpl("RPL section name is not null-terminated.");
        std::string name(begin, end);
        result.info.section_names.push_back(name);
        result.info.sections.push_back({std::move(name), type, flags, address, offset, section_size, alignment,
                                        be32(section + 24), be32(section + 28), be32(section + 36)});
    }
    // Decode ELF32 symbol tables and relocation records without applying them.
    std::vector<std::vector<RplSymbol>> symbols_by_section(shnum);
    for (std::uint16_t i = 0; i < shnum; ++i) {
        const auto& section = result.info.sections[i];
        if (section.type != kShtSymtab && section.type != 11u) continue; // SYMTAB / DYNSYM
        if (section.entry_size != 16u || section.size % 16u != 0 ||
            section.link >= shnum || result.info.sections[section.link].type != kShtStrtab)
            return fail_rpl("Invalid RPL symbol-table entry size or linked string table.");
        const auto& strings_section = result.info.sections[section.link];
        if (strings_section.size == 0 || strings_section.size > 16u * 1024u * 1024u)
            return fail_rpl("Invalid or oversized RPL symbol-name string table.");
        std::vector<char> strings(strings_section.size);
        in.clear();
        in.seekg(static_cast<std::streamoff>(strings_section.file_offset), std::ios::beg);
        in.read(strings.data(), static_cast<std::streamsize>(strings.size()));
        if (!in || strings.front() != '\0' || strings.back() != '\0')
            return fail_rpl("Could not validate RPL symbol-name string table.");
        const auto count = section.size / 16u;
        auto& table = symbols_by_section[i];
        table.reserve(count);
        for (std::uint32_t n = 0; n < count; ++n) {
            std::array<std::uint8_t, 16> raw{};
            in.clear();
            in.seekg(static_cast<std::streamoff>(section.file_offset + n * 16u), std::ios::beg);
            in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
            if (!in) return fail_rpl("Could not read complete RPL symbol table.");
            const auto name_offset = be32(raw.data());
            if (name_offset >= strings.size())
                return fail_rpl("RPL symbol name offset is outside its string table.");
            const auto begin = strings.begin() + name_offset;
            const auto end = std::find(begin, strings.end(), '\0');
            if (end == strings.end()) return fail_rpl("RPL symbol name is not null-terminated.");
            RplSymbol symbol;
            symbol.table_section = i;
            symbol.index = n;
            symbol.name_offset = name_offset;
            symbol.value = be32(raw.data() + 4);
            symbol.size = be32(raw.data() + 8);
            symbol.info = raw[12];
            symbol.other = raw[13];
            symbol.section_index = be16(raw.data() + 14);
            symbol.name.assign(begin, end);
            table.push_back(symbol);
            result.info.symbols.push_back(std::move(symbol));
        }
    }
    for (std::uint16_t i = 0; i < shnum; ++i) {
        const auto& section = result.info.sections[i];
        if (section.type != kShtRel && section.type != kShtRela) continue;
        const std::uint32_t expected_entry_size = section.type == kShtRel ? 8u : 12u;
        if (section.entry_size != expected_entry_size ||
            section.size % expected_entry_size != 0 ||
            section.link >= shnum || section.info >= shnum ||
            (result.info.sections[section.link].type != kShtSymtab &&
             result.info.sections[section.link].type != 11u))
            return fail_rpl("Invalid RPL relocation section links or entry size.");
        const auto& symbol_table = symbols_by_section[section.link];
        const auto count = section.size / expected_entry_size;
        for (std::uint32_t n = 0; n < count; ++n) {
            std::array<std::uint8_t, 12> raw{};
            in.clear();
            in.seekg(static_cast<std::streamoff>(section.file_offset + n * expected_entry_size), std::ios::beg);
            in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(expected_entry_size));
            if (!in) return fail_rpl("Could not read complete RPL relocation table.");
            const auto info = be32(raw.data() + 4);
            const auto symbol_index = info >> 8;
            if (symbol_index >= symbol_table.size())
                return fail_rpl("RPL relocation references a symbol outside its symbol table.");
            RplRelocation relocation;
            relocation.section_index = i;
            relocation.target_section = static_cast<std::uint16_t>(section.info);
            relocation.offset = be32(raw.data());
            relocation.symbol_index = symbol_index;
            relocation.type = static_cast<std::uint8_t>(info & 0xFFu);
            relocation.has_addend = section.type == kShtRela;
            if (relocation.has_addend)
                relocation.addend = static_cast<std::int32_t>(be32(raw.data() + 8));
            result.info.relocations.push_back(relocation);
        }
    }
    result.valid = true;
    return result;
}
RpxLoadPlan build_rpx_load_plan(const std::filesystem::path& file, std::uint64_t max_memory_bytes) {
    const auto inspected = inspect_rpx(file);
    if (!inspected.valid) return plan_fail(inspected.error.c_str());
    RpxLoadPlan plan;
    plan.entry_point = inspected.info.entry_point;
    bool entry_is_executable = false;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> load_ranges;
    for (std::size_t i = 0; i < inspected.info.sections.size(); ++i) {
        const auto& section = inspected.info.sections[i];
        if ((section.flags & kShfAlloc) == 0 || section.size == 0) continue;
        if (!is_power_of_two(section.alignment))
            return plan_fail("An allocatable section has a non-power-of-two alignment.");
        if (section.alignment > 1 && section.address % section.alignment != 0)
            return plan_fail("An allocatable section address violates its alignment.");
        const std::uint64_t end = static_cast<std::uint64_t>(section.address) + section.size;
        if (end > 0x100000000ull)
            return plan_fail("An allocatable section exceeds the 32-bit address space.");
        const bool no_bits = section.type == kShtNobits;
        if (!no_bits && section.file_offset > std::numeric_limits<std::uint32_t>::max())
            return plan_fail("Section file offset is not representable.");
        if (plan.total_memory_size > max_memory_bytes ||
            section.size > max_memory_bytes - plan.total_memory_size)
            return plan_fail("RPX allocatable sections exceed the configured memory budget.");
        plan.total_memory_size += section.size;
        if ((section.flags & kShfExecInstr) != 0 &&
            plan.entry_point >= section.address && plan.entry_point < end)
            entry_is_executable = true;
        plan.segments.push_back({
            static_cast<std::uint16_t>(i), section.name, section.address,
            section.file_offset, no_bits ? 0u : section.size, section.size,
            section.flags, section.alignment, no_bits
        });
        load_ranges.emplace_back(section.address, end);
    }
    std::sort(load_ranges.begin(), load_ranges.end());
    for (std::size_t i = 1; i < load_ranges.size(); ++i) {
        if (load_ranges[i].first < load_ranges[i - 1].second)
            return plan_fail("Allocatable RPX sections overlap in guest memory.");
    }
    if (plan.segments.empty()) return plan_fail("RPX contains no non-empty allocatable sections.");
    if (!entry_is_executable)
        return plan_fail("RPX entry point is not inside an allocatable executable section.");
    plan.valid = true;
    return plan;
}
RpxImage load_rpx_segments(const std::filesystem::path& file, std::uint64_t max_memory_bytes) {
    const auto plan = build_rpx_load_plan(file, max_memory_bytes);
    if (!plan.valid) {
        RpxImage failed;
        failed.error = plan.error;
        return failed;
    }
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        RpxImage failed;
        failed.error = "Could not reopen RPX file for segment loading.";
        return failed;
    }
    std::error_code ec;
    const auto file_size = std::filesystem::file_size(file, ec);
    if (ec) {
        RpxImage failed;
        failed.error = "Could not determine RPX file size during segment loading.";
        return failed;
    }
    RpxImage image;
    image.entry_point = plan.entry_point;
    image.total_memory_size = plan.total_memory_size;
    image.segments.reserve(plan.segments.size());
    for (const auto& segment : plan.segments) {
        if (segment.file_size > segment.memory_size ||
            !range_ok(segment.file_offset, segment.file_size, file_size)) {
            RpxImage failed;
            failed.error = "Segment file range is invalid during loading.";
            return failed;
        }
        RpxLoadedSegment loaded;
        loaded.section_index = segment.section_index;
        loaded.name = segment.name;
        loaded.load_address = segment.load_address;
        loaded.flags = segment.flags;
        loaded.alignment = segment.alignment;
        loaded.bytes.assign(segment.memory_size, 0);
        if (segment.file_size != 0) {
            in.clear();
            in.seekg(static_cast<std::streamoff>(segment.file_offset), std::ios::beg);
            in.read(reinterpret_cast<char*>(loaded.bytes.data()),
                    static_cast<std::streamsize>(segment.file_size));
            if (!in || static_cast<std::uint32_t>(in.gcount()) != segment.file_size) {
                RpxImage failed;
                failed.error = "Could not read complete RPX section payload.";
                return failed;
            }
        }
        image.segments.push_back(std::move(loaded));
    }
    image.valid = true;
    return image;
}
BudgetedRpxImage load_rpx_segments(
    const std::filesystem::path& file,
    blueend::memory::HostMemoryBudget& host_budget,
    std::uint64_t max_memory_bytes) {
    BudgetedRpxImage result;
    const auto plan = build_rpx_load_plan(file, max_memory_bytes);
    if (!plan.valid) {
        result.image.error = plan.error;
        return result;
    }

    // Reserve before allocating any segment payloads. The reservation remains
    // owned by the returned object for as long as its RPX buffers are retained.
    result.reservation = blueend::memory::HostMemoryReservation(
        host_budget, plan.total_memory_size);
    if (!result.reservation.valid()) {
        result.image.error = "RPX image exceeds the available host-memory budget.";
        return result;
    }

    result.image = load_rpx_segments(file, max_memory_bytes);
    if (!result.image.valid) result.reservation.reset();
    return result;
}

}
