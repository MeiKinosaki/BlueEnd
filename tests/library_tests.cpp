#ifdef NDEBUG
#undef NDEBUG
#endif
#include "library/game_library.hpp"
#include "loader/rpx_inspector.hpp"
#include "memory/address_space.hpp"
#include "memory/host_memory_budget.hpp"
#include "cpu/espresso_state.hpp"
#include "cpu/espresso_decoder.hpp"
#include "cpu/espresso_executor.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>
#include <iomanip>
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>
#include <utility>

namespace {
void put16(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint16_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value >> 8);
    bytes[offset + 1] = static_cast<std::uint8_t>(value);
}
void put32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value >> 24);
    bytes[offset + 1] = static_cast<std::uint8_t>(value >> 16);
    bytes[offset + 2] = static_cast<std::uint8_t>(value >> 8);
    bytes[offset + 3] = static_cast<std::uint8_t>(value);
}
std::vector<std::uint8_t> make_minimal_rpx() {
    constexpr std::size_t header = 52, shoff = 52, shsize = 40;
    constexpr std::size_t payload_offset = header + 4 * shsize;
    constexpr std::size_t names_offset = payload_offset + 4;
    const char names[] = "\0.text\0.bss\0.shstrtab\0";
    constexpr std::size_t names_size = sizeof(names) - 1;
    std::vector<std::uint8_t> bytes(names_offset + names_size, 0);
    bytes[0] = 0x7f; bytes[1] = 'E'; bytes[2] = 'L'; bytes[3] = 'F';
    bytes[4] = 1; bytes[5] = 2; bytes[6] = 1;
    put16(bytes, 16, 0xFE01); put16(bytes, 18, 20);
    put32(bytes, 20, 1); put32(bytes, 24, 0x1000);
    put32(bytes, 32, static_cast<std::uint32_t>(shoff));
    put16(bytes, 40, 52); put16(bytes, 46, 40);
    put16(bytes, 48, 4); put16(bytes, 50, 3);

    const auto text = shoff + shsize;
    put32(bytes, text, 1); put32(bytes, text + 4, 1);
    put32(bytes, text + 8, 6); put32(bytes, text + 12, 0x1000);
    put32(bytes, text + 16, static_cast<std::uint32_t>(payload_offset));
    put32(bytes, text + 20, 4); put32(bytes, text + 32, 4);

    const auto bss = shoff + 2 * shsize;
    put32(bytes, bss, 7); put32(bytes, bss + 4, 8);
    put32(bytes, bss + 8, 3); put32(bytes, bss + 12, 0x2000);
    put32(bytes, bss + 20, 16); put32(bytes, bss + 32, 16);

    const auto str = shoff + 3 * shsize;
    put32(bytes, str, 12); put32(bytes, str + 4, 3);
    put32(bytes, str + 16, static_cast<std::uint32_t>(names_offset));
    put32(bytes, str + 20, static_cast<std::uint32_t>(names_size));
    std::copy(std::begin(names), std::end(names), bytes.begin() + names_offset);
    return bytes;
}
void write_bytes(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
}


int main() {
    // Host-memory accounting is bounded, thread-safe and rejects underflow.
    blueend::memory::HostMemoryBudget host_budget(1024);
    assert(host_budget.limit_bytes() == 1024);
    assert(host_budget.try_reserve(700));
    assert(host_budget.used_bytes() == 700);
    assert(host_budget.available_bytes() == 324);
    assert(host_budget.peak_bytes() == 700);
    assert(!host_budget.try_reserve(325));
    assert(host_budget.used_bytes() == 700);
    assert(!host_budget.release(701));
    assert(host_budget.used_bytes() == 700);
    assert(host_budget.release(200));
    assert(host_budget.used_bytes() == 500);
    assert(host_budget.try_reserve(500));
    assert(host_budget.peak_bytes() == 1000);
    assert(host_budget.release(1000));
    assert(host_budget.used_bytes() == 0);
    assert(host_budget.try_reserve(0));
    assert(host_budget.release(0));

    // RAII reservations return host memory automatically and transfer ownership on move.
    {
        blueend::memory::HostMemoryReservation reservation(host_budget, 256);
        assert(reservation.valid() && reservation.size_bytes() == 256);
        assert(host_budget.used_bytes() == 256);
        blueend::memory::HostMemoryReservation moved(std::move(reservation));
        assert(moved.valid() && moved.size_bytes() == 256);
        assert(!reservation.valid());
        assert(host_budget.used_bytes() == 256);
        blueend::memory::HostMemoryReservation rejected(host_budget, 1025);
        assert(!rejected.valid());
    }
    assert(host_budget.used_bytes() == 0);

    // Signed and unsigned immediate comparisons update the selected CR field.
    blueend::cpu::EspressoState compare_state;
    compare_state.reset(0x2000);
    compare_state.gpr[3] = 0xFFFFFFFFu;
    // cmpi crf0,r3,1: -1 < 1, so CR0[LT] is set.
    assert(blueend::cpu::execute_compare_immediate(compare_state, 0x2C030001u));
    assert((compare_state.cr >> 28) == 0x8u);
    // cmpli crf0,r3,1: 0xFFFFFFFF > 1, so CR0[GT] is set.
    assert(blueend::cpu::execute_compare_immediate(compare_state, 0x28030001u));
    assert((compare_state.cr >> 28) == 0x4u);
    // Equal unsigned operands set CR0[EQ].
    compare_state.gpr[3] = 7u;
    assert(blueend::cpu::execute_compare_immediate(compare_state, 0x28030007u));
    assert((compare_state.cr >> 28) == 0x2u);

    // D-form carry arithmetic: addic, addic. and subfic.
    blueend::cpu::EspressoState carry_state;
    carry_state.reset(0x1E00);
    carry_state.gpr[3] = 0xFFFFFFFFu;
    // addic r4,r3,1 -> zero with carry set; does not record CR.
    carry_state.cr = 0x12345678u;
    assert(blueend::cpu::execute_arithmetic_immediate(carry_state, 0x30830001u));
    assert(carry_state.gpr[4] == 0u && (carry_state.xer & (1u << 29)) != 0u);
    assert(carry_state.cr == 0x12345678u && carry_state.pc == 0x1E04u);
    // addic. r5,r3,1 -> zero, carry set, CR0=EQ.
    assert(blueend::cpu::execute_arithmetic_immediate(carry_state, 0x34A30001u));
    assert(carry_state.gpr[5] == 0u && (carry_state.xer & (1u << 29)) != 0u);
    assert((carry_state.cr >> 28) == 2u);
    // A non-carrying addic clears a previously set CA bit.
    carry_state.gpr[3] = 0u;
    assert(blueend::cpu::execute_arithmetic_immediate(carry_state, 0x3083FFFFu));
    assert(carry_state.gpr[4] == 0xFFFFFFFFu && (carry_state.xer & (1u << 29)) == 0u);
    // subfic r6,r3,5 -> 4 and CA=1 (no unsigned borrow).
    carry_state.gpr[3] = 1u;
    assert(blueend::cpu::execute_arithmetic_immediate(carry_state, 0x20C30005u));
    assert(carry_state.gpr[6] == 4u && (carry_state.xer & (1u << 29)) != 0u);
    // subfic r6,r3,5 -> 0xFFFFFFFC and CA=0 (borrow).
    carry_state.gpr[3] = 9u;
    assert(blueend::cpu::execute_arithmetic_immediate(carry_state, 0x20C30005u));
    assert(carry_state.gpr[6] == 0xFFFFFFFCu && (carry_state.xer & (1u << 29)) == 0u);
    const auto carry_pc = carry_state.pc;
    assert(!blueend::cpu::execute_arithmetic_immediate(carry_state, 0x00000000u));
    assert(carry_state.pc == carry_pc);

    // X-form signed/unsigned register comparisons update only the selected CR field.
    blueend::cpu::EspressoState register_compare_state;
    register_compare_state.reset(0x1F00);
    register_compare_state.gpr[3] = 0xFFFFFFFFu;
    register_compare_state.gpr[4] = 1u;
    const auto encode_compare = [](std::uint8_t bf, std::uint8_t ra,
                                   std::uint8_t rb, std::uint16_t xo) {
        return (31u << 26) | (static_cast<std::uint32_t>(bf) << 23) |
               (static_cast<std::uint32_t>(ra) << 16) |
               (static_cast<std::uint32_t>(rb) << 11) |
               (static_cast<std::uint32_t>(xo) << 1);
    };
    register_compare_state.cr = 0x00ABCDEFu;
    assert(blueend::cpu::execute_compare_xform(
        register_compare_state, encode_compare(0, 3, 4, 0))); // cmp: -1 < 1
    assert((register_compare_state.cr >> 28) == 8u);
    assert((register_compare_state.cr & 0x0FFFFFFFu) == 0x00ABCDEFu);
    assert(blueend::cpu::execute_compare_xform(
        register_compare_state, encode_compare(2, 3, 4, 32))); // cmpl: UINT_MAX > 1
    assert(((register_compare_state.cr >> 20) & 0xFu) == 4u);
    register_compare_state.gpr[3] = 9u;
    register_compare_state.gpr[4] = 9u;
    register_compare_state.xer = 0x80000000u; // SO is reflected in the CR field.
    assert(blueend::cpu::execute_compare_xform(
        register_compare_state, encode_compare(1, 3, 4, 0)));
    assert(((register_compare_state.cr >> 24) & 0xFu) == 3u); // EQ | SO
    const auto compare_pc = register_compare_state.pc;
    assert(!blueend::cpu::execute_compare_xform(
        register_compare_state, encode_compare(0, 3, 4, 999)));
    assert(!blueend::cpu::execute_compare_xform(
        register_compare_state, encode_compare(0, 3, 4, 0) | (1u << 21)));
    assert(register_compare_state.pc == compare_pc);

    // Initial D-form immediate PowerPC instruction coverage.
    blueend::cpu::EspressoState exec_state;
    exec_state.reset(0x1000);
    exec_state.gpr[3] = 10;
    // addi r4,r3,-2
    assert(blueend::cpu::execute_immediate(exec_state, 0x3883FFFEu));
    assert(exec_state.gpr[4] == 8 && exec_state.pc == 0x1004);
    // addis r5,r0,1
    assert(blueend::cpu::execute_immediate(exec_state, 0x3CA00001u));
    assert(exec_state.gpr[5] == 0x00010000u);
    // ori r6,r5,0x1234
    assert(blueend::cpu::execute_immediate(exec_state, 0x60A61234u));
    assert(exec_state.gpr[6] == 0x00011234u);
    // oris r7,r6,0x8000
    assert(blueend::cpu::execute_immediate(exec_state, 0x64C78000u));
    assert(exec_state.gpr[7] == 0x80011234u);
    // andi. r8,r7,0x00FF sets CR0 to LT/GT/EQ and SO.
    assert(blueend::cpu::execute_immediate(exec_state, 0x70E800FFu));
    assert(exec_state.gpr[8] == 0x34u);
    assert((exec_state.cr >> 28) == 4u);
    const auto old_pc = exec_state.pc;
    assert(!blueend::cpu::execute_immediate(exec_state, 0x00000000u));
    assert(exec_state.pc == old_pc);
    // D-form loads/stores against a writable guest RAM segment.
    blueend::loader::RpxImage data_image;
    data_image.valid = true;
    blueend::loader::RpxLoadedSegment data_segment;
    data_segment.load_address = 0x3000;
    data_segment.flags = 0x1; // SHF_WRITE
    data_segment.bytes = {0x80, 0x01, 0xFF, 0xFE, 0x12, 0x34, 0x56, 0x78,
                          0, 0, 0, 0, 0, 0, 0, 0};
    data_image.segments.push_back(data_segment);
    blueend::memory::AddressSpace data_memory;
    assert(data_memory.map_image(data_image));
    blueend::cpu::EspressoState ls_state;
    ls_state.reset(0x4000);
    ls_state.gpr[3] = 0x3000;
    // lwz r4,0(r3)
    assert(blueend::cpu::execute_load_store(ls_state, data_memory, 0x80830000u));
    assert(ls_state.gpr[4] == 0x8001FFFEu);
    // lbz r5,0(r3)
    assert(blueend::cpu::execute_load_store(ls_state, data_memory, 0x88A30000u));
    assert(ls_state.gpr[5] == 0x80u);
    // lhz r6,4(r3)
    assert(blueend::cpu::execute_load_store(ls_state, data_memory, 0xA0C30004u));
    assert(ls_state.gpr[6] == 0x1234u);
    // lha r7,0(r3), sign extending 0x8001
    assert(blueend::cpu::execute_load_store(ls_state, data_memory, 0xA8E30000u));
    assert(ls_state.gpr[7] == 0xFFFF8001u);
    // stw r4,8(r3)
    assert(blueend::cpu::execute_load_store(ls_state, data_memory, 0x90830008u));
    std::array<std::uint8_t, 4> stored_word{};
    assert(data_memory.read(0x3008, stored_word));
    assert((stored_word == std::array<std::uint8_t, 4>{0x80, 0x01, 0xFF, 0xFE}));
    // Indexed X-form memory instructions use RA + RB and preserve big-endian data.
    ls_state.gpr[10] = 0u;
    assert(blueend::cpu::execute_load_store_xform(
        ls_state, data_memory, (31u << 26) | (9u << 21) | (3u << 16) | (10u << 11) | (23u << 1))); // lwzx
    assert(ls_state.gpr[9] == 0x8001FFFEu);
    assert(blueend::cpu::execute_load_store_xform(
        ls_state, data_memory, (31u << 26) | (11u << 21) | (3u << 16) | (10u << 11) | (87u << 1))); // lbzx
    assert(ls_state.gpr[11] == 0x80u);
    ls_state.gpr[12] = 0xA1B2C3D4u;
    assert(blueend::cpu::execute_load_store_xform(
        ls_state, data_memory, (31u << 26) | (12u << 21) | (3u << 16) | (10u << 11) | (151u << 1))); // stwx
    assert(data_memory.read(0x3000, stored_word));
    assert((stored_word == std::array<std::uint8_t, 4>{0xA1, 0xB2, 0xC3, 0xD4}));
    const auto indexed_pc = ls_state.pc;
    assert(!blueend::cpu::execute_load_store_xform(ls_state, data_memory, 0x7C000000u));
    assert(ls_state.pc == indexed_pc);

    // Misaligned lwz must not change PC or destination.
    const auto ls_pc = ls_state.pc;
    ls_state.gpr[8] = 0xCAFEBABEu;
    assert(!blueend::cpu::execute_load_store(ls_state, data_memory, 0x81030001u));
    assert(ls_state.pc == ls_pc && ls_state.gpr[8] == 0xCAFEBABEu);
    // A store into a non-writable code segment is rejected.
    // I-form and B-form branch behavior, including link and conditional skip.
    blueend::cpu::EspressoState branch_state;
    branch_state.reset(0x1000);
    // b +8
    assert(blueend::cpu::execute_branch(branch_state, 0x48000008u));
    assert(branch_state.pc == 0x1008);
    // b +4 with link records return address.
    assert(blueend::cpu::execute_branch(branch_state, 0x48000005u));
    assert(branch_state.pc == 0x100Cu && branch_state.lr == 0x100Cu);
    // bc with BO=20 (ignore CR and CTR), BD=+8.
    branch_state.pc = 0x2000;
    assert(blueend::cpu::execute_branch(branch_state, 0x42800008u));
    assert(branch_state.pc == 0x2008);
    // bc with BO=12 tests CR bit true; CR bit 0 is clear so branch is skipped.
    branch_state.pc = 0x3000;
    branch_state.cr = 0;
    assert(blueend::cpu::execute_branch(branch_state, 0x41800008u));
    assert(branch_state.pc == 0x3004);
    const auto branch_pc = branch_state.pc;
    assert(!blueend::cpu::execute_branch(branch_state, 0x60000000u));
    assert(branch_state.pc == branch_pc);

    // XO/X-form integer operations: destination fields differ by instruction family.
    const auto encode_xo = [](std::uint8_t rs_rt, std::uint8_t ra, std::uint8_t rb,
                              std::uint16_t xo, bool record = false) {
        return (31u << 26) | (static_cast<std::uint32_t>(rs_rt) << 21) |
               (static_cast<std::uint32_t>(ra) << 16) |
               (static_cast<std::uint32_t>(rb) << 11) |
               (static_cast<std::uint32_t>(xo) << 1) | (record ? 1u : 0u);
    };
    blueend::cpu::EspressoState integer_state;
    integer_state.reset(0x5000);
    integer_state.gpr[3] = 7;
    integer_state.gpr[4] = 5;
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(5, 3, 4, 266)));
    assert(integer_state.gpr[5] == 12 && integer_state.pc == 0x5004); // add RT,RA,RB
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(6, 3, 4, 40)));
    assert(integer_state.gpr[6] == 0xFFFFFFFEu); // subf RT,RA,RB
    integer_state.gpr[3] = 0xFFFFFFFEu;
    integer_state.gpr[4] = 3;
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(7, 3, 4, 235)));
    assert(integer_state.gpr[7] == 0xFFFFFFFAu); // mullw low word
    integer_state.gpr[3] = 0xF0F0u;
    integer_state.gpr[4] = 0x0FF0u;
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(3, 8, 4, 28)));
    assert(integer_state.gpr[8] == 0x00F0u); // and RA,RS,RB
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(3, 9, 4, 444)));
    assert(integer_state.gpr[9] == 0xFFF0u); // or
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(3, 10, 4, 316)));
    assert(integer_state.gpr[10] == 0xFF00u); // xor
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(3, 11, 4, 124)));
    assert(integer_state.gpr[11] == 0xFFFF000Fu); // nor
    integer_state.gpr[3] = 0x00010000u;
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(3, 12, 4, 26)));
    assert(integer_state.gpr[12] == 15u); // cntlzw RA,RS
    integer_state.gpr[3] = 1u;
    integer_state.gpr[4] = 4u;
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(3, 13, 4, 24)));
    assert(integer_state.gpr[13] == 16u); // slw
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(13, 14, 4, 536)));
    assert(integer_state.gpr[14] == 1u); // srw
    integer_state.gpr[3] = 0u;
    integer_state.gpr[4] = 0u;
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(15, 3, 4, 266, true)));
    assert(integer_state.gpr[15] == 0u && (integer_state.cr >> 28) == 2u);
    // Extended integer arithmetic and logical operations.
    integer_state.gpr[3] = 0xFFFFFFFFu;
    integer_state.gpr[4] = 0u;
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(5, 3, 4, 10)));
    assert(integer_state.gpr[5] == 0xFFFFFFFFu);
    assert((integer_state.xer & (1u << 29)) == 0u); // addc has no carry.
    integer_state.gpr[3] = 0xFFFFFFFFu;
    integer_state.gpr[4] = 1u;
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(5, 3, 4, 10)));
    assert(integer_state.gpr[5] == 0u);
    assert((integer_state.xer & (1u << 29)) != 0u);
    integer_state.gpr[3] = 0u;
    integer_state.gpr[4] = 0u;
    integer_state.xer |= (1u << 29);
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(5, 3, 4, 138)));
    assert(integer_state.gpr[5] == 1u); // adde consumes CA.
    integer_state.gpr[3] = 0xF0F0u;
    integer_state.gpr[4] = 0x0FF0u;
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(3, 16, 4, 60)));
    assert(integer_state.gpr[16] == 0xF000u); // andc
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(3, 17, 4, 284)));
    assert(integer_state.gpr[17] == 0xFFFF00FFu); // eqv
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(3, 18, 4, 476)));
    assert(integer_state.gpr[18] == 0xFFFFFF0Fu); // nand
    integer_state.gpr[3] = 0x80u;
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(3, 19, 4, 954)));
    assert(integer_state.gpr[19] == 0xFFFFFF80u); // extsb
    integer_state.gpr[3] = 0x8001u;
    assert(blueend::cpu::execute_integer_xform(integer_state, encode_xo(3, 20, 4, 922)));
    assert(integer_state.gpr[20] == 0xFFFF8001u); // extsh

    const auto integer_pc = integer_state.pc;
    assert(!blueend::cpu::execute_integer_xform(integer_state, encode_xo(5, 3, 4, 266) | 0x400u));
    assert(!blueend::cpu::execute_integer_xform(integer_state, 0x60000000u));
    assert(integer_state.pc == integer_pc);


    // Rotate-and-mask immediate instructions (rlwinm, rlwimi, rlwnm).
    blueend::cpu::EspressoState rotate_state;
    rotate_state.reset(0x5800);
    rotate_state.gpr[3] = 0x12345678u;
    // rlwinm r4,r3,8,8,23 -> rotate left then retain bits 8..23.
    const auto rlwinm = (20u << 26) | (3u << 21) | (4u << 16) |
                        (8u << 11) | (8u << 6) | (23u << 1);
    assert(blueend::cpu::execute_rotate_immediate(rotate_state, rlwinm));
    assert(rotate_state.gpr[4] == 0x00567800u);
    // rlwimi merges selected rotated bits into the old destination.
    rotate_state.gpr[4] = 0xA5A5A5A5u;
    const auto rlwimi = (20u << 26) | (3u << 21) | (4u << 16) |
                        (8u << 11) | (8u << 6) | (23u << 1);
    assert(blueend::cpu::execute_rotate_immediate(rotate_state, rlwimi));
    assert(rotate_state.gpr[4] == 0xA55678A5u);
    // rlwnm takes the rotate count from the low five bits of RB.
    rotate_state.gpr[5] = 4u;
    const auto rlwnm = (23u << 26) | (3u << 21) | (6u << 16) |
                       (5u << 11) | (0u << 6) | (31u << 1);
    assert(blueend::cpu::execute_rotate_immediate(rotate_state, rlwnm));
    assert(rotate_state.gpr[6] == 0x23456781u);

    // Single-step CPU execution fetches big-endian instructions from executable guest memory.
    blueend::loader::RpxImage program_image;
    program_image.valid = true;
    blueend::loader::RpxLoadedSegment program_segment;
    program_segment.load_address = 0x6000;
    program_segment.flags = 0x6; // SHF_ALLOC | SHF_EXECINSTR
    const auto append_instruction = [&](std::uint32_t value) {
        program_segment.bytes.push_back(static_cast<std::uint8_t>(value >> 24));
        program_segment.bytes.push_back(static_cast<std::uint8_t>(value >> 16));
        program_segment.bytes.push_back(static_cast<std::uint8_t>(value >> 8));
        program_segment.bytes.push_back(static_cast<std::uint8_t>(value));
    };
    append_instruction(0x38600007u); // addi r3,r0,7
    append_instruction(0x38830005u); // addi r4,r3,5
    append_instruction(0x00000000u); // invalid primary opcode -> Program exception
    program_image.segments.push_back(program_segment);
    blueend::memory::AddressSpace program_memory;
    assert(program_memory.map_image(program_image));
    blueend::cpu::EspressoState stepped_cpu;
    stepped_cpu.reset(0x6000);
    assert(blueend::cpu::execute_one(stepped_cpu, program_memory) ==
           blueend::cpu::StepResult::Executed);
    assert(stepped_cpu.gpr[3] == 7 && stepped_cpu.pc == 0x6004);
    assert(blueend::cpu::execute_one(stepped_cpu, program_memory) ==
           blueend::cpu::StepResult::Executed);
    assert(stepped_cpu.gpr[4] == 12 && stepped_cpu.pc == 0x6008);
    assert(blueend::cpu::execute_one(stepped_cpu, program_memory) ==
           blueend::cpu::StepResult::ExceptionPending);
    assert(stepped_cpu.pending_exception == blueend::cpu::Exception::Program);
    assert(stepped_cpu.pc == 0x6008);

    blueend::cpu::EspressoState misaligned_cpu;
    misaligned_cpu.reset(0x6002);
    assert(blueend::cpu::execute_one(misaligned_cpu, program_memory) ==
           blueend::cpu::StepResult::MisalignedInstruction);
    assert(misaligned_cpu.pending_exception == blueend::cpu::Exception::Alignment);
    blueend::cpu::EspressoState unmapped_cpu;
    unmapped_cpu.reset(0x7000);
    assert(blueend::cpu::execute_one(unmapped_cpu, program_memory) ==
           blueend::cpu::StepResult::InstructionAccessFault);
    assert(unmapped_cpu.pending_exception == blueend::cpu::Exception::InstructionStorage);


    // Exception entry saves the interrupted context and selects the vector.
    blueend::cpu::EspressoState exception_cpu;
    exception_cpu.reset(0x12345678u);
    exception_cpu.msr = (1u << 15) | (1u << 14) | (1u << 13) |
                        (1u << 5) | (1u << 4);
    exception_cpu.pending_exception = blueend::cpu::Exception::Program;
    assert(blueend::cpu::dispatch_pending_exception(exception_cpu));
    assert(exception_cpu.srr0 == 0x12345678u);
    assert(exception_cpu.srr1 == ((1u << 15) | (1u << 14) | (1u << 13) |
                                  (1u << 5) | (1u << 4)));
    assert(exception_cpu.pc == 0x700u);
    assert(exception_cpu.msr == 0u);
    assert(exception_cpu.pending_exception == blueend::cpu::Exception::None);
    assert(!blueend::cpu::dispatch_pending_exception(exception_cpu));

    exception_cpu.reset(0x80001000u);
    exception_cpu.msr = (1u << 6) | (1u << 15) | (1u << 5) | (1u << 4);
    exception_cpu.pending_exception = blueend::cpu::Exception::DataStorage;
    assert(blueend::cpu::dispatch_pending_exception(exception_cpu));
    assert(exception_cpu.srr0 == 0x80001000u);
    assert(exception_cpu.pc == 0xFFF00300u);
    assert(exception_cpu.msr == (1u << 6));

    // RFI restores the saved program counter and machine state register.
    blueend::cpu::EspressoState rfi_state;
    rfi_state.reset(0x700u);
    rfi_state.srr0 = 0x23456000u;
    rfi_state.srr1 = 0x0000A030u;
    rfi_state.msr = 0u;
    rfi_state.pending_exception = blueend::cpu::Exception::Program;
    assert(blueend::cpu::execute_return_from_interrupt(rfi_state, 0x4C000064u));
    assert(rfi_state.pc == 0x23456000u);
    assert(rfi_state.msr == 0x0000A030u);
    assert(rfi_state.pending_exception == blueend::cpu::Exception::None);
    const auto rfi_pc = rfi_state.pc;
    assert(!blueend::cpu::execute_return_from_interrupt(rfi_state, 0x4C000000u));
    assert(rfi_state.pc == rfi_pc);
    rfi_state.msr = (1u << 14);
    assert(!blueend::cpu::execute_return_from_interrupt(rfi_state, 0x4C000064u));
    assert(rfi_state.pc == rfi_pc);

    // Espresso architectural state scaffold: reset and register storage.
    blueend::cpu::EspressoState cpu_state;
    cpu_state.gpr[3] = 0x12345678u;
    cpu_state.fpr[2] = 0x3FF0000000000000ull;
    cpu_state.lr = 0x2000;
    cpu_state.pending_exception = blueend::cpu::Exception::Program;
    cpu_state.reset(0xFFF00100u);
    assert(cpu_state.pc == 0xFFF00100u);
    assert(cpu_state.gpr[3] == 0 && cpu_state.fpr[2] == 0);
    assert(cpu_state.lr == 0 && cpu_state.pending_exception == blueend::cpu::Exception::None);
    assert(cpu_state.instruction_address_aligned());
    cpu_state.pc = 0x1002;
    assert(!cpu_state.instruction_address_aligned());

    namespace fs = std::filesystem;
    using blueend::library::GameFormat;
    using blueend::library::GameLibrary;
    const auto root = fs::temp_directory_path() / "blueend_library_test";
    const auto covers = root / "covers";
    std::error_code ec; fs::remove_all(root, ec);
    fs::create_directories(root / "titles" / "ExtractedTitle" / "code");
    fs::create_directories(root / "titles" / "ExtractedTitle" / "content");
    fs::create_directories(root / "titles" / "ExtractedTitle" / "meta");
    std::ofstream(root / "titles" / "ExtractedTitle" / "meta" / "meta.xml")
        << "<menu><title_id>0005000012345678</title_id><longname_en>Test &amp; Demo Game</longname_en></menu>";
    std::ofstream(root / "game-one.RPX").put('x');
    std::ofstream(root / "game-two.wud").put('x');
    std::ofstream(root / "game-three.WUX").put('x');
    std::ofstream(root / "module-one.RPL").put('x');
    std::ofstream(root / "notes.txt").put('x');
    fs::create_directories(covers);
    std::ofstream(covers / "0005000012345678.png").put('x');
    std::ofstream(covers / "game-one.jpg").put('x');

    GameLibrary library;
    library.add_directory(root); library.add_directory(root);
    library.set_cover_directory(covers);
    assert(library.directories().size() == 1);
    const auto entries = library.scan();
    assert(entries.size() == 5);
    bool found_rpx = false, found_rpl = false, found_wud = false, found_wux = false, found_folder = false;
    for (const auto& entry : entries) {
        found_rpx |= entry.format == GameFormat::Rpx && !entry.is_directory;
        found_rpl |= entry.format == GameFormat::Rpl && !entry.is_directory;
        found_wud |= entry.format == GameFormat::Wud;
        found_wux |= entry.format == GameFormat::Wux;
        if (entry.is_directory) {
            found_folder = true;
            assert(entry.display_name == "Test & Demo Game");
            assert(entry.title_id == "0005000012345678");
            assert(entry.cover_path == covers / "0005000012345678.png");
        }
        if (entry.path.filename() == "game-one.RPX")
            assert(entry.cover_path == covers / "game-one.jpg");
    }
    assert(found_rpx && found_rpl && found_wud && found_wux && found_folder);
    // Oversized meta.xml is rejected before its contents are allocated.
    const auto metadata_path = root / "titles" / "ExtractedTitle" / "meta" / "meta.xml";
    {
        std::ofstream oversized(metadata_path, std::ios::binary | std::ios::trunc);
        oversized.seekp(1024 * 1024);
        oversized.put('x');
    }
    const auto oversized_scan = library.scan();
    const auto extracted_entry = std::find_if(oversized_scan.begin(), oversized_scan.end(),
        [](const auto& entry) { return entry.is_directory; });
    assert(extracted_entry != oversized_scan.end());
    assert(extracted_entry->display_name == "ExtractedTitle");
    {
        std::ofstream metadata(metadata_path, std::ios::binary | std::ios::trunc);
        metadata << "<menu><title_id>0005000012345678</title_id><longname_en>Test &amp; Demo Game</longname_en></menu>";
    }
    const auto favorite = root / "game-one.RPX";
    assert(library.set_favorite(favorite, true)); assert(library.is_favorite(favorite));
    assert(library.set_favorite(favorite, true)); assert(library.favorites().size() == 1);
    const auto favorite_entries = library.scan(true);
    assert(favorite_entries.size() == 1 && favorite_entries.front().path == favorite);
    const auto config = root / "library.ini";
    assert(library.save_config(config));
    GameLibrary restored; assert(restored.load_config(config));
    assert(restored.directories().size() == 1);
    assert(restored.is_favorite(favorite));
    assert(restored.cover_directory() == covers);
    assert(restored.set_favorite(favorite, false)); assert(!restored.is_favorite(favorite));
    assert(restored.remove_directory(root)); assert(restored.directories().empty());
    const auto old_config = root / "old-library.ini";
    { std::ofstream out(old_config); out << "BLUEEND_LIBRARY_1\nD " << std::quoted(root.generic_string()) << '\n'; }
    GameLibrary migrated; assert(migrated.load_config(old_config));
    assert(migrated.directories().size() == 1 && migrated.cover_directory().empty());

    // A structurally valid minimal ELF32 big-endian Cafe OS RPX is accepted.
    const auto valid_rpx = root / "valid.rpx";
    const auto valid_bytes = make_minimal_rpx();
    write_bytes(valid_rpx, valid_bytes);
    // Allocatable .text and .bss sections may not overlap in guest address space.
    auto overlapping_rpx = valid_bytes;
    put32(overlapping_rpx, 52 + 2 * 40 + 12, 0x1000);
    const auto overlapping_path = root / "overlapping.rpx";
    write_bytes(overlapping_path, overlapping_rpx);
    const auto overlapping_plan = blueend::loader::build_rpx_load_plan(overlapping_path);
    assert(!overlapping_plan.valid);
    assert(overlapping_plan.error.find("overlap") != std::string::npos);
    auto valid_rpl_bytes = valid_bytes;
    put16(valid_rpl_bytes, 16, 1); // ELF ET_REL: relocatable PowerPC module.
    put32(valid_rpl_bytes, 24, 0); // Relocatable modules have no executable entry point.
    const auto valid_rpl = root / "module.rpl";
    write_bytes(valid_rpl, valid_rpl_bytes);
    const auto rpl_result = blueend::loader::inspect_rpl(valid_rpl);
    assert(rpl_result.valid);
    assert(rpl_result.info.section_count == 4);
    assert(rpl_result.info.section_names[1] == ".text");
    // Checked R_PPC_ADDR32 relocation uses the symbol's section base and addend.
    blueend::loader::RplResult relocation_module;
    relocation_module.valid = true;
    relocation_module.info.sections.resize(3);
    relocation_module.info.sections[2].type = 9; // SHT_REL
    relocation_module.info.sections[2].link = 0; // relocation section links symbol table #0
    relocation_module.info.sections[2].info = 1; // relocations target section #1
    blueend::loader::RplSymbol relocation_symbol;
    relocation_symbol.table_section = 0;
    relocation_symbol.index = 0;
    relocation_symbol.section_index = 2;
    relocation_symbol.value = 0x20;
    relocation_module.info.symbols.push_back(relocation_symbol);
    blueend::loader::RplRelocation relocation;
    relocation.section_index = 2;
    relocation.target_section = 1;
    relocation.symbol_index = 0;
    relocation.type = 1; // R_PPC_ADDR32
    relocation.addend = 4;
    relocation.has_addend = true;
    relocation_module.info.relocations.push_back(relocation);
    std::vector<std::vector<std::uint8_t>> relocation_buffers(3);
    relocation_buffers[1] = {0, 0, 0, 0};
    std::vector<std::uint32_t> relocation_addresses{0, 0x1000, 0x2000};
    std::string relocation_error;
    assert(blueend::loader::apply_rpl_relocations(
        relocation_module, relocation_buffers, relocation_addresses, &relocation_error));
    assert(relocation_error.empty());
    assert((relocation_buffers[1] == std::vector<std::uint8_t>{0, 0, 0x20, 0x24}));
    // R_PPC_ADDR16_LO extracts the low half of the resolved guest address.
    relocation_symbol.section_index = 0xFFF1u; // SHN_ABS
    relocation_symbol.value = 0x12345678u;
    relocation_module.info.symbols[0] = relocation_symbol;
    relocation_module.info.relocations[0].type = 4;
    relocation_module.info.relocations[0].addend = 0;
    relocation_buffers[1] = {0, 0};
    assert(blueend::loader::apply_rpl_relocations(
        relocation_module, relocation_buffers, relocation_addresses, &relocation_error));
    assert((relocation_buffers[1] == std::vector<std::uint8_t>{0x56, 0x78}));
    // R_PPC_REL24 patches only the branch displacement, preserving LK.
    relocation_module.info.relocations[0].type = 10;
    relocation_module.info.relocations[0].addend = 0;
    relocation_buffers[1] = {0x48, 0, 0, 1}; // bl with a zero displacement
    relocation_addresses[1] = 0x1000;
    relocation_symbol.value = 0x1100;
    relocation_module.info.symbols[0] = relocation_symbol;
    assert(blueend::loader::apply_rpl_relocations(
        relocation_module, relocation_buffers, relocation_addresses, &relocation_error));
    assert((relocation_buffers[1] == std::vector<std::uint8_t>{0x48, 0, 1, 1}));
    // R_PPC_REL14 patches conditional branch displacement and preserves control bits.
    relocation_module.info.relocations[0].type = 11;
    relocation_symbol.value = 0x1100;
    relocation_module.info.symbols[0] = relocation_symbol;
    relocation_buffers[1] = {0x41, 0x80, 0, 1}; // conditional branch, LK=1
    assert(blueend::loader::apply_rpl_relocations(
        relocation_module, relocation_buffers, relocation_addresses, &relocation_error));
    assert((relocation_buffers[1] == std::vector<std::uint8_t>{0x41, 0x80, 1, 1}));
    // Undefined strong symbols resolve through the supplied Cafe OS/module import table.
    relocation_module.info.relocations[0].type = 1;
    relocation_module.info.relocations[0].addend = 0;
    relocation_symbol.section_index = 0; // SHN_UNDEF
    relocation_symbol.info = 0x10; // STB_GLOBAL
    relocation_symbol.name = "OSAllocFromSystem";
    relocation_module.info.symbols[0] = relocation_symbol;
    relocation_buffers[1] = {0, 0, 0, 0};
    const std::unordered_map<std::string, std::uint32_t> imports{
        {"OSAllocFromSystem", 0x12340000u}};
    assert(blueend::loader::apply_rpl_relocations(
        relocation_module, relocation_buffers, relocation_addresses, &relocation_error, imports));
    assert((relocation_buffers[1] == std::vector<std::uint8_t>{0x12, 0x34, 0, 0}));
    // Missing strong imports fail without committing any earlier writes.
    const auto before_missing_import = relocation_buffers;
    assert(!blueend::loader::apply_rpl_relocations(
        relocation_module, relocation_buffers, relocation_addresses, &relocation_error));
    assert(relocation_error.find("OSAllocFromSystem") != std::string::npos);
    assert(relocation_buffers == before_missing_import);
    // Defined global symbols become exports that another RPL module can import.
    relocation_symbol.section_index = 2;
    relocation_symbol.value = 0x40;
    relocation_symbol.info = 0x10; // STB_GLOBAL
    relocation_module.info.symbols[0] = relocation_symbol;
    std::unordered_map<std::string, std::uint32_t> exports;
    assert(blueend::loader::collect_rpl_exports(
        relocation_module, relocation_addresses, exports, &relocation_error));
    assert(exports.at("OSAllocFromSystem") == 0x2040u);
    // Conflicting strong definitions are rejected without modifying the export table.
    relocation_module.info.symbols[0].value = 0x80;
    const auto exports_before_conflict = exports;
    assert(!blueend::loader::collect_rpl_exports(
        relocation_module, relocation_addresses, exports, &relocation_error));
    assert(exports == exports_before_conflict);
    // R_PPC_REL32 writes a signed displacement from the relocation place.
    relocation_module.info.relocations[0].type = 26;
    relocation_symbol.section_index = 0xFFF1u; // SHN_ABS
    relocation_symbol.value = 0x1100u;
    relocation_symbol.info = 0x10; // STB_GLOBAL
    relocation_module.info.symbols[0] = relocation_symbol;
    relocation_module.info.relocations[0].addend = 4;
    relocation_buffers[1] = {0, 0, 0, 0};
    assert(blueend::loader::apply_rpl_relocations(
        relocation_module, relocation_buffers, relocation_addresses, &relocation_error));
    assert((relocation_buffers[1] == std::vector<std::uint8_t>{0, 0, 1, 4}));
    relocation_symbol.value = 0x0F00u;
    relocation_module.info.symbols[0] = relocation_symbol;
    relocation_module.info.relocations[0].addend = 0;
    relocation_buffers[1] = {0, 0, 0, 0};
    assert(blueend::loader::apply_rpl_relocations(
        relocation_module, relocation_buffers, relocation_addresses, &relocation_error));
    assert((relocation_buffers[1] == std::vector<std::uint8_t>{0xFF, 0xFF, 0xFF, 0}));
    // An unresolved weak import is defined as zero instead of aborting the link.
    relocation_module.info.relocations[0].type = 1; // R_PPC_ADDR32
    relocation_symbol.section_index = 0; // SHN_UNDEF
    relocation_symbol.info = 0x20; // STB_WEAK
    relocation_symbol.name = "OptionalWeakHook";
    relocation_module.info.symbols[0] = relocation_symbol;
    relocation_buffers[1] = {0xAA, 0xBB, 0xCC, 0xDD};
    assert(blueend::loader::apply_rpl_relocations(
        relocation_module, relocation_buffers, relocation_addresses, &relocation_error));
    assert((relocation_buffers[1] == std::vector<std::uint8_t>{0, 0, 0, 0}));
    // A group link commits every module together, or none of them.
    relocation_module.info.relocations[0].type = 1;
    blueend::loader::RplModuleLinkUnit group_first;
    group_first.module = relocation_module;
    group_first.section_data = relocation_buffers;
    group_first.section_data[1] = {0x11, 0x22, 0x33, 0x44};
    group_first.section_addresses = relocation_addresses;
    blueend::loader::RplModuleLinkUnit group_second;
    group_second.module = relocation_module;
    group_second.module.info.relocations[0].type = 250; // Force second member to fail.
    group_second.section_data = relocation_buffers;
    group_second.section_data[1] = {0x55, 0x66, 0x77, 0x88};
    group_second.section_addresses = relocation_addresses;
    std::vector<blueend::loader::RplModuleLinkUnit> module_group;
    module_group.push_back(group_first);
    module_group.push_back(group_second);
    const auto group_first_before = module_group[0].section_data;
    const auto group_second_before = module_group[1].section_data;
    assert(!blueend::loader::link_rpl_module_group(
        module_group, {}, &relocation_error));
    assert(!relocation_error.empty());
    assert(module_group[0].section_data == group_first_before);
    assert(module_group[1].section_data == group_second_before);
    module_group[1].module.info.relocations[0].type = 1;
    assert(blueend::loader::link_rpl_module_group(
        module_group, {}, &relocation_error));
    assert(relocation_error.empty());
    assert((module_group[0].section_data[1] ==
            std::vector<std::uint8_t>{0, 0, 0, 0}));
    assert((module_group[1].section_data[1] ==
            std::vector<std::uint8_t>{0, 0, 0, 0}));
    // Unsupported relocations fail atomically and leave all target bytes untouched.
    relocation_module.info.relocations[0].type = 250;
    const auto before_unsupported = relocation_buffers;
    assert(!blueend::loader::apply_rpl_relocations(
        relocation_module, relocation_buffers, relocation_addresses, &relocation_error));
    assert(!relocation_error.empty() && relocation_buffers == before_unsupported);
    // Malformed relocation metadata must be rejected before any relocation is applied.
    auto bad_relocation_rpl = valid_rpl_bytes;
    const auto null_section = 52u;
    const auto bad_reloc_offset = static_cast<std::uint32_t>(bad_relocation_rpl.size());
    bad_relocation_rpl.resize(bad_relocation_rpl.size() + 8u, 0);
    put32(bad_relocation_rpl, null_section + 4, 9u); // SHT_REL
    put32(bad_relocation_rpl, null_section + 16, bad_reloc_offset);
    put32(bad_relocation_rpl, null_section + 20, 8u);
    put32(bad_relocation_rpl, null_section + 24, 99u); // Invalid symbol-table link
    put32(bad_relocation_rpl, null_section + 28, 1u);
    put32(bad_relocation_rpl, null_section + 36, 8u);
    const auto bad_relocation_path = root / "bad-relocation.rpl";
    write_bytes(bad_relocation_path, bad_relocation_rpl);
    assert(!blueend::loader::inspect_rpl(bad_relocation_path).valid);
    auto invalid_rpl_bytes = valid_rpl_bytes;
    put16(invalid_rpl_bytes, 18, 3); // Wrong machine.
    const auto invalid_rpl = root / "invalid-module.rpl";
    write_bytes(invalid_rpl, invalid_rpl_bytes);
    assert(!blueend::loader::inspect_rpl(invalid_rpl).valid);
    const auto valid_result = blueend::loader::inspect_rpx(valid_rpx);
    assert(valid_result.valid);
    assert(valid_result.info.entry_point == 0x1000);
    assert(valid_result.info.section_count == 4);
    assert(valid_result.info.section_names.size() == 4);
    assert(valid_result.info.section_names[1] == ".text");
    assert(valid_result.info.section_names[2] == ".bss");
    assert(valid_result.info.section_names[3] == ".shstrtab");

    const auto plan = blueend::loader::build_rpx_load_plan(valid_rpx);
    assert(plan.valid);
    assert(plan.entry_point == 0x1000);
    assert(plan.segments.size() == 2);
    assert(plan.total_memory_size == 20);
    assert(plan.segments[0].name == ".text");
    assert(plan.segments[0].file_size == 4 && plan.segments[0].memory_size == 4);
    assert(!plan.segments[0].zero_fill);
    assert(plan.segments[1].name == ".bss");
    assert(plan.segments[1].file_size == 0 && plan.segments[1].memory_size == 16);
    assert(plan.segments[1].zero_fill);
    assert(!blueend::loader::build_rpx_load_plan(valid_rpx, 19).valid);

    const auto loaded = blueend::loader::load_rpx_segments(valid_rpx);
    assert(loaded.valid);
    assert(loaded.entry_point == 0x1000);
    assert(loaded.total_memory_size == 20);
    assert(loaded.segments.size() == 2);
    assert(loaded.segments[0].bytes.size() == 4);
    assert(loaded.segments[1].bytes.size() == 16);
    assert(std::all_of(loaded.segments[1].bytes.begin(), loaded.segments[1].bytes.end(),
                       [](std::uint8_t value) { return value == 0; }));

    // RPX payload allocations are reserved before loading and released with
    // the owning BudgetedRpxImage.
    blueend::memory::HostMemoryBudget rpx_host_budget(20);
    {
        auto budgeted = blueend::loader::load_rpx_segments(valid_rpx, rpx_host_budget);
        assert(budgeted.valid());
        assert(budgeted.image.total_memory_size == 20);
        assert(rpx_host_budget.used_bytes() == 20);
        assert(rpx_host_budget.available_bytes() == 0);
    }
    assert(rpx_host_budget.used_bytes() == 0);
    {
        blueend::memory::HostMemoryBudget mapped_host_budget(20);
        auto budgeted = blueend::loader::load_rpx_segments(valid_rpx, mapped_host_budget);
        assert(budgeted.valid());
        blueend::memory::AddressSpace budgeted_guest_memory;
        assert(budgeted_guest_memory.map_image(std::move(budgeted)));
        assert(budgeted_guest_memory.region_count() == 2);
        assert(mapped_host_budget.used_bytes() == 20);
        budgeted_guest_memory.clear();
        assert(mapped_host_budget.used_bytes() == 0);
    }
    {
        blueend::memory::HostMemoryBudget insufficient_budget(19);
        auto rejected = blueend::loader::load_rpx_segments(valid_rpx, insufficient_budget);
        assert(!rejected.valid());
        assert(!rejected.image.valid);
        assert(!rejected.image.error.empty());
        assert(insufficient_budget.used_bytes() == 0);
    }

    auto bad_alignment = valid_bytes;
    put32(bad_alignment, 52 + 40 + 32, 3);
    const auto bad_alignment_rpx = root / "bad-alignment.rpx";
    write_bytes(bad_alignment_rpx, bad_alignment);
    assert(!blueend::loader::build_rpx_load_plan(bad_alignment_rpx).valid);

    auto bad_entry = valid_bytes;
    put32(bad_entry, 24, 0x3000);
    const auto bad_entry_rpx = root / "bad-entry.rpx";
    write_bytes(bad_entry_rpx, bad_entry);
    assert(!blueend::loader::build_rpx_load_plan(bad_entry_rpx).valid);

    // Map the loaded RPX into a bounded 32-bit guest address space.
    blueend::memory::AddressSpace guest_memory;
    std::string map_error;
    assert(guest_memory.map_image(loaded, &map_error));
    assert(map_error.empty());
    assert(guest_memory.region_count() == 2);
    assert(guest_memory.is_mapped(0x1000, 4));
    assert(guest_memory.is_readable(0x1000, 4));
    assert(guest_memory.is_writable(0x2000, 16));
    assert(!guest_memory.is_writable(0x1000, 4));
    assert(!guest_memory.is_readable(0x3000, 1));
    assert(!guest_memory.is_mapped(0xFFFFFFF0u, 32));
    assert(guest_memory.is_executable(0x1000));
    assert(!guest_memory.is_executable(0x2000));
    std::vector<std::uint8_t> guest_text(4, 0xFF);
    assert(guest_memory.read(0x1000, guest_text));
    assert(std::all_of(guest_text.begin(), guest_text.end(), [](std::uint8_t v) { return v == 0; }));
    const std::vector<std::uint8_t> patch{0xAA};
    assert(!guest_memory.write(0x1000, patch)); // .text is not writable
    assert(guest_memory.write(0x2000, patch));  // .bss is writable
    std::vector<std::uint8_t> bss_byte(1, 0);
    assert(guest_memory.read(0x2000, bss_byte) && bss_byte[0] == 0xAA);
    assert(!guest_memory.read(0x1003, std::span<std::uint8_t>(guest_text.data(), 2)));
    // The move overload transfers segment buffers without making a second payload copy.
    blueend::loader::RpxImage movable_image;
    movable_image.valid = true;
    blueend::loader::RpxLoadedSegment movable_segment;
    movable_segment.load_address = 0x9000;
    movable_segment.flags = 0x1;
    movable_segment.bytes.assign(1024, 0x5A);
    movable_image.segments.push_back(std::move(movable_segment));
    blueend::memory::AddressSpace move_memory(2048);
    assert(move_memory.map_image(std::move(movable_image)));
    assert(move_memory.mapped_bytes() == 1024);
    assert(movable_image.segments[0].bytes.empty());

    // The guest memory budget rejects a mapping before mutating the address space.
    blueend::loader::RpxImage oversized_image;
    oversized_image.valid = true;
    blueend::loader::RpxLoadedSegment oversized_segment;
    oversized_segment.load_address = 0xA000;
    oversized_segment.flags = 0x1;
    oversized_segment.bytes.assign(1025, 0xCC);
    oversized_image.segments.push_back(std::move(oversized_segment));
    std::string budget_error;
    assert(!move_memory.map_image(std::move(oversized_image), &budget_error));
    assert(!budget_error.empty());
    assert(move_memory.region_count() == 1 && move_memory.mapped_bytes() == 1024);
    move_memory.clear();
    assert(move_memory.mapped_bytes() == 0);

    // Cross-region access over adjacent mappings and atomic permission rejection.
    blueend::loader::RpxImage adjacent_image;
    adjacent_image.valid = true;
    blueend::loader::RpxLoadedSegment adjacent_a;
    adjacent_a.load_address = 0xB000;
    adjacent_a.flags = 0x1;
    adjacent_a.bytes = {0x11, 0x22};
    blueend::loader::RpxLoadedSegment adjacent_b;
    adjacent_b.load_address = 0xB002;
    adjacent_b.flags = 0x1;
    adjacent_b.bytes = {0x33, 0x44};
    adjacent_image.segments.push_back(std::move(adjacent_a));
    adjacent_image.segments.push_back(std::move(adjacent_b));
    blueend::memory::AddressSpace adjacent_memory;
    assert(adjacent_memory.map_image(std::move(adjacent_image)));
    std::array<std::uint8_t, 4> adjacent_read{};
    assert(adjacent_memory.read(0xB000, adjacent_read));
    assert((adjacent_read == std::array<std::uint8_t, 4>{0x11, 0x22, 0x33, 0x44}));
    const std::array<std::uint8_t, 4> adjacent_write{0xAA, 0xBB, 0xCC, 0xDD};
    assert(adjacent_memory.write(0xB000, adjacent_write));
    assert(adjacent_memory.read(0xB000, adjacent_read));
    assert(adjacent_read == adjacent_write);

    blueend::loader::RpxImage protected_image;
    protected_image.valid = true;
    blueend::loader::RpxLoadedSegment protected_a;
    protected_a.load_address = 0xC000;
    protected_a.flags = 0x1;
    protected_a.bytes = {0x10, 0x20};
    blueend::loader::RpxLoadedSegment protected_b;
    protected_b.load_address = 0xC002;
    protected_b.flags = 0x4;
    protected_b.bytes = {0x30, 0x40};
    protected_image.segments.push_back(std::move(protected_a));
    protected_image.segments.push_back(std::move(protected_b));
    blueend::memory::AddressSpace protected_memory;
    assert(protected_memory.map_image(std::move(protected_image)));
    const std::array<std::uint8_t, 4> rejected_write{1, 2, 3, 4};
    assert(!protected_memory.write(0xC000, rejected_write));
    std::array<std::uint8_t, 4> protected_read{};
    assert(protected_memory.read(0xC000, protected_read));
    assert((protected_read == std::array<std::uint8_t, 4>{0x10, 0x20, 0x30, 0x40}));

    // 4 KiB Cafe OS virtual-page table: translation, permissions and unmapping.
    blueend::loader::RpxImage virtual_backing_image;
    virtual_backing_image.valid = true;
    blueend::loader::RpxLoadedSegment virtual_backing;
    virtual_backing.load_address = 0x10000;
    virtual_backing.flags = 0x1;
    virtual_backing.bytes.assign(2 * blueend::memory::kGuestPageSize, 0);
    virtual_backing_image.segments.push_back(std::move(virtual_backing));
    blueend::memory::AddressSpace virtual_memory;
    assert(virtual_memory.map_image(std::move(virtual_backing_image)));
    std::string page_error;
    using namespace blueend::memory;
    assert(!virtual_memory.map_virtual_page(0x40000001, 0x10000,
        PageRead | PageWrite, &page_error)); // unaligned virtual page
    assert(!page_error.empty());
    assert(virtual_memory.map_virtual_page(0x40000000, 0x10000,
        PageRead | PageWrite, &page_error));
    assert(virtual_memory.map_virtual_page(0x40001000, 0x11000,
        PageRead | PageWrite, &page_error));
    assert(virtual_memory.page_mapping_count() == 2);
    assert(!virtual_memory.map_virtual_page(0x40000000, 0x10000,
        PageRead | PageWrite, &page_error)); // duplicate virtual page
    assert(!virtual_memory.map_virtual_page(0x40002000, 0x12000,
        PageRead, &page_error)); // physical backing absent

    const std::array<std::uint8_t, 4> virtual_initial{0x12, 0x34, 0x56, 0x78};
    assert(virtual_memory.write_virtual(0x40000FFE, virtual_initial));
    std::array<std::uint8_t, 4> virtual_readback{};
    assert(virtual_memory.read_virtual(0x40000FFE, virtual_readback));
    assert(virtual_readback == virtual_initial);

    const std::array<std::uint8_t, 4> denied_virtual_write{0xAA, 0xBB, 0xCC, 0xDD};
    // Create a second virtual alias where the second page is read-only.
    assert(virtual_memory.map_virtual_page(0x40002000, 0x10000,
        PageRead | PageWrite, &page_error));
    assert(virtual_memory.map_virtual_page(0x40003000, 0x11000,
        PageRead, &page_error));
    assert(!virtual_memory.write_virtual(0x40002FFE, denied_virtual_write));
    assert(virtual_memory.read_virtual(0x40002FFE, virtual_readback));
    assert(virtual_readback == virtual_initial); // failed cross-page write is atomic
    assert(!virtual_memory.read_virtual(0x40004000,
        std::span<std::uint8_t>(virtual_readback.data(), 1))); // unmapped page

    assert(virtual_memory.unmap_virtual_page(0x40003000));
    assert(virtual_memory.unmap_virtual_page(0x40002000));
    assert(virtual_memory.unmap_virtual_page(0x40001000));
    assert(virtual_memory.page_mapping_count() == 1);
    assert(!virtual_memory.unmap_virtual_page(0x40001000));
    assert(!virtual_memory.read_virtual(0x40000FFE, virtual_readback));
    // TLB caches repeated translations and invalidates after remapping.
    assert(virtual_memory.map_virtual_page(0x50000000, 0x10000,
        PageRead | PageWrite, &page_error));
    std::array<std::uint8_t, 2> tlb_probe{};
    assert(virtual_memory.read_virtual(0x50000000, tlb_probe));
    assert(virtual_memory.read_virtual(0x50000000, tlb_probe));
    assert(virtual_memory.tlb_misses() > 0);
    assert(virtual_memory.tlb_hits() > 0);
    assert(virtual_memory.unmap_virtual_page(0x50000000));
    assert(virtual_memory.map_virtual_page(0x50000000, 0x11000,
        PageRead | PageWrite, &page_error));
    assert(virtual_memory.read_virtual(0x50000000, tlb_probe));
    assert(tlb_probe[0] == 0x56 && tlb_probe[1] == 0x78);

    // Espresso instruction fetch can use virtual mappings and execute permissions.
    blueend::loader::RpxImage executable_image;
    executable_image.valid = true;
    blueend::loader::RpxLoadedSegment executable_segment;
    executable_segment.load_address = 0x20000;
    executable_segment.flags = 0x4; // executable backing
    executable_segment.bytes.assign(blueend::memory::kGuestPageSize, 0);
    executable_segment.bytes[0] = 0x38;
    executable_segment.bytes[1] = 0x60;
    executable_segment.bytes[2] = 0x00;
    executable_segment.bytes[3] = 0x05; // addi r3,r0,5
    executable_image.segments.push_back(std::move(executable_segment));
    blueend::memory::AddressSpace executable_memory;
    assert(executable_memory.map_image(std::move(executable_image)));
    assert(executable_memory.map_virtual_page(0x60000000, 0x20000,
        PageRead | PageExecute, &page_error));
    std::array<std::uint8_t, 4> fetched_instruction{};
    blueend::memory::VirtualAccessFault fetch_fault{};
    assert(executable_memory.read_virtual_executable(
        0x60000000, fetched_instruction, &fetch_fault));
    assert(fetch_fault == blueend::memory::VirtualAccessFault::None);

    blueend::cpu::EspressoState virtual_cpu;
    virtual_cpu.reset(0x60000000);
    virtual_cpu.virtual_memory_enabled = true;
    assert(blueend::cpu::execute_one(virtual_cpu, executable_memory) ==
        blueend::cpu::StepResult::Executed);
    assert(virtual_cpu.gpr[3] == 5u && virtual_cpu.pc == 0x60000004u);

    assert(executable_memory.map_virtual_page(0x60001000, 0x20000,
        PageRead, &page_error));
    assert(!executable_memory.read_virtual_executable(
        0x60001000, fetched_instruction, &fetch_fault));
    assert(fetch_fault == blueend::memory::VirtualAccessFault::PermissionDenied);
    virtual_cpu.pc = 0x60001000;
    assert(blueend::cpu::execute_one(virtual_cpu, executable_memory) ==
        blueend::cpu::StepResult::InstructionAccessFault);
    assert(virtual_cpu.pending_exception == blueend::cpu::Exception::InstructionStorage);
    assert(virtual_cpu.dar == 0x60001000u);
    assert(virtual_cpu.dsisr == static_cast<std::uint32_t>(
        blueend::memory::VirtualAccessFault::PermissionDenied));

    // Espresso lwz/stw data accesses route through the virtual page table.
    blueend::loader::RpxImage data_access_image;
    data_access_image.valid = true;
    blueend::loader::RpxLoadedSegment code_page;
    code_page.load_address = 0x30000;
    code_page.flags = 0x4;
    code_page.bytes.assign(blueend::memory::kGuestPageSize, 0);
    // lwz r4,0(r3); stw r4,4(r3), PowerPC big-endian encodings.
    const std::array<std::uint8_t, 8> load_store_code{
        0x80, 0x83, 0x00, 0x00, 0x90, 0x83, 0x00, 0x04};
    std::copy(load_store_code.begin(), load_store_code.end(), code_page.bytes.begin());
    blueend::loader::RpxLoadedSegment data_page;
    data_page.load_address = 0x31000;
    data_page.flags = 0x1;
    data_page.bytes.assign(blueend::memory::kGuestPageSize, 0);
    data_page.bytes[0] = 0x12;
    data_page.bytes[1] = 0x34;
    data_page.bytes[2] = 0x56;
    data_page.bytes[3] = 0x78;
    data_access_image.segments.push_back(std::move(code_page));
    data_access_image.segments.push_back(std::move(data_page));
    blueend::memory::AddressSpace data_access_memory;
    assert(data_access_memory.map_image(std::move(data_access_image)));
    assert(data_access_memory.map_virtual_page(0x61000000, 0x30000,
        PageRead | PageExecute, &page_error));
    assert(data_access_memory.map_virtual_page(0x71000000, 0x31000,
        PageRead | PageWrite, &page_error));
    blueend::cpu::EspressoState data_cpu;
    data_cpu.reset(0x61000000);
    data_cpu.virtual_memory_enabled = true;
    data_cpu.gpr[3] = 0x71000000;
    assert(blueend::cpu::execute_one(data_cpu, data_access_memory) ==
        blueend::cpu::StepResult::Executed);
    assert(data_cpu.gpr[4] == 0x12345678u);
    assert(data_cpu.pc == 0x61000004u);
    assert(blueend::cpu::execute_one(data_cpu, data_access_memory) ==
        blueend::cpu::StepResult::Executed);
    std::array<std::uint8_t, 4> stored_data{};
    assert(data_access_memory.read_virtual(0x71000004, stored_data));
    assert((stored_data == std::array<std::uint8_t, 4>{0x12, 0x34, 0x56, 0x78}));

    // An unmapped virtual data address records DAR/DSISR and raises Data Storage.
    data_cpu.pc = 0x61000000;
    data_cpu.gpr[3] = 0x72000000;
    assert(blueend::cpu::execute_one(data_cpu, data_access_memory) ==
        blueend::cpu::StepResult::ExceptionPending);
    assert(data_cpu.pending_exception == blueend::cpu::Exception::DataStorage);
    assert(data_cpu.dar == 0x72000000u);
    assert(data_cpu.memory_fault == blueend::cpu::MemoryFault::UnmappedPage);

    // A mapped but read-only virtual page reports permission denied for stw.
    assert(data_access_memory.map_virtual_page(0x72000000, 0x31000,
        PageRead, &page_error));
    data_cpu.pc = 0x61000004;
    data_cpu.gpr[3] = 0x72000000;
    data_cpu.gpr[4] = 0xDEADBEEFu;
    assert(blueend::cpu::execute_one(data_cpu, data_access_memory) ==
        blueend::cpu::StepResult::ExceptionPending);
    assert(data_cpu.pending_exception == blueend::cpu::Exception::DataStorage);
    assert(data_cpu.dar == 0x72000004u);
    assert(data_cpu.memory_fault == blueend::cpu::MemoryFault::PermissionDenied);

    // Misaligned lwz raises Alignment, not Data Storage, and records DAR.
    data_cpu.pc = 0x61000000;
    data_cpu.gpr[3] = 0x71000001;
    assert(blueend::cpu::execute_one(data_cpu, data_access_memory) ==
        blueend::cpu::StepResult::ExceptionPending);
    assert(data_cpu.pending_exception == blueend::cpu::Exception::Alignment);
    assert(data_cpu.memory_fault == blueend::cpu::MemoryFault::Alignment);
    assert(data_cpu.dar == 0x71000001u);

    // Virtual address wraparound is reported distinctly.
    std::array<std::uint8_t, 4> overflow_probe{};
    blueend::memory::VirtualAccessFault overflow_fault{};
    assert(!data_access_memory.read_virtual_checked(
        0xFFFFFFFEu, overflow_probe, &overflow_fault));
    assert(overflow_fault == blueend::memory::VirtualAccessFault::AddressOverflow);

    data_access_memory.clear();
    executable_memory.clear();
    virtual_memory.clear();
    assert(virtual_memory.page_mapping_count() == 0);

    blueend::memory::AddressSpace duplicate_memory;
    assert(duplicate_memory.map_image(loaded));
    assert(!duplicate_memory.map_image(loaded, &map_error));
    assert(!map_error.empty());
    guest_memory.clear();
    assert(guest_memory.region_count() == 0);

    // Invalid magic and truncated headers must be rejected.
    const auto invalid_rpx = root / "invalid.rpx";
    { std::ofstream out(invalid_rpx, std::ios::binary); out << "not an RPX"; }
    const auto invalid_result = blueend::loader::inspect_rpx(invalid_rpx);
    assert(!invalid_result.valid && !invalid_result.error.empty());
    const auto truncated_rpx = root / "truncated.rpx";
    write_bytes(truncated_rpx, std::vector<std::uint8_t>(valid_bytes.begin(), valid_bytes.begin() + 20));
    assert(!blueend::loader::inspect_rpx(truncated_rpx).valid);

    // A section table pointing beyond EOF and a section with an out-of-file payload fail.
    auto bad_table = valid_bytes;
    put32(bad_table, 32, 0xFFFFFFF0u);
    const auto bad_table_rpx = root / "bad-table.rpx";
    write_bytes(bad_table_rpx, bad_table);
    assert(!blueend::loader::inspect_rpx(bad_table_rpx).valid);
    auto bad_section = valid_bytes;
    put32(bad_section, 52 + 40 + 16, 0xFFFFFFF0u);
    const auto bad_section_rpx = root / "bad-section.rpx";
    write_bytes(bad_section_rpx, bad_section);
    assert(!blueend::loader::inspect_rpx(bad_section_rpx).valid);
    fs::remove_all(root, ec);
    return 0;
}
