#pragma once
#include "tls.h"
#include "tls_mock.h"

struct TlsFixture {
    TlsFixture() {
        tls_cleanup();
        tls_mock = TlsMock{};
    }
    ~TlsFixture() {
        while (tls_mock.live_easy)
            tls_easy_cleanup(reinterpret_cast<CURL *>(1));
        tls_cleanup();
    }
};
