# same tools as the plugin maker's own release build (.github/workflows/release.yml: ubuntu-24.04)
FROM ubuntu:24.04
RUN apt-get update && apt-get install -y --no-install-recommends gcc-arm-linux-gnueabi g++-arm-linux-gnueabi cmake ninja-build python3 python3-pyelftools gcc g++ libc6-dev ca-certificates && rm -rf /var/lib/apt/lists/*
