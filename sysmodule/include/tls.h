#pragma once
#include <curl/curl.h>

// Startup preparation; failed initialization retries at most once per 30
// seconds, only with no live handles. Shutdown cleanup likewise requires no
// live handles.
void tls_initialize(void);
void tls_cleanup(void);

// HTTPS fails closed without trusted roots, RNG, and a valid certificate clock.
// Explicit HTTP is HTTP-only, never a fallback for failed HTTPS.
CURL *tls_easy_init(bool https = true);
void tls_easy_cleanup(CURL *curl);
