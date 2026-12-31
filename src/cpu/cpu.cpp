#include "cpu/cpu.h"
#include <algorithm>
#include <cmath>

namespace b2 {
bool handle_fault(Cpu& cpu,const GuestTrap& trap,std::uint32_t instruction,std::uint32_t next) {
    cpu.eip=instruction;
    const GuestTrap fault(trap.vector,instruction,instruction,trap.operand,trap.write);
    HostFloatingScope host(cpu.floating);
    if(!cpu.kernel || !cpu.kernel->exception || !cpu.kernel->exception(cpu.kernel->context,cpu,fault)) throw fault;
    if(cpu.eip!=instruction && cpu.eip!=next)
        throw NativeBoundary(cpu.eip,"exception resumed outside the faulting instruction and its continuation");
    return cpu.eip==instruction;
}

void title_hud_widget(Cpu& cpu,Memory& memory) {
    auto& layout=*cpu.hud_layout;
    const auto object=cpu.registers[ecx];
    for(unsigned i=0;i<32;++i) {
        if(memory.load<std::uint32_t>(0x3D8580+i*4)!=object) continue;
        const auto first=memory.load<std::uint32_t>(object+8);
        const auto next=i==31?33U:memory.load<std::uint32_t>(memory.load<std::uint32_t>(0x3D8584+i*4)+8);
        if(first>=next || next>layout.anchors.size()) throw NativeBoundary(cpu.eip,"invalid HUD widget range");
        const auto method=memory.load<std::uint32_t>(memory.load<std::uint32_t>(object)+4);
        // World markers and the split divider use scene/screen coordinates.
        if(method==0x1F790 || method==0x24080) break;
        auto anchor=std::bit_cast<float>(memory.load<std::uint32_t>(cpu.registers[esp]));
        // All mode layouts share these authored right-column left edges:
        // full view, standard split, and the two native-wide split panes.
        // Anchor the column's right edge regardless of which widget uses it.
        for(const auto column:{0x4D2158U,0x4D207CU,0x4D1F68U,0x4D1FE4U})
            if(anchor==std::bit_cast<float>(memory.load<std::uint32_t>(column))) {
                anchor+=std::bit_cast<float>(memory.load<std::uint32_t>(0x2B08D4))*
                    std::bit_cast<float>(memory.load<std::uint32_t>(cpu.registers[esp]+8));
                break;
            }
        // Lesson targets ignore the caller's x and use their own right edge.
        if(method==0x21F50) anchor=std::bit_cast<float>(memory.load<std::uint32_t>(0x4D4884));
        for(auto index=first;index<next;++index) {layout.anchors[index]=anchor;layout.active|=1ULL<<index;}
        break;
    }
}
float title_outline_x(const Cpu& cpu,float x) {
    // Widescreen can shrink an outline below one guest pixel. Fractional
    // offsets can then cover different columns on either side of the glyph.
    // Round the distance up to a whole render pixel before restoring the sign,
    // without widening past the original offset or moving the glyph itself.
    const auto draw=cpu.hud_layout?cpu.hud_layout->draw_scale:1.0f;
    const auto magnitude=std::fabs(x);
    if(!(draw>0) || draw>=1 || !std::isfinite(x) || magnitude>=1) return x;
    // Called inside the x87 operand sequence: SSE only, with the host's default rounding.
    const auto mxcsr=_mm_getcsr();_mm_setcsr(0x1F80);
    const auto scale=std::max(1.0f,cpu.hud_layout->pixel_scale);
    const auto resolved=std::ceil(magnitude*scale)/scale;
    const auto result=std::copysign(std::min(magnitude/draw,std::max(magnitude,resolved)),x);
    _mm_setcsr(mxcsr);
    return result;
}
bool title_hud_gauges(Memory& memory) {
    const auto ram=memory.primary();
    const auto manager=ram.load<std::uint32_t>(0x3D8570);
    if(!manager) return false;
    const auto list=ram.load<std::uint32_t>(manager+0x3C),count=ram.load<std::uint32_t>(manager+0x40);
    // 1AA10 installs the two tachometers followed by the two boost meters.
    // C1440 skips queues with bit 0 set or an empty node chain.
    for(unsigned i=0;i<4;++i) {
        const auto widget=ram.load<std::uint32_t>(0x3D8580+i*4);
        if(!widget) continue;
        const auto index=ram.load<std::uint32_t>(widget+8);
        if(index>=count) continue;
        const auto queue=list+index*16;
        if(!(ram.load<std::uint32_t>(queue)&1) && ram.load<std::uint32_t>(queue+8)!=UINT32_MAX) return true;
    }
    return false;
}
// The original loop (11036..11161) runs one step per frame and never catches up. Replay
// up to a quarter second of missed steps for slow frames; drop longer host stalls, such
// as a dragged window, an open file picker or a sleeping PC.
static std::uint64_t due_steps(std::uint64_t elapsed,std::uint64_t frequency,unsigned rate) {
    return std::min<std::uint64_t>(elapsed/frequency,rate/4);
}
void title_timing(Cpu& cpu,Memory& memory,std::uint32_t next_scene) {
    auto& timing=*cpu.game_timing;
    constexpr std::uint64_t frequency=733333333;
    const auto scene=memory.load<std::uint32_t>(0x34AB5C);
    const auto loading=scene?memory.load<std::uint32_t>(scene+0x10):0;
    // 1114E keeps the requested scene in EDI until 11080 switches scenes.
    // The outgoing update may already have released its models and returned
    // without a flip. Run the switch before allowing another draw-only frame.
    const bool changed=!timing.started || next_scene!=scene || scene!=timing.scene || loading!=timing.loading;
    if(changed) title_presentation(cpu,memory,0);
    if(changed || !timing.pending) {
        const auto cycles=read_timestamp(cpu);
        const auto rate=memory.load<std::uint32_t>(0x352720)?50U:60U;
        // Physics, replay input, ghost samples and sound events all consume
        // original fixed steps. Only their scheduling follows the host clock.
        // Scene/loading transitions start a fresh schedule, excluding load time. It starts half a step into the
        // first update: a presentation paced at the original rate then keeps every frame far from a step
        // boundary, so timing jitter cannot produce 0- and 2-update frames.
        const auto elapsed=changed?frequency+frequency/2:timing.remainder+(cycles-timing.last_cycles)*rate;
        timing.pending=due_steps(elapsed,frequency,rate);timing.remainder=elapsed%frequency;
        timing.last_cycles=cycles;timing.started=true;
        timing.scene=scene;timing.loading=loading;
    }
    timing.update=timing.pending!=0;
    if(timing.update) {--timing.pending;++timing.step;}
    timing.render=timing.pending==0;
}
void title_loading(Cpu& cpu,Memory& memory,bool update) {
    auto& timing=*cpu.game_timing;
    constexpr std::uint64_t frequency=733333333;
    HostFloatingScope floating(cpu.floating);
    if(!update) {
        const auto cycles=read_timestamp(cpu);
        const auto rate=memory.load<std::uint32_t>(0x352720)?50U:60U;
        const auto elapsed=timing.loading_started?cycles-timing.loading_cycles:frequency/rate;
        const auto accumulated=timing.loading_started?timing.loading_remainder+elapsed*rate:frequency+frequency/2;
        if(!timing.loading_started) timing.loading_fade_error=0;
        timing.loading_steps=static_cast<std::uint32_t>(due_steps(accumulated,frequency,rate));
        timing.loading_remainder=accumulated%frequency;
        timing.loading_delta=float(double(elapsed)/frequency);
        timing.loading_cycles=cycles;timing.loading_started=true;
        return;
    }
    // Loading also runs in blocking scene constructors, outside the main loop.
    // Its UI consumes original fixed steps on a separate clock; the fade uses
    // elapsed display time. Never modify the gameplay delta at 598188.
    const auto saved=cpu;
    for(unsigned i=0;i<timing.loading_steps;++i) {
        const auto stack=saved.registers[esp]-0x1000;
        memory.store<std::uint32_t>(stack,0xADE3D);
        cpu.registers[esp]=stack;cpu.registers[ecx]=0x4CB2C8;
        invoke_native(cpu,memory,0x3F6F0);
    }
    const auto quantum=cpu.quantum_remaining;
    cpu=saved;cpu.quantum_remaining=quantum;
}
std::uint32_t title_loading_fade(Cpu& cpu,Memory& memory) {
    HostFloatingScope floating(cpu.floating);
    auto& timing=*cpu.game_timing;
    // ADE20 copies the last display, then subtracts an integer RGB amount.
    // Preserve its original 8 (NTSC) / 10 (PAL) units per normal frame,
    // carrying fractional units instead of discarding them on short displays.
    const auto rate=memory.load<std::uint32_t>(0x352720)?50U:60U;
    const auto original=std::trunc(double(std::bit_cast<float>(memory.load<std::uint32_t>(0x598188)))*510);
    const auto amount=original*rate*timing.loading_delta+timing.loading_fade_error;
    const auto whole=std::floor(amount+0.5);
    timing.loading_fade_error=amount-whole;
    return static_cast<std::uint32_t>(std::clamp(whole,0.0,255.0));
}
std::uint32_t title_traffic_fade(Cpu& cpu,Memory& memory,std::uint32_t vehicle) {
    const auto ram=memory.primary();
    // 9B380 used the simulation's player-distance cache for body opacity,
    // but its LOD and wheels use the active camera (9BEBC and C3180).
    // A detached Crash flyover can therefore see a nearby car fading away.
    const auto camera=ram.load<std::uint32_t>(ram.load<std::uint32_t>(0x443EB0));
    const auto position=ram.load<std::uint32_t>(camera+4)+0x40;
    std::array<float,3> car,view;
    std::memcpy(car.data(),ram.access(vehicle+0x30,sizeof(car)),sizeof(car));
    std::memcpy(view.data(),ram.access(position,sizeof(view)),sizeof(view));
    const auto original_end=std::bit_cast<float>(ram.load<std::uint32_t>(0x2C1ACC));
    const auto original_width=std::bit_cast<float>(ram.load<std::uint32_t>(0x2C1AD0));
    const auto limit=std::bit_cast<float>(ram.load<std::uint32_t>(0x2C1B64));
    // All guest reads precede this non-throwing scalar SIMD calculation. Keep
    // x87 resident instead of saving/restoring its whole stack for every car.
    const auto mxcsr=_mm_getcsr();_mm_setcsr(0x1F80);
    // Match the extended display list, bounded by the original traffic pool's
    // 750-unit lifetime. Physics and traffic spawning keep their own ranges.
    const auto end=std::min(original_end*cpu.draw_distance,limit),width=original_width*cpu.draw_distance;
    float squared=0;
    for(unsigned axis=0;axis<3;++axis) {const auto delta=car[axis]-view[axis];squared+=delta*delta;}
    const auto start=end-width;
    // Most visible traffic needs neither a square root nor a division.
    const auto alpha=squared<=start*start?1.f:squared>=end*end?0.f:
        (end-_mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(squared))))/width;
    _mm_setcsr(mxcsr);
    return std::bit_cast<std::uint32_t>(alpha);
}
bool title_traffic_visible(Cpu& cpu,Memory& memory,std::uint32_t vehicle,std::uint32_t views,unsigned view) {
    const auto ram=memory.primary();
    if(ram.load<std::uint8_t>(vehicle+0x101)&(1U<<view)) return true;
    if(cpu.draw_distance<=1 || !ram.load<std::uint32_t>(views+view*0x60+0x10)) return false;
    // Use the distance 9E950 just measured for this active view. Only its final
    // render-list tests change; collision/nearby lists and lifetime flags do not.
    const auto id=ram.load<std::uint16_t>(vehicle+0x10C);
    const auto distance=std::bit_cast<float>(ram.load<std::uint32_t>(0x4B30A0+(id+view*0xFE)*4));
    const auto end=std::bit_cast<float>(ram.load<std::uint32_t>(0x2C1B60));
    const auto limit=std::bit_cast<float>(ram.load<std::uint32_t>(0x2C1B64));
    const auto mxcsr=_mm_getcsr();_mm_setcsr(0x1F80);
    const bool visible=distance<std::min(end*cpu.draw_distance,limit);
    _mm_setcsr(mxcsr);
    return visible;
}
void skip_title_intro(Cpu& cpu,Memory& memory) {
    if(!cpu.skip_intro || memory.load<std::uint32_t>(0x4CCAA8)!=19) return;
    const auto intro=cpu.registers[ecx];
    if(memory.load<std::uint32_t>(intro+8)>=5) return;
    // Finish the last logo. The original update enters record 5 (PRESS START),
    // clears the logo and enables the title controls without pressing Start.
    memory.store<std::uint32_t>(intro+8,4);
    memory.store<std::uint32_t>(intro+4,memory.load<std::uint32_t>(0x333FCC));
}
const CompiledFunction* lookup_native(std::uint32_t) noexcept;
std::uint32_t read_port(Cpu& cpu,std::uint16_t port,unsigned width) {
    if(!cpu.kernel || !cpu.kernel->read_port) throw NativeBoundary(cpu.eip,std::format("unbound {}-bit input port 0x{:04X}",width,port));
    HostFloatingScope host(cpu.floating);
    return cpu.kernel->read_port(cpu.kernel->context,port,width);
}
void write_port(Cpu& cpu,std::uint16_t port,unsigned width,std::uint32_t value) {
    if(!cpu.kernel || !cpu.kernel->write_port) throw NativeBoundary(cpu.eip,std::format("unbound {}-bit output port 0x{:04X}",width,port));
    HostFloatingScope host(cpu.floating);
    cpu.kernel->write_port(cpu.kernel->context,port,width,value);
}
void invoke_native(Cpu& cpu, Memory& memory, std::uint32_t address) {
    cpu.eip = address;
    if(address>0xFFF00000U && address<0xFFF02000U && !(address&15U)) {
        const auto ordinal=(address-0xFFF00000U)/16;
        if(!cpu.kernel || !cpu.kernel->entries[ordinal]) throw NativeBoundary(address,"kernel function is unbound");
        HostFloatingScope host(cpu.floating);
        cpu.kernel->entries[ordinal](cpu.kernel->context,cpu,memory);
        return;
    }
    const auto* found=lookup_native(address);
    if(!found)
        throw NativeBoundary(address, "function is absent from the fixed native table");
    found->run(cpu, memory);
}
}
