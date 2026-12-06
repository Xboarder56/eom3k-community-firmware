#ifndef __replay_web_stdio_h
#define __replay_web_stdio_h
// The small part of <stdio.h> the replay host uses, for the WebAssembly build (see ../libc.c).
#include <stdarg.h>
#include <stddef.h>

typedef struct replay_file FILE;
extern FILE* const stdin;
extern FILE* const stdout;
extern FILE* const stderr;
#define EOF (-1)

FILE* fopen(const char* path, const char* mode);
FILE* open_memstream(char** text, size_t* size);
int fclose(FILE* file);
char* fgets(char* line, int size, FILE* file);
int fputc(int c, FILE* file);
int fputs(const char* text, FILE* file);
int puts(const char* text);
size_t fwrite(const void* data, size_t size, size_t count, FILE* file);
int printf(const char* format, ...) __attribute__((format(printf, 1, 2)));
int fprintf(FILE* file, const char* format, ...) __attribute__((format(printf, 2, 3)));
int vfprintf(FILE* file, const char* format, va_list args);
int snprintf(char* out, size_t size, const char* format, ...) __attribute__((format(printf, 3, 4)));
int vsnprintf(char* out, size_t size, const char* format, va_list args);

#endif
