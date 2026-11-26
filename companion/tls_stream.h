#ifndef NBT_COMPANION_TLS_STREAM_H
#define NBT_COMPANION_TLS_STREAM_H

#include <string>

namespace nbt_companion {

// Generate a P-256 self-signed server identity (one day by default) using the operating
// system CSPRNG. Both outputs are PEM and remain caller-owned in-memory data.
bool CreateServerIdentity(std::string& cert_pem, std::string& key_pem,
                          std::string& error, unsigned validity_days = 1);

// TLS 1.2 mutual-authenticated byte stream over an already-connected socket
// (including QNX RFCOMM sockets). The server certificate and key, and the
// enrolled client's exact leaf certificate, are supplied as bounded PEM
// strings. No files are created by this class.
class TlsStream {
public:
    enum { Timeout = -2 };

    TlsStream();
    ~TlsStream();

    bool OpenServerPem(int connected_fd,
                       const std::string& server_cert_pem,
                       const std::string& server_key_pem,
                       const std::string& enrolled_client_cert_pem,
                       const std::string& client_cert_sha256_hex,
                       int timeout_ms);

    // Read/write one or more TLS application records. A successful read may
    // return fewer than capacity bytes. Each call is bounded to 16 KiB.
    // Read returns Timeout on an idle timeout, 0 on orderly TLS EOF, -1 on
    // transport/TLS error, or the positive number of plaintext bytes read.
    int Read(void* buffer, int capacity, int timeout_ms);
    int Write(const void* buffer, int length, int timeout_ms);
    void Close();
    const std::string& LastError() const;
    bool IsOpen() const;

private:
    struct Impl;
    Impl* impl_;
};

} // namespace nbt_companion

#endif
