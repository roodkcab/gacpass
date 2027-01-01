#!/bin/bash
set -euo pipefail
key=$(mktemp)
trap 'rm -f "$key"' EXIT
curl --fail --silent --show-error --max-time 60 https://apt.llvm.org/llvm-snapshot.gpg.key -o "$key"
echo "8b2a587ffd672c4687e7581dad4b2f6c1bb2ad6b480cd9771ba2ff48e0b8c75d  $key" | sha256sum -c -
sudo install -m644 "$key" /etc/apt/keyrings/llvm.asc
echo 'deb [signed-by=/etc/apt/keyrings/llvm.asc] https://apt.llvm.org/noble/ llvm-toolchain-noble-23 main' |
    sudo tee /etc/apt/sources.list.d/llvm23.list
sudo apt-get update -o APT::Update::Error-Mode=any
sudo apt-get install -y --no-install-recommends clang-23 libwayland-dev libxkbcommon-dev \
    libcairo2-dev libpango1.0-dev libfontconfig-dev libglib2.0-dev libdecor-0-dev libx11-dev \
    libxfixes-dev liburing-dev weston libdecor-0-plugin-1-cairo
