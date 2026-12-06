#pragma once

#include <array>
#include <cstdint>

namespace blueend::cpu {

// Architectural exception identifiers. Dispatch and vector handling are implemented
// by later CPU execution stages; this type only records the pending cause.
enum class Exception : std::uint8_t {
    None,
    SystemCall,
    Program,
    ExternalInterrupt,
    Decrementer,
    DataStorage,
    InstructionStorage,
    Alignment,
    FloatingPointUnavailable,
    FloatingPoint
};

enum class MemoryFault : std::uint8_t {
    None,
    UnmappedPage,
    PermissionDenied,
    UnbackedPhysicalPage,
    AddressOverflow,
    Alignment
};

struct EspressoState {
    std::array<std::uint32_t, 32> gpr{};
    // Store raw 64-bit FPR contents to preserve exact guest bit patterns.
    std::array<std::uint64_t, 32> fpr{};

    std::uint32_t pc{};
    std::uint32_t lr{};
    std::uint32_t ctr{};
    std::uint32_t cr{};
    std::uint32_t xer{};
    std::uint32_t msr{};
    std::uint32_t fpscr{};

    std::uint32_t srr0{};
    std::uint32_t srr1{};
    std::uint32_t dar{};
    std::uint32_t dsisr{};
    Exception pending_exception{Exception::None};
    bool virtual_memory_enabled{};
    MemoryFault memory_fault{MemoryFault::None};

    void reset(std::uint32_t reset_vector = 0xFFF00100u) noexcept;
    bool instruction_address_aligned() const noexcept;
};

} // namespace blueend::cpu
