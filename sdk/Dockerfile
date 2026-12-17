# The Nugget SDK's build image (sdk/make-sdk-image.sh makes it): the
# project's m68k cross-compiler, the C library apps link with (BusyBox's
# thread-free uClibc) and the fonts as C headers -- what sdk/build.sh needs,
# not the 1.3 GB image that builds the toolchain itself. And for the 68030
# Macs (sdk/build.sh --030): Debian's m68k-linux-gnu gcc and g++.
# The paths are the project build's, so userland/nugapp/build-app.sh runs
# here unchanged.
FROM debian:trixie-slim
# (the 68030 Macs' apps: Debian's m68k-linux-gnu gcc and g++, and glibc --
# the same release the SE/30's root takes its C library from)
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    g++-m68k-linux-gnu && rm -rf /var/lib/apt/lists/*
RUN useradd -m -s /bin/bash build
ADD x-tools.tar /home/build/
ADD sysroot.tar /home/build/work/
COPY include /opt/nugget/include
RUN chown -R build:build /home/build
ENV PATH=/home/build/x-tools/m68k-macplus-uclinux-uclibc/bin:$PATH
USER build
WORKDIR /app
