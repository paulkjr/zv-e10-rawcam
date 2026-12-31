/* The few things of the C library that the camera code needs. Files, network, threads and programs do not exist here: asking for them fails, like on a camera without a card. */
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdbool.h>
#include <errno.h>
#include <pthread.h>
void js_log(const char *s, int n);
static int err; int *__errno_location(void) { return &err; }
#define NO(...) { __VA_ARGS__; err = ENOENT; return -1; }

/* ---- memory: one row of blocks, the first free one that fits is used */
#define POOL (3u << 20)
typedef struct { uint32_t size, used; uint32_t pad[2]; } block; static _Alignas(16) uint8_t pool[POOL]; static bool started;
static block *next(block *b) { return (block *)((uint8_t *)(b + 1) + b->size); }
#define END ((block *)(pool + POOL))
void *memcpy(void *d, const void *s, size_t n) { return __builtin_memcpy(d, s, n); }
void *memmove(void *d, const void *s, size_t n) { return __builtin_memmove(d, s, n); }
void *memset(void *d, int c, size_t n) { return __builtin_memset(d, c, n); }
void *malloc(size_t n) {
    if (!started) { started = true; ((block *)pool)->size = POOL - sizeof(block); }
    if (n > POOL) return NULL; n = (n + 15u) & ~15u; if (!n) n = 16;
    for (block *b = (block *)pool; b < END; b = next(b)) {
        if (b->used) continue; for (block *q = next(b); q < END && !q->used; q = next(b)) b->size += q->size + sizeof(block);
        if (b->size < n) continue;
        if (b->size >= n + sizeof(block) + 16) { uint32_t all = b->size; b->size = n; block *q = next(b); q->size = all - n - sizeof(block); q->used = 0; }
        b->used = 1; return b + 1;
    }
    err = ENOMEM; return NULL;
}
void free(void *p) { if (p) ((block *)p - 1)->used = 0; }
void *calloc(size_t a, size_t b) { void *p = malloc(a * b); if (p) memset(p, 0, a * b); return p; }
void *realloc(void *p, size_t n) { if (!p) return malloc(n); uint32_t have = ((block *)p - 1)->size; if (n <= have) return p; void *q = malloc(n); if (q) { memcpy(q, p, have); free(p); } return q; }

/* ---- text */
size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
int strncmp(const char *a, const char *b, size_t n) { for (; n; n--, a++, b++) { if (*a != *b) return (uint8_t)*a - (uint8_t)*b; if (!*a) return 0; } return 0; }
int strcmp(const char *a, const char *b) { return strncmp(a, b, (size_t)-1); }
static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
int strncasecmp(const char *a, const char *b, size_t n) { for (; n; n--, a++, b++) { int d = low((uint8_t)*a) - low((uint8_t)*b); if (d || !*a) return d; } return 0; }
int strcasecmp(const char *a, const char *b) { return strncasecmp(a, b, (size_t)-1); }
int memcmp(const void *a, const void *b, size_t n) { const uint8_t *x = a, *y = b; for (; n; n--, x++, y++) if (*x != *y) return *x - *y; return 0; }
void *memchr(const void *a, int c, size_t n) { const uint8_t *x = a; for (; n; n--, x++) if (*x == (uint8_t)c) return (void *)x; return NULL; }
char *strchr(const char *s, int c) { for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return NULL; } }
char *strrchr(const char *s, int c) { const char *r = NULL; for (;; s++) { if (*s == (char)c) r = s; if (!*s) return (char *)r; } }
char *strstr(const char *s, const char *f) { size_t n = strlen(f); for (;; s++) { if (!strncmp(s, f, n)) return (char *)s; if (!*s) return NULL; } }
char *strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++)) {} return r; }
char *strncpy(char *d, const char *s, size_t n) { size_t i = 0; for (; i < n && s[i]; i++) d[i] = s[i]; for (; i < n; i++) d[i] = 0; return d; }
char *strcat(char *d, const char *s) { strcpy(d + strlen(d), s); return d; }
unsigned long long strtoull(const char *s, char **e, int base) {
    const char *p = s; while (*p == ' ' || (*p >= 9 && *p <= 13)) p++; bool neg = *p == '-'; if (*p == '-' || *p == '+') p++;
    if ((base == 0 || base == 16) && p[0] == '0' && low(p[1]) == 'x') { p += 2; base = 16; } else if (!base) base = *p == '0' ? 8 : 10;
    unsigned long long v = 0; const char *first = p; for (;; p++) { int c = low((uint8_t)*p), d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'z' ? c - 'a' + 10 : 99; if (d >= base) break; v = v * (unsigned)base + (unsigned)d; }
    if (e) *e = (char *)(p == first ? s : p); return neg ? 0 - v : v;
}
unsigned long strtoul(const char *s, char **e, int b) { return (unsigned long)strtoull(s, e, b); }
long strtol(const char *s, char **e, int b) { return (long)strtoull(s, e, b); }
long __isoc23_strtol(const char *s, char **e, int b) { return strtol(s, e, b); }
void qsort(void *base, size_t n, size_t z, int (*cmp)(const void *, const void *)) { uint8_t *a = base; for (size_t i = 1; i < n; i++) for (size_t j = i; j && cmp(a + (j - 1) * z, a + j * z) > 0; j--) for (size_t k = 0; k < z; k++) { uint8_t t = a[j * z + k]; a[j * z + k] = a[(j - 1) * z + k]; a[(j - 1) * z + k] = t; } }
static uint16_t kind[384]; static int32_t lower[384]; static const uint16_t *kp; static const int32_t *lp;
const unsigned short **__ctype_b_loc(void) {     /* the bits of glibc, little-endian */
    if (!kp) { for (int c = 0; c < 128; c++) { uint16_t v = 0; bool up = c >= 'A' && c <= 'Z', lo = c >= 'a' && c <= 'z', di = c >= '0' && c <= '9'; if (up) v |= 1 << 8; if (lo) v |= 1 << 9; if (up || lo) v |= 1 << 10; if (di) v |= 1 << 11; if (di || (low(c) >= 'a' && low(c) <= 'f')) v |= 1 << 12; if (c == ' ' || (c >= 9 && c <= 13)) v |= 1 << 13; if (c >= 32 && c < 127) v |= 1 << 14; if (c > 32 && c < 127) v |= 1 << 15; if (c == ' ' || c == 9) v |= 1; if (c < 32 || c == 127) v |= 2; if (c > 32 && c < 127 && !(up || lo || di)) v |= 4; if (up || lo || di) v |= 8; kind[128 + c] = v; } kp = kind + 128; }
    return (const unsigned short **)&kp;
}
const int32_t **__ctype_tolower_loc(void) { if (!lp) { for (int c = -128; c < 256; c++) lower[128 + c] = low(c); lp = lower + 128; } return &lp; }

/* ---- printf into a piece of memory */
typedef struct { char *b; size_t n, at; } sink; static void put(sink *s, char c) { if (s->at + 1 < s->n) s->b[s->at] = c; s->at++; }
static int number(char *t, unsigned long long v, unsigned base, bool big) { char r[24]; int n = 0; do { unsigned d = (unsigned)(v % base); r[n++] = (char)(d < 10 ? '0' + d : (big ? 'A' : 'a') + d - 10); v /= base; } while (v); for (int i = 0; i < n; i++) t[i] = r[n - 1 - i]; return n; }
int vsnprintf(char *b, size_t n, const char *f, va_list a) {
    sink s = {b, n, 0};
    for (; *f; f++) {
        if (*f != '%') { put(&s, *f); continue; } f++;
        bool left = false, zero = false, plus = false, space = false, alt = false; for (;; f++) { if (*f == '-') left = true; else if (*f == '0') zero = true; else if (*f == '+') plus = true; else if (*f == ' ') space = true; else if (*f == '#') alt = true; else break; }
        int w = 0, p = -1; if (*f == '*') { w = va_arg(a, int); if (w < 0) { left = true; w = -w; } f++; } else while (*f >= '0' && *f <= '9') w = w * 10 + *f++ - '0';
        if (*f == '.') { f++; p = 0; if (*f == '*') { p = va_arg(a, int); f++; } else while (*f >= '0' && *f <= '9') p = p * 10 + *f++ - '0'; }
        int l = 0; for (;; f++) { if (*f == 'l') l++; else if (*f == 'h') l--; else if (*f == 'j') l = 2; else if (*f != 'z' && *f != 't') break; }
        char t[400]; const char *o = t; int m = 0; char sign = 0;
        switch (*f) {
        case 'd': case 'i': { long long v = l >= 2 ? va_arg(a, long long) : va_arg(a, int); if (l == -1) v = (short)v; if (l == -2) v = (signed char)v; sign = v < 0 ? '-' : plus ? '+' : space ? ' ' : 0; m = number(t, v < 0 ? 0 - (unsigned long long)v : (unsigned long long)v, 10, false); goto digits; }
        case 'u': case 'x': case 'X': case 'o': { unsigned long long v = l >= 2 ? va_arg(a, unsigned long long) : va_arg(a, unsigned); if (l == -1) v = (uint16_t)v; if (l == -2) v = (uint8_t)v; m = 0; if (alt && v && *f != 'o' && *f != 'u') { t[m++] = '0'; t[m++] = *f; } m += number(t + m, v, *f == 'o' ? 8 : *f == 'u' ? 10 : 16, *f == 'X'); goto digits; }
        case 'p': t[0] = '0'; t[1] = 'x'; m = 2 + number(t + 2, (uintptr_t)va_arg(a, void *), 16, false); zero = false; break;
        digits: if (p >= 0) { zero = false; if (p < 60 && m < p) { for (int i = m; i--;) t[p - m + i] = t[i]; for (int i = 0; i < p - m; i++) t[i] = '0'; m = p; } } break;
        case 'f': case 'F': case 'g': case 'e': {
            double v = va_arg(a, double); if (p < 0) p = 6; if (p > 9) p = 9; sign = v < 0 || (v == 0 && __builtin_signbit(v)) ? '-' : plus ? '+' : space ? ' ' : 0; if (v < 0) v = -v; if (v != v || v > 1e18) { t[0] = '?'; m = 1; break; }
            unsigned long long ten = 1; for (int i = 0; i < p; i++) ten *= 10; unsigned long long whole = (unsigned long long)v; double rest = (v - (double)whole) * (double)ten; unsigned long long part = (unsigned long long)rest; double over = rest - (double)part; if (over > 0.5 || (over == 0.5 && (part & 1 || (!p && whole & 1)))) part++; if (part >= ten) { part -= ten; whole++; }
            m = number(t, whole, 10, false); if (p) { t[m++] = '.'; char q[24]; int k = number(q, part, 10, false); for (int i = k; i < p; i++) t[m++] = '0'; for (int i = 0; i < k; i++) t[m++] = q[i]; }
            if (*f == 'g' && p) { while (m && t[m - 1] == '0') m--; if (m && t[m - 1] == '.') m--; } break; }
        case 'c': t[0] = (char)va_arg(a, int); m = 1; zero = false; break;
        case 's': o = va_arg(a, const char *); if (!o) o = "(null)"; while ((p < 0 || m < p) && o[m]) m++; zero = false; break;
        case '%': t[0] = '%'; m = 1; break;
        default: put(&s, '%'); if (!*f) { f--; } else put(&s, *f); continue;
        }
        int fill = w - m - (sign != 0); if (!left && !zero) while (fill-- > 0) put(&s, ' '); if (sign) put(&s, sign); if (!left && zero) while (fill-- > 0) put(&s, '0'); for (int i = 0; i < m; i++) put(&s, o[i]); if (left) while (fill-- > 0) put(&s, ' ');
    }
    if (n) b[s.at < n ? s.at : n - 1] = 0; return (int)s.at;
}
int snprintf(char *b, size_t n, const char *f, ...) { va_list a; va_start(a, f); int r = vsnprintf(b, n, f, a); va_end(a); return r; }
void __assert_fail(const char *what, const char *file, unsigned line, const char *fn) { (void)file; (void)line; (void)fn; js_log(what, (int)strlen(what)); __builtin_trap(); }

/* ---- what is not here */
int open(const char *p, int f, ...) NO((void)p, (void)f)
int access(const char *p, int m) NO((void)p, (void)m)
int mkdir(const char *p, unsigned m) NO((void)p, (void)m)
int unlink(const char *p) NO((void)p)
int rename(const char *a, const char *b) NO((void)a, (void)b)
int read(int a, void *b, size_t n) NO((void)a, (void)b, (void)n)
int write(int a, const void *b, size_t n) NO((void)a, (void)b, (void)n)
int readlink(const char *a, char *b, size_t n) NO((void)a, (void)b, (void)n)
void *mmap(void *a, size_t n, int p, int f, int d, long o) { (void)a; (void)n; (void)p; (void)f; (void)d; (void)o; err = ENOMEM; return (void *)-1; }
int mprotect(void *a, size_t n, int p) NO((void)a, (void)n, (void)p)
int socket(int a, int b, int c) NO((void)a, (void)b, (void)c)
int fork(void) NO()
long syscall(long n, ...) NO((void)n)
int waitpid(int p, int *s, int o) NO((void)p, (void)s, (void)o)
int pthread_create(pthread_t *t, const pthread_attr_t *a, void *(*f)(void *), void *u) { (void)t; (void)a; (void)f; (void)u; return EAGAIN; }
