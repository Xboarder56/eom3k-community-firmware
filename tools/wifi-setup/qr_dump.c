// Prints the code util/qr_small.c makes for argv[1]: the mask, then one line of 0 and 1 a row.
// Built and read by qr_check.py.
#include "util/qr_small.h"
#include <stdio.h>
#include <string.h>

int main(int argc, char** argv) {
    qr_small_t q;
    if (argc < 2 || !qr_small_encode(argv[1], strlen(argv[1]), &q)) {
        puts("none");
        return 0;
    }
    printf("%d\n", q.mask);
    for (int y = 0; y < q.size; y++) {
        for (int x = 0; x < q.size; x++)
            putchar(qr_small_dark(&q, x, y) ? '1' : '0');
        putchar('\n');
    }
    return 0;
}
