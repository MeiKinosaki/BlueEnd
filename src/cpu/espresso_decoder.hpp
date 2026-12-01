#pragma once

#include "espresso_state.hpp"
#include <cstdint>
#include <optional>

namespace blueend::cpu {

enum class ImmediateOpcode : std::uint8_t {
    AddImmediate,
    AddImmediateShifted,
    OrImmediate,
    OrImmediateShifted,
    AndImmediateRecord
};

struct DecodedImmediate {
    ImmediateOpcode opcode{};
    std::uint8_t destination{};
    std::uint8_t source{};
    std::uint16_t immediate{};
};

// Decodes the supported D-form immediate instruction subset.
std::optional<DecodedImmediate> decode_immediate(std::uint32_t instruction) noexcept;

// Executes one supported immediate instruction. Returns false for unsupported
// encodings and leaves the architectural state unchanged in that case.
bool execute_immediate(EspressoState& state, std::uint32_t instruction) noexcept;

} // namespace blueend::cpu
