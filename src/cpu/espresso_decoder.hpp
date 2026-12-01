#pragma once

#include "espresso_state.hpp"
#include "memory/address_space.hpp"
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

std::optional<DecodedImmediate> decode_immediate(std::uint32_t instruction) noexcept;
bool execute_immediate(EspressoState& state, std::uint32_t instruction) noexcept;

// Initial D-form integer load/store subset. Memory accesses are big-endian.
// Returns false for unsupported instructions, alignment faults, or unmapped/
// protected memory; on failure the CPU state and guest memory remain unchanged.
bool execute_load_store(EspressoState& state, memory::AddressSpace& memory,
                        std::uint32_t instruction) noexcept;

} // namespace blueend::cpu
