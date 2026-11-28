#include "bridge_client.h"
#include "cli_args.h"

#include <iostream>
#include <string>

namespace {

std::string jsonEscape(const std::string& input) {
    static constexpr char hex[] = "0123456789abcdef";
    std::string output;
    output.reserve(input.size() + 8);
    for (unsigned char character : input) {
        switch (character) {
            case '"': output += "\\\""; break;
            case '\\': output += "\\\\"; break;
            case '\n': output += "\\n"; break;
            case '\r': output += "\\r"; break;
            case '\t': output += "\\t"; break;
            case '\b': output += "\\b"; break;
            case '\f': output += "\\f"; break;
            default:
                if (character < 0x20u) {
                    output += "\\u00";
                    output += hex[(character >> 4u) & 0x0fu];
                    output += hex[character & 0x0fu];
                } else {
                    output += static_cast<char>(character);
                }
        }
    }
    return output;
}

void printUsage(std::ostream& output) {
    output
        << "Melissa GPU Bridge • Termux client\n"
        << "Uso:\n"
        << "  mgpu pair TOKEN\n"
        << "  mgpu info [--json]\n"
        << "  mgpu devices [--json]\n"
        << "  mgpu test [1..1048576] [--json]\n"
        << "  mgpu bench [--json]\n"
        << "  mgpu resize-video ENTRADA SAÍDA [ALTURA] [--json]\n";
}

int printJson(bool success, const char* command, const std::string& output) {
    std::cout << "{\"ok\":" << (success ? "true" : "false")
              << ",\"command\":\"" << command
              << "\",\"output\":\"" << jsonEscape(output) << "\"}\n";
    return success ? 0 : 1;
}

}  // namespace

int main(int argc, const char* const argv[]) {
    const mgpu::cli::Options options = mgpu::cli::parseArgs(argc, argv);
    if (!options.ok) {
        std::cerr << "Erro: " << options.error << "\n\n";
        printUsage(std::cerr);
        return 2;
    }

    if (options.command == mgpu::cli::Command::Help) {
        printUsage(std::cout);
        return 0;
    }

    if (options.command == mgpu::cli::Command::Pair) {
        std::string error;
        if (!mgpu::bridge::saveToken(options.token, error)) {
            std::cerr << "Falha ao parear: " << error << '\n';
            return 1;
        }
        std::cout << "Token salvo com permissão privada em ~/.config/mgpu/token.\n";
        return 0;
    }

    const std::string token = mgpu::bridge::loadToken();
    if (token.empty()) {
        std::cerr << "Este Termux ainda não está pareado. Abra o Melissa GPU Bridge, "
                     "toque no cartão do token e execute:\n  mgpu pair TOKEN\n";
        return 1;
    }

    mgpu::bridge::Operation operation = mgpu::bridge::Operation::Info;
    const char* commandName = "info";
    switch (options.command) {
        case mgpu::cli::Command::Info:
            operation = mgpu::bridge::Operation::Info;
            commandName = "info";
            break;
        case mgpu::cli::Command::Devices:
            operation = mgpu::bridge::Operation::Info;
            commandName = "devices";
            break;
        case mgpu::cli::Command::Test:
            operation = mgpu::bridge::Operation::ComputeTest;
            commandName = "test";
            break;
        case mgpu::cli::Command::Bench:
            operation = mgpu::bridge::Operation::Bench;
            commandName = "bench";
            break;
        case mgpu::cli::Command::VideoResize:
            operation = mgpu::bridge::Operation::VideoResize;
            commandName = "resize-video";
            break;
        case mgpu::cli::Command::Help:
        case mgpu::cli::Command::Pair:
            return 0;
    }

    const mgpu::bridge::Response response = mgpu::bridge::request(
        operation, token, options.elementCount,
        options.inputPath, options.outputPath, options.targetHeight
    );

    if (options.json) {
        return printJson(response.ok, commandName, response.message);
    }
    std::cout << response.message;
    if (response.message.empty() || response.message.back() != '\n') std::cout << '\n';
    return response.ok ? 0 : 1;
}
