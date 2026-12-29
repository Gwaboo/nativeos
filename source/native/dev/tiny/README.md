# TinyCC guest

The optional compiler is [TinyCC](https://bellard.org/tcc/) with a freestanding runtime. The build creates two RISC-V images, each with one target backend. The [host interpreter](rv.h) reads the selected compiler image as data. The RV64 backend compiles and runs the entire program inside guest RAM. The x86-64 backend emits a flat NX64 image for a separate processor execution step or explicit export. See [the Notepad examples](../README.md).

## Build and test

Run from `source/native` on Linux or WSL with Bash, Python 3, Clang with the RISC-V target, LLD and llvm-objcopy. The compiler itself builds offline. The surrounding Native build uses the usual Native toolchain.

```sh
mkdir -p build
bash dev/tiny/build.sh build
bash dev/tiny/check.sh
NATIVE_TINYCC=1 bash build.sh
```

The first command after `mkdir` generates `build/tiny.h`. Rebuilding the firmware regenerates that file. The check compiles each guest from source, executes examples and tests failed builds, out-of-range accesses, budget exhaustion and recovery. The build prints each compiler image size before packaging.

## Execution boundary

* Each invocation receives 4 MiB of zeroed, temporary RAM. All guest registers contain guest values. Fetch, load, store and text extraction check the guest address range before accessing that RAM. RV64 programs can overwrite the compiler inside their own guest.
* A 16 million instruction budget covers compilation and any RV64 execution. The desktop offers other device work a turn every 4,096 guest instructions and every 64 KiB during memory clearing. Unsupported floating-point helpers stop the compiler. The guest allocator reclaims all storage together when Notepad releases it.
* The guest can report a short diagnostic, a short output line and a status. The x86-64 backend also returns a guest offset into an image descriptor. The host checks the full extent, magic, length and entry offset while the guest is stopped. It treats the resulting machine code as untrusted. The guest receives no host address, file handle or device access.

## NX64 output

[nxlink.h](nxlink.h) resolves TinyCC symbols and relocations for the fixed process addresses. The file begins with `NX64` and a little-endian 32-bit entry offset relative to the payload. The executable payload starts at `0x400000` and holds up to 64 KiB including any initializer template. The user-mode runtime supplies a separate zeroed, non-executable 64 KiB data mapping at `0x420000` and a 64 KiB stack below `0x460000`. If the program has initialized data, a small startup routine copies the template into the writable mapping before entering `main`. Returning through the runtime stub reports EAX.

The cross linker adds only the referenced memory and text helpers. The last 512 bytes of the writable mapping are reserved. The [window API](include/native.h) uses a mailbox at `0x42fe00`. The `puts` helper writes a null-terminated output line to the final 48 bytes at `0x42ffd0`. The host reads these fixed areas on successful return. It never dereferences program-provided pointers. The code runs only when the [user-mode runtime](../../apps/x64/runtime.h) can establish isolation.

## Source and license

`vendor/` contains the unmodified TinyCC sources and headers used by this build. They come from [Debian's original TinyCC 0.9.27 git snapshot](https://deb.debian.org/debian/pool/main/t/tcc/tcc_0.9.27+git20200814.62c30a4a.orig.tar.bz2), commit `62c30a4a`, dated 2020-08-14. The archive SHA-256 is `d63c113bcdd657f51c8ee197a0b0a24203603313e19a52b5f678d40ab7f5df35`, as recorded in the [Debian source description](https://deb.debian.org/debian/pool/main/t/tcc/tcc_0.9.27+git20200814.62c30a4a-2.dsc).

TinyCC is copyright Fabrice Bellard and contributors. The ELF and STABS definitions include work by the Free Software Foundation. Original notices are retained in the source files. This guest uses TinyCC under the [GNU Lesser General Public License, version 2.1](vendor/COPYING), without warranty. The added guest build files `config.h`, `runtime.h`, `guest.c`, `guest.ld`, `nxlink.h` and `build.sh` are supplied under LGPL-2.1-or-later. The guest and the host communicate through the guest instruction interface.

For a modified compiler, edit the guest sources and run the same commands above to rebuild and relink. Keep the notices, license and corresponding source, including the guest runtime and build scripts, available alongside distributed images.
