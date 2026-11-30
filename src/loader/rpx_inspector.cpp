#include "rpx_inspector.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <utility>

namespace blueend::loader {
namespace {
constexpr std::uint32_t kElfHeaderSize = 52;
constexpr std::uint32_t kSectionHeaderSize = 40;
constexpr std::uint32_t kShtStrtab = 3;
constexpr std::uint32_t kShtNobits = 8;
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
RpxResult fail(const char* message) { RpxResult r; r.error = message; return r; }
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
    for (std::uint16_t i = 0; i < shnum; ++i) {
        const auto* section = sections.data() + static_cast<std::size_t>(i) * shentsize;
        const auto name_offset = be32(section);
        const auto type = be32(section + 4);
        const auto offset = be32(section + 16);
        const auto section_size = be32(section + 20);
        if (name_offset >= names.size()) return fail("Section name offset is outside the string table.");
        if (type != kShtNobits && !range_ok(offset, section_size, size))
            return fail("A section exceeds file bounds.");
        const auto begin = names.begin() + name_offset;
        const auto end = std::find(begin, names.end(), '\0');
        if (end == names.end()) return fail("Section name is not null-terminated.");
        info.section_names.emplace_back(begin, end);
    }
    RpxResult result;
    result.valid = true;
    result.info = std::move(info);
    return result;
}
}
