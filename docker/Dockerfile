# Build environment: ARM cross toolchain (armv7, soft-float, static) and host tools
# for the tests. Used by scripts/build-arm.sh and `make docker-test`.
FROM debian:bookworm-slim

RUN apt-get update -qq \
    && apt-get install -y -qq --no-install-recommends \
        gcc-arm-linux-gnueabi libc6-dev-armel-cross binutils-arm-linux-gnueabi \
        gcc libc6-dev make python3 git ca-certificates file \
    && rm -rf /var/lib/apt/lists/*

# The repository is mounted as a volume at /src; git describe needs this.
RUN git config --global --add safe.directory /src
WORKDIR /src
