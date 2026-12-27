// Times each kernel in Blood and in C on one core, and checks that every variant gives the same answer.
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "esp_chip_info.h"
#include "esp_cpu.h"
#include "esp_idf_version.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "kernels.h"
#include "sdkconfig.h"

#define DECLARE(P)                                                                                                  \
    uint32_t P##_add(uint32_t, uint32_t);                                                                           \
    uint32_t P##_fib(uint32_t);                                                                                     \
    uint32_t P##_crc32(const uint32_t *, size_t, const uint8_t *, size_t);                                          \
    uint64_t P##_fnv1a(const uint8_t *, size_t);                                                                    \
    void P##_sha256(const uint32_t *, size_t, const uint8_t *, size_t, uint32_t *, size_t);                         \
    uint32_t P##_sieve(uint8_t *, size_t);                                                                          \
    void P##_heapsort(int32_t *, size_t);                                                                           \
    void P##_matmul(const float *, size_t, const float *, size_t, float *, size_t, uint32_t);                       \
    uint32_t P##_mandelbrot(uint32_t, uint32_t);                                                                    \
    void P##_blend565(uint16_t *, size_t, const uint16_t *, size_t, uint32_t);                                      \
    uint32_t P##_vec(uint32_t);
DECLARE(gcc)
DECLARE(clang)
DECLARE(checked)

typedef struct {
    const char *name;
    typeof(gcc_add) *add;
    typeof(gcc_fib) *fib;
    typeof(gcc_crc32) *crc32;
    typeof(gcc_fnv1a) *fnv1a;
    typeof(gcc_sha256) *sha256;
    typeof(gcc_sieve) *sieve;
    typeof(gcc_heapsort) *heapsort;
    typeof(gcc_matmul) *matmul;
    typeof(gcc_mandelbrot) *mandelbrot;
    typeof(gcc_blend565) *blend565;
    typeof(gcc_vec) *vec;
} variant_t;

#define VARIANT(P)                                                                                                  \
    { #P, P##_add, P##_fib, P##_crc32, P##_fnv1a, P##_sha256, P##_sieve, P##_heapsort, P##_matmul, P##_mandelbrot, \
      P##_blend565, P##_vec }
// `volatile` keeps GCC from calling its own kernels directly, which it could inline.
static const volatile variant_t variants[] = { VARIANT(gcc), VARIANT(clang), VARIANT(checked), VARIANT(blood) };
#define VARIANTS (sizeof variants / sizeof variants[0])

// Every buffer is in internal RAM, so PSRAM plays no part.
enum { BYTES = 16384, FLAGS = 32768, ITEMS = 2000, SIDE = 32, PIXELS = 8192, RUNS = 21, CALLS = 1000 };
static uint8_t data[BYTES], flags[FLAGS];
static int32_t items[ITEMS];
static float ma[SIDE * SIDE], mb[SIDE * SIDE], mc[SIDE * SIDE];
static uint16_t dst[PIXELS], src[PIXELS];
static uint32_t table[256];
static uint32_t state[8];
static const uint32_t k256[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};
static const uint32_t start256[8] = {
    0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
};

static uint32_t rng;
static uint32_t next(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

// Refills what a kernel changes, so each run does the same work.
static void reset(void)
{
    rng = 2463534242u;
    for (int i = 0; i < ITEMS; i++) items[i] = (int32_t)next();
    for (int i = 0; i < PIXELS; i++) dst[i] = (uint16_t)next();
    memcpy(state, start256, sizeof state);
}

static void setup(void)
{
    rng = 88172645u;
    for (int i = 0; i < BYTES; i++) data[i] = (uint8_t)next();
    for (int i = 0; i < PIXELS; i++) src[i] = (uint16_t)next();
    for (int i = 0; i < SIDE * SIDE; i++) {
        ma[i] = (float)(int)(next() % 2000) / 128.0f - 7.0f;
        mb[i] = (float)(int)(next() % 2000) / 128.0f - 7.0f;
    }
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int bit = 0; bit < 8; bit++) c = c & 1 ? 0xEDB88320 ^ (c >> 1) : c >> 1;
        table[i] = c;
    }
}

static uint32_t digest(const void *p, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t *)p)[i]) * 16777619u;
    return h;
}

// One run: the cycles go to `*cycles`, and the answer comes back.
#define TIMED(call)                                                                                                 \
    do {                                                                                                            \
        uint32_t start = esp_cpu_get_cycle_count();                                                                 \
        call;                                                                                                       \
        *cycles = esp_cpu_get_cycle_count() - start;                                                                \
    } while (0)

typedef uint32_t kernel_t(const volatile variant_t *v, uint32_t *cycles);

static uint32_t run_call(const volatile variant_t *v, uint32_t *cycles)
{
    typeof(gcc_add) *add = v->add;
    uint32_t r = 0;
    TIMED(for (uint32_t i = 0; i < CALLS; i++) r = add(r, i));
    return r;
}
static uint32_t run_fib(const volatile variant_t *v, uint32_t *cycles)
{
    uint32_t r;
    TIMED(r = v->fib(22));
    return r;
}
static uint32_t run_crc32(const volatile variant_t *v, uint32_t *cycles)
{
    uint32_t r;
    TIMED(r = v->crc32(table, 256, data, BYTES));
    return r;
}
static uint32_t run_fnv1a(const volatile variant_t *v, uint32_t *cycles)
{
    uint64_t r;
    TIMED(r = v->fnv1a(data, BYTES));
    return digest(&r, sizeof r);
}
static uint32_t run_sha256(const volatile variant_t *v, uint32_t *cycles)
{
    TIMED(v->sha256(k256, 64, data, BYTES, state, 8));
    return digest(state, sizeof state);
}
static uint32_t run_sieve(const volatile variant_t *v, uint32_t *cycles)
{
    uint32_t r;
    TIMED(r = v->sieve(flags, FLAGS));
    return r;
}
static uint32_t run_heapsort(const volatile variant_t *v, uint32_t *cycles)
{
    TIMED(v->heapsort(items, ITEMS));
    for (int i = 1; i < ITEMS; i++) {
        if (items[i - 1] > items[i]) return 0;
    }
    return digest(items, sizeof items);
}
static uint32_t run_matmul(const volatile variant_t *v, uint32_t *cycles)
{
    TIMED(v->matmul(ma, SIDE * SIDE, mb, SIDE * SIDE, mc, SIDE * SIDE, SIDE));
    return digest(mc, sizeof mc);
}
static uint32_t run_mandelbrot(const volatile variant_t *v, uint32_t *cycles)
{
    uint32_t r;
    TIMED(r = v->mandelbrot(64, 100));
    return r;
}
static uint32_t run_blend565(const volatile variant_t *v, uint32_t *cycles)
{
    TIMED(v->blend565(dst, PIXELS, src, PIXELS, 11));
    return digest(dst, sizeof dst);
}
static uint32_t run_vec(const volatile variant_t *v, uint32_t *cycles)
{
    uint32_t r;
    TIMED(r = v->vec(4000));
    return r;
}

static const struct {
    const char *name;
    kernel_t *run;
} kernels[] = {
    { "call", run_call },         { "fib", run_fib },       { "crc32", run_crc32 },
    { "fnv1a", run_fnv1a },       { "sha256", run_sha256 }, { "sieve", run_sieve },
    { "heapsort", run_heapsort }, { "matmul", run_matmul }, { "mandelbrot", run_mandelbrot },
    { "blend565", run_blend565 }, { "vec", run_vec },
};

static int wrong;

static void measure(int kernel, const volatile variant_t *v, uint32_t want)
{
    uint32_t t[RUNS];
    uint32_t answer = 0;
    // The first run only fills the caches.
    for (int i = -1; i < RUNS; i++) {
        uint32_t cycles;
        reset();
        answer = kernels[kernel].run(v, &cycles);
        if (answer != want) break;
        if (i < 0) continue;
        int at = i;
        for (; at > 0 && t[at - 1] > cycles; at--) t[at] = t[at - 1];
        t[at] = cycles;
    }
    if (answer != want) {
        wrong++;
        printf("WRONG,%s,%s,%08" PRIx32 ",want %08" PRIx32 "\n", kernels[kernel].name, v->name, answer, want);
        return;
    }
    printf("RESULT,%s,%s,%" PRIu32 ",%" PRIu32 ",%" PRIu32 "\n", kernels[kernel].name, v->name, t[0], t[RUNS / 2],
           t[RUNS - 1]);
}

static void bench(void *done)
{
    setup();
    for (int k = 0; k < (int)(sizeof kernels / sizeof kernels[0]); k++) {
        uint32_t cycles;
        reset();
        uint32_t want = kernels[k].run(&variants[0], &cycles);
        for (int v = 0; v < (int)VARIANTS; v++) {
            measure(k, &variants[v], want);
            vTaskDelay(2);
        }
    }
    xSemaphoreGive(done);
    vTaskDelete(NULL);
}

void app_main(void)
{
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    // The cycle counter against the clock, in MHz.
    int64_t t0 = esp_timer_get_time();
    uint32_t c0 = esp_cpu_get_cycle_count();
    while (esp_timer_get_time() - t0 < 100000) { }
    uint32_t mhz = (esp_cpu_get_cycle_count() - c0 + 50000) / 100000;

    printf("BENCH,1,%s,v%d.%d,%" PRIu32 ",%s,O%s,%s\n", CONFIG_IDF_TARGET, chip.revision / 100, chip.revision % 100, mhz,
           BENCH_PORT, BENCH_OPT, esp_get_idf_version());
    // Core 1 has nothing else to do, so little interrupts the kernels.
    SemaphoreHandle_t done = xSemaphoreCreateBinary();
    xTaskCreatePinnedToCore(bench, "bench", 12288, done, configMAX_PRIORITIES - 2, NULL, 1);
    xSemaphoreTake(done, portMAX_DELAY);
    printf(wrong ? "BENCH FAILED,%d\n" : "BENCH OK,%d\n", wrong);
}
