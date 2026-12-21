#include "espresso_decoder.hpp"

#include <array>
#include <bit>

namespace blueend::cpu {
namespace {
constexpr std::uint32_t kPrimaryOpcodeMask = 0xFC000000u;
constexpr unsigned kPrimaryOpcodeShift = 26;
constexpr unsigned kRegDShift = 21;
constexpr unsigned kRegAShift = 16;
constexpr std::uint32_t kXerSummaryOverflow = 0x80000000u;
constexpr std::uint32_t kCr0Mask = 0xF0000000u;

std::uint32_t sign_extend_16(std::uint16_t value) noexcept {
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(
        static_cast<std::int16_t>(value)));
}
void update_cr0(EspressoState& state, std::uint32_t value) noexcept {
    std::uint32_t field = (state.xer & kXerSummaryOverflow) ? 1u : 0u;
    const auto signed_value = static_cast<std::int32_t>(value);
    if (signed_value < 0) field |= 8u;
    else if (signed_value > 0) field |= 4u;
    else field |= 2u;
    state.cr = (state.cr & ~kCr0Mask) | (field << 28);
}
std::uint32_t effective_address(const EspressoState& state, std::uint8_t ra,
                                std::uint16_t immediate) noexcept {
    const auto base = ra == 0 ? 0u : state.gpr[ra];
    return base + sign_extend_16(immediate);
}
}

std::optional<DecodedImmediate> decode_immediate(std::uint32_t instruction) noexcept {
    const auto primary = (instruction & kPrimaryOpcodeMask) >> kPrimaryOpcodeShift;
    const auto rd = static_cast<std::uint8_t>((instruction >> kRegDShift) & 0x1Fu);
    const auto ra = static_cast<std::uint8_t>((instruction >> kRegAShift) & 0x1Fu);
    const auto immediate = static_cast<std::uint16_t>(instruction & 0xFFFFu);
    switch (primary) {
    case 14: return DecodedImmediate{ImmediateOpcode::AddImmediate, rd, ra, immediate};
    case 15: return DecodedImmediate{ImmediateOpcode::AddImmediateShifted, rd, ra, immediate};
    case 24: return DecodedImmediate{ImmediateOpcode::OrImmediate, ra, rd, immediate};
    case 25: return DecodedImmediate{ImmediateOpcode::OrImmediateShifted, ra, rd, immediate};
    case 28: return DecodedImmediate{ImmediateOpcode::AndImmediateRecord, ra, rd, immediate};
    default: return std::nullopt;
    }
}

bool execute_immediate(EspressoState& state, std::uint32_t instruction) noexcept {
    const auto decoded = decode_immediate(instruction);
    if (!decoded) return false;
    const auto& d = *decoded;
    const std::uint32_t source = state.gpr[d.source];
    std::uint32_t result = 0;
    switch (d.opcode) {
    case ImmediateOpcode::AddImmediate:
        result = (d.source == 0 ? 0u : source) + sign_extend_16(d.immediate);
        state.gpr[d.destination] = result;
        break;
    case ImmediateOpcode::AddImmediateShifted:
        result = (d.source == 0 ? 0u : source) + (sign_extend_16(d.immediate) << 16);
        state.gpr[d.destination] = result;
        break;
    case ImmediateOpcode::OrImmediate:
        result = source | d.immediate;
        state.gpr[d.destination] = result;
        break;
    case ImmediateOpcode::OrImmediateShifted:
        result = source | (static_cast<std::uint32_t>(d.immediate) << 16);
        state.gpr[d.destination] = result;
        break;
    case ImmediateOpcode::AndImmediateRecord:
        result = source & d.immediate;
        state.gpr[d.destination] = result;
        update_cr0(state, result);
        break;
    }
    state.pc += 4u;
    return true;
}

bool execute_arithmetic_immediate(EspressoState& state, std::uint32_t instruction) noexcept {
    const auto opcode = instruction >> 26;
    if (opcode != 8u && opcode != 12u && opcode != 13u) return false; // subfic, addic, addic.
    const auto rt = static_cast<unsigned>((instruction >> 21) & 0x1Fu);
    const auto ra = static_cast<unsigned>((instruction >> 16) & 0x1Fu);
    const auto immediate = sign_extend_16(static_cast<std::uint16_t>(instruction));
    const auto lhs = state.gpr[ra];
    std::uint32_t result = 0;
    bool carry = false;
    if (opcode == 8u) {
        // subfic: rD = sign-extended immediate - rA; CA means no borrow.
        const auto minuend = immediate;
        result = minuend - lhs;
        carry = minuend >= lhs;
    } else {
        // addic/addic.: rD = rA + sign-extended immediate; CA is carry-out.
        const auto wide = static_cast<std::uint64_t>(lhs) +
                          static_cast<std::uint64_t>(immediate);
        result = static_cast<std::uint32_t>(wide);
        carry = (wide >> 32) != 0;
    }
    constexpr std::uint32_t kXerCarry = 1u << 29;
    if (carry) state.xer |= kXerCarry;
    else state.xer &= ~kXerCarry;
    state.gpr[rt] = result;
    if (opcode == 13u) update_cr0(state, result);
    state.pc += 4u;
    return true;
}

bool execute_compare_immediate(EspressoState& state, std::uint32_t instruction) noexcept {
    const auto opcode = instruction >> 26;
    if (opcode != 10u && opcode != 11u) return false; // cmpli / cmpi
    const auto bf = static_cast<unsigned>((instruction >> 23) & 0x7u);
    const bool is_64 = ((instruction >> 21) & 1u) != 0;
    if (is_64) return false; // Espresso is 32-bit; reject unsupported L=1 form.
    const auto ra = static_cast<unsigned>((instruction >> 16) & 0x1Fu);
    const auto lhs = state.gpr[ra];
    const auto immediate = static_cast<std::uint16_t>(instruction & 0xFFFFu);
    const std::uint32_t rhs = opcode == 11u ? sign_extend_16(immediate)
                                            : static_cast<std::uint32_t>(immediate);
    std::uint32_t field = (state.xer & kXerSummaryOverflow) ? 1u : 0u;
    if (opcode == 11u) {
        const auto a = static_cast<std::int32_t>(lhs);
        const auto b = static_cast<std::int32_t>(rhs);
        if (a < b) field |= 8u;
        else if (a > b) field |= 4u;
        else field |= 2u;
    } else {
        if (lhs < rhs) field |= 8u;
        else if (lhs > rhs) field |= 4u;
        else field |= 2u;
    }
    const auto shift = 28u - (bf * 4u);
    const auto mask = 0xFu << shift;
    state.cr = (state.cr & ~mask) | (field << shift);
    state.pc += 4u;
    return true;
}

bool execute_compare_xform(EspressoState& state, std::uint32_t instruction) noexcept {
    if ((instruction >> 26) != 31u) return false;
    const auto xo = (instruction >> 1) & 0x3FFu;
    if (xo != 0u && xo != 32u) return false; // cmp / cmpl
    const auto bf = static_cast<unsigned>((instruction >> 23) & 0x7u);
    if (((instruction >> 21) & 1u) != 0u) return false; // 64-bit compare is not supported.
    const auto ra = static_cast<unsigned>((instruction >> 16) & 0x1Fu);
    const auto rb = static_cast<unsigned>((instruction >> 11) & 0x1Fu);
    const auto lhs = state.gpr[ra];
    const auto rhs = state.gpr[rb];
    std::uint32_t field = (state.xer & kXerSummaryOverflow) ? 1u : 0u;
    if (xo == 0u) {
        const auto a = static_cast<std::int32_t>(lhs);
        const auto b = static_cast<std::int32_t>(rhs);
        if (a < b) field |= 8u;
        else if (a > b) field |= 4u;
        else field |= 2u;
    } else {
        if (lhs < rhs) field |= 8u;
        else if (lhs > rhs) field |= 4u;
        else field |= 2u;
    }
    const auto shift = 28u - (bf * 4u);
    const auto mask = 0xFu << shift;
    state.cr = (state.cr & ~mask) | (field << shift);
    state.pc += 4u;
    return true;
}

bool execute_load_store(EspressoState& state, memory::AddressSpace& memory,
                        std::uint32_t instruction) noexcept {
    const auto primary = (instruction & kPrimaryOpcodeMask) >> kPrimaryOpcodeShift;
    const auto reg = static_cast<std::uint8_t>((instruction >> kRegDShift) & 0x1Fu);
    const auto ra = static_cast<std::uint8_t>((instruction >> kRegAShift) & 0x1Fu);
    const auto imm = static_cast<std::uint16_t>(instruction & 0xFFFFu);
    const auto address = effective_address(state, ra, imm);

    enum class Kind { Load, Store };
    Kind kind{};
    std::size_t width{};
    bool sign_extend = false;
    switch (primary) {
    case 32: kind = Kind::Load; width = 4; break; // lwz
    case 34: kind = Kind::Load; width = 1; break; // lbz
    case 40: kind = Kind::Load; width = 2; break; // lhz
    case 42: kind = Kind::Load; width = 2; sign_extend = true; break; // lha
    case 36: kind = Kind::Store; width = 4; break; // stw
    case 38: kind = Kind::Store; width = 1; break; // stb
    case 44: kind = Kind::Store; width = 2; break; // sth
    default: return false;
    }

    if ((width == 2 && (address & 1u)) || (width == 4 && (address & 3u))) {
        state.dar = address;
        state.memory_fault = MemoryFault::Alignment;
        return false;
    }

    std::array<std::uint8_t, 4> bytes{};
    if (kind == Kind::Load) {
        const auto output = std::span<std::uint8_t>(bytes.data(), width);
        memory::VirtualAccessFault access_fault{};
        const bool read_ok = state.virtual_memory_enabled
            ? memory.read_virtual_checked(address, output, &access_fault)
            : memory.read(address, output);
        if (!read_ok) {
            if (state.virtual_memory_enabled) {
                state.dar = address;
                state.memory_fault = static_cast<MemoryFault>(access_fault);
            }
            return false;
        }
        std::uint32_t value = 0;
        for (std::size_t i = 0; i < width; ++i)
            value = (value << 8) | bytes[i];
        if (sign_extend && (value & 0x8000u))
            value |= 0xFFFF0000u;
        state.gpr[reg] = value;
    } else {
        const auto value = state.gpr[reg];
        for (std::size_t i = 0; i < width; ++i)
            bytes[i] = static_cast<std::uint8_t>(value >> ((width - 1 - i) * 8));
        const auto input = std::span<const std::uint8_t>(bytes.data(), width);
        memory::VirtualAccessFault access_fault{};
        const bool write_ok = state.virtual_memory_enabled
            ? memory.write_virtual_checked(address, input, &access_fault)
            : memory.write(address, input);
        if (!write_ok) {
            if (state.virtual_memory_enabled) {
                state.dar = address;
                state.memory_fault = static_cast<MemoryFault>(access_fault);
            }
            return false;
        }
    }
    state.pc += 4u;
    return true;
}


bool execute_load_store_xform(EspressoState& state, memory::AddressSpace& memory,
                              std::uint32_t instruction) noexcept {
    if ((instruction >> 26) != 31u) return false;
    const auto xo = (instruction >> 1) & 0x3FFu;
    enum class Kind { Load, Store };
    Kind kind{};
    std::size_t width{};
    bool sign_extend = false;
    switch (xo) {
    case 23: kind = Kind::Load; width = 4; break; // lwzx
    case 87: kind = Kind::Load; width = 1; break; // lbzx
    case 279: kind = Kind::Load; width = 2; break; // lhzx
    case 343: kind = Kind::Load; width = 2; sign_extend = true; break; // lhax
    case 151: kind = Kind::Store; width = 4; break; // stwx
    case 215: kind = Kind::Store; width = 1; break; // stbx
    case 407: kind = Kind::Store; width = 2; break; // sthx
    default: return false;
    }

    const auto reg = static_cast<unsigned>((instruction >> 21) & 0x1Fu);
    const auto ra = static_cast<unsigned>((instruction >> 16) & 0x1Fu);
    const auto rb = static_cast<unsigned>((instruction >> 11) & 0x1Fu);
    const auto base = ra == 0u ? 0u : state.gpr[ra];
    const auto address = base + state.gpr[rb];

    if ((width == 2u && (address & 1u)) || (width == 4u && (address & 3u))) {
        state.dar = address;
        state.memory_fault = MemoryFault::Alignment;
        return false;
    }

    std::array<std::uint8_t, 4> bytes{};
    if (kind == Kind::Load) {
        const auto output = std::span<std::uint8_t>(bytes.data(), width);
        memory::VirtualAccessFault fault{};
        const bool ok = state.virtual_memory_enabled
            ? memory.read_virtual_checked(address, output, &fault)
            : memory.read(address, output);
        if (!ok) {
            if (state.virtual_memory_enabled) {
                state.dar = address;
                state.memory_fault = static_cast<MemoryFault>(fault);
            }
            return false;
        }
        std::uint32_t value = 0;
        for (std::size_t i = 0; i < width; ++i)
            value = (value << 8u) | bytes[i];
        if (sign_extend && (value & 0x8000u) != 0u) value |= 0xFFFF0000u;
        state.gpr[reg] = value;
    } else {
        const auto value = state.gpr[reg];
        for (std::size_t i = 0; i < width; ++i)
            bytes[i] = static_cast<std::uint8_t>(value >> ((width - 1u - i) * 8u));
        const auto input = std::span<const std::uint8_t>(bytes.data(), width);
        memory::VirtualAccessFault fault{};
        const bool ok = state.virtual_memory_enabled
            ? memory.write_virtual_checked(address, input, &fault)
            : memory.write(address, input);
        if (!ok) {
            if (state.virtual_memory_enabled) {
                state.dar = address;
                state.memory_fault = static_cast<MemoryFault>(fault);
            }
            return false;
        }
    }
    state.pc += 4u;
    return true;
}

namespace {
std::int32_t sign_extend_branch(std::uint32_t value, unsigned bits) noexcept {
    const std::uint32_t sign = 1u << (bits - 1u);
    const std::uint32_t mask = (1u << bits) - 1u;
    value &= mask;
    return static_cast<std::int32_t>((value ^ sign) - sign);
}
}

bool execute_branch(EspressoState& state, std::uint32_t instruction) noexcept {
    const auto opcode = instruction >> 26;
    const auto current_pc = state.pc;
    const auto fallthrough = current_pc + 4u;
    if (opcode == 18u) {
        const auto displacement = sign_extend_branch(instruction & 0x03FFFFFCu, 26);
        const bool absolute = (instruction & 2u) != 0;
        if ((instruction & 1u) != 0) state.lr = fallthrough;
        state.pc = absolute ? static_cast<std::uint32_t>(displacement)
                            : current_pc + static_cast<std::uint32_t>(displacement);
        return true;
    }
    if (opcode == 16u) {
        const auto bo = static_cast<std::uint8_t>((instruction >> 21) & 0x1Fu);
        const auto bi = static_cast<std::uint8_t>((instruction >> 16) & 0x1Fu);
        const auto displacement = sign_extend_branch(instruction & 0x0000FFFCu, 16);
        const bool absolute = (instruction & 2u) != 0;
        const bool link = (instruction & 1u) != 0;
        bool ctr_ok = true;
        if ((bo & 0x04u) == 0) {
            --state.ctr;
            ctr_ok = ((state.ctr != 0u) != ((bo & 0x02u) != 0));
        }
        bool condition_ok = true;
        if ((bo & 0x10u) == 0) {
            const bool cr_bit = ((state.cr >> (31u - bi)) & 1u) != 0;
            condition_ok = cr_bit == ((bo & 0x08u) != 0);
        }
        if (link) state.lr = fallthrough;
        if (ctr_ok && condition_ok)
            state.pc = absolute ? static_cast<std::uint32_t>(displacement)
                                : current_pc + static_cast<std::uint32_t>(displacement);
        else state.pc = fallthrough;
        return true;
    }
    return false;
}

namespace {
constexpr std::uint32_t kXerCarryBit = 1u << 29;

std::uint32_t rotate_mask(std::uint32_t begin, std::uint32_t end) noexcept {
    std::uint32_t mask = 0;
    for (std::uint32_t bit = 0; bit < 32; ++bit) {
        const bool selected = begin <= end
            ? (bit >= begin && bit <= end)
            : (bit >= begin || bit <= end);
        if (selected) mask |= (1u << (31u - bit));
    }
    return mask;
}

void set_carry(EspressoState& state, bool carry) noexcept {
    if (carry) state.xer |= kXerCarryBit;
    else state.xer &= ~kXerCarryBit;
}
}

bool execute_rotate_immediate(EspressoState& state, std::uint32_t instruction) noexcept {
    const auto opcode = instruction >> 26;
    if (opcode != 20u && opcode != 21u && opcode != 23u) return false;
    const auto rs = static_cast<unsigned>((instruction >> 21) & 0x1Fu);
    const auto ra = static_cast<unsigned>((instruction >> 16) & 0x1Fu);
    const auto shift_field = static_cast<unsigned>((instruction >> 11) & 0x1Fu);
    const auto mb = static_cast<unsigned>((instruction >> 6) & 0x1Fu);
    const auto me = static_cast<unsigned>((instruction >> 1) & 0x1Fu);
    const auto shift = opcode == 23u
        ? static_cast<unsigned>(state.gpr[shift_field] & 0x1Fu)
        : shift_field;
    const auto rotated = std::rotl(state.gpr[rs], static_cast<int>(shift));
    const auto mask = rotate_mask(mb, me);
    const auto selected = rotated & mask;
    std::uint32_t result = selected;
    if (opcode == 20u)
        result = (state.gpr[ra] & ~mask) | selected; // rlwimi
    state.gpr[ra] = result;
    if ((instruction & 1u) != 0) update_cr0(state, result);
    state.pc += 4u;
    return true;
}

bool execute_integer_xform(EspressoState& state, std::uint32_t instruction) noexcept {
    if ((instruction >> 26) != 31u) return false;
    const auto rs_rt = static_cast<std::uint8_t>((instruction >> 21) & 0x1Fu);
    const auto ra = static_cast<std::uint8_t>((instruction >> 16) & 0x1Fu);
    const auto rb = static_cast<std::uint8_t>((instruction >> 11) & 0x1Fu);
    const auto xo = (instruction >> 1) & 0x3FFu;
    const bool record = (instruction & 1u) != 0;
    const std::uint32_t a = state.gpr[rs_rt];
    const std::uint32_t b = state.gpr[rb];
    std::uint32_t result = 0;
    std::uint8_t destination = rs_rt;
    const auto lhs = state.gpr[ra];
    const auto carry_in = (state.xer & kXerCarryBit) != 0u ? 1u : 0u;
    std::uint64_t wide = 0;
    switch (xo) {
    case 266: result = lhs + b; break; // add RT,RA,RB
    case 8: // subfc RT,RA,RB
        wide = static_cast<std::uint64_t>(b) +
               static_cast<std::uint64_t>(static_cast<std::uint32_t>(~lhs)) + 1u;
        result = static_cast<std::uint32_t>(wide);
        set_carry(state, (wide >> 32) != 0u);
        break;
    case 10: // addc RT,RA,RB
        wide = static_cast<std::uint64_t>(lhs) + b;
        result = static_cast<std::uint32_t>(wide);
        set_carry(state, (wide >> 32) != 0u);
        break;
    case 40: result = b - lhs; break; // subf RT,RA,RB
    case 104: result = 0u - lhs; break; // neg RT,RA
    case 136: // subfe RT,RA,RB = RB + ~RA + CA
        wide = static_cast<std::uint64_t>(b) +
               static_cast<std::uint64_t>(~lhs) + carry_in;
        result = static_cast<std::uint32_t>(wide);
        set_carry(state, (wide >> 32) != 0u);
        break;
    case 138: // adde RT,RA,RB = RA + RB + CA
        wide = static_cast<std::uint64_t>(lhs) + b + carry_in;
        result = static_cast<std::uint32_t>(wide);
        set_carry(state, (wide >> 32) != 0u);
        break;
    case 200: // subfze RT,RA = ~RA + CA
        wide = static_cast<std::uint64_t>(~lhs) + carry_in;
        result = static_cast<std::uint32_t>(wide);
        set_carry(state, (wide >> 32) != 0u);
        break;
    case 202: // addze RT,RA = RA + CA
        wide = static_cast<std::uint64_t>(lhs) + carry_in;
        result = static_cast<std::uint32_t>(wide);
        set_carry(state, (wide >> 32) != 0u);
        break;
    case 235: result = static_cast<std::uint32_t>(
                    static_cast<std::uint64_t>(lhs) * b); break; // mullw
    case 26: destination = ra; result = std::countl_zero(a); break; // cntlzw
    case 28: destination = ra; result = a & b; break; // and
    case 60: destination = ra; result = a & ~b; break; // andc
    case 124: destination = ra; result = ~(a | b); break; // nor
    case 284: destination = ra; result = ~(a ^ b); break; // eqv
    case 316: destination = ra; result = a ^ b; break; // xor
    case 412: destination = ra; result = a | ~b; break; // orc
    case 444: destination = ra; result = a | b; break; // or
    case 476: destination = ra; result = ~(a & b); break; // nand
    case 954: destination = ra; result = static_cast<std::uint32_t>(
                    static_cast<std::int32_t>(static_cast<std::int8_t>(a))); break; // extsb
    case 922: destination = ra; result = static_cast<std::uint32_t>(
                    static_cast<std::int32_t>(static_cast<std::int16_t>(a))); break; // extsh
    case 24: {
        destination = ra;
        const auto shift = b & 0x3Fu;
        result = shift >= 32 ? 0u : a << shift;
        break;
    }
    case 536: {
        destination = ra;
        const auto shift = b & 0x3Fu;
        result = shift >= 32 ? 0u : a >> shift;
        break;
    }
    default: return false;
    }
    state.gpr[destination] = result;
    if (record) update_cr0(state, result);
    state.pc += 4u;
    return true;
}

} // namespace blueend::cpu
