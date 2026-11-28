#pragma once
#include <stddef.h>
#define MBEDTLS_HAVE_TIME_DATE
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    unsigned loaded;
} mbedtls_x509_crt;
typedef struct {
    unsigned unused;
} mbedtls_x509_crt_profile;
extern const mbedtls_x509_crt_profile mbedtls_x509_crt_profile_default;
void mbedtls_x509_crt_init(mbedtls_x509_crt *roots);
void mbedtls_x509_crt_free(mbedtls_x509_crt *roots);
int mbedtls_x509_crt_parse_der(mbedtls_x509_crt *roots,
                               const unsigned char *data, size_t size);
#ifdef __cplusplus
}
#endif
