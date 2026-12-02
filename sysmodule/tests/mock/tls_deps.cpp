#include "tls_mock.h"
#include "omnisave.h"
#include <mbedtls/ssl.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <ctime>

TlsMock tls_mock;
char g_http_last_err[CURL_ERROR_SIZE] = {};
const mbedtls_x509_crt_profile mbedtls_x509_crt_profile_default = {};

static bool fault(RootFault kind) {
    return tls_mock.fault == kind &&
           tls_mock.current_index == tls_mock.fault_index;
}

extern "C" bool hosversionAtLeast(u32 major, u32 minor, u32 micro) {
    return tls_mock.firmware >= ((major << 16) | (minor << 8) | micro);
}
extern "C" void __libnx_init_time(void) {
    ++tls_mock.clock_initializations;
    if (!tls_mock.clock_bootstrap_failure)
        tls_mock.c_time = tls_mock.sdk_time;
}
extern "C" time_t time(time_t *output) noexcept {
    time_t now = tls_mock.c_time;
    if (output)
        *output = now;
    return now;
}
extern "C" Result timeGetCurrentTime(TimeType, u64 *output) {
    *output = tls_mock.sdk_time;
    return tls_mock.clock_read_failure ? 1 : 0;
}
extern "C" u64 armGetSystemTick(void) { return tls_mock.ticks; }
extern "C" u64 armNsToTicks(u64 ns) { return ns * 192 / 10000; }
extern "C" Result csrngInitialize(void) {
    return tls_mock.rng_init_failure ? 1 : 0;
}
extern "C" void csrngExit(void) { ++tls_mock.rng_exits; }
extern "C" Result csrngGetRandomBytes(void *buffer, size_t size) {
    ++tls_mock.rng_requests;
    if (tls_mock.rng_request_failure)
        return 1;
    memset(buffer, 0xA5, size);
    return 0;
}
extern "C" Result sslInitialize(u32) {
    return tls_mock.ssl_init_failure ? 1 : 0;
}
extern "C" void sslExit(void) { ++tls_mock.ssl_exits; }
extern "C" Result sslGetCertificateBufSize(u32 *ids, u32, u32 *size) {
    tls_mock.current_index = ids[0] < 1000 ? ids[0] - 1 : ids[0] - 1000 + 3;
    tls_mock.ids.push_back(ids[0]);
    *size = sizeof(SslBuiltInCertificateInfo) + 16;
    if (fault(RootFault::ShortBuffer))
        *size = 1;
    if (fault(RootFault::LargeBuffer))
        *size = 8193;
    return fault(RootFault::SizeQuery) ? 1 : 0;
}
extern "C" Result sslGetCertificates(void *buffer, u32 size, u32 *ids, u32,
                                     u32 *total) {
    auto *info = static_cast<SslBuiltInCertificateInfo *>(buffer);
    info->cert_id = ids[0];
    info->status = tls_mock.untrusted_only ||
                           std::find(tls_mock.untrusted_ids.begin(),
                                     tls_mock.untrusted_ids.end(),
                                     ids[0]) != tls_mock.untrusted_ids.end()
                       ? 2
                       : SslTrustedCertStatus_EnabledTrusted;
    info->cert_size = 4;
    info->cert_data = static_cast<u8 *>(buffer) + sizeof(*info);
    if (fault(RootFault::BeforeBuffer))
        info->cert_data =
            reinterpret_cast<u8 *>(reinterpret_cast<uintptr_t>(buffer) - 1);
    if (fault(RootFault::AfterBuffer))
        info->cert_data = static_cast<u8 *>(buffer) + size + 1;
    if (fault(RootFault::EmptyCertificate))
        info->cert_size = 0;
    if (fault(RootFault::OversizedCertificate))
        info->cert_size = size;
    *total = fault(RootFault::Count) ? 0 : 1;
    return fault(RootFault::Retrieve) ? 1 : 0;
}
extern "C" void mbedtls_x509_crt_init(mbedtls_x509_crt *roots) {
    roots->loaded = 0;
}
extern "C" void mbedtls_x509_crt_free(mbedtls_x509_crt *roots) {
    roots->loaded = 0;
    ++tls_mock.frees;
}
extern "C" int mbedtls_x509_crt_parse_der(mbedtls_x509_crt *roots,
                                          const unsigned char *, size_t) {
    if (fault(RootFault::Parse))
        return -1;
    ++roots->loaded;
    ++tls_mock.parses;
    return 0;
}
extern "C" void mbedtls_ssl_conf_rng(mbedtls_ssl_config *config,
                                     int (*random)(void *, unsigned char *,
                                                   size_t),
                                     void *data) {
    config->random = random;
    config->random_data = data;
}
extern "C" void mbedtls_ssl_conf_authmode(mbedtls_ssl_config *config,
                                          int mode) {
    config->authmode = mode;
}
extern "C" void
mbedtls_ssl_conf_cert_profile(mbedtls_ssl_config *config,
                              const mbedtls_x509_crt_profile *profile) {
    config->profile = profile;
}
extern "C" void mbedtls_ssl_conf_ca_chain(mbedtls_ssl_config *config,
                                          mbedtls_x509_crt *roots, void *) {
    config->roots = roots;
}
extern "C" CURLsslset curl_global_sslset(curl_sslbackend, const char *,
                                         const void *) {
    ++tls_mock.selections;
    return tls_mock.selection;
}
extern "C" CURLcode curl_global_init(long) {
    ++tls_mock.init_calls;
    return tls_mock.global_result;
}
extern "C" void curl_global_cleanup(void) { ++tls_mock.cleanup_calls; }
extern "C" const char *curl_version(void) {
    return "libcurl/7.69.1 mbedTLS/2.28.10";
}
extern "C" CURL *curl_easy_init(void) {
    if (tls_mock.easy_failure)
        return nullptr;
    ++tls_mock.live_easy;
    return reinterpret_cast<CURL *>(1);
}
extern "C" void curl_easy_cleanup(CURL *) {
    ++tls_mock.easy_cleanups;
    --tls_mock.live_easy;
}
extern "C" CURLcode curl_easy_setopt(CURL *, CURLoption option, ...) {
    if (static_cast<int>(option) == tls_mock.option_failure)
        return CURLE_UNKNOWN_OPTION;
    va_list args;
    va_start(args, option);
    if (option == CURLOPT_SSL_VERIFYPEER)
        tls_mock.peer = va_arg(args, long);
    if (option == CURLOPT_SSL_VERIFYHOST)
        tls_mock.hostname = va_arg(args, long);
    if (option == CURLOPT_SSL_CTX_FUNCTION)
        tls_mock.callback = va_arg(args, TlsCallback);
    if (option == CURLOPT_PROTOCOLS)
        tls_mock.protocols = va_arg(args, long);
    va_end(args);
    return CURLE_OK;
}
extern "C" Result fsOpenSdCardFileSystem(FsFileSystem *) {
    return tls_mock.fs_failure ? 1 : 0;
}
extern "C" void fsFsClose(FsFileSystem *) {}
void fs_log(FsFileSystem *, const char *format, ...) {
    char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    tls_mock.logs.emplace_back(text);
}
