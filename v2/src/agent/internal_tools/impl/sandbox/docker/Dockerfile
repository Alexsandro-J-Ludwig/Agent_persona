FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
      ca-certificates curl git bash \
    && rm -rf /var/lib/apt/lists/*

RUN userdel -r ubuntu || true && useradd -m -u 1000 -s /bin/bash sandbox
USER sandbox
WORKDIR /workspace