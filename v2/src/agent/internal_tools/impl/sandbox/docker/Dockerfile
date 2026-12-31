FROM node:24-bookworm-slim AS node_runtime
ARG SANDBOX_JAVASCRIPT=0
RUN mkdir -p /runtime/bin /runtime/lib/node_modules \
    && if [ "$SANDBOX_JAVASCRIPT" = 1 ]; then \
         cp /usr/local/bin/node /runtime/bin/ \
         && cp -a /usr/local/lib/node_modules/npm /runtime/lib/node_modules/ \
         && ln -s ../lib/node_modules/npm/bin/npm-cli.js /runtime/bin/npm \
         && ln -s ../lib/node_modules/npm/bin/npx-cli.js /runtime/bin/npx; \
       fi

FROM ubuntu:24.04

ARG DEBIAN_FRONTEND=noninteractive
ARG SANDBOX_PYTHON=0
ARG SANDBOX_JAVA=0
ARG SANDBOX_CPP=0
ARG SANDBOX_RUST=0
ARG SANDBOX_GO=0
ARG SANDBOX_MAVEN=0
ARG SANDBOX_CSHARP=0
ARG SANDBOX_NETWORK=none
ARG SANDBOX_EXTRA_APT
RUN set -eu; set -f; \
    case "$SANDBOX_NETWORK" in bridge|none) ;; *) echo "Use bridge ou none" >&2; exit 1;; esac; \
    set -- ca-certificates curl git bash; \
    if [ "$SANDBOX_PYTHON" = 1 ]; then set -- "$@" python3 python3-pip python3-venv; fi; \
    if [ "$SANDBOX_JAVA" = 1 ]; then set -- "$@" openjdk-21-jdk-headless; fi; \
    if [ "$SANDBOX_CPP" = 1 ]; then set -- "$@" g++ make cmake ninja-build pkg-config; fi; \
    if [ "$SANDBOX_RUST" = 1 ]; then set -- "$@" rustc cargo gcc libc6-dev pkg-config; fi; \
    if [ "$SANDBOX_GO" = 1 ]; then set -- "$@" golang-go; fi; \
    if [ "$SANDBOX_MAVEN" = 1 ]; then set -- "$@" maven; fi; \
    if [ "$SANDBOX_CSHARP" = 1 ]; then set -- "$@" dotnet-sdk-8.0; fi; \
    apt-get update && apt-get install -y --no-install-recommends -- "$@" $SANDBOX_EXTRA_APT \
    && rm -rf /var/lib/apt/lists/*

COPY --from=node_runtime /runtime/ /usr/local/
ENV PLAYWRIGHT_BROWSERS_PATH=/opt/playwright
ENV NODE_PATH=/usr/local/lib/node_modules
ARG SANDBOX_JAVASCRIPT=0
ARG SANDBOX_TYPESCRIPT=0
ARG SANDBOX_PLAYWRIGHT=0
ARG SANDBOX_EXTRA_NPM
RUN set -eu; set -f; \
    if [ "$SANDBOX_JAVASCRIPT" = 1 ]; then \
        node --version && npm --version; \
        if [ "$SANDBOX_TYPESCRIPT" = 1 ]; then npm install -g --no-audit --no-fund typescript; fi; \
        if [ -n "$SANDBOX_EXTRA_NPM" ]; then npm install -g --no-audit --no-fund -- $SANDBOX_EXTRA_NPM; fi; \
        if [ "$SANDBOX_PLAYWRIGHT" = 1 ]; then \
            npm install -g --no-audit --no-fund @playwright/test@1.66.1 \
            && playwright install --with-deps chromium \
            && chmod -R a+rX "$PLAYWRIGHT_BROWSERS_PATH" \
            && rm -rf /var/lib/apt/lists/*; \
        fi; \
    elif [ "$SANDBOX_TYPESCRIPT" = 1 ] || [ "$SANDBOX_PLAYWRIGHT" = 1 ] || [ -n "$SANDBOX_EXTRA_NPM" ]; then \
        echo "TypeScript, Playwright e pacotes npm exigem SANDBOX_JAVASCRIPT=1" >&2; exit 1; \
    fi

RUN userdel -r ubuntu || true && useradd -m -u 1000 -s /bin/bash sandbox
USER sandbox
WORKDIR /workspace
