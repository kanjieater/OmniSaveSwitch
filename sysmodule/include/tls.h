#pragma once
#include <curl/curl.h>

// Called once at process startup/shutdown, outside transfer execution.
void tls_initialize(void);
void tls_cleanup(void);

// Configures verified mbedTLS with the cached Nintendo trust store.
// Returns NULL rather than permitting a request without trusted roots.
CURL *tls_easy_init(void);
