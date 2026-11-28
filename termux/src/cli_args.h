#pragma once

#include <cstdint>
#include <string>

namespace mgpu::cli {

constexpr std::uint32_t kDefaultElementCount = 256u;
constexpr std::uint32_t kMaxElementCount = 1'048'576u;
constexpr std::uint32_t kDefaultVideoHeight = 480u;

enum class Command {
    Help,
    Pair,
    Info,
    Devices,
    Test,
    Bench,
    VideoResize
};

struct Options {
    Command command = Command::Help;
    std::uint32_t elementCount = kDefaultElementCount;
    std::uint32_t targetHeight = kDefaultVideoHeight;
    bool json = false;
    bool ok = true;
    std::string token;
    std::string inputPath;
    std::string outputPath;
    std::string error;
};

Options parseArgs(int argc, const char* const argv[]);

}  // namespace mgpu::cli
