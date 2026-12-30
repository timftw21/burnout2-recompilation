#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

struct SDL_AudioStream;
namespace b2 {
struct EffectsImage;
struct SpatialResult;
// Each Xbox ear record holds 31 encoded filter taps and a sample delay.
using HrtfEntry=std::array<std::array<std::uint8_t,32>,2>;
struct AudioFormat {
    std::uint16_t tag=1,channels=1,block_align=2,bits=16,samples_per_block=0;
    std::uint32_t rate=48000;
    bool operator==(const AudioFormat&) const = default;
    std::int32_t pitch() const;
};
struct MixBin {std::uint32_t bin;std::int32_t volume;};
struct AudioPosition {std::uint32_t play,write;};
struct AudioPerformance {std::uint64_t batches=0,mix_ns=0,overruns=0;};
struct AudioCompletion {std::uint32_t token=0,bytes=0,status=0;};
enum class AudioBus {none,submix,effects,effects_manual};
std::vector<float> decode_audio(AudioFormat,std::span<const std::byte>);
void save_audio_wave(const std::filesystem::path&,std::span<const float> stereo);
class Audio {
public:
    explicit Audio(bool output=true,float gain=1);
    ~Audio();
    Audio(const Audio&)=delete;
    Audio& operator=(const Audio&)=delete;
    std::uint32_t create(AudioFormat,AudioBus bus=AudioBus::none,std::uint32_t input_bin=UINT32_MAX,std::uint32_t flags=0);
    void release(std::uint32_t);
    void data(std::uint32_t,std::span<const std::byte>);
    void bind(std::uint32_t,std::span<const std::byte>,std::uint32_t source_address=0); // Caller keeps storage alive until unbound.
    void format(std::uint32_t,AudioFormat);
    bool play(std::uint32_t,unsigned flags);
    void stop(std::uint32_t,unsigned flags=0,std::uint64_t delay=0);
    std::uint32_t status(std::uint32_t);
    AudioPosition positions(std::uint32_t);
    std::uint32_t position(std::uint32_t);
    void position(std::uint32_t,std::uint32_t bytes);
    void region(std::uint32_t,bool loop,std::uint32_t start,std::uint32_t bytes);
    void volume(std::uint32_t,std::int32_t hundredths_db);
    void headroom(std::uint32_t,std::uint32_t hundredths_db);
    void mixbin_headroom(std::uint32_t bin,std::uint32_t shift);
    void mixbins(std::uint32_t,std::span<const MixBin>,bool volumes_only=false);
    std::int32_t frequency(std::uint32_t,std::uint32_t hz);
    void pitch(std::uint32_t,std::int32_t);
    void route(std::uint32_t,std::uint32_t destination);
    void spatial(std::uint32_t,const SpatialResult&);
    void spatial(std::span<const std::uint32_t>,std::span<const SpatialResult>);
    void packets(std::uint32_t,unsigned capacity);
    bool packet(std::uint32_t,std::span<const std::byte>,std::uint32_t token);
    unsigned completed(std::uint32_t,std::span<AudioCompletion>);
    std::uint32_t packet_status(std::uint32_t);
    bool pause(std::uint32_t,unsigned mode);
    void flush(std::uint32_t,unsigned flags=0,std::uint64_t delay=0);
    void discontinuity(std::uint32_t);
    void mix(std::span<float> stereo);
    void output_gain(float);
    void smooth_effects(bool);
    std::uint32_t sample_clock() const {return frames_processed_.load(std::memory_order_relaxed);}
    void effects(const EffectsImage&,std::uint32_t reverb_index=UINT32_MAX);
    void effect_data(std::uint32_t byte_offset,std::span<std::byte> destination);
    void effect_data(std::uint32_t byte_offset,std::span<const std::byte> source,bool deferred);
    void commit_effects();
    std::uint32_t effect_x(std::uint32_t byte_offset,unsigned size);
    void effect_x(std::uint32_t byte_offset,unsigned size,std::uint32_t value);
    std::uint32_t effect_scratch(std::uint32_t byte_offset,unsigned size);
    void effect_scratch(std::uint32_t byte_offset,unsigned size,std::uint32_t value);
    std::uint32_t effect_program(std::uint32_t byte_offset,unsigned size);
    std::string failure();
    bool output_ready() const {return stream_!=nullptr;}
    // Explicit diagnostics, called between guest slices. Replay opens no device.
    void capture(const std::filesystem::path& directory);
    void performance(bool);
    AudioPerformance performance() const;
    static std::string inspect_capture(const std::filesystem::path& capture,const std::filesystem::path& effects,
                                      const std::filesystem::path& output);
private:
    friend std::string check_audio(const std::filesystem::path&,const std::filesystem::path&);
    struct VoiceControls {
        AudioFormat format;
        std::array<float,128> block{};
        std::uint32_t cached_block=UINT32_MAX,source_address=0;
        double cursor=0,step=1;
        float gain=1,headroom=1,spatial_gain=1;
        std::array<float,2> spatial_pan{1,1};
        std::array<float,2> front_back{1,0},environment_gain{1,0},environment_pole{};
        std::array<std::array<float,2>,2> environment_history{};
        double spatial_pitch=1;
        std::array<std::uint32_t,8> bins{0,1};
        std::array<float,32> bin_gains{};
        std::uint32_t bin_count=2,input_bin=UINT32_MAX;
        std::uint32_t byte_count=0,play_start=0,play_frames=0,loop_start=0,loop_frames=0,route=0;
        AudioBus bus=AudioBus::none;
        bool used=false,playing=false,loop=false;
    };
    struct LegacyVoiceState : VoiceControls {
        std::array<float,8> previous_gains{};
        bool gains_ready=false;
    };
    struct VoiceState : LegacyVoiceState {
        HrtfEntry ears{},previous_ears{};
        std::array<float,128> history{};
        std::array<std::array<float,2>,3> previous_samples{};
        double previous_step=0;
        float center=1;
        std::uint32_t flags=0,stop_flags=0;
        std::uint64_t stop_after=0;
        bool allocated=false,synchronized=false;
        void reset_history() {
            previous_samples={};previous_step=0;environment_history={};history={};previous_ears={};gains_ready=false;
        }
    };
    struct Packets;
    struct Voice : VoiceState {
        std::vector<std::byte> encoded;
        std::span<const std::byte> source;
        std::unique_ptr<Packets> packets;
    };
    Voice& voice(std::uint32_t);
    Voice& packet_voice(std::uint32_t);
    void publish_status(const Voice&);
    void publish_statuses();
    void publish_position(const Voice&);
    static AudioPosition current_position(const Voice&);
    std::uint32_t reserve_controls(unsigned count);
    void apply_controls(); // Consumer holds the SDL stream lock.
    static std::uint32_t frames(AudioFormat,std::uint32_t bytes);
    std::array<float,2> sample(Voice&,std::uint32_t frame);
    void mix_unlocked(std::span<float>);
    void mix_sources(std::span<float>);
    void mix_bins(std::span<float>,unsigned frames);
    bool acquire_voice(Voice&);
    bool can_synchronize(const Voice&) const;
    void stop_voice(Voice&,unsigned flags);
    void flush_packets(Voice&,unsigned flags);
    bool next_packet(Voice&);
    std::array<float,2> resample(Voice&,unsigned first,float fraction);
    void filter_ears(Voice&,std::span<const float>,std::span<std::array<float,2>>);
    void mix_voice(Voice&,std::span<const std::array<float,2>>,std::span<float>,unsigned frames);
    void send_voice(Voice&,std::span<const std::array<float,2>>,std::span<float>,unsigned frames);
    struct Capture;
    std::unique_ptr<Capture> snapshot();
    void restore(const Capture&);
    struct Probe;
    Probe* probe_=nullptr;
    struct Effects;
    std::unique_ptr<Effects> effects_;
    bool smooth_effects_=false;
    struct Live;
    std::unique_ptr<Live> live_;
    SDL_AudioStream* stream_=nullptr;
    std::vector<Voice> voices_;
    std::array<std::atomic<std::uint32_t>,256> statuses_{};
    std::array<std::atomic<std::uint64_t>,256> positions_{};
    struct ControlQueue;
    std::unique_ptr<ControlQueue> controls_; // Game-thread producer, audio-thread consumer.
    void effect_parameter(std::uint32_t word,std::uint32_t value,unsigned mask);
    std::array<std::uint32_t,32> bin_headroom_{};
    std::atomic<std::uint32_t> frames_processed_{0};
    std::atomic<bool> performance_enabled_{false};
    std::atomic<std::uint64_t> mix_batches_{0},mix_ns_{0},mix_overruns_{0};
    std::atomic<bool> failed_{false};
    std::array<char,256> failure_{};
};
std::string check_audio(const std::filesystem::path& effects={},const std::filesystem::path& output={});
}
