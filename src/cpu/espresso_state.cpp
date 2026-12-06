#include "espresso_state.hpp"

namespace blueend::cpu {

void EspressoState::reset(std::uint32_t reset_vector) noexcept {
    gpr.fill(0);
    fpr.fill(0);
    pc = reset_vector;
    lr = 0;
    ctr = 0;
    cr = 0;
    xer = 0;
    msr = 0;
    fpscr = 0;
    srr0 = 0;
    srr1 = 0;
    dar = 0;
    dsisr = 0;
    pending_exception = Exception::None;
    virtual_memory_enabled = false;
    memory_fault = MemoryFault::None;
}

bool EspressoState::instruction_address_aligned() const noexcept {
    return (pc & 0x3u) == 0;
}

} // namespace blueend::cpu
