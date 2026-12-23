#!/bin/sh
set -eu
cd "$(dirname "$0")"
version=0.53.10
case "$(uname -s)-$(uname -m)" in
    Linux-aarch64|Linux-arm64) target=linux-arm64; sha=105402bf1f6bfd7f1b7860b9ac42e332933b5b7c5d46313b209776400f64b625 ;;
    Linux-x86_64) target=linux-amd64; sha=ef599093c3157bc419da8494e0310a6e1b1a72351ae0842ae93e61ca295b52b6 ;;
    Darwin-arm64) target=darwin-arm64; sha=f58b9ac94938f37f6778c9c8e962766d31362703e37692967918d08062967fa2 ;;
    *) echo 'Expected Linux x86-64/arm64 or macOS arm64' >&2; exit 1 ;;
esac
mkdir -p vendor
tmp=$(mktemp -d vendor/download.XXXXXX)
trap 'rm -rf "$tmp"' EXIT
fetch() {
    curl -fsSL --retry 3 "https://github.com/hegeldev/hegel/releases/download/libhegel/$version/$1" -o "$tmp/$2"
    printf '%s  %s\n' "$3" "$tmp/$2" | shasum -a 256 -c -
    mv "$tmp/$2" "vendor/$2"
}
fetch hegel.h hegel.h a36b01c7ab57b312e4399b9cd6650a229f25dd7b4cf938cdc27bacee3d6535f9
fetch "libhegel-$target.a" libhegel.a "$sha"
