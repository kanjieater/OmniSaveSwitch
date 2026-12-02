#pragma once
#include <curl/curl.h>
#include <switch.h>
#include <string>
#include <vector>

enum class RootFault {
    None,
    SizeQuery,
    ShortBuffer,
    LargeBuffer,
    Retrieve,
    Count,
    BeforeBuffer,
    AfterBuffer,
    EmptyCertificate,
    OversizedCertificate,
    Parse
};
using TlsCallback = CURLcode (*)(CURL *, void *, void *);
struct TlsMock {
    RootFault fault = RootFault::None;
    int fault_index = 0;
    int current_index = 0;
    unsigned firmware = 0x160100;
    bool ssl_init_failure = false;
    unsigned clock_initializations = 0, live_easy = 0;
    u64 ticks = 0, sdk_time = 1795000000;
    long long c_time = 1795000000;
    bool clock_read_failure = false, clock_bootstrap_failure = false;
    bool rng_init_failure = false;
    bool rng_request_failure = false;
    unsigned rng_exits = 0, rng_requests = 0;
    bool fs_failure = false;
    bool untrusted_only = false;
    bool easy_failure = false;
    CURLsslset selection = CURLSSLSET_OK;
    CURLcode global_result = CURLE_OK;
    int option_failure = -1;
    unsigned init_calls = 0, cleanup_calls = 0, ssl_exits = 0;
    unsigned parses = 0, frees = 0, easy_cleanups = 0, selections = 0;
    long peer = 0, hostname = 0, protocols = 0;
    TlsCallback callback = nullptr;
    std::vector<u32> ids;
    std::vector<u32> untrusted_ids;
    std::vector<std::string> logs;
};
extern TlsMock tls_mock;
