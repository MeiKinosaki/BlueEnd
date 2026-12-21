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
    // Each instruction starts with a fresh diagnostic; a previous fault must not
    // influence exception routing for the next instruction.
    state.memory_fault = MemoryFault::None;
    if (!state.instruction_address_aligned()) {
        state.memory_fault = MemoryFault::Alignment;
        state.dar = state.pc;
        state.pending_exception = Exception::Alignment;
        return StepResult::MisalignedInstruction;
    }
    std::array<std::uint8_t, 4> bytes{};
    if (state.virtual_memory_enabled) {
        memory::VirtualAccessFault fault{};
        if (!memory.read_virtual_executable(state.pc, bytes, &fault)) {
            state.dar = state.pc;
            state.memory_fault = static_cast<MemoryFault>(fault);
            state.dsisr = static_cast<std::uint32_t>(fault);
            state.pending_exception = Exception::InstructionStorage;
            return StepResult::InstructionAccessFault;
        }
    } else {
        if (!memory.is_executable(state.pc) || !memory.read(state.pc, bytes)) {
            state.dar = state.pc;
            state.memory_fault = MemoryFault::UnbackedPhysicalPage;
            state.dsisr = 0;
            state.pending_exception = Exception::InstructionStorage;
            return StepResult::InstructionAccessFault;
        }
    }

    const std::uint32_t instruction = read_be32(bytes);
    const std::uint32_t primary = instruction >> 26;
    bool executed = false;

    switch (primary) {
    case 8: case 12: case 13:
        executed = execute_arithmetic_immediate(state, instruction);
        break;
    case 10: case 11:
        executed = execute_compare_immediate(state, instruction);
        break;
    case 14: case 15: case 24: case 25: case 28:
        executed = execute_immediate(state, instruction);
        break;
    case 20: case 21: case 23:
        executed = execute_rotate_immediate(state, instruction);
        break;
    case 16: case 18:
        executed = execute_branch(state, instruction);
        break;
    case 19:
        // Privileged return-from-interrupt (rfi) is an instruction in the
        // XL-form group; route it before treating other opcode-19 forms as invalid.
        executed = execute_return_from_interrupt(state, instruction);
        break;
    case 31:
        executed = execute_load_store_xform(state, memory, instruction);
        if (!executed) executed = execute_compare_xform(state, instruction);
        if (!executed) executed = execute_integer_xform(state, instruction);
        break;
    case 32: case 34: case 36: case 38: case 40: case 42: case 44:
        executed = execute_load_store(state, memory, instruction);
        if (!executed) {
            if (state.memory_fault == MemoryFault::Alignment) {
                state.pending_exception = Exception::Alignment;
                return StepResult::ExceptionPending;
            }
            if (!state.virtual_memory_enabled)
                state.memory_fault = MemoryFault::UnbackedPhysicalPage;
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


bool execute_return_from_interrupt(EspressoState& state, std::uint32_t instruction) noexcept {
    if ((instruction >> 26) != 19u || ((instruction >> 1) & 0x3FFu) != 50u)
        return false;
    constexpr std::uint32_t kMsrPrivilege = 1u << 14;
    if ((state.msr & kMsrPrivilege) != 0u) return false;
    state.pc = state.srr0;
    state.msr = state.srr1;
    state.pending_exception = Exception::None;
    return true;
}

bool dispatch_pending_exception(EspressoState& state) noexcept {
    std::uint32_t vector = 0;
    switch (state.pending_exception) {
    case Exception::SystemCall: vector = 0xC00u; break;
    case Exception::DataStorage: vector = 0x300u; break;
    case Exception::InstructionStorage: vector = 0x400u; break;
    case Exception::ExternalInterrupt: vector = 0x500u; break;
    case Exception::Alignment: vector = 0x600u; break;
    case Exception::Program: vector = 0x700u; break;
    case Exception::FloatingPointUnavailable: vector = 0x800u; break;
    case Exception::Decrementer: vector = 0x900u; break;
    case Exception::FloatingPoint: vector = 0xF00u; break;
    case Exception::None: return false;
    }
    constexpr std::uint32_t kMsrEe = 1u << 15;
    constexpr std::uint32_t kMsrPr = 1u << 14;
    constexpr std::uint32_t kMsrFp = 1u << 13;
    constexpr std::uint32_t kMsrIle = 1u << 16;
    constexpr std::uint32_t kMsrIr = 1u << 5;
    constexpr std::uint32_t kMsrDr = 1u << 4;
    constexpr std::uint32_t kMsrIp = 1u << 6;
    state.srr0 = state.pc;
    state.srr1 = state.msr;
    const std::uint32_t prefix = (state.msr & kMsrIp) ? 0xFFF00000u : 0u;
    state.msr &= ~(kMsrEe | kMsrPr | kMsrFp | kMsrIle | kMsrIr | kMsrDr);
    state.pc = prefix + vector;
    state.pending_exception = Exception::None;
    return true;
}

} // namespace blueend::cpu
