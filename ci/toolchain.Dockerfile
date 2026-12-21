# CI image: Ubuntu 24.04, GTK/WebKitGTK dev packages, xvfb, pinned Node and the packaged Rattle
# toolchain (RT#3: CI cannot bootstrap Rattle itself). Build it in WSL next to the toolchain:
#   docker build -f ci/toolchain.Dockerfile \
#     --build-context toolchain=$HOME/rattle-toolchain/3237c1496bb7566637d2bacf51c67d8c984d4e56 \
#     -t ghcr.io/bbosdotai/long-toolchain:3237c1496bb7 ci
#   docker push ghcr.io/bbosdotai/long-toolchain:3237c1496bb7
FROM ubuntu:24.04

LABEL org.opencontainers.image.source="https://github.com/BBOSdotAI/long"

ARG RATTLE_SHA=3237c1496bb7566637d2bacf51c67d8c984d4e56
ARG NODE_VERSION=v26.14.0
ARG PNPM_VERSION=12.30.1

RUN apt-get update -q && DEBIAN_FRONTEND=noninteractive apt-get install -y -q --no-install-recommends \
      build-essential pkg-config git ca-certificates xz-utils file \
      libgtk-3-dev libwebkit2gtk-4.1-dev xvfb xauth dbus-x11 \
    && rm -rf /var/lib/apt/lists/*

# Same pin and checksum as scripts/install-node.sh.
ADD --checksum=sha256:9d71dc178e15eb59247e7acfc863b1ad501d0c8feffbec81ff775d43cfb0e8f1 \
    https://nodejs.org/dist/${NODE_VERSION}/node-${NODE_VERSION}-linux-x64.tar.xz /tmp/node.tar.xz
RUN mkdir -p /opt/node && tar -xJf /tmp/node.tar.xz -C /opt/node --strip-components=1 && rm /tmp/node.tar.xz \
    && PATH=/opt/node/bin:$PATH npm install -g pnpm@${PNPM_VERSION}

# The toolchain checks itself against the SHA256SUMS that docs/toolchain.md records.
COPY --from=toolchain . /opt/rattle-toolchain/${RATTLE_SHA}
RUN cd /opt/rattle-toolchain/${RATTLE_SHA} && sha256sum -c --quiet SHA256SUMS

ENV PATH=/opt/node/bin:$PATH \
    TOOLCHAIN=/opt/rattle-toolchain/${RATTLE_SHA}
