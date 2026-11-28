#!/usr/bin/env bash
set -euo pipefail
# Retain the existing HTTP implementation; replace only its TLS backend.
CURL_VERSION=7.69.1
CURL_SHA256=03c7d5e6697f7b7e40ada1b2256e565a555657398e6c1fcfa4cb251ccd819d4f
PORT_REVISION=742d197c46a6bdbc492b343e8f96a72396837edb
PORT_SHA256=723c7d884fc7c39ae1a3115ba245bb8c1415da47bbd60ab8f943ca98f92ebc9a
for pin in 'devkitA64 r29.2-1' 'libnx 4.12.0-1' 'switch-mbedtls 2.28.10-1' 'switch-zlib 1.3.1-1'; do
    test "$(dkp-pacman -Q "${pin%% *}")" = "$pin"
done
mkdir -p /build
cd /build
curl -fsSL --retry 3 "https://curl.se/download/curl-${CURL_VERSION}.tar.xz" -o curl.tar.xz
curl -fsSL --retry 3 "https://raw.githubusercontent.com/devkitPro/pacman-packages/${PORT_REVISION}/switch/curl/switch-curl.patch" -o switch-curl.patch
printf '%s  %s\n' "$CURL_SHA256" curl.tar.xz "$PORT_SHA256" switch-curl.patch | sha256sum -c -
tar -xf curl.tar.xz
cd "curl-${CURL_VERSION}"
patch -p1 < ../switch-curl.patch
patch -p1 < /deps/portability.patch
source /opt/devkitpro/switchvars.sh
export CFLAGS="$CFLAGS -std=gnu11"
export LDFLAGS="-specs=/opt/devkitpro/libnx/switch.specs $LDFLAGS"
./buildconf
./configure --prefix=/opt/omnisave/curl --host=aarch64-none-elf \
    --disable-shared --enable-static --disable-ipv6 --disable-unix-sockets \
    --disable-manual --disable-ntlm-wb --disable-threaded-resolver \
    --without-ssl --without-polarssl --without-cyassl --without-wolfssl \
    --without-libnx --with-mbedtls=/opt/devkitpro/portlibs/switch \
    --with-default-ssl-backend=mbedtls --without-ca-bundle --without-ca-path
# Fail rather than accidentally shipping the old backend or system CA files.
grep -q '^#define USE_MBEDTLS 1' lib/curl_config.h
! grep -q '^#define USE_LIBNX 1' lib/curl_config.h
make -j4 -C lib
make -C lib install
make -C include install
rm -rf /build
