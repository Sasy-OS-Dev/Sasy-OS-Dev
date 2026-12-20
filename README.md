# SASY v1.1.0

**SASY** is an independent, true x86_64 bare-metal UEFI operating system featuring a modern 32-bit true-color HD graphical shell, an in-memory hierarchical RAMFS, a real FAT32 LFN filesystem driver (AHCI/USB) with external storage auto-mounts (`/ext/`), an Intel e1000 network stack (DHCP, ARP, DNS, ICMP, TCP/HTTP, BearSSL TLS 1.2), an integrated **FASM x86_64 flat assembler**, a Windows 11-style graphical File Manager (`files`), and a custom graphical application framework & compiler (**sasymaker** / `smaker`) with a built-in editor (`sasyeditor` / `edit`).

## Key Features in v1.1.0
- **Integrated FASM x86_64 Assembler (`fasm`):** Write Intel-syntax `.asm` files and assemble them directly into pure x86_64 machine code binaries on FAT32, executed natively by the CPU.
- **Fluent Graphical File Manager (`files`):** Windows 11-style explorer with sidebar quick access (`/`, `/home/sasy`, `/system`, `/bin`, `/ext`, `/home/emu`), detailed list view, vector icons, inline file/folder creation, rename, and real FAT32 free space gauge.
- **HTTPS & Web Browser (`web`, `down`):** BearSSL TLS 1.2 stack with certificate verification, paper HTML rendering, clickable links, and `down` (curl/wget-style file downloader).
- **Multi-Window Manager:** Smooth multi-windowing with pixel-perfect Z-order touch routing, draggable windows, and bottom-right resize grip.
- **Real Storage & External Mounts (`/ext/`):** Dynamic plug-and-play for USB Mass Storage flash drives, SATA SSD/HDDs, and IDE drives.
- **Security & IoT Sandbox:** Safe `/home/emu` clone to test destructive commands like `rm -rf /` without touching the real disk.

## Quick Start (Termux / Linux)
Requirements: `clang`, `lld`, `qemu-system-x86_64`, `dosfstools`.

```bash
# Compile the bare-metal UEFI kernel and build BOOTX64.EFI
./build.sh

# Run SASY
./run.sh
