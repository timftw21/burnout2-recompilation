#include "cpu/cpu.h"
#include <format>

namespace b2 {
// Keep formatting and exception construction out of every generated CPU file.
NativeBoundary::NativeBoundary(std::uint32_t address, std::string_view reason)
    : std::runtime_error(std::format("Native boundary at 0x{:08X}: {}", address, reason)), address(address) {}

GuestTrap::GuestTrap(unsigned vector,std::uint32_t address,std::uint32_t resume,std::uint32_t operand,bool write)
    : std::runtime_error(std::format("Guest exception {} at 0x{:08X}, {} 0x{:08X}",vector,address,write?"write":"read",operand)),
      vector(vector),address(address),resume(resume),operand(operand),write(write) {}

void Memory::invalid_access(std::uint32_t address,bool write) {
    throw GuestTrap(14,0,0,address,write);
}

void Memory::protect(std::span<PageAccess> pages) {
    if(!pages.empty() && (pages.size()*4096!=bytes_.size() || (base_&4095)))
        throw std::runtime_error("Page table does not cover primary RAM");
    pages_=pages;primary_pages_=pages.empty()?nullptr:pages.data();protected_ram_=bytes_.data();
}
void Memory::protect(std::uint32_t base,std::uint32_t size,bool read,bool write) {
    const auto first=(base-base_)>>12,last=first+(size>>12);
    if((base|size)&4095 || last>pages_.size()) throw std::runtime_error("Invalid guest page range");
    for(auto i=last;i>first;--i) {
        auto& page=pages_[i-1];
        page.read=read?(i<pages_.size() && pages_[i].read?8192:4096):0;
        page.write=write?(i<pages_.size() && pages_[i].write?8192:4096):0;
    }
    if(first && size) {
        auto& prior=pages_[first-1];
        if(prior.read) prior.read=read?8192:4096;
        if(prior.write) prior.write=write?8192:4096;
    }
}
bool Memory::permitted(std::size_t offset,std::size_t size,bool write) const noexcept {
    const auto end=(offset+size-1)>>12;
    if(end>=pages_.size()) return false;
    for(auto i=offset>>12;i<=end;++i) if(!(write?pages_[i].write:pages_[i].read)) return false;
    return true;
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
