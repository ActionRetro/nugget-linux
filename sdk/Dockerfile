# The Nugget SDK's build image (sdk/make-sdk-image.sh makes it): the
# project's m68k cross-compiler, the C library apps link with (BusyBox's
# thread-free uClibc) and the fonts as C headers -- what sdk/build.sh needs,
# in about 200 MB, not the 1.3 GB image that builds the toolchain itself.
# The paths are the project build's, so userland/nugapp/build-app.sh runs
# here unchanged.
FROM debian:trixie-slim
RUN useradd -m -s /bin/bash build
ADD x-tools.tar /home/build/
ADD sysroot.tar /home/build/work/
COPY include /opt/nugget/include
RUN chown -R build:build /home/build
ENV PATH=/home/build/x-tools/m68k-macplus-uclinux-uclibc/bin:$PATH
USER build
WORKDIR /app
