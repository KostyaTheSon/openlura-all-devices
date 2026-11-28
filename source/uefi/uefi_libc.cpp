#include <cstdint>
#include <cstddef>
#include <cstdarg>

extern "C" {

void* memcpy(void* dst, const void* src, size_t n) {
    auto* d = (uint8_t*)dst;
    const auto* s = (const uint8_t*)src;
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
    return dst;
}

void* memmove(void* dst, const void* src, size_t n) {
    auto* d = (uint8_t*)dst;
    const auto* s = (const uint8_t*)src;
    if (d < s) {
        for (size_t i = 0; i < n; ++i) d[i] = s[i];
    } else if (d > s) {
        for (size_t i = n; i > 0; --i) d[i - 1] = s[i - 1];
    }
    return dst;
}

void* memset(void* dst, int c, size_t n) {
    auto* d = (uint8_t*)dst;
    for (size_t i = 0; i < n; ++i) d[i] = (uint8_t)c;
    return dst;
}

size_t strlen(const char* s) {
    size_t n = 0;
    while (s[n]) ++n;
    return n;
}

int strcmp(const char* a, const char* b) {
    while (*a && (*a == *b)) { ++a; ++b; }
    return (uint8_t)*a - (uint8_t)*b;
}

float floorf(float x) {
    int i = (int)x;
    return (x < (float)i) ? (float)(i - 1) : (float)i;
}

float ceilf(float x) {
    int i = (int)x;
    return (x > (float)i) ? (float)(i + 1) : (float)i;
}

float fmaxf(float a, float b) { return a > b ? a : b; }
float fminf(float a, float b) { return a < b ? a : b; }
float fabsf(float x) { return x < 0.0f ? -x : x; }

float fmodf(float x, float y) {
    if (y == 0.0f) return 0.0f;
    int q = (int)(x / y);
    return x - (float)q * y;
}

float sqrtf(float x) {
    if (x <= 0.0f) return 0.0f;
    float res;
    __asm__("sqrtss %1, %0" : "=x"(res) : "x"(x));
    return res;
}

float sinf(float x) {
    constexpr float PI = 3.14159265358979323846f;
    constexpr float TWO_PI = 6.28318530717958647692f;
    x = fmodf(x, TWO_PI);
    if (x > PI) x -= TWO_PI;
    if (x < -PI) x += TWO_PI;
    float x2 = x * x;
    return x * (1.0f - x2 * (1.0f/6.0f - x2 * (1.0f/120.0f - x2 * (1.0f/5040.0f - x2 / 362880.0f))));
}

float cosf(float x) {
    return sinf(x + 1.57079632679489661923f);
}

void sincosf(float x, float* s, float* c) {
    *s = sinf(x);
    *c = cosf(x);
}

float expf(float x) {
    if (x < -20.0f) return 0.0f;
    if (x > 20.0f) x = 20.0f;
    // Range reduction: exp(x) = 2^k * exp(r), |r| <= ln(2)/2
    constexpr float INV_LN2 = 1.4426950408889634f;
    constexpr float LN2 = 0.6931471805599453f;
    int k = (int)(x * INV_LN2 + (x >= 0.0f ? 0.5f : -0.5f));
    float r = x - (float)k * LN2;
    float er = 1.0f + r * (1.0f + r * (0.5f + r * (1.0f/6.0f + r * (1.0f/24.0f + r / 120.0f))));
    union { float f; uint32_t u; } pow2k;
    int expBits = k + 127;
    if (expBits <= 0) return 0.0f;
    if (expBits >= 255) expBits = 254;
    pow2k.u = (uint32_t)expBits << 23;
    return er * pow2k.f;
}

float atan2f(float y, float x) {
    constexpr float PI = 3.14159265358979323846f;
    constexpr float HALF_PI = 1.57079632679489661923f;
    if (x == 0.0f) return (y > 0.0f) ? HALF_PI : (y < 0.0f ? -HALF_PI : 0.0f);
    float ax = fabsf(x), ay = fabsf(y);
    float a = (ax > ay) ? (ay / ax) : (ax / ay);
    float s = a * a;
    float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax) r = HALF_PI - r;
    if (x < 0.0f) r = PI - r;
    if (y < 0.0f) r = -r;
    return r;
}

} // extern "C"

extern "C" int __mingw_vsnprintf(char* buf, size_t maxSz, const char* fmt, va_list ap) {
    size_t pos = 0;
    auto putc = [&](char c) {
        if (maxSz > 0 && pos + 1 < maxSz) buf[pos] = c;
        ++pos;
    };
    for (const char* p = fmt; *p; ++p) {
        if (*p != '%') { putc(*p); continue; }
        ++p;
        while (*p >= '0' && *p <= '9') ++p;
        if (*p == 'd' || *p == 'i') {
            int v = va_arg(ap, int);
            if (v < 0) { putc('-'); v = -v; }
            char tmp[16]; int n = 0;
            do { tmp[n++] = (char)('0' + (v % 10)); v /= 10; } while (v > 0);
            while (n > 0) putc(tmp[--n]);
        } else if (*p == 'u') {
            unsigned v = va_arg(ap, unsigned);
            char tmp[16]; int n = 0;
            do { tmp[n++] = (char)('0' + (v % 10)); v /= 10; } while (v > 0);
            while (n > 0) putc(tmp[--n]);
        } else if (*p == 's') {
            const char* s = va_arg(ap, const char*);
            if (!s) s = "(null)";
            while (*s) putc(*s++);
        } else if (*p == 'c') {
            putc((char)va_arg(ap, int));
        } else if (*p == '%') {
            putc('%');
        }
    }
    if (maxSz > 0) buf[(pos < maxSz) ? pos : (maxSz - 1)] = '\0';
    return (int)pos;
}

extern "C" int __mingw_snprintf(char* buf, size_t maxSz, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = __mingw_vsnprintf(buf, maxSz, fmt, ap);
    va_end(ap);
    return r;
}

extern "C" int snprintf(char* buf, size_t maxSz, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = __mingw_vsnprintf(buf, maxSz, fmt, ap);
    va_end(ap);
    return r;
}

extern "C" float powf(float x, float y) {
    if (y == 0.0f) return 1.0f;
    if (x <= 0.0f) return 0.0f;
    float log2x;
    __asm__("fyl2x" : "=t"(log2x) : "0"(x), "u"(1.0f) : "st(1)");
    return expf(y * log2x * 0.6931471805599453f);
}
