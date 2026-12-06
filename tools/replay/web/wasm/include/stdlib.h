#ifndef __replay_web_stdlib_h
#define __replay_web_stdlib_h
#include <stddef.h>

void* malloc(size_t size);
void* calloc(size_t count, size_t size);
void* realloc(void* old, size_t size);
void free(void* memory);
int atoi(const char* text);
long atol(const char* text);
double atof(const char* text);
long strtol(const char* text, char** end, int base);
unsigned long strtoul(const char* text, char** end, int base);
_Noreturn void exit(int code);
_Noreturn void abort(void);

#endif
