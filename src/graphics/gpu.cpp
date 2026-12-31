#include "graphics/gpu.h"
#include "mods/texture_packs.h"
#include "graphics/ui_art.h"
#include "graphics/shaders.h"
#include <thread>
#include "cpu/cpu.h"
#include <d3d11.h>
#include "platform/com_ptr.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <map>
#include <optional>
#include <sstream>
#include <tuple>

namespace b2 {
using Microsoft::WRL::ComPtr;
namespace {
float real(std::uint32_t bits) {return std::bit_cast<float>(bits);}
unsigned attribute_bytes(std::uint32_t format) {
    const auto size=(format>>4)&15,type=format&15;
    if(format==0x16 || format==0x40) return 4;
    if(format==0x72) return 12;
    if(!size || size>4) throw std::runtime_error("Invalid NV097 vertex attribute size");
    switch(type) {case 2:return size*4;case 1:case 5:return size*2;case 4:return size;}
    throw std::runtime_error("Unsupported NV097 vertex attribute format");
}
void checked_gpu(HRESULT status) {if(FAILED(status)) throw std::runtime_error(std::format("GPU completion query failed: 0x{:08X}",static_cast<unsigned>(status)));}
// These methods do more than retain a register value. The prefix counts let a
// whole packet of ordinary state writes use one copy, including repeated writes.
constexpr auto method_effects=[] {
    std::array<std::uint16_t,2049> counts{};
    constexpr unsigned ranges[][2]={{0,0},{0x110,0x110},{0x12C,0x12C},{0x2C0,0x2FC},{0x440,0x7BC},
        {0x840,0x93C},{0x9D0,0x9DC},{0xA20,0xA2C},{0xA50,0xA5C},{0xAF0,0xBFC},
        {0x17C8,0x17D0},{0x17FC,0x1800},{0x1808,0x1808},{0x1810,0x1810},{0x1818,0x1818},{0x1880,0x1AFC},
        {0x1D70,0x1D70},{0x1D94,0x1D94},{0x1E90,0x1E90},{0x1E9C,0x1EA4}};
    for(const auto& range:ranges) for(unsigned method=range[0];method<=range[1];method+=4) counts[method/4+1]=1;
    for(unsigned i=1;i<counts.size();++i) counts[i]+=counts[i-1];
    return counts;
}();
bool has_method_effect(unsigned method,unsigned words=1) {
    const auto first=method/4;return method_effects[first]!=method_effects[first+words];
}
}
struct Gpu::Impl {
    Renderer& renderer;Memory& memory;Gpu& owner;
    std::uint32_t semaphore_base;
    std::array<std::array<std::uint32_t,2048>,8> registers{};
    std::array<std::array<std::uint32_t,4>,4> windows{};
    bool window_set=false,multiple_windows=false;
    std::array<std::uint32_t,8> objects{};
    VertexProgram program;
    std::uint32_t draw_program=0,fixed_program=0,layout_program=0,prepared_layout=0;
    bool program_dirty=true;
    FixedTransform prepared_fixed{};VertexLayout prepared_attributes{};
    VertexConstants constants{};
    ProgramVertex current{};
    std::uint32_t program_load=0,constant_load=0,primitive=0,target=0,overlay_target=0,array_first=0,array_count=0;
    std::array<std::uint32_t,32768> indices;
    unsigned index_count=0;
    std::vector<std::uint32_t> inline_words;
    struct Draw {
        RenderState state;VertexConstants constants;ProgramView view;ProgramVertex current;
        Renderer::PreparedState bindings;
        std::array<VertexStream,16> streams{};
        std::uint32_t layout=0,count=0,stream_count=0;
        std::vector<std::uint32_t> indices;
        std::vector<std::uint32_t> packed;
    };
    std::vector<Draw> draws;
    std::array<Renderer::StreamDraw,256> stream_draws{};
    unsigned draw_count=0;
    std::uint64_t coverage=UINT64_MAX;
    struct Surface {std::uint32_t identifier,width,height;std::uint64_t revision=0;bool color_cleared=false;};
    Surface* active_surface=nullptr;
    std::uint64_t surface_revision=0;
    using TargetKey=std::array<std::uint32_t,4>;
    std::map<TargetKey,Surface> targets;
    TargetKey active_key{};
    using TextureKey=std::array<std::uint32_t,4>;
    struct Texture {std::uint32_t identifier;std::uint64_t size,captured=0;bool ui_art=false;};
    std::map<TextureKey,Texture> textures;
    // Recent non-cube bindings. Handles stay valid across surface writes,
    // but changing storage or introducing a surface alias changes resolution.
    struct Binding {TextureKey key;std::uint32_t identifier;};
    std::array<Binding,256> bindings{};
    struct Cubemap {std::uint32_t identifier;std::array<std::uint64_t,6> revisions;std::uint64_t size;};
    std::map<TextureKey,Cubemap> cubemaps;
    struct Fence {
        enum class Kind {semaphore,count,report};
        ComPtr<ID3D11Query> query,occlusion;
        Kind kind=Kind::semaphore;
        std::uint64_t work=0;
        std::uint32_t written=0;
        std::array<std::uint32_t,24> values{};
        std::uint64_t epoch=0;
        std::uint32_t address=0,divisor=1,cursor=0;
    };
    std::array<Fence,64> fences;
    unsigned fence_head=0,fence_count=0;
    std::uint32_t command_cursor=0,completed_cursor=0;
    ComPtr<ID3D11Query> visibility_query;
    bool visibility_enabled=false,visibility_active=false;
    std::uint64_t visibility_epoch=0,completed_epoch=0;
    double visibility_result=0;
    const std::chrono::steady_clock::time_point started=std::chrono::steady_clock::now();
    std::uint64_t gpu_work=0;
    GpuStats statistics;
    Performance* profile=nullptr;
    std::filesystem::path capture_requested,capture_directory;
    std::ostringstream capture_trace;
    unsigned capture_draws=0;
    std::uint64_t capture_serial=0,capture_bytes=0;
    unsigned capture_textures=0;
    bool capture_truncated=false,capture_automated=false;
    Impl(Renderer& r,Memory& m,Gpu& o,std::uint32_t base):renderer(r),memory(m),owner(o),semaphore_base(base) {
        registers[0][0x38C/4]=registers[0][0x390/4]=0x1B02;
        for(auto& row:windows) row.fill(0x0FFF0000);
        for(auto& attribute:current.attributes) attribute={0,0,0,1};
        current.attributes[3]={1,1,1,1};draws.resize(256);inline_words.reserve(4096);
        const D3D11_QUERY_DESC description{D3D11_QUERY_EVENT,0};
        const D3D11_QUERY_DESC occlusion{D3D11_QUERY_OCCLUSION,0};
        for(auto& fence:fences) {
            checked_gpu(renderer.native_device()->CreateQuery(&description,&fence.query));
            checked_gpu(renderer.native_device()->CreateQuery(&occlusion,&fence.occlusion));
        }
        checked_gpu(renderer.native_device()->CreateQuery(&occlusion,&visibility_query));
    }
    ~Impl() {if(visibility_active) renderer.native_context()->End(visibility_query.Get());}
    std::uint32_t reg(unsigned method) const {return registers[0][method/4];}
    void flush() {
        if(!draw_count) return;
        std::optional<PerfScope> timing;
        if(profile) timing.emplace(profile,PerfPhase::gpu_commands,unsigned(PerfGpuCommand::flush));
        const Renderer::Visibility visibility{this,[](void* context,bool original) {
            auto& gpu=*static_cast<Impl*>(context);
            if(!original) gpu.finish_visibility();
            else if(gpu.visibility_enabled && !gpu.visibility_active) {
                gpu.renderer.native_context()->Begin(gpu.visibility_query.Get());gpu.visibility_active=true;
            }
        }};
        renderer.visibility(visibility_enabled?&visibility:nullptr);
        struct ResetVisibility {Renderer& renderer;~ResetVisibility(){renderer.visibility(nullptr);}} reset{renderer};
        renderer.begin(0,1,false);
        try {
            for(unsigned i=0;i<draw_count;++i) {
                const auto& draw=draws[i];
                stream_draws[i]={&draw.state,&draw.constants,&draw.view,std::span(draw.streams).first(draw.stream_count),
                    &draw.current,draw.indices,&draw.bindings,draw.layout,draw.count};
            }
            renderer.draw_streams(std::span(stream_draws).first(draw_count));
            for(const auto& draw:std::span(draws).first(draw_count)) {
                statistics.vertices+=draw.indices.empty()?draw.count:draw.indices.size();++statistics.draws;
            }
            finish_visibility();
        } catch(...) {renderer.end();draw_count=0;throw;}
        renderer.end();draw_count=0;++gpu_work;
    }
    void invalidate_memory(std::uint32_t address,std::uint32_t size,bool released=true) {
        if(!size) return;
        address&=0x0FFFFFFF;
        const auto end=std::uint64_t(address)+size;
        if(end>0x10000000ULL) throw std::runtime_error("Invalid GPU storage invalidation range");
        // Submit borrowed vertex RAM and texture references before their storage
        // changes. Already submitted D3D11 work retains its resources.
        flush();
        bindings={};
        const auto overlaps=[&](std::uint32_t base,std::uint64_t bytes) {
            base&=0x0FFFFFFF;return base<end && address<std::uint64_t(base)+bytes;
        };
        for(unsigned i=0;released && i<fence_count;++i) {
            auto& completion=fences[(fence_head+i)%fences.size()];
            if(completion.kind==Fence::Kind::report && overlaps(completion.address,16)) completion.written=0;
        }
        for(auto found=textures.begin();found!=textures.end();) {
            if(overlaps(found->first[0],found->second.size)) {renderer.release(found->second.identifier);found=textures.erase(found);}
            else ++found;
        }
        for(auto found=cubemaps.begin();found!=cubemaps.end();) {
            if(overlaps(found->first[0],found->second.size)) {renderer.release(found->second.identifier);found=cubemaps.erase(found);}
            else ++found;
        }
        // A remapped tile still owns its image and pending visibility reports.
        if(!released) return;
        for(auto found=targets.begin();found!=targets.end();) {
            const auto& [key,surface]=*found;
            const auto format=key[2],pitch=key[3];
            const bool linear=((format>>8)&15)==1;
            const auto color_bytes=(format&15)==3?2U:4U,depth_bytes=((format>>4)&15)==1?2U:4U;
            const auto color_size=std::uint64_t(surface.height-1)*(linear?(pitch&0xFFFF):surface.width*color_bytes)+surface.width*color_bytes;
            const auto depth_size=std::uint64_t(surface.height-1)*(linear?(pitch>>16):surface.width*depth_bytes)+surface.width*depth_bytes;
            if(overlaps(key[0],color_size) || (key[1] && overlaps(key[1],depth_size))) {
                if(active_surface==&surface) active_surface=nullptr;
                if(target==surface.identifier) target=0;
                renderer.release(surface.identifier);found=targets.erase(found);
            } else ++found;
        }
    }
    bool select_target(std::uint32_t clear_flags=0) {
        const auto horizontal=reg(0x200),vertical=reg(0x204);
        const auto clip_width=horizontal>>16,clip_height=vertical>>16;
        if(!clip_width || !clip_height)
            throw std::runtime_error(std::format("Unsupported NV097 surface clip H=0x{:08X}, V=0x{:08X}, format=0x{:08X}, pitch=0x{:08X}, offset=0x{:08X}",
                horizontal,vertical,reg(0x208),reg(0x20C),reg(0x210)));
        const auto color=reg(0x208)&15,zeta=(reg(0x208)>>4)&15;
        if((color!=3 && color!=4 && color!=5 && color!=8) || (zeta!=1 && zeta!=2))
            throw std::runtime_error(std::format("Unsupported NV097 surface format=0x{:08X}, pitch=0x{:08X}, color=0x{:08X}, depth=0x{:08X}",
                reg(0x208),reg(0x20C),reg(0x210),reg(0x214)));
        const auto format=reg(0x208),type=(format>>8)&15;
        if(type!=1 && type!=2) throw std::runtime_error("Unsupported NV097 surface layout");
        const auto width=type==2?1U<<((format>>16)&15):(horizontal&0xFFFF)+clip_width;
        const auto height=type==2?1U<<((format>>24)&15):(vertical&0xFFFF)+clip_height;
        const auto clear_h=reg(0x1D98),clear_v=reg(0x1D9C);
        const bool complete_clear=(clear_flags&0xF0)==0xF0 && !(clear_h&0xFFFF) && !(clear_v&0xFFFF) &&
            (clear_h>>16)+1>=width && (clear_v>>16)+1>=height;
        const std::array key{reg(0x210),reg(0x214),format,reg(0x20C)};
        if(!clear_flags && target && active_surface && key==active_key &&
           width<=active_surface->width && height<=active_surface->height) return false;
        auto found=targets.find(key);
        if(found==targets.end() || width>found->second.width || height>found->second.height) bindings={};
        if(found==targets.end() && !key[1]) {
            // A packed surface can change between pitched and Morton views.
            // A uniform image needs no work. Otherwise reinterpret the pixels
            // before the next producer modifies the same backing allocation.
            const auto packed_pitch=width*(color==3?2U:4U);
            for(auto alias=targets.begin();alias!=targets.end();++alias) {
                const auto& [alias_key,surface]=*alias;
                const auto alias_type=(alias_key[2]>>8)&15;
                if(alias_key[0]!=key[0] || alias_key[1] || alias_type==type ||
                    (alias_key[2]&255)!=(format&255) || surface.width!=width || surface.height!=height ||
                    (type==1 && (key[3]&0xFFFF)!=packed_pitch) ||
                    (alias_type==1 && (alias_key[3]&0xFFFF)!=packed_pitch)) continue;
                flush();
                if(!complete_clear && !surface.color_cleared) {
                    renderer.remap_target(surface.identifier,type==2);
                    alias->second.revision=++surface_revision;++gpu_work;
                }
                auto node=targets.extract(alias);node.key()=key;
                found=targets.insert(std::move(node)).position;break;
            }
        }
        if(found==targets.end()) {
            flush();found=targets.emplace(key,Surface{renderer.create_target(width,height,color==3?SurfaceColor::rgb565:SurfaceColor::rgba8,
                zeta==1?SurfaceDepth::z16:SurfaceDepth::z24s8),width,height}).first;
        } else if(width>found->second.width || height>found->second.height) {
            flush();auto& surface=found->second;
            const auto w=std::max(width,surface.width),h=std::max(height,surface.height);
            renderer.grow_target(surface.identifier,w,h);surface.width=w;surface.height=h;surface.color_cleared=false;
        }
        if(target!=found->second.identifier) {flush();target=found->second.identifier;renderer.set_target(target);}
        active_surface=&found->second;active_key=key;
        return complete_clear && (clear_h>>16)+1>=active_surface->width && (clear_v>>16)+1>=active_surface->height;
    }
    std::uint32_t texture(unsigned stage,ProgramView& view,RenderState& state) {
        const auto method=0x1B00+stage*0x40,format=reg(method+4),image=reg(method+0x1C),pitch=reg(method+0x10)>>16;
        const auto code=(format>>8)&255;
        const auto [bpp,block,linear]=texture_layout(static_cast<TextureFormat>(code));
        auto width=linear?image>>16:1U<<((format>>20)&15),height=linear?image&0xFFFF:1U<<((format>>24)&15);
        const auto dimensions=(format>>4)&15;
        auto depth=dimensions==3?1U<<(format>>28):1U;
        const auto mips=(format>>16)&15;
        if(!width || !height || width>4096 || height>4096 || !mips || depth>2048)
            throw std::runtime_error("Invalid NV097 texture dimensions");
        const bool cube=(format&4)!=0;
        const auto address=reg(method)&0x0FFFFFFF;
        if(linear) view.texture_scales[stage]={1.0f/width,1.0f/height,1.0f/depth,1};
        const auto wrap=state.texture_address[stage];
        const bool border=!(format&8) && ((wrap&15)==4 || (dimensions>=2 && ((wrap>>8)&15)==4) ||
                                        (dimensions==3 && ((wrap>>16)&15)==4));
        if(border) {
            // Four texels precede the interior on each axis. Morton images
            // round the enclosing rectangle up to powers of two, at least 16.
            state.texture_extent[stage]={width,height,depth,(wrap&0x0F0F0F)|(dimensions<<24)|(linear?0x80000000U:0)};
            const auto padded=[linear](unsigned n){return linear?n+8:std::max(16U,n*2);};
            width=padded(width);if(dimensions>=2) height=padded(height);if(dimensions==3) depth=padded(depth);
            state.texture_address[stage]=0x030303;
        }
        const TextureKey key{address,border?format:format|8U,linear?image:0U,linear?pitch:0U};
        auto& binding=bindings[((address>>7)^(address>>15)^(address>>23))%bindings.size()];
        // Captures need to emit each texture's bytes. Cubemaps must check
        // individual face revisions even when their descriptor is unchanged.
        if(!cube && binding.key==key && capture_directory.empty()) return binding.identifier;
        // Sampling a GPU-produced surface must see its current GPU contents,
        // rather than the original RAM allocation used for ordinary textures.
        const auto surface_at=[&](std::uint32_t offset)->Surface* {
            for(auto& [surface_key,surface]:targets) {
                const auto surface_format=surface_key[2],surface_color=surface_format&15,surface_type=(surface_format>>8)&15;
                const bool matching_color=surface_color==3?(code==5 || code==0x11):(code==6 || code==7 || code==0x12 || code==0x1E);
                if(surface_key[0]==offset && surface.width==width && surface.height==height && matching_color &&
                    ((surface_type==1)==linear) && (!linear || (surface_key[3]&0xFFFF)==pitch)) return &surface;
            }
            return nullptr;
        };
        if(!cube && depth==1 && mips==1) if(const auto surface=surface_at(address)) {
            binding={key,surface->identifier};return surface->identifier;
        }
        std::uint64_t size=0;
        for(unsigned level=0;level<mips;++level) {
            const auto w=std::max(1U,width>>level),h=std::max(1U,height>>level),d=std::max(1U,depth>>level);
            size+=(block?std::uint64_t((w+3)/4)*((h+3)/4)*block:std::uint64_t(linear?pitch:w*bpp)*h)*d;
        }
        if(cube) {
            const auto face_stride=(size+127)&~std::uint64_t(127);
            if(depth==1 && mips==1) {
                std::array<std::uint32_t,6> faces{};
                std::array<std::uint64_t,6> revisions{};
                unsigned matched=0;
                for(unsigned face=0;face<faces.size();++face) {
                    const auto offset=std::uint64_t(address)+face*face_stride;
                    if(offset>UINT32_MAX) throw std::runtime_error("Cubemap address exceeds memory");
                    if(const auto surface=surface_at(static_cast<std::uint32_t>(offset))) {
                        faces[face]=surface->identifier;revisions[face]=surface->revision;++matched;
                    }
                }
                if(matched && matched!=faces.size()) throw std::runtime_error("Partially GPU-produced cubemap is unsupported");
                if(matched) {
                    auto found=cubemaps.find(key);
                    if(found==cubemaps.end() || found->second.revisions!=revisions) {
                        // Execute pending producers before copying their faces;
                        // subsequent car draws reuse this snapshot until a write.
                        flush();
                        const auto identifier=renderer.copy_cubemap(faces,found==cubemaps.end()?0:found->second.identifier);
                        found=cubemaps.insert_or_assign(key,Cubemap{identifier,revisions,face_stride*6}).first;
                    }
                    return found->second.identifier;
                }
            }
            size=face_stride*6;
        }
        if(!size || size>64*1024*1024) throw std::runtime_error("NV097 texture payload exceeds its bound");
        auto found=textures.find(key);
        if(found==textures.end()) {
            const TextureData source{width,height,static_cast<TextureFormat>(code),
            Bytes(static_cast<const std::byte*>(memory.access(address,static_cast<std::size_t>(size))),static_cast<std::size_t>(size)),
            mips,linear?pitch:0,cube,depth};
            found=textures.emplace(key,Texture{renderer.upload(source),size,0,ui_art_candidate(source)}).first;
        }
        if(!capture_directory.empty() && found->second.captured!=capture_serial) {
            found->second.captured=capture_serial;
            const auto name=std::format("texture-{:04}.bin",capture_textures++);
            if(capture_data(name,Bytes(static_cast<const std::byte*>(memory.access(address,static_cast<std::size_t>(size))),static_cast<std::size_t>(size)))) {
                const auto bytes=Bytes(static_cast<const std::byte*>(memory.access(address,static_cast<std::size_t>(size))),static_cast<std::size_t>(size));
                capture_trace<<std::format("{{\"type\":\"texture\",\"resource\":{},\"address\":{},\"format\":{},\"width\":{},\"height\":{},\"depth\":{},\"mip_levels\":{},\"pitch\":{},\"cubemap\":{},\"bytes\":{},\"data\":{},\"texture_id\":{}}}\n",
                    found->second.identifier,json(hex32(address)),json(hex32(format)),width,height,depth,mips,linear?pitch:0,cube,size,json(name),
                    json(texture_id({width,height,static_cast<TextureFormat>(code),bytes,mips,linear?pitch:0,cube,depth})));
            }
        }
        if(!cube) binding={key,found->second.identifier};
        return found->second.identifier;
    }
    RenderState state(ProgramView& view) {
        std::optional<PerfScope> timing;
        if(profile) timing.emplace(profile,PerfPhase::gpu_commands,unsigned(PerfGpuCommand::state));
        RenderState s;
        s.coverage=coverage;
        const auto horizontal=reg(0x200),vertical=reg(0x204);
        s.scissor_test=true;s.scissor={std::int32_t(horizontal&0xFFFF),std::int32_t(vertical&0xFFFF),
            std::int32_t((horizontal&0xFFFF)+(horizontal>>16)),std::int32_t((vertical&0xFFFF)+(vertical>>16))};
        if(window_set) {
            if(!multiple_windows && !(reg(0x2B4)&1)) {
                for(unsigned i=0;i<2;++i) {
                    const auto range=windows[0][i];
                    s.scissor[i]=std::max(s.scissor[i],int(range&4095));
                    s.scissor[i+2]=std::max(s.scissor[i],std::min(s.scissor[i+2],int(range>>16)+1));
                }
            } else {
                s.clip_windows=true;s.exclude_windows=(reg(0x2B4)&1)!=0;s.windows=windows;
            }
        }
        s.primitive=primitive;s.blend=reg(0x304)!=0;s.depth_test=reg(0x30C)!=0;s.depth_write=reg(0x35C)!=0;
        if(reg(0x17BC)) {s.logic_op=0x1500|(reg(0x17C0)&15);s.blend=false;}
        s.blend_color=reg(0x34C);
        s.flat=reg(0x37C)==0x1D00;s.flat_first=(reg(0x9FC)&1)!=0;
        s.dither=reg(0x310)!=0 && (reg(0x208)&15)==3;
        if(primitive==1) {
            s.point_size=float(reg(0x43C)&0x1FF)/8;
            s.point_sprite=reg(0x31C)!=0;s.point_scale=reg(0x318)!=0;
            for(unsigned i=0;i<8;++i) s.point_parameters[i]=real(reg(0xA30+i*4));
        }
        s.alpha_test=reg(0x300)!=0;s.cull=reg(0x308)!=0;s.front_ccw=reg(0x3A0)==0x901;
        s.depth_function=reg(0x354);s.alpha_function=reg(0x33C);s.alpha_reference=reg(0x340);
        s.blend_source=reg(0x344);s.blend_destination=reg(0x348);s.blend_equation=reg(0x350);
        s.cull_face=reg(0x39C);s.color_mask=reg(0x358);s.stencil_test=reg(0x32C)!=0;
        s.stencil_write_mask=reg(0x360)&255;s.stencil_function=reg(0x364);s.stencil_reference=reg(0x368)&255;s.stencil_read_mask=reg(0x36C)&255;
        s.stencil_fail=reg(0x370);s.stencil_depth_fail=reg(0x374);s.stencil_pass=reg(0x378);
        if(primitive>=5) {
            s.front_mode=reg(0x38C);s.back_mode=reg(0x390);
            if(s.front_mode-0x1B00>2 || s.back_mode-0x1B00>2) throw std::runtime_error("Invalid NV097 polygon mode");
            s.offset_modes=(reg(0x330)!=0)|((reg(0x334)!=0)<<1)|((reg(0x338)!=0)<<2);
            s.polygon_offset=(s.offset_modes&((1U<<(s.front_mode-0x1B00))|(1U<<(s.back_mode-0x1B00))))!=0;
            s.polygon_offset_scale=real(reg(0x384));s.polygon_offset_bias=real(reg(0x388));
        }
        s.fog_enable=reg(0x2A4)!=0;const auto fog_color=reg(0x2A8);
        s.fog_color=(fog_color&0xFF00FF00U)|((fog_color&255)<<16)|((fog_color>>16)&255);s.fog_mode=reg(0x29C);
        s.fog_parameters={real(reg(0x9C0)),real(reg(0x9C4))};
        s.combiner_control=reg(0x1E60);s.final_inputs={reg(0x288),reg(0x28C)};s.final_factors={reg(0x1E20),reg(0x1E24)};
        for(unsigned i=0;i<8;++i) {
            s.color_inputs[i]=reg(0xAC0+i*4);s.alpha_inputs[i]=reg(0x260+i*4);
            s.color_outputs[i]=reg(0x1E40+i*4);s.alpha_outputs[i]=reg(0xAA0+i*4);
            s.factor0[i]=reg(0xA60+i*4);s.factor1[i]=reg(0xA80+i*4);
        }
        s.dot_mapping=reg(0x1E74);
        for(unsigned i=0;i<4;++i) {
            const auto method=0x1B00+i*0x40;
            s.texture_modes[i]=(reg(0x1E70)>>(i*5))&31;
            s.texture_sources[i]=i<2?0:(reg(0x1E78)>>(8+i*4))&15;
            s.texture_clip[i]=(reg(0x17F8)>>(i*4))&15;s.texture_address[i]=reg(method+8);
            s.texture_filter[i]=reg(method+0x14);s.texture_control[i]=reg(method+12);
            s.texture_border_color[i]=reg(method+0x24);
            s.alpha_kill[i]=(s.texture_control[i]&4)!=0;
            const auto code=(reg(method+4)>>8)&255;
            s.texture_opaque[i]=code==3 || code==0x1C || code==7 || code==0x1E;
            const auto mode=s.texture_modes[i];
            if(i && (mode==6 || mode==7)) {
                s.bump_matrix[i-1]={real(reg(method+0x28)),real(reg(method+0x2C)),real(reg(method+0x34)),real(reg(method+0x30))};
                s.bump_scale[i]=real(reg(method+0x38));s.bump_offset[i]=real(reg(method+0x3C));
            }
            if((reg(method+12)&0x40000000U) && mode && mode!=4 && mode!=5 && mode!=10 && mode!=17) {
                s.textures[i]=texture(i,view,s);
            }
        }
        return s;
    }
    void draw(std::uint32_t first,std::uint32_t count,std::span<const std::uint32_t> elements={},bool inlined=false) {
        std::optional<PerfScope> timing;
        if(profile) timing.emplace(profile,PerfPhase::gpu_commands,unsigned(PerfGpuCommand::draw));
        if(!primitive || !count || count>32768 || first>0xFFFFFF-count) throw std::runtime_error("Invalid NV097 draw range");
        select_target();
        ProgramView view{};
        const auto render_state=state(view); // Resolving feedback can flush pending draws.
        auto& draw=draws[draw_count];draw.stream_count=0;draw.view=view;draw.packed.clear();
        draw.current=current;draw.count=count;
        draw.view.depth_scale=constants[58][2];
        if(draw.view.depth_scale<=0) throw std::runtime_error("NV097 viewport depth scale was not initialized");
        draw.state=render_state;
        const auto mode=reg(0x1E94)&3;
        std::uint32_t shader;
        if(mode==2) {
            if(program_dirty) {draw_program=renderer.prepare_program(program);program_dirty=false;}
            shader=draw_program;
        }
        else if(mode==0) {
            FixedTransform fixed{};fixed.skin=reg(0x328);fixed.normalize=reg(0x3A4)!=0;
            fixed.lighting=reg(0x314)!=0;
            fixed.fog=reg(0x2A4)!=0;fixed.fog_source=reg(0x2A0);
            for(unsigned stage=0;stage<4;++stage) {
                fixed.texture_matrix[stage]=reg(0x420+stage*4)!=0;
                for(unsigned lane=0;lane<4;++lane) fixed.texgen[stage][lane]=reg(0x3C0+stage*16+lane*4);
            }
            if(!fixed_program || fixed!=prepared_fixed) {fixed_program=renderer.prepare_fixed(fixed);prepared_fixed=fixed;}
            shader=fixed_program;
        } else throw std::runtime_error("Unsupported NV097 transform mode");
        renderer.snapshot_constants(shader,constants,draw.constants);
        if(mode==0 && prepared_fixed.lighting) {
            // Fixed transforms occupy the first 96 rows. Keep light data in
            // this draw's private snapshot, away from the game's constants.
            auto& k=draw.constants;
            k[96]={real(reg(0xA10)),real(reg(0xA14)),real(reg(0xA18)),real(reg(0x3B4))};
            k[97]={real(reg(0x3A8)),real(reg(0x3AC)),real(reg(0x3B0)),0};
            k[98]={float(reg(0x3BC)&0xFFFF),float(reg(0x298)&255),float(reg(0x294)&0x30001),float(reg(0x3B8)!=0)};
            k[99]={real(reg(0x9E0)),real(reg(0x9E4)),real(reg(0x9E8)),0};
            for(unsigned light=0;light<8;++light) if((reg(0x3BC)>>(light*2))&3) {
                const unsigned base=0x1000+light*0x80;
                constexpr unsigned fields[]={0,12,24,40,52,64,76,92,104};
                for(unsigned f=0;f<std::size(fields);++f) {
                    const auto src=base+fields[f];
                    k[100+light*9+f]={real(reg(src)),real(reg(src+4)),real(reg(src+8)),0};
                }
                k[100+light*9][3]=real(reg(base+36));k[106+light*9][3]=real(reg(base+88));
            }
        }
        VertexLayout layout{};
        std::array<std::uint32_t,16> bases{},strides{},ends{};
        unsigned inline_stride=0;
        for(unsigned attribute=0;attribute<16;++attribute) {
            const auto format=reg(0x1760+attribute*4),stride=format>>8,type=format&255;
            if(!((type>>4)&15)) continue;
            const auto bytes=attribute_bytes(type);
            if(inlined) {layout[attribute]={0,inline_stride,type};inline_stride+=(bytes+3)&~3U;continue;}
            if(!stride || stride>2048 || stride<bytes) throw std::runtime_error("Invalid NV097 vertex stream stride");
            const auto address=reg(0x1720+attribute*4)&0x0FFFFFFF;
            unsigned stream=0;
            for(;stream<draw.stream_count;++stream) if(strides[stream]==stride && address>=bases[stream] && address-bases[stream]+bytes<=stride) break;
            if(stream==draw.stream_count) {bases[stream]=address;strides[stream]=stride;++draw.stream_count;}
            layout[attribute]={stream,address-bases[stream],type};
            ends[stream]=std::max(ends[stream],layout[attribute].offset+bytes);
        }
        if(inlined) {
            if(!inline_stride || inline_words.size()*4!=std::size_t(count)*inline_stride)
                throw std::runtime_error("NV097 inline vertex payload differs from its layout");
            draw.packed=inline_words;draw.stream_count=1;
            draw.streams[0]={std::as_bytes(std::span(draw.packed)),inline_stride};
        }
        for(unsigned stream=0;!inlined && stream<draw.stream_count;++stream) {
            const auto size=std::uint64_t(count-1)*strides[stream]+ends[stream];
            const auto address=std::uint64_t(bases[stream])+std::uint64_t(first)*strides[stream];
            if(address>UINT32_MAX || size>8*1024*1024) throw std::runtime_error("NV097 vertex stream exceeds its bound");
            draw.streams[stream]={Bytes(static_cast<const std::byte*>(memory.access(static_cast<std::uint32_t>(address),static_cast<std::size_t>(size))),static_cast<std::size_t>(size)),strides[stream]};
        }
        if(shader!=layout_program || layout!=prepared_attributes) {
            prepared_layout=renderer.prepare_layout(shader,layout);layout_program=shader;prepared_attributes=layout;
        }
        draw.layout=prepared_layout;draw.bindings=renderer.prepare(draw.state);
        if(!capture_directory.empty()) capture_draw(first,draw,shader,elements);
        draw.indices.assign(elements.begin(),elements.end());
        if(draw.state.color_mask) {active_surface->revision=++surface_revision;active_surface->color_cleared=false;}
        if(++draw_count==draws.size()) flush();
    }
    // Out of line, so the trained profile of method() still applies.
    [[clang::noinline]] void draw_arrays() {if(const auto count=std::exchange(array_count,0U)) draw(array_first,count);}
    [[clang::noinline]] void queue_arrays(std::uint32_t first,std::uint32_t count) {
        if(!primitive) throw std::runtime_error("NV097 vertices outside begin/end");
        // DrawVertices (2196B0) sends one primitive as contiguous chunks of up to 256 vertices.
        if(array_count && first==array_first+array_count && array_count+count<=32768) array_count+=count;
        else {draw_arrays();array_first=first;array_count=count;}
    }
    bool capture_data(std::string_view name,Bytes bytes) {
        if(bytes.size()>64*1024*1024-capture_bytes) {capture_truncated=true;return false;}
        std::ofstream output(capture_directory/name,std::ios::binary);
        output.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
        if(!output) throw std::runtime_error("Cannot write captured GPU bytes");
        capture_bytes+=bytes.size();return true;
    }
    void capture_shader(ShaderKind kind,unsigned index=0,const VertexProgram* vertex=nullptr) {
        const auto binary=shader_binary(kind,vertex);
        const auto name=std::format("shader-{:02}-{:02}.dxbc",unsigned(kind),index);
        if(!capture_data(name,binary.bytes)) return;
        capture_trace<<std::format("{{\"type\":\"native_shader\",\"kind\":{},\"constant_first\":{},\"constant_count\":{},\"input_mask\":{},\"bytes\":{},\"data\":{}",
            unsigned(kind),binary.constant_first,binary.constant_count,binary.input_mask,binary.bytes.size(),json(name));
        capture_trace<<",\"constant_rows\":[";bool comma=false;
        for(unsigned row=0;row<192;++row) if(binary.constant_mask[row/64]&(std::uint64_t(1)<<(row%64))) {
            if(comma) capture_trace<<',';
            capture_trace<<row;comma=true;
        }
        capture_trace<<']';
        if(vertex) capture_trace<<std::format(",\"program_start\":{},\"program\":{}",vertex->start,json(hex_bytes(std::as_bytes(std::span(vertex->tokens)))));
        capture_trace<<"}\n";
    }
    void capture_draw(std::uint32_t first,const Draw& draw,std::uint32_t shader,std::span<const std::uint32_t> elements) {
        if(capture_trace.tellp()>48*1024*1024 || capture_draws==2048) {capture_truncated=true;return;}
        const auto number=capture_draws++;
        capture_trace<<std::format("{{\"type\":\"draw\",\"draw\":{},\"first\":{},\"count\":{},\"target\":{},\"shader\":{},\"program_start\":{},\"primitive\":{},\"coverage\":[{},{}],\"registers\":{},\"program\":{},\"constants\":{},\"current\":{},\"textures\":[",
            number,first,draw.count,target,shader,program.start,draw.state.primitive,std::uint32_t(draw.state.coverage),std::uint32_t(draw.state.coverage>>32),json(hex_bytes(std::as_bytes(std::span(registers[0])))),
            json(hex_bytes(std::as_bytes(std::span(program.tokens)))),json(hex_bytes(std::as_bytes(std::span(constants)))),
            json(hex_bytes(std::as_bytes(std::span(current.attributes)))));
        for(unsigned i=0;i<4;++i) {
            if(i) capture_trace<<',';const auto& scale=draw.view.texture_scales[i];
            capture_trace<<std::format("{{\"resource\":{},\"scale\":[{},{},{},{}]}}",draw.state.textures[i],scale[0],scale[1],scale[2],scale[3]);
        }
        capture_trace<<"],\"streams\":[";
        for(unsigned i=0;i<draw.stream_count;++i) {
            if(i) capture_trace<<',';const auto& stream=draw.streams[i];
            const auto name=std::format("vertex-{:04}-{}.bin",number,i);
            capture_trace<<std::format("{{\"stride\":{},\"size\":{},\"prefix\":{},\"data\":{}}}",stream.stride,stream.bytes.size(),
                json(hex_bytes(stream.bytes.first(std::min<std::size_t>(128,stream.bytes.size())))),capture_data(name,stream.bytes)?json(name):"null");
        }
        capture_trace<<"],\"attributes\":[";
        for(unsigned i=0;i<prepared_attributes.size();++i) {
            if(i) capture_trace<<',';const auto& attribute=prepared_attributes[i];
            capture_trace<<std::format("[{}, {}, {}]",attribute.stream,attribute.offset,attribute.format);
        }
        const auto name=std::format("indices-{:04}.bin",number);
        capture_trace<<std::format("],\"indices\":{{\"count\":{},\"element_bytes\":4,\"data\":{}}}",elements.size(),
            !elements.empty() && capture_data(name,std::as_bytes(elements))?json(name):"null");
        capture_trace<<"}\n";
    }
    void capture_flip() {
        if(!capture_directory.empty()) {
            save_png(renderer.read_target(0),capture_directory/"frame.png");
            for(const auto& [key,surface]:targets) {
                const auto name=std::format("target-{}-{:08X}.png",surface.identifier,key[0]);
                save_png(renderer.read_target(surface.identifier),capture_directory/name);
                capture_trace<<std::format("{{\"type\":\"surface\",\"resource\":{},\"color\":{},\"depth\":{},\"format\":{},\"pitch\":{},\"width\":{},\"height\":{},\"image\":{}}}\n",
                    surface.identifier,json(hex32(key[0])),json(hex32(key[1])),json(hex32(key[2])),json(hex32(key[3])),surface.width,surface.height,json(name));
            }
            capture_trace<<std::format("{{\"type\":\"end\",\"draws\":{},\"binary_bytes\":{},\"truncated\":{}}}\n",capture_draws,capture_bytes,capture_truncated);
            write_text(capture_directory/"draws.jsonl",capture_trace.view(),false);
            capture_directory.clear();capture_trace=std::ostringstream{};
        }
        if(!capture_requested.empty()) {
            capture_directory=std::move(capture_requested);capture_requested.clear();
            std::filesystem::create_directories(capture_directory);
            capture_draws=0;capture_truncated=false;capture_textures=0;capture_bytes=0;++capture_serial;
            const auto vertices=static_vertex_shaders();
            capture_trace<<std::format("{{\"type\":\"header\",\"format\":\"b2-gpu-frame-v1\",\"game_inputs_automated\":{},\"adapter\":{},\"native_shader_bank\":{}}}\n",
                capture_automated,json(renderer.adapter()),!vertices.empty());
            if(!vertices.empty()) {
                for(unsigned i=0;i<unsigned(ShaderKind::count);++i)
                    if(i!=unsigned(ShaderKind::vertex) && i!=unsigned(ShaderKind::launch)) capture_shader(ShaderKind(i));
                for(unsigned i=0;i<vertices.size();++i) capture_shader(vertices[i].launch?ShaderKind::launch:ShaderKind::vertex,i,&vertices[i].program);
            }
        }
    }
    Fence& completion() {
        if(fence_count==fences.size()) {
            poll();
            if(fence_count==fences.size()) {
                ++statistics.fence_queue_waits;
                await([&]{return fence_count<fences.size();},PerfGpuWait::queue_space);
            }
        }
        auto& result=fences[(fence_head+fence_count)%fences.size()];
        result.work=gpu_work;result.written=0;result.address=0;result.cursor=0;result.epoch=visibility_epoch;++fence_count;
        return result;
    }
    void finish_visibility() {
        if(!visibility_active) return;
        auto& result=completion();result.kind=Fence::Kind::count;
        renderer.native_context()->End(visibility_query.Get());
        result.occlusion.Swap(visibility_query);result.divisor=renderer.raster_samples_per_pixel();visibility_active=false;
    }
    void visibility_report(std::uint32_t data) {
        if(reg(0x1A8)!=12 || (data>>24)!=1 || (data&15)) throw std::runtime_error("Unsupported NV097 visibility report DMA/type/offset");
        const auto address=data&0xFFFFFF;memory.access(address,16);
        flush();finish_visibility();
        auto& result=completion();result.kind=Fence::Kind::report;result.address=address;result.written=1;
        renderer.native_context()->End(result.query.Get());
    }
    void fence(std::uint32_t address,std::uint32_t value) {
        flush();
        // Semaphore writes at the same GPU command position share completion.
        // No guest thread runs between these host-side packet methods. Retain
        // the latest word per slot and publish it only when that query finishes.
        Fence* result=fence_count?&fences[(fence_head+fence_count-1)%fences.size()]:nullptr;
        if(!result || result->kind!=Fence::Kind::semaphore || result->work!=gpu_work) {
            result=&completion();result->kind=Fence::Kind::semaphore;
            renderer.native_context()->End(result->query.Get());++statistics.fence_queries;
        }
        if(address) {const auto slot=(address-semaphore_base)/4;result->values[slot]=value;result->written|=1U<<slot;}
        if(address==semaphore_base) result->cursor=command_cursor;
        ++statistics.fences;
    }
    bool retire() {
        const auto& completed=fences[fence_head];
        if(completed.kind==Fence::Kind::count) {
            UINT64 samples=0;
            const auto status=renderer.native_context()->GetData(completed.occlusion.Get(),&samples,sizeof(samples),D3D11_ASYNC_GETDATA_DONOTFLUSH);
            checked_gpu(status);if(status!=S_OK) return false;
            if(completed_epoch!=completed.epoch) {completed_epoch=completed.epoch;visibility_result=0;}
            visibility_result+=double(samples)/completed.divisor;
        } else {
            BOOL finished=FALSE;
            const auto status=renderer.native_context()->GetData(completed.query.Get(),&finished,sizeof(finished),D3D11_ASYNC_GETDATA_DONOTFLUSH);
            checked_gpu(status);if(status!=S_OK || !finished) return false;
            if(completed.kind==Fence::Kind::report) {
                if(completed_epoch!=completed.epoch) {completed_epoch=completed.epoch;visibility_result=0;}
                if(completed.written) {
                    const auto timestamp=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-started).count());
                    memory.store<std::uint64_t>(completed.address,timestamp);
                    memory.store<std::uint32_t>(completed.address+8,static_cast<std::uint32_t>(std::min(double(UINT32_MAX),std::round(visibility_result))));
                    memory.store<std::uint32_t>(completed.address+12,0);
                }
            } else for(auto slots=completed.written;slots;slots&=slots-1) {
                const auto slot=std::countr_zero(slots);memory.store<std::uint32_t>(semaphore_base+slot*4,completed.values[slot]);
            }
        }
        if(completed.cursor) completed_cursor=completed.cursor;
        fence_head=(fence_head+1)%static_cast<unsigned>(fences.size());--fence_count;
        return true;
    }
    void poll() {
        if(!fence_count) return;
        PerfScope timing(profile,PerfPhase::gpu_wait,std::uint32_t(PerfGpuWait::poll));
        while(fence_count && retire()) {}
    }
    template<class Complete> void await(Complete complete,PerfGpuWait reason) {
        PerfScope timing(profile,PerfPhase::gpu_wait,std::uint32_t(reason));
        if(complete()) return;
        // Submit once, then observe completion without implicit repeat flushes.
        renderer.native_context()->Flush();
        unsigned polls=0;
        while(!complete()) {
            if(!fence_count) throw std::runtime_error("Requested GPU fence has no submitted completion point");
            if(!retire()) {
                // A slow device is still a valid wait. GetData also reports
                // device loss, but guard against drivers that return S_FALSE.
                if(!(++polls&4095)) checked_gpu(renderer.native_device()->GetDeviceRemovedReason());
                std::this_thread::yield();
            }
        }
    }
    // Each packet overwrites its full range. Claim space without first
    // zero-filling the indices that the unpack loop is about to write.
    std::uint32_t* append_indices(unsigned count) {
        if(count>indices.size()-index_count) throw std::runtime_error("NV097 inline draw exceeds its bound");
        auto* output=indices.data()+index_count;index_count+=count;return output;
    }
    void method(unsigned subchannel,unsigned method,std::uint32_t data) {
        ++statistics.methods;
        if(method==0) {objects[subchannel]=data;return;}
        registers[subchannel][method/4]=data;
        if(subchannel!=0) {
            if(method>=0x300) throw std::runtime_error(std::format("Unimplemented GPU object 0x{:X}, subchannel {} method 0x{:X}",objects[subchannel],subchannel,method));
            return;
        }
        if(method==0x100 && !data) return;
        if(objects[0]!=0xD) throw std::runtime_error(std::format("NV097 object 0x{:X} is unbound at method 0x{:X}, value 0x{:X}",objects[0],method,data));
        if(!has_method_effect(method)) return;
        if(method>=0x2C0 && method<0x300) {
            // Each write replaces the selected interval and every higher
            // interval on that axis. Reprogramming slot zero clears old clips.
            const unsigned axis=(method-0x2C0)/32,first=(method&31)/4;
            for(unsigned i=first;i<8;++i) windows[i/2][2*(i%2)+axis]=data&0x0FFF0FFF;
            window_set=true;multiple_windows=false;
            for(unsigned i=1;i<8;++i) for(unsigned j=0;j<2;++j)
                multiple_windows|=windows[i/2][2*(i%2)+j]!=windows[0][j];
        } else if(method==0x17C8) {
            if(data!=1) throw std::runtime_error("Unsupported NV097 report counter type");
            flush();finish_visibility();++visibility_epoch;
        } else if(method==0x17CC) {
            if(data>1) throw std::runtime_error("Invalid NV097 visibility enable");
            flush();finish_visibility();visibility_enabled=data!=0;
        } else if(method==0x17D0) visibility_report(data);
        else if(method==0x17FC) {
            if(data) {if(primitive) throw std::runtime_error("Nested NV097 begin/end");primitive=data;index_count=0;inline_words.clear();}
            else {
                draw_arrays();
                if(!inline_words.empty()) {
                    if(index_count) throw std::runtime_error("NV097 inline arrays and elements are mixed");
                    unsigned stride=0;
                    for(unsigned attribute=0;attribute<16;++attribute) {
                        const auto format=reg(0x1760+attribute*4)&255;
                        if((format>>4)&15) stride+=(attribute_bytes(format)+3)&~3U;
                    }
                    if(!stride || (inline_words.size()*4)%stride) throw std::runtime_error("Incomplete NV097 inline vertex");
                    draw(0,static_cast<std::uint32_t>(inline_words.size()*4/stride),{},true);
                }
                if(index_count) {
                    const auto elements=std::span(indices).first(index_count);
                    draw(0,*std::ranges::max_element(elements)+1,elements);
                }
                primitive=0;index_count=0;
            }
        } else if(method==0x1810) queue_arrays(data&0xFFFFFF,(data>>24)+1);
        else if(method==0x1800) {auto* out=append_indices(2);out[0]=data&0xFFFF;out[1]=data>>16;}
        else if(method==0x1808) *append_indices(1)=data;
        else if(method==0x1818) inline_words.push_back(data);
        else if(method>=0x1880 && method<=0x18FC) {
            const auto attribute=(method-0x1880)/8,lane=((method-0x1880)/4)%2;
            if(!lane) current.attributes[attribute]={real(data),0,0,1};else current.attributes[attribute][1]=real(data);
        } else if(method>=0x1900 && method<=0x193C) current.attributes[(method-0x1900)/4]={
            float(static_cast<std::int16_t>(data)),float(static_cast<std::int16_t>(data>>16)),0,1};
        else if(method>=0x1940 && method<=0x197C) current.attributes[(method-0x1940)/4]={
            float(data&255)/255,float((data>>8)&255)/255,float((data>>16)&255)/255,float(data>>24)/255};
        else if(method>=0x1980 && method<=0x19FC) {
            const auto attribute=(method-0x1980)/8,lane=((method-0x1980)/4)%2*2;
            current.attributes[attribute][lane]=float(static_cast<std::int16_t>(data));
            current.attributes[attribute][lane+1]=float(static_cast<std::int16_t>(data>>16));
        } else if(method>=0x1A00 && method<=0x1AFC) current.attributes[(method-0x1A00)/16][((method-0x1A00)/4)%4]=real(data);
        else if(method>=0x440 && method<=0x47C) constants[4+(method-0x440)/16][((method-0x440)/4)%4]=real(data);
        else if(method>=0x480 && method<=0x57C) {
            const auto index=(method-0x480)/4;constants[8+(index/16)*8+(index%16)/4][index%4]=real(data);
        } else if(method>=0x580 && method<=0x67C) {
            const auto index=(method-0x580)/4;constants[12+(index/16)*8+(index%16)/4][index%4]=real(data);
        } else if(method>=0x680 && method<=0x6BC) constants[(method-0x680)/16][((method-0x680)/4)%4]=real(data);
        else if(method>=0x6C0 && method<=0x7BC) {
            const auto index=(method-0x6C0)/4;constants[68+(index/16)*8+(index%16)/4][index%4]=real(data);
        } else if(method>=0x840 && method<=0x93C) {
            const auto index=(method-0x840)/4;constants[64+(index/16)*8+(index%16)/4][index%4]=real(data);
        } else if(method>=0x9D0 && method<=0x9DC) constants[57][(method-0x9D0)/4]=real(data);
        else if(method>=0xA50 && method<=0xA5C) constants[56][(method-0xA50)/4]=real(data);
        else if(method>=0xA20 && method<=0xA2C) constants[59][(method-0xA20)/4]=real(data);
        else if(method>=0xAF0 && method<=0xAFC) constants[58][(method-0xAF0)/4]=real(data);
        else if(method==0x1E9C) program_load=data;
        else if(method==0x1EA0) {program_dirty|=program.start!=data;program.start=data;}
        else if(method==0x1EA4) constant_load=data;
        else if(method>=0xB00 && method<=0xB7C) {
            if(program_load>=program.tokens.size()) throw std::runtime_error("NV097 program upload outside instruction memory");
            const auto lane=((method-0xB00)/4)%4;
            program_dirty|=program.tokens[program_load][lane]!=data;program.tokens[program_load][lane]=data;if(lane==3) ++program_load;
        } else if(method>=0xB80 && method<=0xBFC) {
            if(constant_load>=constants.size()) throw std::runtime_error("NV097 constant upload outside context memory");
            const auto lane=((method-0xB80)/4)%4;constants[constant_load][lane]=real(data);if(lane==3) ++constant_load;
        } else if(method==0x1E90) {
            flush();auto launch=program;launch.start=data;ProgramVertex input{};
            for(unsigned lane=0;lane<4;++lane) input.attributes[0][lane]=real(reg(0x1E80+lane*4));
            renderer.launch_program(renderer.prepare_program(launch,true),constants,input);
            ++gpu_work;
        } else if(method==0x1D94) {
            flush();const auto complete_clear=select_target(data);
            const auto h=reg(0x1D98),v=reg(0x1D9C);
            const std::array<std::int32_t,4> rectangle{std::int32_t(h&0xFFFF),std::int32_t(v&0xFFFF),
                std::int32_t((h>>16)+1),std::int32_t((v>>16)+1)};
            const auto value=reg(0x1D8C),zeta=(reg(0x208)>>4)&15;
            renderer.clear_buffers(data,reg(0x1D90),zeta==1?float(value&0xFFFF)/65535:float(value>>8)/16777215,static_cast<std::uint8_t>(value),rectangle);
            if(data&0xF0) {active_surface->revision=++surface_revision;active_surface->color_cleared=complete_clear;}
            if(!capture_directory.empty()) {
                if(capture_trace.tellp()>32*1024*1024) capture_truncated=true;
                else capture_trace<<std::format("{{\"type\":\"clear\",\"target\":{},\"flags\":{},\"color\":{},\"format\":{},\"rectangle\":[{},{},{},{}]}}\n",
                    target,data,json(hex32(reg(0x1D90))),json(hex32(reg(0x208))),rectangle[0],rectangle[1],rectangle[2],rectangle[3]);
            }
            ++statistics.clears;
            ++gpu_work;
        } else if(method==0x1D70) {
            if(reg(0x1A4)!=8 || reg(0x1D6C)>92 || (reg(0x1D6C)&3)) throw std::runtime_error("Unbound NV097 semaphore DMA range");
            fence(semaphore_base+reg(0x1D6C),data);
        } else if(method==0x110) {
            // WAIT_FOR_IDLE orders GPU commands, not the submitting CPU. Our
            // single immediate context orders draws, copies and resource reuse.
            // Submit queued draws (and snapshot their RAM) before proceeding;
            // CPU-visible completion still uses semaphore queries and wait().
            flush();
        }
        else if(method==0x12C) {
            flush();select_target();
            if(overlay_target) {
                if(target!=overlay_target) throw std::runtime_error("Overlay presentation changed its scene target");
                renderer.end_overlay();overlay_target=0;
            } else renderer.copy_to_main();
            target=0;active_surface=nullptr;++statistics.flips;++gpu_work;capture_flip();if(owner.flip) owner.flip();
        }
        if(inline_words.size()>2*1024*1024) throw std::runtime_error("NV097 inline draw exceeds its bound");
    }
};
Gpu::Gpu(Renderer& renderer,Memory& memory,std::uint32_t semaphore_base):impl_(std::make_unique<Impl>(renderer,memory,*this,semaphore_base)) {}
Gpu::~Gpu()=default;
void Gpu::invalidate_memory(std::uint32_t address,std::uint32_t size) {impl_->invalidate_memory(address,size);}
void Gpu::remap_tile(std::uint32_t address,std::uint32_t size) {impl_->invalidate_memory(address,size,false);}
std::uint32_t Gpu::completed_cursor() const {return impl_->completed_cursor;}
void Gpu::performance(Performance* profile) {impl_->profile=profile;}
void Gpu::capture_frame(const std::filesystem::path& directory,bool automated) {
    if(directory.empty() || !impl_->capture_requested.empty() || !impl_->capture_directory.empty())
        throw std::runtime_error("A frame capture is already pending");
    impl_->capture_requested=directory;impl_->capture_automated=automated;
}
void Gpu::submit(std::uint32_t begin,std::uint32_t end,bool flush) {
    auto& g=*impl_;
    PerfScope timing(g.profile,PerfPhase::gpu_commands);
    if(end<begin || ((end-begin)&3) || end-begin>4*1024*1024) throw std::runtime_error("Invalid native GPU submission range");
    // A push-buffer submission is a bounded RAM range. Validate it once;
    // individual packet bounds still protect every header and payload read.
    const auto start=begin;
    if(!g.completed_cursor) g.completed_cursor=begin;
    const auto* commands=end==begin?nullptr:static_cast<const std::byte*>(g.memory.access(begin,end-begin));
    const auto word_at=[&](std::uint32_t address) {std::uint32_t word;std::memcpy(&word,commands+(address-start),4);return word;};
    ++g.statistics.submissions;
    while(begin<end) {
        const auto header=word_at(begin);begin+=4;++g.statistics.packets;
        if(header&0xA0030003U) throw std::runtime_error(std::format("Unsupported NV2A packet 0x{:08X} at 0x{:08X}",header,begin-4));
        const auto count=(header>>18)&0x7FF,first=header&0x1FFC,subchannel=(header>>13)&7;
        if(count>(end-begin)/4 || (!(header&0x40000000U) && count && first+(count-1)*4>=0x2000))
            throw std::runtime_error("NV2A packet extends beyond its submission or method bank");
        if(count && subchannel==0 && g.objects[0]==0xD) {
            const bool repeated=(header&0x40000000U)!=0;
            if(!has_method_effect(first,repeated?1:count)) {
                if(repeated) g.registers[0][first/4]=word_at(begin+(count-1)*4);
                else if(count==1) g.registers[0][first/4]=word_at(begin);
                else std::memcpy(g.registers[0].data()+first/4,commands+(begin-start),count*4);
                g.statistics.methods+=count;begin+=count*4;continue;
            }
            if(repeated && (first==0x1800 || first==0x1808)) {
                const auto elements=first==0x1800?count*2:count;
                auto* output=g.append_indices(elements);
                if(first==0x1808) std::memcpy(output,commands+(begin-start),count*4);
                else {
                    for(unsigned i=0;i<count;++i) {
                        const auto pair=word_at(begin+i*4);
                        output[i*2]=pair&0xFFFF;output[i*2+1]=pair>>16;
                    }
                }
                g.registers[0][first/4]=word_at(begin+(count-1)*4);
                g.statistics.methods+=count;begin+=count*4;continue;
            }
            if(repeated && first==0x1818) {
                if(count>2*1024*1024-g.inline_words.size()) throw std::runtime_error("NV097 inline draw exceeds its bound");
                const auto previous=g.inline_words.size();g.inline_words.resize(previous+count);
                std::memcpy(g.inline_words.data()+previous,commands+(begin-start),count*4);
                g.registers[0][first/4]=g.inline_words.back();g.statistics.methods+=count;begin+=count*4;continue;
            }
            const bool tokens=first>=0xB00 && first<=0xB7C;
            const bool constants=first>=0xB80 && first<=0xBFC;
            if(!repeated && (tokens || constants) && !(first&15) && !(count&3) && first+count*4<=(tokens?0xB80U:0xC00U)) {
                const auto index=tokens?g.program_load:g.constant_load;
                const auto limit=tokens?g.program.tokens.size():g.constants.size();
                if(index>limit || count/4>limit-index) throw std::runtime_error("NV097 shader upload outside its memory bank");
                const auto* payload=commands+(begin-start);
                if(tokens) {
                    g.program_dirty|=std::memcmp(g.program.tokens[index].data(),payload,count*4)!=0;
                    std::memcpy(g.program.tokens[index].data(),payload,count*4);g.program_load+=count/4;
                }
                else {std::memcpy(g.constants[index].data(),payload,count*4);g.constant_load+=count/4;}
                std::memcpy(g.registers[0].data()+first/4,payload,count*4);g.statistics.methods+=count;begin+=count*4;continue;
            }
        }
        for(unsigned word=0;word<count;++word) {
            const auto method=first+((header&0x40000000U)?0:word*4);
            if(method==0x1D70) g.command_cursor=begin+4;
            g.method(subchannel,method,word_at(begin));begin+=4;
        }
    }
    g.flush();if(flush) {g.renderer.native_context()->Flush();g.poll();}
}
void Gpu::begin_overlay() {
    auto& g=*impl_;
    if(g.overlay_target) throw std::runtime_error("Scene overlays already begun");
    g.flush();g.select_target();g.renderer.begin_overlay();g.overlay_target=g.target;++g.gpu_work;
}
void Gpu::restore_feedback() {auto& g=*impl_;g.flush();g.renderer.restore_feedback();}
void Gpu::preload_ui(std::uint32_t address,std::uint32_t format) {
    // Only resident single-level, two-dimensional BC3 atlases can be redrawn.
    // Use the regular texture cache so replacement packs, captures, storage
    // invalidation and live Clean HUD changes all retain their usual behavior.
    if((format&4) || ((format>>4)&15)!=2 || ((format>>8)&255)!=unsigned(TextureFormat::dxt5) ||
       ((format>>16)&15)!=1) return;
    auto& g=*impl_;address&=0x0FFFFFFF;
    const Impl::TextureKey key{address,format,0,0};
    if(!address || g.textures.contains(key)) return;
    const auto width=1U<<((format>>20)&15),height=1U<<((format>>24)&15);
    const auto size=width*height;
    const auto* bytes=static_cast<const std::byte*>(g.memory.try_access(address,size));
    if(!bytes) return;
    const TextureData source{width,height,TextureFormat::dxt5,{bytes,size}};
    if(ui_art_candidate(source)) g.textures.emplace(key,Impl::Texture{g.renderer.upload(source),size,0,true});
}
void Gpu::clean_hud(bool enabled) {
    auto& g=*impl_;g.flush();g.renderer.clean_hud(enabled);g.bindings={};
    // Only atlas candidates need new uploads. Keep world textures, rendered
    // surfaces and their feedback history in place.
    for(auto it=g.textures.begin();it!=g.textures.end();) {
        if(it->second.ui_art) {g.renderer.release(it->second.identifier);it=g.textures.erase(it);}
        else ++it;
    }
}
void Gpu::coverage(std::uint64_t value) {impl_->coverage=value;}
bool Gpu::busy() {auto& g=*impl_;g.poll();return g.fence_count!=0;}
void Gpu::wait() {auto& g=*impl_;g.flush();g.finish_visibility();g.fence(0,0);g.await([&]{return !g.fence_count;},PerfGpuWait::idle);}
void Gpu::wait_fence(std::uint32_t value,std::uint32_t issued) {
    auto& g=*impl_;
    // Match the SDK's unsigned comparison, including counter wraparound.
    g.await([&]{return issued-value>=issued-g.memory.load<std::uint32_t>(g.semaphore_base);},PerfGpuWait::semaphore);
}
void Gpu::snapshot() {
    auto& g=*impl_;g.flush();
    if(g.overlay_target) {
        g.renderer.set_target(g.overlay_target);g.renderer.end_overlay();g.overlay_target=g.target=0;return;
    }
    // Main holds the last presented frame. The bound surface may belong to an
    // unfinished frame or an offscreen pass when execution stops.
    if(g.statistics.flips) g.renderer.set_target(0);
    else if(g.target) g.renderer.copy_to_main();
    g.target=0;
}
GpuStats Gpu::stats() const {return impl_->statistics;}
}
