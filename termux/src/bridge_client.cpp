#include "bridge_client.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace mgpu::bridge {
namespace {

constexpr std::uint16_t kPort = 43821;
constexpr std::uint64_t kMaxFileBytes = 1'073'741'824ULL;
constexpr std::uint32_t kMaxMessageBytes = 1'048'576U;

bool sendAll(int fd, const void* data, std::size_t size) {
    const auto* bytes = static_cast<const unsigned char*>(data);
    while (size > 0) {
        const ssize_t sent = ::send(fd, bytes, size, MSG_NOSIGNAL);
        if (sent < 0 && errno == EINTR) continue;
        if (sent <= 0) return false;
        bytes += sent;
        size -= static_cast<std::size_t>(sent);
    }
    return true;
}

bool receiveAll(int fd, void* data, std::size_t size) {
    auto* bytes = static_cast<unsigned char*>(data);
    while (size > 0) {
        const ssize_t received = ::recv(fd, bytes, size, 0);
        if (received < 0 && errno == EINTR) continue;
        if (received <= 0) return false;
        bytes += received;
        size -= static_cast<std::size_t>(received);
    }
    return true;
}

bool sendU16(int fd, std::uint16_t value) {
    const unsigned char bytes[2]{
        static_cast<unsigned char>((value >> 8U) & 0xffU),
        static_cast<unsigned char>(value & 0xffU)
    };
    return sendAll(fd, bytes, sizeof(bytes));
}

bool sendU32(int fd, std::uint32_t value) {
    const std::uint32_t network = htonl(value);
    return sendAll(fd, &network, sizeof(network));
}

bool sendU64(int fd, std::uint64_t value) {
    unsigned char bytes[8]{};
    for (int i = 7; i >= 0; --i) {
        bytes[i] = static_cast<unsigned char>(value & 0xffU);
        value >>= 8U;
    }
    return sendAll(fd, bytes, sizeof(bytes));
}

bool receiveU32(int fd, std::uint32_t& value) {
    std::uint32_t network = 0;
    if (!receiveAll(fd, &network, sizeof(network))) return false;
    value = ntohl(network);
    return true;
}

bool receiveU64(int fd, std::uint64_t& value) {
    unsigned char bytes[8]{};
    if (!receiveAll(fd, bytes, sizeof(bytes))) return false;
    value = 0;
    for (unsigned char byte : bytes) value = (value << 8U) | byte;
    return true;
}

std::string tokenPath() {
    const char* home = std::getenv("HOME");
    if (home == nullptr || *home == '\0') return {};
    return std::string(home) + "/.config/mgpu/token";
}

std::string baseName(const std::string& path) {
    const std::size_t separator = path.find_last_of("/\\");
    return separator == std::string::npos ? path : path.substr(separator + 1);
}

}  // namespace

std::string loadToken() {
    const std::string path = tokenPath();
    if (path.empty()) return {};
    std::ifstream input(path);
    std::string token;
    std::getline(input, token);
    while (!token.empty() && (token.back() == '\r' || token.back() == '\n' || token.back() == ' ' || token.back() == '\t')) {
        token.pop_back();
    }
    return token;
}

bool saveToken(const std::string& token, std::string& error) {
    if (token.empty() || token.size() > 256) {
        error = "Token inválido: informe entre 1 e 256 caracteres.";
        return false;
    }
    const char* home = std::getenv("HOME");
    if (home == nullptr || *home == '\0') {
        error = "A variável HOME não está definida.";
        return false;
    }
    const std::string config = std::string(home) + "/.config";
    const std::string directory = config + "/mgpu";
    if (::mkdir(config.c_str(), 0700) != 0 && errno != EEXIST) {
        error = "Não foi possível criar ~/.config.";
        return false;
    }
    if (::mkdir(directory.c_str(), 0700) != 0 && errno != EEXIST) {
        error = "Não foi possível criar ~/.config/mgpu.";
        return false;
    }
    const std::string path = directory + "/token";
    FILE* file = std::fopen(path.c_str(), "w");
    if (file == nullptr) {
        error = "Não foi possível salvar o token em ~/.config/mgpu/token.";
        return false;
    }
    const bool written = std::fwrite(token.data(), 1, token.size(), file) == token.size();
    const bool closed = std::fclose(file) == 0;
    if (!written || !closed || ::chmod(path.c_str(), 0600) != 0) {
        error = "Falha ao gravar ou proteger o arquivo do token.";
        return false;
    }
    return true;
}

Response request(
    Operation operation,
    const std::string& token,
    std::uint32_t elementCount,
    const std::string& inputPath,
    const std::string& outputPath,
    std::uint32_t targetHeight
) {
    Response response;
    if (token.empty() || token.size() > 256) {
        response.message = "Token ausente. Abra o app e execute: mgpu pair TOKEN";
        return response;
    }

    int inputFile = -1;
    std::ifstream file;
    std::uint64_t inputSize = 0;
    std::string fileName;
    if (operation == Operation::VideoResize) {
        if (targetHeight < 144 || targetHeight > 2160 || targetHeight % 2 != 0) {
            response.message = "Altura deve ser par e ficar entre 144 e 2160.";
            return response;
        }
        fileName = baseName(inputPath);
        if (fileName.empty() || fileName.size() > 255) {
            response.message = "Nome de arquivo de entrada inválido.";
            return response;
        }
        file.open(inputPath, std::ios::binary);
        if (!file) {
            response.message = "Não foi possível abrir o vídeo de entrada.";
            return response;
        }
        file.seekg(0, std::ios::end);
        const std::streamoff end = file.tellg();
        if (end <= 0 || static_cast<std::uint64_t>(end) > kMaxFileBytes) {
            response.message = "O arquivo precisa ter entre 1 byte e 1 GiB.";
            return response;
        }
        inputSize = static_cast<std::uint64_t>(end);
        file.seekg(0, std::ios::beg);
        if (outputPath.empty()) {
            response.message = "Informe o caminho do arquivo de saída.";
            return response;
        }
    }

    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        response.message = "Não foi possível criar o socket local.";
        return response;
    }

    timeval timeout{};
    timeout.tv_sec = 1800;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(kPort);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
        ::close(fd);
        response.message = "Melissa GPU Bridge não está disponível. Abra o aplicativo e mantenha o serviço ativo.";
        return response;
    }

    const unsigned char magic[4]{0x4d, 0x47, 0x50, 0x31};
    bool sent = sendAll(fd, magic, sizeof(magic)) &&
                sendAll(fd, &operation, 1) &&
                sendU16(fd, static_cast<std::uint16_t>(token.size())) &&
                sendAll(fd, token.data(), token.size());

    if (sent && operation == Operation::ComputeTest) {
        sent = sendU32(fd, elementCount);
    } else if (sent && operation == Operation::VideoResize) {
        sent = sendU32(fd, targetHeight) &&
               sendU64(fd, inputSize) &&
               sendU16(fd, static_cast<std::uint16_t>(fileName.size())) &&
               sendAll(fd, fileName.data(), fileName.size());
        char buffer[64 * 1024];
        while (sent && file) {
            file.read(buffer, sizeof(buffer));
            const std::streamsize count = file.gcount();
            if (count > 0) sent = sendAll(fd, buffer, static_cast<std::size_t>(count));
        }
        if (file.bad()) sent = false;
    }

    if (!sent) {
        ::close(fd);
        response.message = "Falha ao enviar a tarefa ao aplicativo.";
        return response;
    }

    unsigned char responseMagic[4]{};
    unsigned char status = 0;
    std::uint32_t messageSize = 0;
    if (!receiveAll(fd, responseMagic, sizeof(responseMagic)) ||
        std::memcmp(responseMagic, "MGR1", 4) != 0 ||
        !receiveAll(fd, &status, 1) ||
        !receiveU32(fd, messageSize) ||
        messageSize > kMaxMessageBytes) {
        ::close(fd);
        response.message = "Resposta inválida ou incompleta do aplicativo.";
        return response;
    }

    response.message.resize(messageSize);
    if (messageSize > 0 && !receiveAll(fd, response.message.data(), messageSize)) {
        ::close(fd);
        response.message = "A resposta do aplicativo foi interrompida.";
        return response;
    }

    std::uint64_t outputSize = 0;
    if (!receiveU64(fd, outputSize) || outputSize > kMaxFileBytes) {
        ::close(fd);
        response.ok = false;
        response.message += "\nTamanho de saída inválido.";
        return response;
    }

    if (outputSize > 0) {
        if (outputPath.empty()) {
            ::close(fd);
            response.message += "\nO aplicativo retornou um arquivo sem caminho de destino.";
            return response;
        }
        std::ofstream output(outputPath, std::ios::binary | std::ios::trunc);
        if (!output) {
            ::close(fd);
            response.message += "\nNão foi possível criar o arquivo de saída.";
            return response;
        }
        char buffer[64 * 1024];
        std::uint64_t remaining = outputSize;
        while (remaining > 0) {
            const std::size_t chunk = static_cast<std::size_t>(
                remaining < sizeof(buffer) ? remaining : sizeof(buffer)
            );
            if (!receiveAll(fd, buffer, chunk)) {
                output.close();
                ::unlink(outputPath.c_str());
                ::close(fd);
                response.message += "\nDownload do resultado incompleto.";
                return response;
            }
            output.write(buffer, static_cast<std::streamsize>(chunk));
            if (!output) {
                output.close();
                ::unlink(outputPath.c_str());
                ::close(fd);
                response.message += "\nFalha ao gravar o resultado recebido.";
                return response;
            }
            remaining -= chunk;
        }
    }

    ::close(fd);
    response.ok = status == 1;
    if (operation == Operation::VideoResize && response.ok) {
        response.message += "\nArquivo salvo em: " + outputPath;
    }
    return response;
}

}  // namespace mgpu::bridge
