#pragma once

#include "espresso_state.hpp"
#include "memory/address_space.hpp"
#include <cstdint>
#include <optional>

namespace blueend::cpu {
enum class ImmediateOpcode : std::uint8_t {
    AddImmediate, AddImmediateShifted, OrImmediate, OrImmediateShifted, AndImmediateRecord
};
struct DecodedImmediate {
    ImmediateOpcode opcode{};
    std::uint8_t destination{};
    std::uint8_t source{};
    std::uint16_t immediate{};
};
std::optional<DecodedImmediate> decode_immediate(std::uint32_t instruction) noexcept;
bool execute_immediate(EspressoState& state, std::uint32_t instruction) noexcept;
bool execute_rotate_immediate(EspressoState& state, std::uint32_t instruction) noexcept;

// D-form carry arithmetic: subfic, addic and addic.
bool execute_arithmetic_immediate(EspressoState& state, std::uint32_t instruction) noexcept;

// 32-bit signed/unsigned immediate comparisons (cmpi/cmpli).
bool execute_compare_immediate(EspressoState& state, std::uint32_t instruction) noexcept;
// 32-bit signed/unsigned register comparisons (cmp/cmpl).
bool execute_compare_xform(EspressoState& state, std::uint32_t instruction) noexcept;

bool execute_load_store(EspressoState& state, memory::AddressSpace& memory,
                        std::uint32_t instruction) noexcept;
// X-form indexed loads/stores: lbzx/lhzx/lhax/lwzx and stbx/sthx/stwx.
bool execute_load_store_xform(EspressoState& state, memory::AddressSpace& memory,
                              std::uint32_t instruction) noexcept;
// Initial XO/X-form integer operations; unsupported encodings return false.
bool execute_integer_xform(EspressoState& state, std::uint32_t instruction) noexcept;

// Initial I-form and B-form branch subset (b and bc), including AA and LK.
bool execute_branch(EspressoState& state, std::uint32_t instruction) noexcept;
} // namespace blueend::cpu
