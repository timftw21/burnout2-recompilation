#pragma once
#include "cpu/cpu.h"
#include "game/xbe.h"
#include "graphics/gpu.h"
#include <memory>
#include <string>

namespace b2 {
class Input;
struct ScriptResult;
struct GameSettings {
    float aspect=4.f/3;
    bool motion_blur=true;
    bool skip_intro=false,fast_load=false,clean_hud=false;
    unsigned draw_distance=1;
    unsigned camera_fov=100;
    bool loop_track=false;
    unsigned resolution_scale=1;
    bool smooth_effects=false;
};
struct XboxHost {
    Renderer* renderer=nullptr;
    Input* input=nullptr;
    std::function<bool()> poll;
    std::function<void()> flip;
    bool trace_io=false;
    std::array<std::uint32_t,4> watch_semaphores{};
    std::filesystem::path storage_root;
    Performance* performance=nullptr;
    float aspect=4.f/3;
    bool widescreen() const {return aspect>4.f/3;}
    float widescreen_aspect() const {return widescreen()?aspect:16.f/9;}
    bool motion_blur=true;
    bool skip_intro=false,fast_load=false,clean_hud=false;
    bool audio_output=true;
    bool smooth_effects=false;
    unsigned draw_distance=1;
    unsigned camera_fov=100;
    unsigned resolution_scale=1;
    // XC_LANGUAGE answered to the title: 1 English, 3 German, 4 French, 5 Spanish, 6 Italian.
    // The original game reads it once at start-up and honours it only for a European (region 4) executable.
    unsigned language=1;
    std::filesystem::path custom_music_root;
    std::filesystem::path imported_tracks;
    std::filesystem::path mods_root;
    std::vector<std::string> enabled_mods;
    bool loop_track=false;
    std::function<void(bool)> music_loop_changed;
    Achievements* achievements=nullptr;
    std::function<void(const ScriptResult&)> script_output;
};
struct BootIo {
    std::uint32_t ordinal=0,status=0,information=0,callsite=0;
    std::string path;
    std::uint32_t options=0,requested=0;
    std::uint64_t offset=0;
    std::uint32_t buffer=0;
};
struct BootAllocation {
    std::uint32_t address=0,size=0,committed=0,protect=0;
};
struct BootThread {
    std::uint32_t id=0,routine=0,system=0,eip=0,stack=0,wait_object=0;
    std::string state;
    bool suspended=false;
};
struct BootResult {
    bool entry_returned=false,main_reached=false;
    bool graphics_device_created=false,graphics_initialized=false;
    bool audio_device_created=false;
    std::uint32_t audio_buffers=0;
    std::uint32_t audio_effects=0;
    std::string audio_error;
    std::string graphics_adapter;
    GpuStats graphics;
    std::vector<BootIo> io;
    std::vector<BootAllocation> allocations;
    std::vector<BootThread> threads;
    std::array<std::uint32_t,5> last_failed_allocation{};
    std::uint32_t active_thread=0,threads_created=0;
    std::uint64_t vblank_callbacks=0;
    float original_camera_far=0,camera_far=0;
    unsigned original_world_sections=0,extra_world_sections=0;
    std::uint64_t extra_world_batches=0;
    std::string boundary;
    Cpu cpu;
    ExecutionDiagnostic diagnostic;
    std::array<std::uint32_t,16> stack_words{};
    std::uint32_t stack_word_count=0;
    std::array<std::uint64_t,512> service_calls{};
};
class Xbox {
public:
    Xbox(Xbe&,Memory&,std::span<std::byte> ram,const std::filesystem::path& disc = {},XboxHost host = {});
    ~Xbox();
    Xbox(const Xbox&)=delete;
    Xbox& operator=(const Xbox&)=delete;
    BootResult run(std::uint32_t visit_budget,std::uint32_t break_address=0,std::uint32_t break_hit=1);
    bool save_frame(const std::filesystem::path&);
    void output_gain(float);
    bool fast_loading() const;
    struct RaceView {
        unsigned mode,course;
        bool loading,chase;
        std::uint64_t step;
    };
    RaceView race_view() const;
    const char* activity() const; // Static label for the current game mode.
    void settings(const GameSettings&); // Apply at a completed game frame.
    const ScriptResult& startup_scripts() const;
    void capture_frame(const std::filesystem::path& directory,bool automated=false);
    void performance_recording(bool);
    PerfCounters performance_counters() const;
private:
    friend void native_platform(Cpu&,Memory&,std::uint32_t);
    friend void title_enhancement(Cpu&,Memory&,std::uint32_t);
    friend bool title_track(Cpu&,Memory&,std::uint32_t,std::uint32_t);
    friend bool title_music(Cpu&,Memory&,std::uint32_t);
    friend std::string check_track_import(const std::filesystem::path&,const std::filesystem::path&,const std::filesystem::path&,const std::filesystem::path&);
    friend std::string check_storage(const std::filesystem::path&,const std::filesystem::path&);
    friend std::string check_visibility(const std::filesystem::path&,const std::filesystem::path&,bool);
    friend std::string check_replays(const std::filesystem::path&,const std::filesystem::path&,const std::filesystem::path&);
    friend std::string check_mods(const std::filesystem::path&,const std::filesystem::path&,const std::filesystem::path&);
    friend std::string check_audio_listener(const std::filesystem::path&,const std::filesystem::path&);
    friend std::string check_music(const std::filesystem::path&,const std::filesystem::path&,const std::filesystem::path&);
    friend std::string check_custom_music(const std::filesystem::path&,const std::filesystem::path&,const std::filesystem::path&);
    struct State;
    std::unique_ptr<State> state_;
};
std::string check_storage(const std::filesystem::path& xbe,const std::filesystem::path& output);
std::string check_visibility(const std::filesystem::path& xbe,const std::filesystem::path& output,bool warp=false);
std::string check_replays(const std::filesystem::path& xbe,const std::filesystem::path& disc,const std::filesystem::path& output);
std::string check_mods(const std::filesystem::path& xbe,const std::filesystem::path& disc,const std::filesystem::path& output);
std::string check_track_import(const std::filesystem::path& xbe,const std::filesystem::path& disc,const std::filesystem::path& assets,const std::filesystem::path& output);
std::string check_audio_listener(const std::filesystem::path& xbe,const std::filesystem::path& output);
std::string check_music(const std::filesystem::path& xbe,const std::filesystem::path& disc,const std::filesystem::path& output);
std::string check_custom_music(const std::filesystem::path& xbe,const std::filesystem::path& output,const std::filesystem::path& cache={});
}
