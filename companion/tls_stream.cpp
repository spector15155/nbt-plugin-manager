#include "tls_stream.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/error.h>
#include <mbedtls/ecp.h>
#include <mbedtls/entropy.h>
#include <mbedtls/md.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/x509.h>

namespace nbt_companion {
namespace {

const size_t kMaxIdentityPem = 32768;
const size_t kMaxClientCertPem = 32768;
const int kMaxIo = 16384;

struct RandomSource {
    int fd;
    RandomSource() : fd(open("/dev/urandom", O_RDONLY)) {}
    ~RandomSource() { if (fd >= 0) close(fd); }
};

int SystemRandom(void* opaque, unsigned char* output, size_t length) {
    RandomSource* source = static_cast<RandomSource*>(opaque);
    if (!source || source->fd < 0 || (!output && length)) return -1;
    size_t done = 0;
    while (done < length) {
        ssize_t n = read(source->fd, output + done, length - done);
        if (n > 0) { done += static_cast<size_t>(n); continue; }
        if (n < 0 && errno == EINTR) continue;
        return -1;
    }
    return 0;
}

std::string ErrorText(const char* what, int code) {
    char detail[160];
    mbedtls_strerror(code, detail, sizeof(detail));
    return std::string(what) + ": " + detail;
}

bool FormatTime(time_t value, char output[16]) {
    struct tm* utc = gmtime(&value);
    if (!utc) return false;
    return strftime(output, 16, "%Y%m%d%H%M%S", utc) == 14;
}

bool SetError(std::string* error, const std::string& value) {
    if (error) *error = value;
    return false;
}

} // namespace

bool CreateServerIdentity(std::string& cert_pem, std::string& key_pem,
                          std::string& error, unsigned validity_days) {
    cert_pem.clear(); key_pem.clear(); error.clear();
    if(validity_days<1 || validity_days>3650)return SetError(&error,"invalid identity lifetime");
    RandomSource random;
    if (random.fd < 0) return SetError(&error, "cannot open /dev/urandom");

    mbedtls_ctr_drbg_context drbg;
    mbedtls_pk_context key;
    mbedtls_x509write_cert cert;
    mbedtls_mpi serial;
    mbedtls_ctr_drbg_init(&drbg); mbedtls_pk_init(&key);
    mbedtls_x509write_crt_init(&cert); mbedtls_mpi_init(&serial);
    int rc = mbedtls_ctr_drbg_seed(&drbg, SystemRandom, &random,
        reinterpret_cast<const unsigned char*>("NBT companion identity"), 23);
    if (rc == 0) rc = mbedtls_pk_setup(&key, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY));
    if (rc == 0) rc = mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1,
        mbedtls_pk_ec(key), mbedtls_ctr_drbg_random, &drbg);

    unsigned char serial_bytes[16];
    if (rc == 0) rc = SystemRandom(&random, serial_bytes, sizeof(serial_bytes));
    if (rc == 0) rc = mbedtls_mpi_read_binary(&serial, serial_bytes, sizeof(serial_bytes));
    if (rc == 0) rc = mbedtls_x509write_crt_set_serial(&cert, &serial);

    char not_before[16], not_after[16];
    time_t now = time(NULL);
    if (rc == 0 && (now == static_cast<time_t>(-1) ||
                    !FormatTime(now - 15 * 60, not_before) ||
                    !FormatTime(now + static_cast<time_t>(validity_days)*86400, not_after))) rc = -1;
    if (rc == 0) {
        mbedtls_x509write_crt_set_version(&cert, MBEDTLS_X509_CRT_VERSION_3);
        mbedtls_x509write_crt_set_md_alg(&cert, MBEDTLS_MD_SHA256);
        mbedtls_x509write_crt_set_subject_key(&cert, &key);
        mbedtls_x509write_crt_set_issuer_key(&cert, &key);
        rc = mbedtls_x509write_crt_set_subject_name(&cert, "CN=NBT Store Debug");
    }
    if (rc == 0) rc = mbedtls_x509write_crt_set_issuer_name(&cert, "CN=NBT Store Debug");
    if (rc == 0) rc = mbedtls_x509write_crt_set_validity(&cert, not_before, not_after);
    if (rc == 0) rc = mbedtls_x509write_crt_set_basic_constraints(&cert, 0, -1);
    if (rc == 0) rc = mbedtls_x509write_crt_set_key_usage(&cert, MBEDTLS_X509_KU_DIGITAL_SIGNATURE);
    static unsigned char server_auth_oid[] = { 0x2b, 0x06, 0x01, 0x05, 0x05, 0x07, 0x03, 0x01 };
    mbedtls_asn1_sequence extended_usage;
    memset(&extended_usage, 0, sizeof(extended_usage));
    extended_usage.buf.tag = MBEDTLS_ASN1_OID;
    extended_usage.buf.len = sizeof(server_auth_oid);
    extended_usage.buf.p = server_auth_oid;
    if (rc == 0) rc = mbedtls_x509write_crt_set_ext_key_usage(&cert, &extended_usage);
    unsigned char cert_buffer[8192], key_buffer[4096];
    memset(cert_buffer, 0, sizeof(cert_buffer)); memset(key_buffer, 0, sizeof(key_buffer));
    if (rc == 0) rc = mbedtls_x509write_crt_pem(&cert, cert_buffer, sizeof(cert_buffer),
                                                mbedtls_ctr_drbg_random, &drbg);
    if (rc == 0) rc = mbedtls_pk_write_key_pem(&key, key_buffer, sizeof(key_buffer));
    if (rc == 0) {
        cert_pem.assign(reinterpret_cast<char*>(cert_buffer));
        key_pem.assign(reinterpret_cast<char*>(key_buffer));
    } else {
        error = ErrorText("server identity generation failed", rc);
        cert_pem.clear(); key_pem.clear();
    }
    memset(cert_buffer, 0, sizeof(cert_buffer)); memset(key_buffer, 0, sizeof(key_buffer));
    memset(serial_bytes, 0, sizeof(serial_bytes));
    mbedtls_mpi_free(&serial); mbedtls_x509write_crt_free(&cert);
    mbedtls_pk_free(&key); mbedtls_ctr_drbg_free(&drbg);
    return rc == 0;
}

struct TlsStream::Impl {
    int fd;
    int timeout_ms;
    std::string error;
    struct timespec deadline;
    bool deadline_valid;
    RandomSource random;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_ssl_config config;
    mbedtls_ssl_context ssl;
    mbedtls_x509_crt own_cert;
    mbedtls_x509_crt client_cert;
    mbedtls_pk_context own_key;
    bool ssl_setup;
    bool opened;

    Impl() : fd(-1), timeout_ms(0), deadline_valid(false), ssl_setup(false), opened(false) {
        mbedtls_ctr_drbg_init(&drbg); mbedtls_ssl_config_init(&config);
        mbedtls_ssl_init(&ssl); mbedtls_x509_crt_init(&own_cert);
        mbedtls_x509_crt_init(&client_cert); mbedtls_pk_init(&own_key);
    }
    ~Impl() {
        mbedtls_ssl_free(&ssl); mbedtls_ssl_config_free(&config);
        mbedtls_x509_crt_free(&own_cert); mbedtls_x509_crt_free(&client_cert);
        mbedtls_pk_free(&own_key); mbedtls_ctr_drbg_free(&drbg);
    }
    static int Send(void* opaque, const unsigned char* buffer, size_t length) {
        Impl* self = static_cast<Impl*>(opaque);
        if (length > static_cast<size_t>(kMaxIo)) return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
        int ready = self->Wait(POLLOUT);
        if (ready == 0) return MBEDTLS_ERR_SSL_TIMEOUT;
        if (ready < 0)
            return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
        ssize_t n;
        do { n = write(self->fd, buffer, length); } while (n < 0 && errno == EINTR);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return MBEDTLS_ERR_SSL_WANT_WRITE;
        return n > 0 ? static_cast<int>(n) : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    }
    static int Recv(void* opaque, unsigned char* buffer, size_t length) {
        Impl* self = static_cast<Impl*>(opaque);
        if (length > static_cast<size_t>(kMaxIo)) return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
#ifdef __QNXNTO__
        // The nonblocking RFCOMM node pulls pending bytes from the Bluetooth
        // stack on read. Waiting for POLLIN first can strand the ClientHello.
        int remaining = self->RemainingMs();
        if (remaining == 0) return MBEDTLS_ERR_SSL_TIMEOUT;
        ssize_t n = read(self->fd, buffer, length);
        if (n < 0 && errno == EINTR) return MBEDTLS_ERR_SSL_WANT_READ;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            usleep((remaining < 10 ? remaining : 10) * 1000);
            return MBEDTLS_ERR_SSL_WANT_READ;
        }
#else
        int ready = self->Wait(POLLIN);
        if (ready == 0) return MBEDTLS_ERR_SSL_TIMEOUT;
        if (ready < 0)
            return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
        ssize_t n;
        do { n = read(self->fd, buffer, length); } while (n < 0 && errno == EINTR);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return MBEDTLS_ERR_SSL_WANT_READ;
#endif
        if (n == 0) return MBEDTLS_ERR_SSL_CONN_EOF;
        return n > 0 ? static_cast<int>(n) : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    }
    bool Fail(const std::string& message) { error = message; return false; }
    bool SetDeadline(int milliseconds) {
        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
            deadline_valid = false;
            error = "monotonic clock unavailable";
            return false;
        }
        deadline = now;
        deadline.tv_sec += milliseconds / 1000;
        deadline.tv_nsec += static_cast<long>(milliseconds % 1000) * 1000000L;
        if (deadline.tv_nsec >= 1000000000L) { ++deadline.tv_sec; deadline.tv_nsec -= 1000000000L; }
        deadline_valid = true;
        return true;
    }
    int RemainingMs() const {
        if (!deadline_valid) return 0;
        struct timespec now;
        if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
        int64_t remaining_ns = (static_cast<int64_t>(deadline.tv_sec) - static_cast<int64_t>(now.tv_sec)) * 1000000000LL +
                               static_cast<int64_t>(deadline.tv_nsec) - static_cast<int64_t>(now.tv_nsec);
        if (remaining_ns <= 0) return 0;
        int64_t ms = (remaining_ns + 999999LL) / 1000000LL;
        return ms > 2147483647LL ? 2147483647 : static_cast<int>(ms);
    }
    bool Expired() const { return RemainingMs() == 0; }
    int Wait(short events) {
        for (;;) {
            int remaining = RemainingMs();
            if (remaining == 0) return 0;
            struct pollfd pfd;
            pfd.fd = fd; pfd.events = events; pfd.revents = 0;
            int ready = poll(&pfd, 1, remaining);
            if (ready < 0 && errno == EINTR) continue;
            if (ready <= 0) return ready;
            if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) return -1;
            return ready;
        }
    }
};

TlsStream::TlsStream() : impl_(new Impl) {}
TlsStream::~TlsStream() { Close(); delete impl_; }

bool TlsStream::OpenServerPem(int connected_fd,
        const std::string& server_cert_pem, const std::string& server_key_pem,
        const std::string& enrolled_client_cert_pem,
        const std::string& client_cert_sha256_hex, int timeout_ms) {
    if (impl_->ssl_setup) return impl_->Fail("TLS stream instances are single-use");
    impl_->error.clear();
    if (connected_fd < 0 || timeout_ms <= 0 || timeout_ms > 60000)
        return impl_->Fail("invalid socket or timeout");
    if (server_cert_pem.empty() || server_cert_pem.size() > kMaxIdentityPem ||
        server_key_pem.empty() || server_key_pem.size() > kMaxIdentityPem ||
        enrolled_client_cert_pem.empty() || enrolled_client_cert_pem.size() > kMaxClientCertPem)
        return impl_->Fail("certificate or key exceeds input bounds");
    if (client_cert_sha256_hex.size() != 64)
        return impl_->Fail("client certificate pin must be 64 hexadecimal characters");
    for (size_t i = 0; i < client_cert_sha256_hex.size(); ++i) {
        char c = client_cert_sha256_hex[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
            return impl_->Fail("client certificate pin is not hexadecimal");
    }
    impl_->fd = connected_fd; impl_->timeout_ms = timeout_ms;
    int rc = mbedtls_ctr_drbg_seed(&impl_->drbg, SystemRandom, &impl_->random,
        reinterpret_cast<const unsigned char*>("NBT Bluetooth TLS"), 17);
    if (rc == 0) rc = mbedtls_x509_crt_parse(&impl_->own_cert,
        reinterpret_cast<const unsigned char*>(server_cert_pem.c_str()), server_cert_pem.size() + 1);
    if (rc == 0) rc = mbedtls_pk_parse_key(&impl_->own_key,
        reinterpret_cast<const unsigned char*>(server_key_pem.c_str()), server_key_pem.size() + 1,
        NULL, 0, mbedtls_ctr_drbg_random, &impl_->drbg);
    if (rc == 0) rc = mbedtls_x509_crt_parse(&impl_->client_cert,
        reinterpret_cast<const unsigned char*>(enrolled_client_cert_pem.c_str()),
        enrolled_client_cert_pem.size() + 1);
    if (rc != 0) return impl_->Fail(ErrorText("certificate/key parse failed", rc));
    rc = mbedtls_ssl_config_defaults(&impl_->config, MBEDTLS_SSL_IS_SERVER,
                                     MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (rc == 0) {
        mbedtls_ssl_conf_min_tls_version(&impl_->config, MBEDTLS_SSL_VERSION_TLS1_2);
        mbedtls_ssl_conf_max_tls_version(&impl_->config, MBEDTLS_SSL_VERSION_TLS1_2);
        static const int suites[] = {
            MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
            MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
            0
        };
        mbedtls_ssl_conf_ciphersuites(&impl_->config, suites);
        mbedtls_ssl_conf_authmode(&impl_->config, MBEDTLS_SSL_VERIFY_REQUIRED);
        mbedtls_ssl_conf_ca_chain(&impl_->config, &impl_->client_cert, NULL);
        mbedtls_ssl_conf_rng(&impl_->config, mbedtls_ctr_drbg_random, &impl_->drbg);
        mbedtls_ssl_conf_renegotiation(&impl_->config, MBEDTLS_SSL_RENEGOTIATION_DISABLED);
        rc = mbedtls_ssl_conf_own_cert(&impl_->config, &impl_->own_cert, &impl_->own_key);
    }
    if (rc == 0) rc = mbedtls_ssl_setup(&impl_->ssl, &impl_->config);
    if (rc != 0) return impl_->Fail(ErrorText("TLS setup failed", rc));
    impl_->ssl_setup = true;
    mbedtls_ssl_set_bio(&impl_->ssl, impl_, Impl::Send, Impl::Recv, NULL);
    if (!impl_->SetDeadline(timeout_ms)) return false;
    do { rc = mbedtls_ssl_handshake(&impl_->ssl); }
    while (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE);
    if (rc == 0 && impl_->Expired()) rc = MBEDTLS_ERR_SSL_TIMEOUT;
    if (rc != 0) return impl_->Fail(ErrorText("TLS 1.2 mutual-authentication failed", rc));
    const mbedtls_x509_crt* peer = mbedtls_ssl_get_peer_cert(&impl_->ssl);
    if (!peer || !peer->raw.p || peer->raw.len == 0 || peer->raw.len > 32768)
        return impl_->Fail("TLS peer certificate is missing or too large");
    unsigned char digest[32];
    rc = mbedtls_sha256(peer->raw.p, peer->raw.len, digest, 0);
    if (rc != 0) return impl_->Fail(ErrorText("client certificate pin hash failed", rc));
    unsigned char expected[32];
    for (size_t i = 0; i < sizeof(expected); ++i) {
        const char* hex = client_cert_sha256_hex.c_str() + i * 2;
        unsigned int byte = 0;
        sscanf(hex, "%2x", &byte); expected[i] = static_cast<unsigned char>(byte);
    }
    volatile unsigned int difference = 0;
    for (size_t i = 0; i < sizeof(digest); ++i) difference |= digest[i] ^ expected[i];
    memset(digest, 0, sizeof(digest)); memset(expected, 0, sizeof(expected));
    if (difference != 0) return impl_->Fail("TLS client certificate pin mismatch");
    impl_->opened = true;
    return true;
}

int TlsStream::Read(void* buffer, int capacity, int timeout_ms) {
    if (!IsOpen() || !buffer || capacity <= 0 || capacity > kMaxIo || timeout_ms <= 0) {
        impl_->error = "invalid TLS read"; return -1;
    }
    impl_->timeout_ms = timeout_ms;
    if (!impl_->SetDeadline(timeout_ms)) return -1;
    int rc;
    do { rc = mbedtls_ssl_read(&impl_->ssl, static_cast<unsigned char*>(buffer), capacity); }
    while (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE);
    if (rc == MBEDTLS_ERR_SSL_TIMEOUT) return Timeout;
    if (rc < 0) impl_->error = ErrorText("TLS read failed", rc);
    return rc;
}

int TlsStream::Write(const void* buffer, int length, int timeout_ms) {
    if (!IsOpen() || (!buffer && length) || length <= 0 || length > kMaxIo || timeout_ms <= 0) {
        impl_->error = "invalid TLS write"; return -1;
    }
    impl_->timeout_ms = timeout_ms;
    if (!impl_->SetDeadline(timeout_ms)) return -1;
    int done = 0;
    while (done < length) {
        int rc = mbedtls_ssl_write(&impl_->ssl,
            static_cast<const unsigned char*>(buffer) + done, length - done);
        if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (rc <= 0) { impl_->error = ErrorText("TLS write failed", rc); return -1; }
        done += rc;
    }
    return done;
}

void TlsStream::Close() {
    if (!impl_) return;
    if (impl_->fd >= 0) {
        if (impl_->timeout_ms > 0) impl_->SetDeadline(impl_->timeout_ms);
        if (impl_->opened) mbedtls_ssl_close_notify(&impl_->ssl);
        impl_->opened = false;
        impl_->fd = -1; // The caller retains ownership of the connected socket.
    }
}
const std::string& TlsStream::LastError() const { return impl_->error; }
bool TlsStream::IsOpen() const { return impl_ && impl_->fd >= 0 && impl_->opened; }

} // namespace nbt_companion
