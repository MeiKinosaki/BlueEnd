#include "espresso_executor.hpp"
#include "espresso_decoder.hpp"

#include <array>
#include <cstdint>

namespace blueend::cpu {
namespace {
std::uint32_t read_be32(const std::array<std::uint8_t, 4>& bytes) noexcept {
    return (static_cast<std::uint32_t>(bytes[0]) << 24) |
           (static_cast<std::uint32_t>(bytes[1]) << 16) |
           (static_cast<std::uint32_t>(bytes[2]) << 8) |
           static_cast<std::uint32_t>(bytes[3]);
}
}

StepResult execute_one(EspressoState& state, memory::AddressSpace& memory) noexcept {
    if (!state.instruction_address_aligned()) {
        state.pending_exception = Exception::Alignment;
        return StepResult::MisalignedInstruction;
    }
    if (!memory.is_executable(state.pc)) {
        state.pending_exception = Exception::InstructionStorage;
        return StepResult::InstructionAccessFault;
    }

    std::array<std::uint8_t, 4> bytes{};
    if (!memory.read(state.pc, bytes)) {
        state.pending_exception = Exception::InstructionStorage;
        return StepResult::InstructionAccessFault;
    }

    const std::uint32_t instruction = read_be32(bytes);
    const std::uint32_t primary = instruction >> 26;
    bool executed = false;

    switch (primary) {
    case 14: case 15: case 24: case 25: case 28:
        executed = execute_immediate(state, instruction);
        break;
    case 16: case 18:
        executed = execute_branch(state, instruction);
        break;
    case 31:
        executed = execute_integer_xform(state, instruction);
        break;
    case 32: case 34: case 36: case 38: case 40: case 42: case 44:
        executed = execute_load_store(state, memory, instruction);
        if (!executed) {
            state.pending_exception = Exception::DataStorage;
            return StepResult::ExceptionPending;
        }
        break;
    default:
        break;
    }

    if (!executed) {
        state.pending_exception = Exception::Program;
        return StepResult::ExceptionPending;
    }

    state.pending_exception = Exception::None;
    return StepResult::Executed;
}

} // namespace blueend::cpu
