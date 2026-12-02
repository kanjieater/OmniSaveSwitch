#pragma once
#include "x509_crt.h"
#define MBEDTLS_SSL_VERIFY_REQUIRED 2
typedef struct {
    int authmode;
    int (*random)(void *, unsigned char *, size_t);
    void *random_data;
    mbedtls_x509_crt *roots;
    const mbedtls_x509_crt_profile *profile;
} mbedtls_ssl_config;
#ifdef __cplusplus
extern "C" {
#endif
void mbedtls_ssl_conf_rng(mbedtls_ssl_config *config,
                          int (*random)(void *, unsigned char *, size_t),
                          void *data);
void mbedtls_ssl_conf_authmode(mbedtls_ssl_config *config, int mode);
void mbedtls_ssl_conf_cert_profile(mbedtls_ssl_config *config,
                                   const mbedtls_x509_crt_profile *profile);
void mbedtls_ssl_conf_ca_chain(mbedtls_ssl_config *config,
                               mbedtls_x509_crt *roots, void *crl);
#ifdef __cplusplus
}
#endif
