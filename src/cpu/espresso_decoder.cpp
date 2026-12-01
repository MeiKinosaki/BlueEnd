#include "espresso_decoder.hpp"

namespace blueend::cpu {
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
    std::uint32_t target{};

    if (opcode == 18u) { // b / bl
        const auto displacement = sign_extend_branch(instruction & 0x03FFFFFCu, 26);
        const bool absolute = (instruction & 2u) != 0;
        if ((instruction & 1u) != 0) state.lr = fallthrough;
        target = absolute ? static_cast<std::uint32_t>(displacement)
                          : current_pc + static_cast<std::uint32_t>(displacement);
        state.pc = target;
        return true;
    }

    if (opcode == 16u) { // bc / bcl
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
        if (ctr_ok && condition_ok) {
            target = absolute ? static_cast<std::uint32_t>(displacement)
                              : current_pc + static_cast<std::uint32_t>(displacement);
            state.pc = target;
        } else {
            state.pc = fallthrough;
        }
        return true;
    }

    return false;
}
} // namespace blueend::cpu
