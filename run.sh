#!/usr/bin/env bash
set -euo pipefail

if [ ! -f esp/EFI/BOOT/BOOTX64.EFI ]; then
    echo "[-] BOOTX64.EFI not found. Run ./build.sh first."
    exit 1
fi

if [ ! -f disk.img ] && command -v mkfs.fat >/dev/null 2>&1; then
    echo "[*] Creating 64MB FAT32 system disk.img..."
    truncate -s 64M disk.img && mkfs.fat -F 32 -n SASY disk.img >/dev/null
fi

OVMF=""
for p in \
    "${PREFIX:-/data/data/com.termux/files/usr}/share/qemu/edk2-x86_64-code.fd" \
    "${PREFIX:-/data/data/com.termux/files/usr}/share/ovmf/OVMF.fd" \
    "/usr/share/OVMF/OVMF_CODE.fd"; do
    if [ -f "$p" ]; then OVMF="$p"; break; fi
done

DISK_ARGS=()
[ -f disk.img ] && DISK_ARGS+=(-drive format=raw,file=disk.img)

MODE="${1:-auto}"
if [ "$MODE" = "gui" ] || { [ "$MODE" = "auto" ] && [ -n "${DISPLAY:-}" ]; }; then
    DISP_ARGS=()
else
    echo "[*] Starting SASY on VNC -> 127.0.0.1:5900"
    DISP_ARGS=(-display vnc=127.0.0.1:0)
fi

exec qemu-system-x86_64 \
    -machine q35 -cpu max -m 256M \
    -drive if=pflash,format=raw,readonly=on,file="$OVMF" \
    -drive format=raw,file=fat:rw:esp \
    "${DISK_ARGS[@]}" \
    -netdev user,id=net0,hostfwd=tcp::8080-:8080 -device e1000,netdev=net0 \
    -device qemu-xhci,id=xhci \
    -device usb-kbd,bus=xhci.0 \
    -device usb-mouse,bus=xhci.0 \
    -vga std -k en-us -serial none \
    "${DISP_ARGS[@]}"
