#include "cli_args.h"

#include <charconv>
#include <string_view>
#include <system_error>
#include <utility>

namespace mgpu::cli {
namespace {

Options invalid(std::string message) {
    Options options;
    options.ok = false;
    options.error = std::move(message);
    return options;
}

bool parseUnsigned(std::string_view text, std::uint32_t minimum,
                   std::uint32_t maximum, std::uint32_t& value) {
    if (text.empty()) return false;
    std::uint64_t parsed = 0;
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto result = std::from_chars(begin, end, parsed, 10);
    if (result.ec != std::errc{} || result.ptr != end ||
        parsed < minimum || parsed > maximum) return false;
    value = static_cast<std::uint32_t>(parsed);
    return true;
}

}  // namespace

Options parseArgs(int argc, const char* const argv[]) {
    if (argc <= 1) return Options{};
    if (argv == nullptr || argv[1] == nullptr) return invalid("Comando ausente.");

    Options options;
    const std::string_view command = argv[1];
    if (command == "help" || command == "--help" || command == "-h") {
        options.command = Command::Help;
        if (argc > 2) return invalid("O comando help não aceita argumentos.");
        return options;
    }
    if (command == "pair") {
        options.command = Command::Pair;
        if (argc != 3 || argv[2] == nullptr || std::string_view(argv[2]).empty() ||
            std::string_view(argv[2]).size() > 256) {
            return invalid("Uso: mgpu pair TOKEN");
        }
        options.token = argv[2];
        return options;
    }
    if (command == "info") options.command = Command::Info;
    else if (command == "devices") options.command = Command::Devices;
    else if (command == "test") options.command = Command::Test;
    else if (command == "bench") options.command = Command::Bench;
    else if (command == "resize-video") options.command = Command::VideoResize;
    else return invalid("Comando desconhecido: " + std::string(command));

    bool countSeen = false;
    bool heightSeen = false;
    int positional = 0;
    for (int index = 2; index < argc; ++index) {
        if (argv[index] == nullptr) return invalid("Argumento vazio.");
        const std::string_view argument = argv[index];
        if (argument == "--json") {
            options.json = true;
            continue;
        }
        if (!argument.empty() && argument.front() == '-') {
            return invalid("Opção desconhecida: " + std::string(argument));
        }

        if (options.command == Command::Test) {
            if (countSeen) return invalid("Argumento posicional inesperado: " + std::string(argument));
            if (!parseUnsigned(argument, 1, kMaxElementCount, options.elementCount)) {
                return invalid("Quantidade inválida. Use um inteiro entre 1 e 1.048.576.");
            }
            countSeen = true;
        } else if (options.command == Command::VideoResize) {
            if (positional == 0) options.inputPath = std::string(argument);
            else if (positional == 1) options.outputPath = std::string(argument);
            else if (positional == 2 && !heightSeen) {
                if (!parseUnsigned(argument, 144, 2160, options.targetHeight) ||
                    options.targetHeight % 2 != 0) {
                    return invalid("Altura inválida. Use um número par entre 144 e 2160.");
                }
                heightSeen = true;
            } else {
                return invalid("Argumento posicional inesperado: " + std::string(argument));
            }
            ++positional;
        } else {
            return invalid("Argumento posicional inesperado: " + std::string(argument));
        }
    }

    if (options.command == Command::VideoResize &&
        (options.inputPath.empty() || options.outputPath.empty() || positional < 2)) {
        return invalid("Uso: mgpu resize-video ENTRADA SAÍDA [ALTURA] [--json]");
    }
    return options;
}

}  // namespace mgpu::cli
