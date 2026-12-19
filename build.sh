#!/usr/bin/env bash
set -euo pipefail

mkdir -p build/bearssl esp/EFI/BOOT

COMMON_FLAGS=(
    -target x86_64-unknown-windows
    -ffreestanding
    -fno-builtin
    -fno-stack-protector
    -mno-stack-arg-probe
    -fshort-wchar
    -mno-red-zone
    -mno-sse -mno-sse2 -mno-mmx
    -O2
)

BSSL_FLAGS=(
    "${COMMON_FLAGS[@]}"
    -w
    -DBR_USE_WIN32_RAND=0
    -DBR_USE_WIN32_TIME=0
    -DBR_USE_GETENTROPY=0
    -DBR_USE_URANDOM=0
    -DBR_USE_UNIX_TIME=0
    -DBR_RDRAND=0
    -DBR_AES_X86NI=0
    -DBR_SSE2=0
    -DBR_PCLMUL=0
    -DBR_POWER8=0
    -DBR_INT128=0
    -Ivendor/shim
    -Ivendor/BearSSL/inc
    -Ivendor/BearSSL/src
)

BSSL_OBJS=()
if [ -d vendor/BearSSL/src ]; then
    echo "[*] Building freestanding BearSSL library (cached)..."
    while IFS= read -r src; do
        name="$(echo "$src" | sed 's|vendor/BearSSL/src/||; s|/|_|g; s|\.c$|.o|')"
        obj="build/bearssl/$name"
        if [ ! -f "$obj" ]; then
            clang "${BSSL_FLAGS[@]}" -c "$src" -o "$obj"
        fi
        BSSL_OBJS+=("$obj")
    done < <(find vendor/BearSSL/src -name '*.c' | sort)
else
    echo "[-] vendor/BearSSL missing. Clone BearSSL first."
    exit 1
fi

echo "[*] Compiling SASY kernel..."
clang "${COMMON_FLAGS[@]}" -Wall -Wextra \
      -Ivendor/shim -Ivendor/BearSSL/inc \
      -c src/kernel.c -o build/kernel.o

echo "[*] Linking BOOTX64.EFI with BearSSL..."
lld-link /subsystem:efi_application \
         /entry:efi_main \
         /nodefaultlib \
         /out:esp/EFI/BOOT/BOOTX64.EFI \
         build/kernel.o "${BSSL_OBJS[@]}"

echo "[+] Build complete:"
ls -lh esp/EFI/BOOT/BOOTX64.EFI
