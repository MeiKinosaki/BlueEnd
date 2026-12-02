#pragma once

#include "espresso_state.hpp"
#include "memory/address_space.hpp"
#include <cstdint>

namespace blueend::cpu {

enum class StepResult : std::uint8_t {
    Executed,
    MisalignedInstruction,
    InstructionAccessFault,
    ExceptionPending
};

// Fetch and execute one guest instruction. Exception vector dispatch is not
// included yet; faults are recorded in EspressoState::pending_exception.
StepResult execute_one(EspressoState& state, memory::AddressSpace& memory) noexcept;

// Save SRR0/SRR1, select the architectural vector and enter the exception handler.
bool dispatch_pending_exception(EspressoState& state) noexcept;
bool execute_return_from_interrupt(EspressoState& state, std::uint32_t instruction) noexcept;

} // namespace blueend::cpu
