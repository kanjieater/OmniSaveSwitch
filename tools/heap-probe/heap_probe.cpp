// Diagnostic build only: observe the sysmodule's existing fixed heap without
// changing its size or transfer return values. Sampling/logging add overhead.
#include "omnisave.h"
#include <malloc.h>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <cstring>

static uint32_t peak_used, peak_arena, failures;
static time_t clock_before, clock_after;
static u64 sdk_clock;
static Result clock_result;
static bool clock_reported;

static void maximum(uint32_t *target, uint32_t value) {
    uint32_t old = __atomic_load_n(target, __ATOMIC_RELAXED);
    while (old < value &&
           !__atomic_compare_exchange_n(target, &old, value, false,
                                        __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
    }
}

static void sample(bool failed) {
    struct mallinfo info = mallinfo();
    maximum(&peak_used, info.uordblks);
    maximum(&peak_arena, info.arena);
    if (failed)
        __atomic_fetch_add(&failures, 1U, __ATOMIC_RELAXED);
}

extern "C" void *__real_malloc(size_t);
extern "C" void *__real_calloc(size_t, size_t);
extern "C" void *__real_realloc(void *, size_t);
extern "C" void __real_free(void *);
extern "C" CURLcode __real_curl_easy_perform(CURL *);
extern "C" CURL *__real_curl_easy_init(void);
extern "C" void __real___libnx_init_time(void);

extern "C" void __wrap___libnx_init_time(void) {
    clock_before = time(nullptr);
    __real___libnx_init_time();
    clock_after = time(nullptr);
    clock_result = timeGetCurrentTime(TimeType_UserSystemClock, &sdk_clock);
}

static int tls_text(CURL *, curl_infotype type, char *text, size_t size,
                    void *) {
    if (type != CURLINFO_TEXT)
        return 0;
    char line[256];
    size_t count = size < sizeof(line) - 1 ? size : sizeof(line) - 1;
    memcpy(line, text, count);
    line[count] = '\0';
    if (!strstr(line, "mbedTLS") && !strstr(line, "ssl_"))
        return 0;
    FsFileSystem sd;
    if (R_SUCCEEDED(fsOpenSdCardFileSystem(&sd))) {
        fs_log(&sd, "TLS_TRACE %s", line);
        fsFsClose(&sd);
    }
    return 0;
}

extern "C" CURL *__wrap_curl_easy_init(void) {
    CURL *curl = __real_curl_easy_init();
    if (curl) {
        curl_easy_setopt(curl, CURLOPT_DEBUGFUNCTION, tls_text);
        curl_easy_setopt(curl, CURLOPT_VERBOSE, 1L);
    }
    return curl;
}

extern "C" void *__wrap_malloc(size_t size) {
    void *result = __real_malloc(size);
    sample(!result && size);
    return result;
}
extern "C" void *__wrap_calloc(size_t count, size_t size) {
    void *result = __real_calloc(count, size);
    sample(!result && count && size);
    return result;
}
extern "C" void *__wrap_realloc(void *old, size_t size) {
    void *result = __real_realloc(old, size);
    sample(!result && size);
    return result;
}
extern "C" void __wrap_free(void *pointer) {
    __real_free(pointer);
    sample(false);
}
extern "C" CURLcode __wrap_curl_easy_perform(CURL *curl) {
    CURLcode result = __real_curl_easy_perform(curl);
    sample(false);
    FsFileSystem sd;
    if (R_SUCCEEDED(fsOpenSdCardFileSystem(&sd))) {
        if (!clock_reported) {
            fs_log(&sd,
                   "TLS_CLOCK before=%lld after=%lld sdk=%llu result=0x%08X",
                   static_cast<long long>(clock_before),
                   static_cast<long long>(clock_after),
                   static_cast<unsigned long long>(sdk_clock), clock_result);
            clock_reported = true;
        }
        long verify = 0;
        curl_easy_getinfo(curl, CURLINFO_SSL_VERIFYRESULT, &verify);
        if (result != CURLE_OK)
            fs_log(&sd, "TLS_VERIFY result=%d flags=0x%lX",
                   static_cast<int>(result), verify);
        struct mallinfo current = mallinfo();
        fs_log(&sd,
               "TLS_HEAP result=%d used=%u arena=%u peak_used=%u peak_arena=%u "
               "allocation_failures=%u budget=1048576",
               static_cast<int>(result),
               static_cast<unsigned>(current.uordblks),
               static_cast<unsigned>(current.arena),
               __atomic_load_n(&peak_used, __ATOMIC_RELAXED),
               __atomic_load_n(&peak_arena, __ATOMIC_RELAXED),
               __atomic_load_n(&failures, __ATOMIC_RELAXED));
        fsFsClose(&sd);
    }
    return result;
}
