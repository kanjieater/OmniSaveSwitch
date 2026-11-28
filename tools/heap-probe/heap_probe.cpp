// Diagnostic build only: observe the sysmodule's existing fixed heap without
// changing its size or transfer return values. Sampling/logging add overhead.
#include "omnisave.h"
#include <malloc.h>
#include <cstddef>
#include <cstdint>

static uint32_t peak_used, peak_arena, failures;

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
