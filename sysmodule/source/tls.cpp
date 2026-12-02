#include "tls.h"
#include "omnisave.h"
#include <mbedtls/ssl.h>
#include <mbedtls/entropy.h>
#include <mbedtls/x509_crt.h>
#include <cstdint>
#include <cstdio>
#include <ctime>

#ifndef MBEDTLS_HAVE_TIME_DATE
#error "OmniSave requires mbedTLS certificate date verification"
#endif

// Custom sysmodule __appInit skips libnx's default newlib clock bootstrap.
// mbedTLS uses C time(), unlike the SDK clock used by the event logger.
extern "C" void __libnx_init_time(void);

static mbedtls_x509_crt s_roots;
static bool s_initialized = false;
static bool s_curl_ready = false;
static bool s_rng_ready = false;
static bool s_trusted = false;
static bool s_status_pending = false;
static unsigned s_root_count = 0, s_handles = 0;
static bool s_usable = false, s_attempted = false;
static u64 s_last_attempt = 0;

static void report(const char *message, unsigned code) {
    snprintf(g_http_last_err, CURL_ERROR_SIZE, "TLS: %s (0x%08X)", message,
             code);
    if (!s_status_pending) {
        FsFileSystem sd;
        if (R_SUCCEEDED(fsOpenSdCardFileSystem(&sd))) {
            fs_log(&sd, "%s", g_http_last_err);
            fsFsClose(&sd);
        }
    }
}

// Introduction versions from libnx's SslCaCertificateId declarations.
// Do not mistake an ID absent on older firmware for a failed trust-store read.
static bool available(u32 id) {
    if (id == 3 || id >= 1058)
        return hosversionAtLeast(16, 0, 0);
    if (id >= 1055)
        return hosversionAtLeast(15, 0, 0);
    if (id >= 1054)
        return hosversionAtLeast(12, 0, 0);
    if (id >= 1039)
        return hosversionAtLeast(11, 0, 0);
    if (id >= 1035)
        return hosversionAtLeast(10, 1, 0);
    if (id >= 1034)
        return hosversionAtLeast(10, 0, 3);
    if (id >= 1033)
        return hosversionAtLeast(6, 0, 0);
    return true;
}

static bool import_roots(void) {
    Result rc = sslInitialize(1);
    if (R_FAILED(rc)) {
        report("Nintendo trust service unavailable", rc);
        return false;
    }
    // Per-ID retrieval avoids the libnx All-ID conversion bound (as in nx.js).
    // This fixed startup scratch buffer never allocates during gameplay.
    alignas(8) static unsigned char buffer[8192];
    bool valid = true;
    for (unsigned index = 0; index < 63; ++index) {
        u32 id = index < 3 ? index + 1 : 1000 + index - 3;
        if (!available(id))
            continue;
        u32 size = 0, total = 0;
        rc = sslGetCertificateBufSize(&id, 1, &size);
        if (R_FAILED(rc) || size < sizeof(SslBuiltInCertificateInfo) ||
            size > sizeof(buffer)) {
            report("Nintendo root size query failed", rc);
            valid = false;
            break;
        }
        rc = sslGetCertificates(buffer, size, &id, 1, &total);
        if (R_FAILED(rc) || total != 1) {
            report("Nintendo root retrieval failed", rc);
            valid = false;
            break;
        }
        const auto *info =
            reinterpret_cast<const SslBuiltInCertificateInfo *>(buffer);
        if (info->status != SslTrustedCertStatus_EnabledTrusted)
            continue;
        uintptr_t begin = reinterpret_cast<uintptr_t>(buffer);
        uintptr_t data = reinterpret_cast<uintptr_t>(info->cert_data);
        if (data < begin || data - begin > size || !info->cert_size ||
            info->cert_size > size - (data - begin)) {
            report("Nintendo trusted root has invalid bounds", id);
            valid = false;
            break;
        }
        int parsed = mbedtls_x509_crt_parse_der(&s_roots, info->cert_data,
                                                info->cert_size);
        if (parsed != 0) {
            report("Nintendo trusted root parse failed",
                   static_cast<unsigned>(parsed));
            valid = false;
            break;
        }
        ++s_root_count;
    }
    sslExit();
    if (!valid)
        return false;
    if (!s_root_count) {
        report("Nintendo trust store contains no trusted roots", 0);
        return false;
    }
    return true;
}

static bool clock_valid(void) {
    u64 sdk = 0;
    Result rc = timeGetCurrentTime(TimeType_UserSystemClock, &sdk);
    time_t now = time(nullptr);
    if (R_SUCCEEDED(rc) && now >= 0 &&
        (static_cast<u64>(now) > sdk ? static_cast<u64>(now) - sdk
                                     : sdk - static_cast<u64>(now)) <= 2)
        return true;
    report("certificate clock unavailable or out of sync", rc);
    return false;
}

void tls_initialize(void) {
    u64 now = armGetSystemTick();
    // Network operations own all handles on the main thread. Never reset shared
    // curl/trust/clock state while a live transfer could still reference it.
    if (s_usable || s_handles ||
        (s_attempted && now - s_last_attempt < armNsToTicks(30000000000ULL)))
        return;
    tls_cleanup();
    s_attempted = s_initialized = s_status_pending = true;
    s_last_attempt = now;
    __libnx_init_time();
    bool clock = clock_valid();
    mbedtls_x509_crt_init(&s_roots);
    Result random = csrngInitialize();
    s_rng_ready = R_SUCCEEDED(random);
    if (!s_rng_ready)
        report("Nintendo CSPRNG initialization failed", random);
    CURLsslset selected =
        curl_global_sslset(CURLSSLBACKEND_MBEDTLS, nullptr, nullptr);
    if (selected != CURLSSLSET_OK) {
        report("mbedTLS backend selection failed",
               static_cast<unsigned>(selected));
        return;
    }
    CURLcode initialized = curl_global_init(CURL_GLOBAL_DEFAULT);
    if (initialized != CURLE_OK) {
        report("curl initialization failed",
               static_cast<unsigned>(initialized));
        return;
    }
    s_curl_ready = true;
    s_trusted = import_roots();
    if (!s_trusted) {
        mbedtls_x509_crt_free(&s_roots);
        mbedtls_x509_crt_init(&s_roots);
        s_root_count = 0;
    }
    s_usable = s_trusted && s_rng_ready && clock;
}

// First network use occurs after setup has created the log directory. Startup
// runs in __appInit, where logging to that directory is not yet safe.
static void log_status(void) {
    if (!s_status_pending)
        return;
    FsFileSystem sd;
    if (R_SUCCEEDED(fsOpenSdCardFileSystem(&sd))) {
        if (s_usable)
            fs_log(&sd, "TLS_READY backend=mbedTLS roots=%u version=%s",
                   s_root_count, curl_version());
        else
            fs_log(&sd, "%s", g_http_last_err);
        fsFsClose(&sd);
        s_status_pending = false;
    }
}

void tls_cleanup(void) {
    if (s_handles) {
        report("cleanup deferred while handles are live", s_handles);
        return;
    }
    if (s_curl_ready)
        curl_global_cleanup();
    if (s_initialized)
        mbedtls_x509_crt_free(&s_roots);
    if (s_rng_ready)
        csrngExit();
    s_rng_ready = false;
    s_initialized = false;
    s_status_pending = false;
    s_curl_ready = false;
    s_trusted = s_usable = s_attempted = false;
    s_root_count = 0;
}

// The SDK mbedTLS entropy shim ignores csrngGetRandomBytes failures. Use a
// checked CSPRNG directly for every TLS random byte instead of that fallback.
static int checked_random(void *, unsigned char *output, size_t size) {
    if (!s_rng_ready)
        return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    Result rc = csrngGetRandomBytes(output, size);
    if (R_FAILED(rc)) {
        s_usable = false;
        report("Nintendo CSPRNG request failed", rc);
        return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    }
    return 0;
}

static CURLcode configure_context(CURL *, void *context, void *) {
    if (!s_usable || !context)
        return CURLE_SSL_CACERT_BADFILE;
    if (!clock_valid()) {
        s_usable = false;
        return CURLE_SSL_CONNECT_ERROR;
    }
    auto *config = static_cast<mbedtls_ssl_config *>(context);
    mbedtls_ssl_conf_rng(config, checked_random, nullptr);
    mbedtls_ssl_conf_authmode(config, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_cert_profile(config, &mbedtls_x509_crt_profile_default);
    mbedtls_ssl_conf_ca_chain(config, &s_roots, nullptr);
    return CURLE_OK;
}

CURL *tls_easy_init(bool https) {
    tls_initialize();
    log_status();
    if (!s_curl_ready || (https && !s_usable))
        return nullptr;
    CURL *curl = curl_easy_init();
    if (!curl)
        return nullptr;
    CURLcode result = curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    if (result == CURLE_OK)
        result = curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    if (result == CURLE_OK)
        result =
            curl_easy_setopt(curl, CURLOPT_SSL_CTX_FUNCTION, configure_context);
    if (result == CURLE_OK)
        result = curl_easy_setopt(curl, CURLOPT_PROTOCOLS,
                                  https ? CURLPROTO_HTTPS : CURLPROTO_HTTP);
    if (result != CURLE_OK) {
        report("cannot configure verified TLS", static_cast<unsigned>(result));
        curl_easy_cleanup(curl);
        return nullptr;
    }
    ++s_handles;
    return curl;
}

void tls_easy_cleanup(CURL *curl) {
    if (!curl)
        return;
    curl_easy_cleanup(curl);
    --s_handles;
}
