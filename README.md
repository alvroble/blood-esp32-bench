# Blood against C on ESP32

[Blood](https://github.com/anomalyco/blood) is a pre-alpha systems language that compiles to native code. This benchmark
times it against C on real ESP32 chips, inside a normal ESP-IDF app. It works with both ports of Blood to ESP32:

| Port | ESP32-S3 | ESP32-P4 | Clang |
|---|---|---|---|
| [alvroble/blood-esp](https://github.com/alvroble/blood-esp) | yes | yes | Espressif 22.1.4 |
| [adonm/blood](https://github.com/adonm/blood/tree/xtensa-esp32s3), branch `xtensa-esp32s3` | yes | no | Espressif 19.1.2 |

On real boards, Blood at `-O3` took 2.3 times as long as C from the same clang on the ESP32-S3 and 1.8 times on the ESP32-P4
(geometric mean of ten kernels). [`results/`](results) has every number. QEMU can check the answers, but its timings mean
nothing.

## What it compares

Each image holds the same kernels four times and runs them one after another on the same core:

- **blood:** ordinary Blood ([`blood/main.blood`](blood/main.blood)). It checks every index and every overflow.
- **clang:** the same algorithms in C ([`c/kernels.h`](c/kernels.h)), compiled by the clang that Blood uses, with the same
  `-O` and CPU flags.
- **checked:** that C again, with the index and overflow checks that Blood does by default. The gap between `clang` and
  `checked` is the price of safety; the one between `checked` and `blood` is Blood's own.
- **gcc:** the C with ESP-IDF's GCC at `-O2`, which is what most ESP32 firmware uses.

| Kernel | Work |
|---|---|
| `call` | 1,000 calls from C to a function that adds two numbers |
| `fib` | `fib(22)`, naive recursion |
| `crc32` | CRC-32 of 16 KB through a table |
| `fnv1a` | 64-bit FNV-1a of 16 KB |
| `sha256` | SHA-256 blocks over 16 KB |
| `sieve` | Primes below 32,768 |
| `heapsort` | 2,000 `i32` in place |
| `matmul` | 32 × 32 `f32` matrices |
| `mandelbrot` | 64 × 64 points, up to 100 `f32` iterations |
| `blend565` | Alpha blend of 8,192 RGB565 pixels |
| `vec` | Grows a list to 4,000 items on the heap and sums it |

## How it measures

- It counts CPU cycles on core 1, which has nothing else to do. Each kernel runs once to fill the caches and then 21 times;
  the log has the minimum, median and maximum.
- The answers of all four variants must match bit for bit, or the run fails.
- Data is in internal RAM and code runs from flash through the cache, as in a normal app.
- The C uses `restrict`, because Blood promises LLVM the same thing. C is built with `-ffp-contract=off`, because Blood never
  fuses a multiply and an add. Without that flag C could be faster in `matmul` and `mandelbrot`, with other last digits.

## Build it

You need ESP-IDF 5.5 with its `export.sh` loaded, and one of the ports.

**alvroble/blood-esp**, with an installed `blood` 0.0.21 on your `PATH` and
[Espressif's clang 22.1.4](https://github.com/espressif/llvm-project/releases/tag/esp-22.1.4_20260825):

```sh
sh blood-esp/tools/esp32-build.sh /tmp/blood-esp /tmp/std-esp
export BLOOD=/tmp/blood-esp BLOOD_STD_STORE=/tmp/std-esp BLOOD_CC=/path/to/clang-22/bin/clang
```

**adonm/blood**, with an installed `blood` 0.0.21 and
[Espressif's clang 19.1.2](https://github.com/espressif/llvm-project/releases/tag/esp-19.1.2_20250312):

```sh
(cd blood && blood build --dev blood.drive.main -o /tmp/blood-adonm && /tmp/blood-adonm build --std-store /tmp/std-adonm)
export BLOOD=/tmp/blood-adonm BLOOD_STD_STORE=/tmp/std-adonm BLOOD_CC=/path/to/clang-19/bin/clang
```

Then name the port, with its commit (`alvroble-feb10b9`, say), the chip and the optimization level (`3` or `s`):

```sh
tools/build.sh alvroble-feb10b9 esp32s3 3      # or esp32p4-v1 (chips before revision 3.0), esp32p4-v3
```

It prints the path of an image to flash at offset 0. **That replaces what is on the board.**

```sh
esptool --port PORT write-flash 0 build/alvroble-feb10b9-esp32s3-O3/bench.bin
python tools/capture.py PORT alvroble-feb10b9-esp32s3-O3.log     # three boots
python tools/report.py alvroble-feb10b9-esp32s3-O3.log
```

`build/*/size.json` says how much flash each variant takes: the sum of `libkernels.a` is Blood with its runtime, and `clang.o`,
`checked.o` and `kernels_gcc.c.obj` are the C.
