# TinyCC guest

The optional compiler is [TinyCC](https://bellard.org/tcc/) and a freestanding runtime built into a RISC-V image. The [host interpreter](rv.h) reads that image as data. TinyCC compiles the Notepad buffer and relocates the resulting RV64 code entirely inside guest RAM. The guest calls `main` and returns a signed 32-bit integer. See [the Notepad example](../README.md).

## Build and test

Run from `source/native` on Linux or WSL with Bash, Python 3, Clang with the RISC-V target, LLD and llvm-objcopy. The compiler itself builds offline. The surrounding Native build uses the usual Native toolchain.

```sh
mkdir -p build
bash dev/tiny/build.sh build
bash dev/tiny/check.sh
NATIVE_TINYCC=1 bash build.sh
```

The first command after `mkdir` generates `build/tiny.h`. Rebuilding the firmware regenerates that file. The check compiles the guest from source, executes examples under the same interpreter and tests failed builds, out-of-range accesses, budget exhaustion and clean recovery. Clang 18 and 21 were tested on the guest build. The size of the generated image varies by compiler version. With Clang 21.1.8 it is 147,000 bytes before packaging.

## Execution boundary

* Each invocation receives 4 MiB of zeroed, temporary RAM. All machine registers contain guest values. Fetch, load, store and text extraction check the guest address range before accessing that RAM. The compiler and its generated program share the same guest. Programs can overwrite the compiler inside that guest.
* The host accepts only a short diagnostic, a short output line and a status marker. No host procedure address, file handle, syscall, device, network connection or firmware service is exposed. The guest's `mprotect` stub does nothing. Host executable pages are never requested.
* A 16 million instruction budget covers compilation and execution together. The desktop offers other device work a turn every 4,096 guest instructions and every 64 KiB during memory clearing. These are instruction counts, with elapsed time dependent on hardware and device work.
* The program runs under an integer RV64 interpreter. Unsupported floating-point helper symbols route to a guest stop. The runtime implements only the services needed by this compiler configuration. Its allocator reclaims all storage together when Notepad releases the guest. Arbitrary operating-system headers, file-backed compilation and general purpose dynamic linking are unavailable.

## Source and license

`vendor/` contains the unmodified TinyCC sources and headers used by this build. They come from [Debian's original TinyCC 0.9.27 git snapshot](https://deb.debian.org/debian/pool/main/t/tcc/tcc_0.9.27+git20200814.62c30a4a.orig.tar.bz2), commit `62c30a4a`, dated 2020-08-14. The archive SHA-256 is `d63c113bcdd657f51c8ee197a0b0a24203603313e19a52b5f678d40ab7f5df35`, as recorded in the [Debian source description](https://deb.debian.org/debian/pool/main/t/tcc/tcc_0.9.27+git20200814.62c30a4a-2.dsc).

TinyCC is copyright Fabrice Bellard and contributors. The ELF and STABS definitions include work by the Free Software Foundation. Original notices are retained in the source files. This guest uses TinyCC under the [GNU Lesser General Public License, version 2.1](vendor/COPYING), without warranty. The added guest build files `config.h`, `runtime.h`, `guest.c`, `guest.ld` and `build.sh` are supplied under LGPL-2.1-or-later. The guest and the host communicate through the guest instruction interface.

For a modified compiler, edit the guest sources and run the same commands above to rebuild and relink. Keep the notices, license and corresponding source, including the guest runtime and build scripts, available alongside distributed images.
