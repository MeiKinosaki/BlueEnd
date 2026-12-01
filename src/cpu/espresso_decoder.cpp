#include "espresso_decoder.hpp"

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
    case ImmediateOpcode::AddImmediate: {
        const std::uint32_t base = d.source == 0 ? 0u : source;
        result = base + sign_extend_16(d.immediate);
        state.gpr[d.destination] = result;
        break;
    }
    case ImmediateOpcode::AddImmediateShifted: {
        const std::uint32_t base = d.source == 0 ? 0u : source;
        result = base + (sign_extend_16(d.immediate) << 16);
        state.gpr[d.destination] = result;
        break;
    }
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

} // namespace blueend::cpu
