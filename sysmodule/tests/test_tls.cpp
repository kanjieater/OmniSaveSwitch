#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "tls.h"
#include "tls_mock.h"
#include <mbedtls/ssl.h>
#include <mbedtls/entropy.h>

#include "tls_fixture.h"

SCENARIO_METHOD(TlsFixture, "TLS imports enabled trusted Nintendo roots once",
                "[tls]") {
    GIVEN("some system certificates are disabled or untrusted") {
        tls_mock.untrusted_ids = {1, 1002, 1017};
        tls_initialize();
        THEN("only trusted roots are imported, and the service is balanced") {
            REQUIRE(tls_mock.clock_initializations == 1);
            REQUIRE(tls_mock.ids.size() == 63);
            REQUIRE(tls_mock.ids.front() == 1);
            REQUIRE(tls_mock.ids.back() == 1059);
            REQUIRE(tls_mock.parses == 60);
            REQUIRE(tls_mock.ssl_exits == 1);
        }
        WHEN("many HTTP handles and TLS contexts are configured") {
            for (unsigned i = 0; i < 100; ++i) {
                CURL *handle = tls_easy_init();
                REQUIRE(handle != nullptr);
                REQUIRE(tls_mock.peer == 1);
                REQUIRE(tls_mock.hostname == 2);
                REQUIRE(tls_mock.callback != nullptr);
                mbedtls_ssl_config context = {};
                REQUIRE(tls_mock.callback(handle, &context, nullptr) ==
                        CURLE_OK);
                REQUIRE(context.authmode == MBEDTLS_SSL_VERIFY_REQUIRED);
                REQUIRE(context.profile == &mbedtls_x509_crt_profile_default);
                REQUIRE(context.roots->loaded == 60);
                tls_easy_cleanup(handle);
            }
            THEN("no per-request trust imports occur") {
                REQUIRE(tls_mock.parses == 60);
            }
        }
        WHEN("initialization is requested again") {
            tls_initialize();
            THEN("live roots and curl globals are not recreated") {
                REQUIRE(tls_mock.selections == 1);
                REQUIRE(tls_mock.init_calls == 1);
                REQUIRE(tls_mock.clock_initializations == 1);
                REQUIRE(tls_mock.parses == 60);
            }
        }
    }
}

SCENARIO_METHOD(TlsFixture,
                "Only CA IDs supported by this firmware are queried", "[tls]") {
    auto version = GENERATE(std::pair<unsigned, unsigned>{0x050000, 35},
                            std::pair<unsigned, unsigned>{0x060000, 36},
                            std::pair<unsigned, unsigned>{0x0A0003, 37},
                            std::pair<unsigned, unsigned>{0x0A0100, 41},
                            std::pair<unsigned, unsigned>{0x0B0000, 56},
                            std::pair<unsigned, unsigned>{0x0C0000, 57},
                            std::pair<unsigned, unsigned>{0x0F0000, 60},
                            std::pair<unsigned, unsigned>{0x100000, 63});
    tls_mock.firmware = version.first;
    tls_initialize();
    REQUIRE(tls_easy_init() != nullptr);
    REQUIRE(tls_mock.ids.size() == version.second);
}

SCENARIO_METHOD(TlsFixture, "Trust service and backend failures fail closed",
                "[tls]") {
    GIVEN("the CSPRNG service cannot initialize") {
        tls_mock.rng_init_failure = true;
        tls_initialize();
        REQUIRE(tls_easy_init() == nullptr);
        REQUIRE(tls_mock.selections == 1);
        REQUIRE(tls_mock.rng_exits == 0);
    }
    GIVEN("the required backend is unavailable") {
        tls_mock.selection = CURLSSLSET_UNKNOWN_BACKEND;
        tls_initialize();
        REQUIRE(tls_easy_init() == nullptr);
        REQUIRE(tls_mock.init_calls == 0);
    }
    GIVEN("curl initialization fails") {
        tls_mock.global_result = CURLE_FAILED_INIT;
        tls_initialize();
        REQUIRE(tls_easy_init() == nullptr);
        REQUIRE(tls_mock.ids.empty());
    }
    GIVEN("Nintendo's trust service cannot initialize") {
        tls_mock.ssl_init_failure = true;
        tls_initialize();
        REQUIRE(tls_easy_init() == nullptr);
        REQUIRE(tls_mock.ssl_exits == 0);
    }
    GIVEN("the trust store has no enabled trusted roots") {
        tls_mock.untrusted_only = true;
        tls_initialize();
        REQUIRE(tls_mock.ids.size() == 63);
        REQUIRE(tls_mock.parses == 0);
        REQUIRE(tls_easy_init() == nullptr);
    }
}

SCENARIO_METHOD(TlsFixture,
                "Partial or malformed trust stores never enable TLS", "[tls]") {
    tls_mock.fault = GENERATE(
        RootFault::SizeQuery, RootFault::ShortBuffer, RootFault::LargeBuffer,
        RootFault::Retrieve, RootFault::Count, RootFault::BeforeBuffer,
        RootFault::AfterBuffer, RootFault::EmptyCertificate,
        RootFault::OversizedCertificate, RootFault::Parse);
    tls_mock.fault_index = 5;
    tls_initialize();
    REQUIRE(tls_easy_init() == nullptr);
    REQUIRE(tls_mock.ssl_exits == 1);
    REQUIRE(tls_mock.parses == 5);
    tls_cleanup();
    REQUIRE(tls_mock.frees == 2);
    REQUIRE(tls_mock.cleanup_calls == 1);
}

SCENARIO_METHOD(TlsFixture, "TLS refuses misconfigured or unavailable handles",
                "[tls]") {
    tls_initialize();
    GIVEN("curl cannot allocate an easy handle") {
        tls_mock.easy_failure = true;
        REQUIRE(tls_easy_init() == nullptr);
    }
    GIVEN("a verification option cannot be configured") {
        tls_mock.option_failure =
            GENERATE(static_cast<int>(CURLOPT_SSL_VERIFYPEER),
                     static_cast<int>(CURLOPT_SSL_VERIFYHOST),
                     static_cast<int>(CURLOPT_SSL_CTX_FUNCTION),
                     static_cast<int>(CURLOPT_PROTOCOLS));
        REQUIRE(tls_easy_init() == nullptr);
        REQUIRE(tls_mock.easy_cleanups == 1);
    }
    GIVEN("curl supplies no TLS context") {
        REQUIRE(tls_easy_init() != nullptr);
        REQUIRE(tls_mock.callback(nullptr, nullptr, nullptr) ==
                CURLE_SSL_CACERT_BADFILE);
    }
    GIVEN("a callback is invoked after trust has been freed") {
        REQUIRE(tls_easy_init() != nullptr);
        TlsCallback callback = tls_mock.callback;
        tls_easy_cleanup(reinterpret_cast<CURL *>(1));
        tls_cleanup();
        mbedtls_ssl_config context = {};
        REQUIRE(callback(nullptr, &context, nullptr) ==
                CURLE_SSL_CACERT_BADFILE);
        REQUIRE(context.authmode == 0);
    }
}

SCENARIO_METHOD(TlsFixture, "TLS randomness fails closed on CSPRNG errors",
                "[tls]") {
    tls_initialize();
    REQUIRE(tls_easy_init() != nullptr);
    mbedtls_ssl_config context = {};
    REQUIRE(tls_mock.callback(nullptr, &context, nullptr) == CURLE_OK);
    REQUIRE(context.random != nullptr);
    unsigned char bytes[16] = {};
    REQUIRE(context.random(context.random_data, bytes, sizeof(bytes)) == 0);
    REQUIRE(bytes[0] == 0xA5);
    WHEN("the random-byte request fails") {
        tls_mock.rng_request_failure = true;
        REQUIRE(context.random(context.random_data, bytes, sizeof(bytes)) ==
                MBEDTLS_ERR_ENTROPY_SOURCE_FAILED);
    }
    WHEN("a context outlives trust cleanup") {
        tls_easy_cleanup(reinterpret_cast<CURL *>(1));
        tls_cleanup();
        REQUIRE(tls_mock.rng_exits == 1);
        REQUIRE(context.random(context.random_data, bytes, sizeof(bytes)) ==
                MBEDTLS_ERR_ENTROPY_SOURCE_FAILED);
        REQUIRE(tls_mock.rng_requests == 1);
    }
}

SCENARIO_METHOD(TlsFixture,
                "Trust cleanup is balanced and independent of logging",
                "[tls]") {
    GIVEN("startup logging cannot open the SD card") {
        tls_mock.fs_failure = true;
        tls_initialize();
        REQUIRE(tls_easy_init() != nullptr);
        REQUIRE(tls_mock.logs.empty());
    }
    GIVEN("both trust loading and SD logging fail") {
        tls_mock.fs_failure = true;
        tls_mock.fault = RootFault::SizeQuery;
        tls_initialize();
        REQUIRE(tls_easy_init() == nullptr);
        REQUIRE(tls_mock.logs.empty());
    }
    GIVEN("a complete lifecycle is followed by redundant cleanup") {
        tls_initialize();
        tls_cleanup();
        tls_cleanup();
        REQUIRE(tls_mock.frees == 1);
        REQUIRE(tls_mock.cleanup_calls == 1);
        WHEN("the process-level trust cache is initialized anew") {
            tls_initialize();
            REQUIRE(tls_easy_init() != nullptr);
            REQUIRE(tls_mock.init_calls == 2);
        }
    }
}
