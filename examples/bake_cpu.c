// The simplest way to bake an SSBUMP: make some heights, bake them, and save the result to bake_cpu.ppm.
//
// Linux and macOS: cc -O2 bake_cpu.c -o bake_cpu -lm
// Windows:         cl /O2 bake_cpu.c

#define SI_SSBUMP_IMPLEMENTATION
#include "../si_ssbump.h"
#include <stdio.h>

#define SIZE 512

static float heights[SIZE * SIZE];

int
main(void)
{
    // Round bumps, where 0 is low and 1 is high. You would load a height map here instead
    for (int y = 0; y < SIZE; ++y) {
        for (int x = 0; x < SIZE; ++x) {
            heights[y * SIZE + x] = fabsf(sinf(x * 6.2831853f / 256) * sinf(y * 6.2831853f / 256));
        }
    }

    sisb_options options = sisb_default_options();
    options.scale = 4.0f;          // How deep the bumps are. This is the one to play with
    options.edge = sisb_edge_wrap; // Only for textures that tile
    uint32_t *ssbump = sisb_ssbump_from_heights(heights, SIZE, SIZE, &options);
    if (!ssbump) return 1;

    // PPM is a tiny image format that GIMP and many image viewers can open
    FILE *file = fopen("bake_cpu.ppm", "wb");
    if (!file) return 1;
    fprintf(file, "P6 %d %d 255\n", SIZE, SIZE);
    for (int i = 0; i < SIZE * SIZE; ++i) fwrite(&ssbump[i], 1, 3, file); // Red, green and blue, without alpha
    fclose(file);

    free(ssbump);
    return 0;
}
