/*
 * The C library of the WebAssembly build: the few functions the replay host calls, and nothing
 * else. There is no operating system under it. "Files" are pieces of memory:
 *
 *   stdin            the recording rows the page hands over (replay_web_input)
 *   stdout, stderr   text the page reads back when main() has returned
 *   fopen()          a file the page handed over by name, or a new one it can read back
 *
 * Memory comes from the end of the module's memory and is never given back: the page restores
 * the module to its first state before every run (see ../src/core.js), which frees everything.
 */
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

int errno;

// ---- memory ----

void* memcpy(void* dst, const void* src, size_t n) {
    return __builtin_memcpy(dst, src, n); // the bulk-memory instruction
}
void* memmove(void* dst, const void* src, size_t n) {
    return __builtin_memmove(dst, src, n);
}
void* memset(void* dst, int c, size_t n) {
    return __builtin_memset(dst, c, n);
}
void bzero(void* dst, size_t n) {
    __builtin_memset(dst, 0, n);
}
int memcmp(const void* a, const void* b, size_t n) {
    const unsigned char* x = a;
    const unsigned char* y = b;
    for (size_t i = 0; i < n; i++) {
        if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    }
    return 0;
}

#define PAGE 65536u
extern unsigned char __heap_base; // set by the linker: the first byte after the data and stack
static uintptr_t heap_next;

// Every block has its size in the 8 bytes before it, for realloc.
void* malloc(size_t size) {
    if (!heap_next) heap_next = ((uintptr_t)&__heap_base + 15u) & ~(uintptr_t)15u;
    if (size > 0x7fffff00u) return NULL;
    size_t need = (size + 8u + 15u) & ~(size_t)15u;
    uintptr_t end = heap_next + need;
    if (end < heap_next) return NULL;
    size_t have = __builtin_wasm_memory_size(0) * (size_t)PAGE;
    if (end > have) {
        size_t pages = (end - have + PAGE - 1u) / PAGE;
        // Ask for more than is needed, so that a growing buffer does not grow the memory each time.
        if (pages < 64u) pages = 64u;
        if (__builtin_wasm_memory_grow(0, pages) == (size_t)-1) {
            pages = (end - have + PAGE - 1u) / PAGE;
            if (__builtin_wasm_memory_grow(0, pages) == (size_t)-1) return NULL;
        }
    }
    size_t* head = (size_t*)heap_next;
    head[0] = size;
    heap_next = end;
    return (void*)((uintptr_t)head + 8u);
}
void free(void* memory) {}
void* calloc(size_t count, size_t size) {
    if (size && count > 0x7fffff00u / size) return NULL;
    void* out = malloc(count * size);
    // Memory the page restored is not all zero.
    if (out) memset(out, 0, count * size);
    return out;
}
void* realloc(void* old, size_t size) {
    if (!old) return malloc(size);
    size_t had = ((size_t*)old)[-2];
    if (size <= had) return old;
    void* out = malloc(size);
    if (out) memcpy(out, old, had);
    return out;
}

// ---- strings ----

size_t strlen(const char* s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}
int strcmp(const char* a, const char* b) {
    while (*a && *a == *b) a++, b++;
    return (unsigned char)*a - (unsigned char)*b;
}
int strncmp(const char* a, const char* b, size_t n) {
    for (; n; n--, a++, b++) {
        if (*a != *b || !*a) return (unsigned char)*a - (unsigned char)*b;
    }
    return 0;
}
static int lower(int c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}
int strcasecmp(const char* a, const char* b) {
    while (*a && lower((unsigned char)*a) == lower((unsigned char)*b)) a++, b++;
    return lower((unsigned char)*a) - lower((unsigned char)*b);
}
char* strchr(const char* s, int c) {
    for (;; s++) {
        if (*s == (char)c) return (char*)s;
        if (!*s) return NULL;
    }
}
char* strrchr(const char* s, int c) {
    const char* found = NULL;
    for (;; s++) {
        if (*s == (char)c) found = s;
        if (!*s) return (char*)found;
    }
}
size_t strcspn(const char* s, const char* reject) {
    size_t n = 0;
    while (s[n] && !strchr(reject, s[n])) n++;
    return n;
}
char* strtok(char* s, const char* separators) {
    static char* rest;
    if (!s) s = rest;
    if (!s) return NULL;
    while (*s && strchr(separators, *s)) s++;
    if (!*s) {
        rest = NULL;
        return NULL;
    }
    char* token = s;
    while (*s && !strchr(separators, *s)) s++;
    rest = *s ? s + 1 : NULL;
    *s = '\0';
    return token;
}

// ---- numbers from text ----

static int digit_of(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'z') return c - 'a' + 10;
    if (c >= 'A' && c <= 'Z') return c - 'A' + 10;
    return 99;
}
static int is_space(int c) {
    return c == ' ' || (c >= '\t' && c <= '\r');
}

// The digits of strtol and strtoul: the value up to `limit` (ERANGE beyond it), and the sign.
static unsigned long parse_unsigned(const char* text, char** end, int base, unsigned long limit,
                                    int* negative, int* overflow) {
    const char* s = text;
    while (is_space((unsigned char)*s)) s++;
    *negative = 0;
    *overflow = 0;
    if (*s == '+' || *s == '-') *negative = *s++ == '-';
    if ((base == 0 || base == 16) && s[0] == '0' && (s[1] == 'x' || s[1] == 'X') &&
        digit_of((unsigned char)s[2]) < 16) {
        s += 2;
        base = 16;
    } else if (base == 0) {
        base = s[0] == '0' ? 8 : 10;
    }
    unsigned long value = 0;
    const char* first = s;
    for (; digit_of((unsigned char)*s) < base; s++) {
        unsigned long d = (unsigned long)digit_of((unsigned char)*s);
        if (value > (limit - d) / (unsigned long)base) *overflow = 1;
        if (!*overflow) value = value * (unsigned long)base + d;
    }
    if (end) *end = (char*)(s == first ? text : s);
    return value;
}
long strtol(const char* text, char** end, int base) {
    int negative, overflow;
    unsigned long value = parse_unsigned(text, end, base, ULONG_MAX, &negative, &overflow);
    unsigned long most = negative ? (unsigned long)LONG_MAX + 1u : (unsigned long)LONG_MAX;
    if (overflow || value > most) {
        errno = ERANGE;
        return negative ? LONG_MIN : LONG_MAX;
    }
    return negative ? (long)(0u - value) : (long)value;
}
unsigned long strtoul(const char* text, char** end, int base) {
    int negative, overflow;
    unsigned long value = parse_unsigned(text, end, base, ULONG_MAX, &negative, &overflow);
    if (overflow) {
        errno = ERANGE;
        return ULONG_MAX;
    }
    return negative ? 0u - value : value;
}
long atol(const char* text) {
    return strtol(text, NULL, 10);
}
int atoi(const char* text) {
    return (int)strtol(text, NULL, 10);
}
// Plain decimals ("600000", "3223.5", "1e3"): all the replay is ever given.
double atof(const char* text) {
    const char* s = text;
    while (is_space((unsigned char)*s)) s++;
    int negative = 0;
    if (*s == '+' || *s == '-') negative = *s++ == '-';
    double digits = 0, scale = 1;
    for (; *s >= '0' && *s <= '9'; s++) digits = digits * 10 + (*s - '0');
    if (*s == '.') {
        for (s++; *s >= '0' && *s <= '9'; s++) {
            digits = digits * 10 + (*s - '0');
            scale *= 10;
        }
    }
    double value = digits / scale;
    if (*s == 'e' || *s == 'E') {
        int exp_negative = 0, exponent = 0;
        s++;
        if (*s == '+' || *s == '-') exp_negative = *s++ == '-';
        for (; *s >= '0' && *s <= '9' && exponent < 400; s++) exponent = exponent * 10 + (*s - '0');
        for (; exponent > 0; exponent--) value = exp_negative ? value / 10 : value * 10;
    }
    return negative ? -value : value;
}

// ---- files ----

struct replay_file {
    char* data;
    size_t size, room, at; // bytes held, bytes allocated, read position
    int writable, in_use;
    char** text_out; // open_memstream: where the text and its size are reported
    size_t* size_out;
    char name[48];
};

#define FILES 8
static struct replay_file file_in, file_out, file_err, files[FILES];
FILE* const stdin = &file_in;
FILE* const stdout = &file_out;
FILE* const stderr = &file_err;

static int put(FILE* file, const char* data, size_t n) {
    if (!file->writable && file != stdout && file != stderr) return -1;
    if (file->size + n + 1 > file->room) {
        size_t room = file->room ? file->room * 2 : 4096;
        while (room < file->size + n + 1) room *= 2;
        char* grown = realloc(file->data, room);
        if (!grown) return -1;
        file->data = grown;
        file->room = room;
    }
    memcpy(file->data + file->size, data, n);
    file->size += n;
    file->data[file->size] = '\0';
    return 0;
}

static FILE* find_file(const char* name) {
    for (int i = 0; i < FILES; i++) {
        if (files[i].in_use && !strcmp(files[i].name, name)) return &files[i];
    }
    return NULL;
}
static FILE* new_file(const char* name) {
    if (strlen(name) >= sizeof(files[0].name)) return NULL;
    for (int i = 0; i < FILES; i++) {
        if (files[i].in_use) continue;
        memset(&files[i], 0, sizeof(files[i]));
        files[i].in_use = 1;
        memcpy(files[i].name, name, strlen(name) + 1);
        return &files[i];
    }
    return NULL;
}

FILE* fopen(const char* path, const char* mode) {
    FILE* file = find_file(path);
    if (mode[0] == 'r') {
        if (file) file->at = 0;
        return file;
    }
    if (!file) file = new_file(path);
    if (!file) return NULL;
    file->size = 0;
    file->writable = 1;
    return file;
}
FILE* open_memstream(char** text, size_t* size) {
    static char empty[1];
    FILE* file = new_file("");
    if (!file) return NULL;
    file->writable = 1;
    file->text_out = text;
    file->size_out = size;
    *text = empty;
    *size = 0;
    return file;
}
int fclose(FILE* file) {
    if (file->text_out) {
        if (file->data) *file->text_out = file->data;
        *file->size_out = file->size;
        file->in_use = 0; // the text now belongs to the caller
    }
    file->writable = 0;
    return 0;
}
char* fgets(char* line, int size, FILE* file) {
    if (size <= 0 || file->at >= file->size) return NULL;
    int n = 0;
    while (n < size - 1 && file->at < file->size) {
        char c = file->data[file->at++];
        line[n++] = c;
        if (c == '\n') break;
    }
    line[n] = '\0';
    return line;
}
int fputc(int c, FILE* file) {
    char byte = (char)c;
    return put(file, &byte, 1) ? EOF : (unsigned char)byte;
}
int fputs(const char* text, FILE* file) {
    return put(file, text, strlen(text)) ? EOF : 0;
}
int puts(const char* text) {
    return fputs(text, stdout) == EOF || fputc('\n', stdout) == EOF ? EOF : 0;
}
size_t fwrite(const void* data, size_t size, size_t count, FILE* file) {
    return put(file, data, size * count) ? 0 : count;
}

// ---- printf: %d %i %u %x %X %o %c %s %p %%, with flags, width, precision, h/l/ll/z/j/t ----

typedef struct {
    FILE* file;  // to a file,
    char* out;   // or into a buffer of `room` bytes
    size_t room, count;
    int failed;
} sink_t;

static void emit(sink_t* sink, const char* data, size_t n) {
    if (sink->file) {
        if (put(sink->file, data, n)) sink->failed = 1;
    } else {
        for (size_t i = 0; i < n; i++) {
            if (sink->count + i + 1 < sink->room) sink->out[sink->count + i] = data[i];
        }
    }
    sink->count += n;
}
static void pad(sink_t* sink, char c, int n) {
    for (; n > 0; n--) emit(sink, &c, 1);
}

static void format(sink_t* sink, const char* f, va_list args) {
    for (; *f; f++) {
        if (*f != '%') {
            const char* run = f;
            while (f[1] && f[1] != '%') f++;
            emit(sink, run, (size_t)(f - run) + 1);
            continue;
        }
        f++;
        int left = 0, zero = 0, plus = 0, space = 0, alt = 0;
        for (;; f++) {
            if (*f == '-') left = 1;
            else if (*f == '0') zero = 1;
            else if (*f == '+') plus = 1;
            else if (*f == ' ') space = 1;
            else if (*f == '#') alt = 1;
            else break;
        }
        int width = 0, precision = -1;
        if (*f == '*') {
            width = va_arg(args, int);
            if (width < 0) left = 1, width = -width;
            f++;
        } else {
            for (; *f >= '0' && *f <= '9'; f++) width = width * 10 + (*f - '0');
        }
        if (*f == '.') {
            f++;
            precision = 0;
            if (*f == '*') {
                precision = va_arg(args, int);
                f++;
            } else {
                for (; *f >= '0' && *f <= '9'; f++) precision = precision * 10 + (*f - '0');
            }
        }
        int size = 0; // -2 hh, -1 h, 0 int, 1 long (and size_t, ptrdiff_t: 32 bits here), 2 long long
        for (;; f++) {
            if (*f == 'h') size--;
            else if (*f == 'l') size++;
            else if (*f == 'j') size = 2;
            else if (*f == 'z' || *f == 't') size = 1;
            else break;
        }
        char digits[24];
        const char* body = digits;
        size_t length = 0;
        char sign = 0;
        const char* prefix = "";
        switch (*f) {
        case '%': emit(sink, "%", 1); continue;
        case 'c':
            digits[0] = (char)va_arg(args, int);
            length = 1;
            break;
        case 's':
            body = va_arg(args, const char*);
            if (!body) body = "(null)";
            while (body[length] && (precision < 0 || length < (size_t)precision)) length++;
            precision = -1;
            break;
        case 'd':
        case 'i':
        case 'u':
        case 'x':
        case 'X':
        case 'o':
        case 'p': {
            unsigned long long value;
            unsigned base = *f == 'o' ? 8 : (*f == 'x' || *f == 'X' || *f == 'p') ? 16 : 10;
            if (*f == 'p') {
                value = (uintptr_t)va_arg(args, void*);
                prefix = "0x";
            } else if (*f == 'd' || *f == 'i') {
                long long v = size >= 2 ? va_arg(args, long long)
                            : size == 1 ? va_arg(args, long) : va_arg(args, int);
                if (size == -1) v = (short)v;
                if (size <= -2) v = (signed char)v;
                if (v < 0) sign = '-';
                else if (plus) sign = '+';
                else if (space) sign = ' ';
                value = v < 0 ? 0ull - (unsigned long long)v : (unsigned long long)v;
            } else {
                value = size >= 2 ? va_arg(args, unsigned long long)
                      : size == 1 ? va_arg(args, unsigned long) : va_arg(args, unsigned);
                if (size == -1) value = (unsigned short)value;
                if (size <= -2) value = (unsigned char)value;
                if (alt && value && base == 16) prefix = *f == 'X' ? "0X" : "0x";
            }
            const char* set = *f == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
            char* at = digits + sizeof(digits);
            while (value) {
                *--at = set[value % base];
                value /= base;
            }
            if (at == digits + sizeof(digits) && precision != 0) *--at = '0';
            body = at;
            length = (size_t)(digits + sizeof(digits) - at);
            if (precision >= 0) zero = 0;
            break;
        }
        default: // not a conversion this library knows: shown as it is
            emit(sink, "%", 1);
            if (*f) emit(sink, f, 1);
            else f--;
            continue;
        }
        int zeros = precision > (int)length ? precision - (int)length : 0;
        int used = (int)length + zeros + (sign ? 1 : 0) + (int)strlen(prefix);
        int fill = width > used ? width - used : 0;
        if (!left && !zero) pad(sink, ' ', fill);
        if (sign) emit(sink, &sign, 1);
        emit(sink, prefix, strlen(prefix));
        if (!left && zero) pad(sink, '0', fill);
        pad(sink, '0', zeros);
        emit(sink, body, length);
        if (left) pad(sink, ' ', fill);
    }
}

int vfprintf(FILE* file, const char* f, va_list args) {
    sink_t sink = { .file = file };
    format(&sink, f, args);
    return sink.failed ? -1 : (int)sink.count;
}
int fprintf(FILE* file, const char* f, ...) {
    va_list args;
    va_start(args, f);
    int n = vfprintf(file, f, args);
    va_end(args);
    return n;
}
int printf(const char* f, ...) {
    va_list args;
    va_start(args, f);
    int n = vfprintf(stdout, f, args);
    va_end(args);
    return n;
}
int vsnprintf(char* out, size_t size, const char* f, va_list args) {
    sink_t sink = { .out = out, .room = size };
    format(&sink, f, args);
    if (size) out[sink.count < size ? sink.count : size - 1] = '\0';
    return (int)sink.count;
}
int snprintf(char* out, size_t size, const char* f, ...) {
    va_list args;
    va_start(args, f);
    int n = vsnprintf(out, size, f, args);
    va_end(args);
    return n;
}

// ---- leaving, and what the page calls ----

// The page's function: it throws, which ends the run where it stands.
__attribute__((import_module("env"), import_name("exit"))) _Noreturn void replay_web_exit(int code);

_Noreturn void exit(int code) {
    replay_web_exit(code);
}
_Noreturn void abort(void) {
    replay_web_exit(134);
}

int main(int argc, char** argv);

/** Room for `size` bytes that the page then fills: the recording (name "") or a named file. */
__attribute__((export_name("replay_web_input"))) char* replay_web_input(const char* name, size_t size) {
    FILE* file = name && name[0] ? new_file(name) : stdin;
    if (!file) return NULL;
    file->data = malloc(size + 1);
    if (!file->data) return NULL;
    file->data[size] = '\0';
    file->size = file->room = size;
    file->at = 0;
    return file->data;
}

/** Memory for the page to write the command line into. */
__attribute__((export_name("replay_web_alloc"))) void* replay_web_alloc(size_t size) {
    return malloc(size);
}

/** Run the host program. `args` is the command line, one argument per line. */
__attribute__((export_name("replay_web_main"))) int replay_web_main(char* args) {
    static char* argv[260];
    int argc = 0;
    argv[argc++] = "replay-host";
    while (*args && argc < 259) {
        argv[argc++] = args;
        while (*args && *args != '\n') args++;
        if (*args) *args++ = '\0';
    }
    argv[argc] = NULL;
    return main(argc, argv);
}

/** What the run wrote: which 1 = stdout, 2 = stderr, or a file by name (which 0). */
__attribute__((export_name("replay_web_output"))) const char* replay_web_output(int which, const char* name) {
    FILE* file = which == 1 ? stdout : which == 2 ? stderr : find_file(name);
    return file && file->data ? file->data : "";
}
__attribute__((export_name("replay_web_output_size"))) size_t replay_web_output_size(int which, const char* name) {
    FILE* file = which == 1 ? stdout : which == 2 ? stderr : find_file(name);
    return file ? file->size : 0;
}
