#pragma once
// Minimal curl surface for host-side policy tests; no real network operations.
#define CURL_ERROR_SIZE 256
#define CURL_GLOBAL_DEFAULT 3
#define CURLPROTO_HTTP 1L
#define CURLPROTO_HTTPS 2L

typedef void CURL;
typedef enum {
    CURLE_OK = 0,
    CURLE_FAILED_INIT = 2,
    CURLE_SSL_CONNECT_ERROR = 35,
    CURLE_UNKNOWN_OPTION = 48,
    CURLE_SSL_CACERT_BADFILE = 77
} CURLcode;
typedef enum { CURLSSLBACKEND_MBEDTLS = 11 } curl_sslbackend;
typedef enum { CURLSSLSET_OK = 0, CURLSSLSET_UNKNOWN_BACKEND = 1 } CURLsslset;
typedef enum {
    CURLOPT_SSL_VERIFYPEER,
    CURLOPT_SSL_VERIFYHOST,
    CURLOPT_SSL_CTX_FUNCTION,
    CURLOPT_PROTOCOLS
} CURLoption;
#ifdef __cplusplus
extern "C" {
#endif
CURLsslset curl_global_sslset(curl_sslbackend id, const char *name,
                              const void *available);
CURLcode curl_global_init(long flags);
void curl_global_cleanup(void);
const char *curl_version(void);
CURL *curl_easy_init(void);
void curl_easy_cleanup(CURL *handle);
CURLcode curl_easy_setopt(CURL *handle, CURLoption option, ...);
#ifdef __cplusplus
}
#endif
