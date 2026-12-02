// Read-only tests of the exact production tls.cpp + pinned curl backend.
#include "omnisave.h"
#include "tls.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mbedtls/ssl.h>
#include <sys/stat.h>

char g_http_last_err[CURL_ERROR_SIZE] = {};
static FILE *report;
static uint32_t verify_flags;

// Observe verification without modifying flags or production authentication.
// curl 7.69.1 does not expose mbedTLS's flags through getinfo.
static int observe_verify(void *, mbedtls_x509_crt *, int, uint32_t *flags) {
    verify_flags |= *flags;
    return 0;
}
extern "C" void __real_mbedtls_ssl_conf_authmode(mbedtls_ssl_config *, int);
extern "C" void __wrap_mbedtls_ssl_conf_authmode(mbedtls_ssl_config *config,
                                                 int mode) {
    __real_mbedtls_ssl_conf_authmode(config, mode);
    verify_flags = 0;
    mbedtls_ssl_conf_verify(config, observe_verify, nullptr);
}

void fs_log(FsFileSystem *, const char *format, ...) {
    va_list args, copy;
    va_start(args, format);
    va_copy(copy, args);
    vprintf(format, args);
    printf("\n");
    if (report) {
        vfprintf(report, format, copy);
        fprintf(report, "\n");
        fflush(report);
    }
    va_end(copy);
    va_end(args);
    consoleUpdate(nullptr);
}

static size_t discard(char *, size_t size, size_t count, void *) {
    return size * count;
}

static bool health_url(char *url, size_t capacity) {
    FILE *config = fopen("sdmc:/switch/omnisave/config.ini", "r");
    if (!config)
        return false;
    char line[768];
    bool found = false;
    while (fgets(line, sizeof(line), config)) {
        if (strncmp(line, "server_address=", 15))
            continue;
        char *address = line + 15;
        address[strcspn(address, "\r\n")] = 0;
        size_t length = strlen(address);
        while (length && address[length - 1] == '/')
            address[--length] = 0;
        if (strncmp(address, "https://", 8) || strchr(address + 8, '@'))
            break;
        int count = snprintf(url, capacity, "%s/api/health", address);
        found = count > 0 && static_cast<size_t>(count) < capacity;
        break;
    }
    fclose(config);
    return found;
}

static bool check(CURL *curl, const char *url, const char *label,
                  long expected_flags, long expected_connections = -1) {
    char error[CURL_ERROR_SIZE] = {};
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, error);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 20L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, discard);
    verify_flags = 0;
    CURLcode result = curl_easy_perform(curl);
    long http = 0, connects = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http);
    curl_easy_getinfo(curl, CURLINFO_NUM_CONNECTS, &connects);
    bool valid =
        expected_flags == 0
            ? result == CURLE_OK && verify_flags == 0 && http == 200 &&
                  (expected_connections < 0 || connects == expected_connections)
            : (result == CURLE_PEER_FAILED_VERIFICATION ||
               result == CURLE_SSL_CONNECT_ERROR) &&
                  verify_flags == static_cast<uint32_t>(expected_flags) &&
                  http == 0;
    fs_log(nullptr,
           "%s: %s curl=%d verify=0x%lX HTTP=%ld new_connections=%ld error=%s",
           label, valid ? "PASS" : "FAIL/INCONCLUSIVE",
           static_cast<int>(result), static_cast<long>(verify_flags), http,
           connects, error);
    return valid;
}

int main() {
    consoleInit(nullptr);
    mkdir("sdmc:/switch/omnisave-tls-validation", 0777);
    report = fopen("sdmc:/switch/omnisave-tls-validation/report.log", "w");
    fs_log(
        nullptr,
        "Production mbedTLS/curl validation. No tokens or save requests sent.");
    Result sockets = socketInitializeDefault();
    unsigned passed = 0;
    if (R_SUCCEEDED(sockets)) {
        tls_initialize();
        char url[1024];
        CURL *curl = tls_easy_init();
        if (curl) {
            if (health_url(url, sizeof(url))) {
                for (unsigned i = 0; i < 4; ++i)
                    passed += check(curl, url, "configured health/reuse", 0,
                                    i == 0 ? 1 : 0);
            }
            passed += check(curl, "https://sha256.badssl.com/",
                            "valid public control", 0);
            passed += check(curl, "https://expired.badssl.com/",
                            "expired certificate", 0x01);
            passed += check(curl, "https://self-signed.badssl.com/",
                            "untrusted CA", 0x08);
            passed += check(curl, "https://wrong.host.badssl.com/",
                            "wrong hostname", 0x04);
            tls_easy_cleanup(curl);
        } else {
            fs_log(nullptr, "TLS initialization failed closed: %s",
                   g_http_last_err);
        }
        tls_cleanup();
        socketExit();
    }
    fs_log(nullptr, "Passed %u/8 checks. Press + to exit, then enable FTP.",
           passed);
    if (report)
        fclose(report);
    report = nullptr;
    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);
    while (appletMainLoop()) {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus)
            break;
        consoleUpdate(nullptr);
    }
    consoleExit(nullptr);
    return passed == 8 ? 0 : 1;
}
