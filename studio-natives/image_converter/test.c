// Checks rgb888_to_argb (NEON and scalar tail) against the formula of Studio's unpackRgb888Slow.
// Built and run by ../build.sh on the build host (ARM64 or x64 Linux).
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void rgb888_to_argb(const uint8_t *src, uint32_t *dst, size_t n);

int main(void) {
    enum { MAX = 4096 + 37 };
    static uint8_t buf[3 * MAX + 16];
    static uint32_t got[MAX + 8];
    srand(12345);
    for (size_t i = 0; i < sizeof buf; i++) buf[i] = (uint8_t)rand();
    size_t sizes[] = {4096, 4096 + 37, 1920, 2340};
    int checked = 0;
    for (size_t off = 0; off < 8; off++) {                       // unaligned sources
        for (size_t n = 0; n <= 100 + 4; n++) {                  // every tail length
            size_t count = n <= 100 ? n : sizes[n - 101];
            const uint8_t *src = buf + off;
            memset(got, 0xAB, sizeof got);
            rgb888_to_argb(src, got, count);
            for (size_t i = 0; i < count; i++) {
                uint32_t r = src[3 * i] & 255, g = src[3 * i + 1] & 255, b = src[3 * i + 2] & 255;
                uint32_t want = 0xFF000000u | r << 16 | g << 8 | b;   // unpackRgb888Slow
                if (got[i] != want) {
                    printf("FAIL off=%zu n=%zu i=%zu got=%08x want=%08x\n", off, count, i, got[i], want);
                    return 1;
                }
            }
            if (got[count] != 0xABABABABu) { printf("FAIL: wrote past the end (off=%zu n=%zu)\n", off, count); return 1; }
            checked++;
        }
    }
    printf("image_converter: %d cases match unpackRgb888Slow\n", checked);
    return 0;
}
