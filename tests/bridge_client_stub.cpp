#include "bridge_client.h"

namespace mgpu::bridge {

std::string loadToken() { return "host-test-token"; }
bool saveToken(const std::string&, std::string&) { return true; }

Response request(
    Operation operation,
    const std::string&,
    std::uint32_t elementCount,
    const std::string&,
    const std::string&,
    std::uint32_t
) {
    switch (operation) {
        case Operation::Info:
            return {true, "Vulkan: disponível\nGPU: Host test stub"};
        case Operation::ComputeTest:
            return {true, "COMPUTE: SUCESSO\nElementos processados: " + std::to_string(elementCount)};
        case Operation::Bench:
            return {true, "=== 1048576 elementos ===\nCOMPUTE: SUCESSO"};
        case Operation::VideoResize:
            return {false, "Host smoke test does not transfer media."};
    }
    return {false, "Unsupported operation"};
}

}  // namespace mgpu::bridge
