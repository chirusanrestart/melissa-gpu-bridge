#pragma once

#include <cstdint>
#include <string>

namespace mgpu::bridge {

enum class Operation : std::uint8_t {
    Info = 1,
    ComputeTest = 2,
    Bench = 3,
    VideoResize = 4
};

struct Response {
    bool ok = false;
    std::string message;
};

std::string loadToken();
bool saveToken(const std::string& token, std::string& error);
Response request(
    Operation operation,
    const std::string& token,
    std::uint32_t elementCount = 256,
    const std::string& inputPath = {},
    const std::string& outputPath = {},
    std::uint32_t targetHeight = 480
);

}  // namespace mgpu::bridge
