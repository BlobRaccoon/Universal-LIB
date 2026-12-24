#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
output="$root/launcher/app/build/generated/overlay"
work="$(mktemp -d)"
trap 'rm -f "$work/injector.xz" "$work/frida-license" "$work/lgpl"; rmdir "$work"' EXIT

curl --fail --location --retry 3 -o "$work/injector.xz" \
  https://github.com/frida/frida/releases/download/17.32.1/frida-inject-17.32.1-android-arm64.xz
echo "7c0ce6493fcc3cd76558c405f86cc81e2456f251ac0be644155b023a1e4b5518  $work/injector.xz" | sha256sum --check
curl --fail --location --retry 3 -o "$work/frida-license" \
  https://raw.githubusercontent.com/frida/frida-core/17.32.1/COPYING
echo "5ea1544b51a28bc823b03159190d4108f9fb4f4ef912389f5137c6d295e175b2  $work/frida-license" | sha256sum --check
curl --fail --location --retry 3 -o "$work/lgpl" \
  https://raw.githubusercontent.com/spdx/license-list-data/v3.26.0/text/LGPL-2.0-only.txt
echo "86dc99d7e5060915ab1dfc1378b7dd351c62088bfa74067e8aa1868c6fdba7d8  $work/lgpl" | sha256sum --check

mkdir -p "$output"
xz -dc "$work/injector.xz" > "$output/frida-inject"
cp "$work/frida-license" "$output/FRIDA-COPYING.txt"
cp "$work/lgpl" "$output/FRIDA-LGPL-2.0.txt"
