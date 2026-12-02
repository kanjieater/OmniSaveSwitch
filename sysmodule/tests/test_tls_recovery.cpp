#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "tls_fixture.h"
#include <mbedtls/ssl.h>
#include <mbedtls/entropy.h>

static void retry_due() { tls_mock.ticks += armNsToTicks(30000000000ULL); }

SCENARIO_METHOD(TlsFixture,
                "Transient TLS preparation failures recover without restart",
                "[tls]") {
    int failure = GENERATE(0, 1, 2, 3, 4, 5, 6, 7);
    tls_mock.rng_init_failure = failure == 0;
    if (failure == 1)
        tls_mock.selection = CURLSSLSET_UNKNOWN_BACKEND;
    if (failure == 2)
        tls_mock.global_result = CURLE_FAILED_INIT;
    tls_mock.ssl_init_failure = failure == 3;
    if (failure == 4) {
        tls_mock.fault = RootFault::Parse;
        tls_mock.fault_index = 5;
    }
    tls_mock.clock_read_failure = failure == 5;
    tls_mock.clock_bootstrap_failure = failure >= 6;
    if (failure == 6)
        tls_mock.c_time = -1;
    if (failure == 7)
        tls_mock.c_time = tls_mock.sdk_time + 3600;
    tls_initialize();
    REQUIRE(tls_easy_init() == nullptr);
    auto attempts = tls_mock.clock_initializations;
    for (unsigned i = 0; i < 20; ++i)
        REQUIRE(tls_easy_init() == nullptr);
    REQUIRE(tls_mock.clock_initializations == attempts);
    tls_mock.rng_init_failure = tls_mock.ssl_init_failure = false;
    tls_mock.selection = CURLSSLSET_OK;
    tls_mock.global_result = CURLE_OK;
    tls_mock.fault = RootFault::None;
    tls_mock.clock_read_failure = tls_mock.clock_bootstrap_failure = false;
    tls_mock.ticks += armNsToTicks(29999999999ULL);
    REQUIRE(tls_easy_init() == nullptr);
    tls_mock.ticks += 1;
    CURL *handle = tls_easy_init();
    REQUIRE(handle != nullptr);
    REQUIRE(tls_mock.clock_initializations == attempts + 1);
    REQUIRE(tls_mock.peer == 1);
    REQUIRE(tls_mock.hostname == 2);
    REQUIRE(tls_mock.protocols == CURLPROTO_HTTPS);
    mbedtls_ssl_config context = {};
    REQUIRE(tls_mock.callback(handle, &context, nullptr) == CURLE_OK);
    REQUIRE(context.roots->loaded == 63);
    REQUIRE(context.authmode == MBEDTLS_SSL_VERIFY_REQUIRED);
    tls_easy_cleanup(handle);
    tls_cleanup();
    REQUIRE(tls_mock.rng_exits == (failure == 0 ? 1 : 2));
    REQUIRE(tls_mock.cleanup_calls == (failure == 1 || failure == 2 ? 1 : 2));
}

SCENARIO_METHOD(
    TlsFixture,
    "Explicit HTTP survives missing CAs but cannot upgrade to HTTPS", "[tls]") {
    int failure = GENERATE(0, 1, 2);
    tls_mock.ssl_init_failure = failure == 0;
    tls_mock.untrusted_only = failure == 1;
    if (failure == 2)
        tls_mock.fault = RootFault::Parse;
    CURL *http = tls_easy_init(false);
    REQUIRE(http != nullptr);
    REQUIRE(tls_mock.protocols == CURLPROTO_HTTP);
    REQUIRE(tls_easy_init() == nullptr);
    tls_mock.ssl_init_failure = tls_mock.untrusted_only = false;
    tls_mock.fault = RootFault::None;
    retry_due();
    tls_initialize();
    REQUIRE(tls_mock.clock_initializations == 1);
    tls_cleanup();
    REQUIRE(tls_mock.cleanup_calls == 0);
    REQUIRE(tls_mock.rng_exits == 0);
    REQUIRE(tls_easy_init() == nullptr);
    tls_easy_cleanup(http);
    REQUIRE(tls_easy_init() != nullptr);
    REQUIRE(tls_mock.protocols == CURLPROTO_HTTPS);
    REQUIRE(tls_mock.clock_initializations == 2);
}

SCENARIO_METHOD(TlsFixture, "A live TLS context prevents shared-state reset",
                "[tls]") {
    CURL *handle = tls_easy_init();
    REQUIRE(handle != nullptr);
    mbedtls_ssl_config context = {};
    REQUIRE(tls_mock.callback(handle, &context, nullptr) == CURLE_OK);
    WHEN("system clock changes after initialization") {
        tls_mock.sdk_time += 3600;
        REQUIRE(tls_mock.callback(handle, &context, nullptr) ==
                CURLE_SSL_CONNECT_ERROR);
    }
    WHEN("CSPRNG fails during a handshake") {
        unsigned char byte;
        tls_mock.rng_request_failure = true;
        REQUIRE(context.random(nullptr, &byte, 1) ==
                MBEDTLS_ERR_ENTROPY_SOURCE_FAILED);
        tls_mock.rng_request_failure = false;
    }
    retry_due();
    REQUIRE(tls_easy_init() == nullptr);
    REQUIRE(tls_mock.clock_initializations == 1);
    REQUIRE(tls_mock.frees == 0);
    tls_easy_cleanup(handle);
    REQUIRE(tls_easy_init() != nullptr);
    REQUIRE(tls_mock.clock_initializations == 2);
    REQUIRE(tls_mock.cleanup_calls == 1);
    tls_easy_cleanup(nullptr);
}
