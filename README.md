# SASY

**SASY** is an independent, true x86_64 bare-metal UEFI operating system featuring a modern, true-color 32-bit HD graphical shell, an in-memory hierarchical RAMFS, a real FAT32 LFN filesystem driver (AHCI/USB) with external storage mounts (`/ext/`), an Intel e1000 network stack (DHCP, ARP, DNS, ICMP, TCP/HTTP, BearSSL TLS 1.2), and a custom graphical application framework & compiler (**sasymaker** / `smaker`) with a built-in nano-style editor (`sasyeditor` / `edit`).

## Features
- **Bare-Metal UEFI x86_64:** Direct hardware takeover, custom GDT, IDT, PIC, PIT timer, and CMOS RTC clock.
- **Modern Graphical Shell:** 32-bit true-color HD interface, dual-aurora gradient backdrop, glass-morphism panels, dynamic multi-window manager with Z-order, and window dragging/resizing.
- **Real Storage & External Mounts:** Native SATA AHCI and USB Mass Storage (BOT/SCSI) support mounted dynamically under `/ext/`, plus an isolated ephemeral sandbox (`/home/emu`).
- **Networking & Crypto:** Real Intel e1000 driver with DHCP DORA, DNS resolution, ICMP ping, TCP stream, and BearSSL-powered HTTPS/TLS 1.2.
- **Sasymaker (`.sm`):** Simple bytecode compiler (`SMK1`) for creating native graphical apps with windows, buttons, inputs, and canvas drawing.

## Quick Start (Termux / Linux)
Requirements: `clang`, `lld`, `qemu-system-x86_64`, `dosfstools`.

```bash
# Compile the bare-metal UEFI kernel and build BOOTX64.EFI
./build.sh

# Run SASY
./run.sh
