FROM ubuntu:24.04 AS build

RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential ca-certificates cmake curl git ninja-build pkg-config tar unzip zip \
    && rm -rf /var/lib/apt/lists/*

ENV VCPKG_ROOT=/opt/vcpkg
ARG VCPKG_COMMIT=4702e381dbbd9b54d3f7e1eb565cd8981c1814cd

RUN git init -q $VCPKG_ROOT \
    && cd $VCPKG_ROOT \
    && git fetch --depth 1 https://github.com/microsoft/vcpkg.git $VCPKG_COMMIT \
    && git checkout -q FETCH_HEAD \
    && ./bootstrap-vcpkg.sh -disableMetrics

WORKDIR /app

ARG TARGETARCH
RUN case "$TARGETARCH" in \
        amd64) echo x64-linux-release ;; \
        arm64) echo arm64-linux-release ;; \
        *) echo "unsupported arch: $TARGETARCH" >&2; exit 1 ;; \
    esac > /triplet

# dependencies: this layer is rebuilt only when vcpkg.json changes
# download the release versions of the libraries for Linux
COPY vcpkg.json ./
RUN $VCPKG_ROOT/vcpkg install \
        --triplet $(cat /triplet) \
        --host-triplet $(cat /triplet) \
        --x-install-root=/app/installed

COPY CMakeLists.txt CMakePresets.json ./
COPY src ./src
COPY tests ./tests

# build release version of our app (cmake build only src, doesn't build tests/)
# `-DVCPKG_MANIFEST_INSTALL` tell cmake that we don't need to download libs one more time
# as they are already downloaded by path in `-DVCPKG_INSTALLED_DIR`
RUN cmake --preset release \
        -DVCPKG_MANIFEST_INSTALL=OFF \
        -DVCPKG_INSTALLED_DIR=/app/installed \
        -DVCPKG_TARGET_TRIPLET=$(cat /triplet) \
        -DVCPKG_HOST_TRIPLET=$(cat /triplet) \
    && cmake --build --preset release --target gateway


FROM ubuntu:24.04

# curl is used by the healthcheck
RUN apt-get update && apt-get install -y --no-install-recommends curl \
    && rm -rf /var/lib/apt/lists/*

COPY --from=build /app/build/release/gateway /usr/local/bin/gateway

# run our services without root laws
USER nobody

EXPOSE 8000 9090

CMD ["gateway", "/etc/gateway/gateway.yaml"]