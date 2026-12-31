#include "cpu/cpu.h"
#include <format>

namespace b2 {
// Keep formatting and exception construction out of every generated CPU file.
NativeBoundary::NativeBoundary(std::uint32_t address, std::string_view reason)
    : std::runtime_error(std::format("Native boundary at 0x{:08X}: {}", address, reason)), address(address) {}

GuestTrap::GuestTrap(unsigned vector,std::uint32_t address,std::uint32_t resume,std::uint32_t operand,bool write)
    : std::runtime_error(std::format("Guest exception {} at 0x{:08X}, {} 0x{:08X}",vector,address,write?"write":"read",operand)),
      vector(vector),address(address),resume(resume),operand(operand),write(write) {}

void Memory::invalid_access(std::uint32_t address,std::size_t size) {
    throw std::runtime_error(std::format("Guest memory access at 0x{:08X}, {} bytes, outside the mapped regions",address,size));
}

void unexpected_return(std::uint32_t address) {
    throw std::runtime_error(std::format("Unexpected return from call at 0x{:08X}",address));
}

void unbound_kernel(std::uint32_t ordinal,std::uint32_t address) {
    throw std::runtime_error(std::format("Unbound Xbox kernel ordinal {} at 0x{:08X}",ordinal,address));
}

void checkpoint(Cpu& cpu, std::uint32_t address) {
    cpu.eip = address;
    if (cpu.diagnostic) {
        auto& diagnostic = *cpu.diagnostic;
        if(address==diagnostic.break_address && !--diagnostic.break_hit)
            throw NativeBoundary(address,"execution diagnostic breakpoint reached");
        if (!diagnostic.remaining) throw NativeBoundary(address, "execution diagnostic budget exhausted");
        --diagnostic.remaining;
        diagnostic.reached_watch|=address==diagnostic.watch_address;
        diagnostic.history[diagnostic.visits++ % diagnostic.history.size()] = address;
    }
    if (cpu.preempt && !cpu.quantum_remaining) {
        cpu.quantum_remaining = 1024;
        cpu.preempt(cpu);
    }
}
}
