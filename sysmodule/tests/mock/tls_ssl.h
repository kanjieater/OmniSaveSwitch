#pragma once
// Native CA-service surface used by tls.cpp; declarations only, no insecure
// TLS.
typedef enum { SslTrustedCertStatus_EnabledTrusted = 1 } SslTrustedCertStatus;
typedef struct {
    u32 cert_id;
    u32 status;
    u64 cert_size;
    u8 *cert_data;
} SslBuiltInCertificateInfo;
#ifdef __cplusplus
extern "C" {
#endif
bool hosversionAtLeast(u32 major, u32 minor, u32 micro);
typedef enum { TimeType_UserSystemClock } TimeType;
Result timeGetCurrentTime(TimeType type, u64 *value);
u64 armGetSystemTick(void);
u64 armNsToTicks(u64 ns);
Result csrngInitialize(void);
void csrngExit(void);
Result csrngGetRandomBytes(void *buffer, size_t size);
Result sslInitialize(u32 sessions);
void sslExit(void);
Result sslGetCertificateBufSize(u32 *ids, u32 count, u32 *size);
Result sslGetCertificates(void *buffer, u32 size, u32 *ids, u32 count,
                          u32 *total);
#ifdef __cplusplus
}
#endif
