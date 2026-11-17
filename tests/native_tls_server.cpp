#include "../companion/tls_stream.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <fstream>
#include <iostream>
#include <string>

static bool readBounded(const char* path, size_t maximum, std::string& output) {
    std::ifstream input(path, std::ios::binary);
    if (!input) return false;
    input.seekg(0, std::ios::end);
    std::streamoff length = input.tellg();
    if (length <= 0 || static_cast<size_t>(length) > maximum) return false;
    input.seekg(0, std::ios::beg);
    output.resize(static_cast<size_t>(length));
    input.read(&output[0], length);
    return input.good() || input.eof();
}

static bool writePublicCert(const char* path, const std::string& certificate) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) return false;
    output.write(certificate.data(), static_cast<std::streamsize>(certificate.size()));
    return output.good();
}

int main(int argc, char** argv) {
    if (argc != 5 && argc != 6) return 2;
    const bool expect_reject = argc == 6 && std::string(argv[5]) == "--expect-reject";
    int requested_port = atoi(argv[4]);
    if (requested_port < 1024 || requested_port > 65535) return 2;
    std::string client_certificate, server_certificate, server_key, error;
    if (!readBounded(argv[1], 32768, client_certificate)) return 3;
    if (!nbt_companion::CreateServerIdentity(server_certificate, server_key, error)) {
        std::cerr << error << std::endl; return 4;
    }
    if (!writePublicCert(argv[2], server_certificate)) return 5;

    int listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener < 0) return 6;
    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(static_cast<unsigned short>(requested_port));
    if (bind(listener, reinterpret_cast<struct sockaddr*>(&address), sizeof(address)) != 0 ||
        listen(listener, 1) != 0) { close(listener); return 7; }
    int connection = accept(listener, NULL, NULL);
    close(listener);
    if (connection < 0) return 9;

    nbt_companion::TlsStream tls;
    bool authenticated = tls.OpenServerPem(connection, server_certificate, server_key,
        client_certificate, argv[3], 3000);
    memset(&server_key[0], 0, server_key.size());
    if (!authenticated) {
        std::cerr << tls.LastError() << std::endl;
        close(connection);
        return expect_reject ? 0 : 10;
    }
    if (expect_reject) { tls.Close(); close(connection); return 11; }

    char request[4];
    char idle_byte;
    if (tls.Read(&idle_byte, 1, 50) != nbt_companion::TlsStream::Timeout) {
        std::cerr << "idle TLS read did not report timeout" << std::endl;
        tls.Close(); close(connection); return 12;
    }
    size_t received = 0;
    while (received < sizeof(request)) {
        int count = tls.Read(request + received, static_cast<int>(sizeof(request) - received), 3000);
        if (count == nbt_companion::TlsStream::Timeout) continue;
        if (count <= 0) { std::cerr << tls.LastError() << std::endl; tls.Close(); close(connection); return 13; }
        received += static_cast<size_t>(count);
    }
    if (memcmp(request, "ping", sizeof(request)) != 0) { tls.Close(); close(connection); return 14; }
    if (tls.Write("pong", 4, 3000) != 4) { std::cerr << tls.LastError() << std::endl; tls.Close(); close(connection); return 15; }
    tls.Close();
    close(connection);
    return 0;
}
