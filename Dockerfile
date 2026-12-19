# syntax=docker/dockerfile:1

FROM docker.io/library/gcc:15.2.0-bookworm AS toolchain

RUN mkdir -p /staging/usr/local/bin /staging/usr/local/include \
        /staging/usr/local/lib/gcc/x86_64-linux-gnu \
        /staging/usr/local/lib64 \
        /staging/usr/local/libexec/gcc/x86_64-linux-gnu/15.2.0 \
    && cp -a \
        /usr/local/bin/gcc \
        /usr/local/bin/g++ \
        /usr/local/bin/c++ \
        /usr/local/bin/cpp \
        /usr/local/bin/x86_64-linux-gnu-gcc \
        /usr/local/bin/x86_64-linux-gnu-g++ \
        /usr/local/bin/x86_64-linux-gnu-c++ \
        /usr/local/bin/x86_64-linux-gnu-gcc-15.2.0 \
        /staging/usr/local/bin/ \
    && cp -a \
        /usr/local/libexec/gcc/x86_64-linux-gnu/15.2.0/cc1 \
        /usr/local/libexec/gcc/x86_64-linux-gnu/15.2.0/cc1plus \
        /usr/local/libexec/gcc/x86_64-linux-gnu/15.2.0/collect2 \
        /usr/local/libexec/gcc/x86_64-linux-gnu/15.2.0/lto-wrapper \
        /usr/local/libexec/gcc/x86_64-linux-gnu/15.2.0/liblto_plugin.so \
        /staging/usr/local/libexec/gcc/x86_64-linux-gnu/15.2.0/ \
    && cp -a \
        /usr/local/lib/gcc/x86_64-linux-gnu/15.2.0 \
        /staging/usr/local/lib/gcc/x86_64-linux-gnu/ \
    && rm -rf /staging/usr/local/lib/gcc/x86_64-linux-gnu/15.2.0/include-fixed \
        /staging/usr/local/lib/gcc/x86_64-linux-gnu/15.2.0/plugin \
        /staging/usr/local/lib/gcc/x86_64-linux-gnu/15.2.0/install-tools \
        /staging/usr/local/lib/gcc/x86_64-linux-gnu/15.2.0/finclude \
        /staging/usr/local/lib/gcc/x86_64-linux-gnu/15.2.0/libcaf_single* \
    && cp -a /usr/local/include/c++ /staging/usr/local/include/ \
    && cp -a \
        /usr/local/lib64/libstdc++* \
        /usr/local/lib64/libgcc_s* \
        /staging/usr/local/lib64/

FROM docker.io/library/python:3.14-slim-bookworm

ARG CMAKE_VERSION=4.5.2

COPY --from=toolchain /staging/usr/local /usr/local

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        binutils \
        ca-certificates \
        curl \
        git \
        libc6-dev \
        libstdc++6 \
        libx11-6 \
        libzstd1 \
        make \
    && printf '/usr/local/lib64\n/usr/local/lib\n' \
        > /etc/ld.so.conf.d/000-local-lib.conf \
    && ldconfig \
    && curl -fsSL \
        "https://github.com/Kitware/CMake/releases/download/v${CMAKE_VERSION}/cmake-${CMAKE_VERSION}-linux-x86_64.tar.gz" \
        | tar -xz --strip-components=1 -C /usr/local \
    && rm -f /usr/local/bin/ccmake /usr/local/bin/cpack /usr/local/bin/cmake-gui \
    && rm -rf /usr/local/share/cmake-4.5/Help \
    && apt-get purge -y --auto-remove curl \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /workspace
