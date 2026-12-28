#pragma once
#include <filesystem>
#include <cstdint>
#include <span>
#include <string>

namespace b2 {
struct MemorySlice {std::uint32_t address,size;};
int run_app(const std::filesystem::path& xbe={},const std::filesystem::path& disc={},unsigned seconds=0,
            const std::filesystem::path& frame={},const std::filesystem::path& controls={},std::span<const MemorySlice> memory={},bool trace_io=false,
            const std::filesystem::path& settings="data/local/settings.cfg",std::span<const std::uint32_t> watch_semaphores={});
std::string check_window(const std::filesystem::path& image,bool warp);
int benchmark_airport(const std::filesystem::path& xbe,const std::filesystem::path& disc,
                      const std::filesystem::path& profile,const std::filesystem::path& output,bool detailed);
}
