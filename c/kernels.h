// The C side of the benchmark. `blood/main.blood` holds the same algorithms in Blood.
//
// Each kernels_*.c includes this file with its own PREFIX. With CHECKED it does what Blood does by
// default: AT() checks every index, and the build adds clang's overflow sanitizers in trap mode.
// Pointers are `restrict` because Blood gives LLVM the same promise.
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Declared here so that clang needs no C library headers.
void *realloc(void *, size_t);
void free(void *);
void abort(void) __attribute__((noreturn));

#define JOIN2(a, b) a##_##b
#define JOIN(a, b) JOIN2(a, b)
#define FN(name) JOIN(PREFIX, name)

#ifdef CHECKED
static inline size_t in_range(size_t i, size_t len)
{
    if (i >= len) __builtin_trap();
    return i;
}
#define AT(p, i) p[in_range((i), p##_len)]
#define TO_U16(x) ({ uint32_t wide = (x); if (wide > 0xFFFF) __builtin_trap(); (uint16_t)wide; })
#else
#define AT(p, i) p[i]
#define TO_U16(x) ((uint16_t)(x))
#endif

// Sums that wrap on purpose, which the sanitizers must leave alone.
static inline uint32_t wrap_add(uint32_t a, uint32_t b)
{
    uint32_t r;
    (void)__builtin_add_overflow(a, b, &r);
    return r;
}
static inline uint64_t wrap_mul64(uint64_t a, uint64_t b)
{
    uint64_t r;
    (void)__builtin_mul_overflow(a, b, &r);
    return r;
}
static inline uint32_t rotr(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }

uint32_t FN(add)(uint32_t a, uint32_t b) { return a + b; }

static uint32_t fib(uint32_t n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

uint32_t FN(fib)(uint32_t n) { return fib(n); }

uint32_t FN(crc32)(const uint32_t *restrict table, size_t table_len, const uint8_t *restrict data, size_t data_len)
{
    uint32_t c = 0xFFFFFFFF;
    for (size_t i = 0; i < data_len; i++) {
        c = AT(table, (c ^ AT(data, i)) & 255) ^ (c >> 8);
    }
    return c ^ 0xFFFFFFFF;
}

uint64_t FN(fnv1a)(const uint8_t *restrict data, size_t data_len)
{
    uint64_t h = 14695981039346656037u;
    for (size_t i = 0; i < data_len; i++) {
        h = wrap_mul64(h ^ AT(data, i), 1099511628211u);
    }
    return h;
}

void FN(sha256)(const uint32_t *restrict k, size_t k_len, const uint8_t *restrict data, size_t data_len,
                uint32_t *restrict state, size_t state_len)
{
    enum { w_len = 64 };
    uint32_t w[w_len] = { 0 };
    for (size_t at = 0; at + 64 <= data_len; at += 64) {
        for (size_t i = 0; i < 16; i++) {
            size_t p = at + i * 4;
            AT(w, i) = (uint32_t)AT(data, p) << 24 | (uint32_t)AT(data, p + 1) << 16
                     | (uint32_t)AT(data, p + 2) << 8 | AT(data, p + 3);
        }
        for (size_t i = 16; i < 64; i++) {
            uint32_t x = AT(w, i - 15), y = AT(w, i - 2);
            uint32_t s0 = rotr(x, 7) ^ rotr(x, 18) ^ (x >> 3);
            uint32_t s1 = rotr(y, 17) ^ rotr(y, 19) ^ (y >> 10);
            AT(w, i) = wrap_add(wrap_add(wrap_add(AT(w, i - 16), s0), AT(w, i - 7)), s1);
        }
        uint32_t a = AT(state, 0), b = AT(state, 1), c = AT(state, 2), d = AT(state, 3);
        uint32_t e = AT(state, 4), f = AT(state, 5), g = AT(state, 6), h = AT(state, 7);
        for (size_t i = 0; i < 64; i++) {
            uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ (~e & g);
            uint32_t t1 = wrap_add(wrap_add(wrap_add(wrap_add(h, s1), ch), AT(k, i)), AT(w, i));
            uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = wrap_add(s0, maj);
            h = g;
            g = f;
            f = e;
            e = wrap_add(d, t1);
            d = c;
            c = b;
            b = a;
            a = wrap_add(t1, t2);
        }
        AT(state, 0) = wrap_add(AT(state, 0), a);
        AT(state, 1) = wrap_add(AT(state, 1), b);
        AT(state, 2) = wrap_add(AT(state, 2), c);
        AT(state, 3) = wrap_add(AT(state, 3), d);
        AT(state, 4) = wrap_add(AT(state, 4), e);
        AT(state, 5) = wrap_add(AT(state, 5), f);
        AT(state, 6) = wrap_add(AT(state, 6), g);
        AT(state, 7) = wrap_add(AT(state, 7), h);
    }
}

uint32_t FN(sieve)(uint8_t *restrict composite, size_t composite_len)
{
    size_t limit = composite_len;
    for (size_t i = 0; i < limit; i++) AT(composite, i) = 0;
    uint32_t count = 0;
    for (size_t n = 2; n < limit; n++) {
        if (AT(composite, n) != 0) continue;
        count += 1;
        for (size_t m = n * n; m < limit; m += n) AT(composite, m) = 1;
    }
    return count;
}

static void sift(int32_t *restrict a, size_t a_len, size_t from, size_t end)
{
    size_t root = from;
    int32_t v = AT(a, root);
    while (root * 2 + 1 < end) {
        size_t child = root * 2 + 1;
        if (child + 1 < end && AT(a, child) < AT(a, child + 1)) child += 1;
        if (v >= AT(a, child)) break;
        AT(a, root) = AT(a, child);
        root = child;
    }
    AT(a, root) = v;
}

void FN(heapsort)(int32_t *restrict a, size_t a_len)
{
    size_t n = a_len;
    if (n < 2) return;
    for (size_t start = n / 2; start > 0;) {
        start -= 1;
        sift(a, a_len, start, n);
    }
    for (size_t end = n; end > 1;) {
        end -= 1;
        int32_t t = AT(a, 0);
        AT(a, 0) = AT(a, end);
        AT(a, end) = t;
        sift(a, a_len, 0, end);
    }
}

void FN(matmul)(const float *restrict a, size_t a_len, const float *restrict b, size_t b_len, float *restrict c,
                size_t c_len, uint32_t n)
{
    for (size_t i = 0; i < n; i++) {
        for (size_t j = 0; j < n; j++) {
            float sum = 0;
            for (size_t k = 0; k < n; k++) sum += AT(a, i * n + k) * AT(b, k * n + j);
            AT(c, i * n + j) = sum;
        }
    }
}

uint32_t FN(mandelbrot)(uint32_t side, uint32_t max)
{
    float step = 3.0f / side;
    uint32_t total = 0;
    for (uint32_t py = 0; py < side; py++) {
        float cy = py * step - 1.5f;
        for (uint32_t px = 0; px < side; px++) {
            float cx = px * step - 2.0f;
            float x = 0, y = 0;
            uint32_t n = 0;
            while (n < max) {
                float xx = x * x, yy = y * y;
                if (xx + yy > 4.0f) break;
                y = 2.0f * x * y + cy;
                x = xx - yy + cx;
                n += 1;
            }
            total += n;
        }
    }
    return total;
}

void FN(blend565)(uint16_t *restrict dst, size_t dst_len, const uint16_t *restrict src, size_t src_len, uint32_t alpha)
{
    uint32_t keep = 32 - alpha;
    for (size_t i = 0; i < dst_len; i++) {
        uint32_t s = AT(src, i), d = AT(dst, i);
        uint32_t r = ((s >> 11) * alpha + (d >> 11) * keep) >> 5;
        uint32_t g = (((s >> 5) & 63) * alpha + ((d >> 5) & 63) * keep) >> 5;
        uint32_t b = ((s & 31) * alpha + (d & 31) * keep) >> 5;
        AT(dst, i) = TO_U16(r << 11 | g << 5 | b);
    }
}

uint32_t FN(vec)(uint32_t n)
{
    uint32_t *v = NULL;
    size_t v_len = 0, cap = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (v_len == cap) {
            cap = cap ? cap * 2 : 4;
            uint32_t *more = realloc(v, cap * sizeof *v);
            if (!more) abort();
            v = more;
        }
        v_len += 1;
        AT(v, v_len - 1) = i ^ 21845;
    }
    uint32_t total = 0;
    for (size_t i = 0; i < v_len; i++) total = wrap_add(total, AT(v, i));
    free(v);
    return total;
}
