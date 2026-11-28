#include "tls.h"
#include "omnisave.h"
#include <mbedtls/ssl.h>
#include <mbedtls/entropy.h>
#include <mbedtls/x509_crt.h>
#include <cstdint>
#include <cstdio>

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
static unsigned s_root_count = 0;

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

void tls_initialize(void) {
    if (s_initialized)
        return;
    s_initialized = true;
    s_status_pending = true;
    __libnx_init_time();
    mbedtls_x509_crt_init(&s_roots);
    Result random = csrngInitialize();
    if (R_FAILED(random)) {
        report("Nintendo CSPRNG initialization failed", random);
        return;
    }
    s_rng_ready = true;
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
}

// First network use occurs after setup has created the log directory. Startup
// runs in __appInit, where logging to that directory is not yet safe.
static void log_status(void) {
    if (!s_status_pending)
        return;
    FsFileSystem sd;
    if (R_SUCCEEDED(fsOpenSdCardFileSystem(&sd))) {
        if (s_trusted)
            fs_log(&sd, "TLS_READY backend=mbedTLS roots=%u version=%s",
                   s_root_count, curl_version());
        else
            fs_log(&sd, "%s", g_http_last_err);
        fsFsClose(&sd);
        s_status_pending = false;
    }
}

void tls_cleanup(void) {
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
    s_trusted = false;
    s_root_count = 0;
}

// The SDK mbedTLS entropy shim ignores csrngGetRandomBytes failures. Use a
// checked CSPRNG directly for every TLS random byte instead of that fallback.
static int checked_random(void *, unsigned char *output, size_t size) {
    if (!s_rng_ready)
        return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    Result rc = csrngGetRandomBytes(output, size);
    if (R_FAILED(rc)) {
        report("Nintendo CSPRNG request failed", rc);
        return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    }
    return 0;
}

static CURLcode configure_context(CURL *, void *context, void *) {
    if (!s_trusted || !context)
        return CURLE_SSL_CACERT_BADFILE;
    auto *config = static_cast<mbedtls_ssl_config *>(context);
    mbedtls_ssl_conf_rng(config, checked_random, nullptr);
    mbedtls_ssl_conf_authmode(config, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_cert_profile(config, &mbedtls_x509_crt_profile_default);
    mbedtls_ssl_conf_ca_chain(config, &s_roots, nullptr);
    return CURLE_OK;
}

CURL *tls_easy_init(void) {
    log_status();
    if (!s_trusted || !s_curl_ready)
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
    if (result != CURLE_OK) {
        report("cannot configure verified TLS", static_cast<unsigned>(result));
        curl_easy_cleanup(curl);
        return nullptr;
    }
    return curl;
}
