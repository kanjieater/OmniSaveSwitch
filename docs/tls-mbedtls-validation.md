# Verified mbedTLS backend

## Scope and evidence

Replace only libcurl's TLS backend. Save extraction/injection, transaction protocol,
64 MiB windows, checkpoints, retry scheduling, and connection ownership are unchanged.

The independent checker reproduced native Nintendo TLS error `2123-0307` while
OmniSave was stopped. In the same experiment, mbedTLS verified the configured
endpoint with Nintendo's enabled/trusted CAs, with zero verification flags. Packet
capture confirmed byte-identical server chains for both clients. Wrong-hostname
verification was independently rejected.

This establishes a working verified alternative. It does **not** establish whether
OmniSave originally triggered persistent Nintendo SSL state, nor rule out internal
Nintendo state/resource leaks. Zero contexts after cleanup applied to the checker,
not earlier OmniSave activity. The exact native certificate-compatibility trigger
has not been reverse-engineered.

## Implementation

- Import enabled/trusted Nintendo roots once at startup, using per-ID retrieval
  as in nx.js `source/tls.cc`, without its insecure fallback. Only IDs documented
  for the current firmware are queried.
- Reject initialization if a supported-ID query/retrieval/parse fails, returned
  certificate bounds are invalid, or no trusted roots exist. Partial stores are
  never used. No OS/SD/downloaded CA fallback is enabled.
- Keep the parsed trust store alive until process shutdown. New connections share
  it; no root parsing is added to gameplay/transfer loops.
- Require peer/hostname verification and mbedTLS `VERIFY_REQUIRED`, the default
  certificate profile, and compiled-in certificate date checking. Legacy
  `verify_tls=0` no longer disables verification. Explicit HTTP works without
  CA availability and is restricted to HTTP-only URLs; HTTPS never downgrades.
- Initialize and hold Nintendo's CSPRNG for the TLS lifetime, and check every
  TLS random-byte request. This avoids the SDK entropy shim's unchecked-error
  behavior without an insecure RNG fallback.
- Run libnx's standard C-clock bootstrap before curl initialization. Custom
  sysmodule startup omits the default app initialization; SDK log timestamps
  alone do not establish that C `time()` is initialized for mbedTLS.
- Retry failed preparation at most once per 30 seconds, only at handle creation
  with zero live handles. Release partial roots and balance curl/CSPRNG ownership
  before retrying. No background worker or FSM/retry-policy changes.
- Check C time against the current SDK clock at initialization and each new TLS
  context. A failed bootstrap or later correction fails closed; quiescent retry
  resamples the clock. No NTP client or clock mutation during a live transfer.
- Retain existing easy-handle reuse and TLS session caching behavior.
- Keep the sysmodule's existing 1 MiB inner heap unchanged.

## Reproducible dependencies

The sysmodule Dockerfile pins the SDK image by immutable digest and checks:

| Dependency | Pin |
|---|---|
| devkitA64 | r29.2-1 |
| libnx | 4.12.0-1 |
| mbedTLS | 2.28.10-1 |
| zlib | 1.3.1-1 |
| curl | 7.69.1, source SHA256 checked |
| devkitPro Switch port patch | commit + SHA256 checked |

curl's pre-existing version is deliberately retained to avoid combining an HTTP
upgrade with the TLS change. The small portability patch keeps Switch proxy
support independent of the selected TLS backend and supports modern autoconf.
Build-tool package versions are also pinned. Future curl/mbedTLS security updates
remain maintenance work; these pins are not a promise of indefinite support.

## Validation status

Host policy tests cover trusted-status filtering, firmware-specific CA IDs,
backend/initialization failures, malformed and partially imported stores,
mandatory verification configuration, CSPRNG failures, one-time C-clock bootstrap,
failed setopts, lifetime/reuse, balanced cleanup, failure-then-recovery, live-handle
reset prevention, HTTP-only operation without CAs, and clock correction recovery. They mock cryptography; they do not substitute for certificate tests.

The production-backend NRO at `2db0e12` passed **8/8** on 2026-11-27: 54 trusted
roots, configured endpoint and public control HTTP 200, repeated connection reuse,
and independent expiry (`0x1`), trust (`0x8`), and hostname (`0x4`) rejections.
These are new backend tests, not results inferred from the original checker.

The first sysmodule candidate still returned curl 35. Its failed-request heap
arena peak was 413744 bytes, with zero allocation failures; this does **not**
establish the budget for successful transfers. At `4616af5`, the clock-initialized sysmodule uploaded the queued 1761224-byte
archive before console reboot. C time changed from `875211` to `1795843711`,
matching SDK time. The server marked the upload completed, verified every byte,
and stored a byte-identical archive (SHA-256 matched the queued backup; all 27 ZIP
entries passed CRC checks). Successful-operation peak arena was **503856 bytes**,
peak used **474544 bytes**, with **zero allocation failures**. These results apply
to that revision, not automatically to subsequent review fixes.

Current review-fix head still requires deployment/start and hardware revalidation.

- [x] Modified curl + production trust loader accepts the endpoint in the NRO.
- [x] Repeated NRO health requests reuse a live connection.
- [x] Independently rejects expired certificates (expiry flag).
- [x] Independently rejects untrusted/self-signed certificates (trust flag).
- [x] Rejects wrong hostname (hostname flag).
- [x] Clock-initialized sysmodule accepts the endpoint (`4616af5`).
- [x] Actual queued save upload succeeds before rebooting (`4616af5`).
- [ ] Revalidate current review-fix head on hardware.
- [ ] Actual save download/checkpoint verification/injection succeeds.
- [ ] Upload/download recovery after sleep/wake succeeds.
- [x] Successful upload/health heap observations fit 1 MiB (`4616af5`); current
  head and download-path budget still need measurement.
- [ ] Extended uptime/repeated-transfer monitoring completes.

### Production-backend certificate smoke test

```sh
docker build -t omnisave-builder ./sysmodule
docker run --rm -v "$PWD:/repo" omnisave-builder make -C /repo/tools/tls-smoke
```

Copy `tools/tls-smoke/omnisave-tls-validation.nro` to
`sdmc:/switch/omnisave-tls-validation/`, run it, then retrieve `report.log` there.
It compiles the **production** trust loader and the pinned mbedTLS libcurl. It
performs unauthenticated health requests and tests the public `badssl.com` valid,
expired, self-signed, and wrong-host endpoints. Positive checks require HTTP 200; configured-endpoint checks require one initial
connection and zero new connections for each of three reuses. Connection/DNS
failures count as inconclusive, not successful certificate rejection. A diagnostic verification
observer leaves mbedTLS's flags and authentication mode unchanged.

### Heap validation build

```sh
docker run --rm -v "$PWD:/repo" omnisave-builder \
  make -C /repo/sysmodule clean all TLS_HEAP_PROBE=1
```

This optional build logs `TLS_HEAP` after each request, sampling libc allocation
usage/arena peaks and failed allocations through linker wrappers. It leaves the
heap size and transfer return values unchanged; instrumentation adds overhead.
Measurements are observed allocator peaks, not a proof about Nintendo's internal
SSL memory. Inspect both peak arena usage versus `1048576` and allocation failures.
Clean-rebuild without `TLS_HEAP_PROBE` for a release artifact.

### Deployment safety

Back up the existing `420000000000000C/exefs.nsp`, current config/state, and queued
save archives before deploying to a test Switch. Do not delete pairing or queued
saves. First confirm the native failure still occurs; then stop/start **only
OmniSave**, without rebooting the console, and confirm the queued upload using
both client and server logs. Keep rollback files until hardware validation passes.
Do not change production certificates, proxy TLS policy, or DNS for these tests.
