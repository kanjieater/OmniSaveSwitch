# Immutable SDK image: devkitA64 r29.2-1, libnx 4.12.0-1,
# mbedTLS 2.28.10-1, zlib 1.3.1-1 (also asserted by build-curl.sh).
FROM devkitpro/devkita64@sha256:1fc388c3a0d34bd2045a6dadcb1020e069d5f876a187fd705de14b4440c00282

ENV DEVKITPRO=/opt/devkitpro
ENV PATH=/opt/devkitpro/tools/bin:/opt/devkitpro/portlibs/switch/bin:/opt/devkitpro/devkitA64/bin:${PATH}

RUN apt-get update && apt-get install -y --no-install-recommends \
    autoconf=2.71-3 automake=1:1.16.5-1.3 libtool=2.4.7-7~deb12u1 \
    pkg-config=1.8.1-1 && rm -rf /var/lib/apt/lists/*
COPY deps /deps
RUN bash /deps/build-curl.sh

WORKDIR /src
