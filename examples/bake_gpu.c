// The same as bake_cpu.c, but baked on the GPU. Saves the result to bake_gpu.ppm.
// Needs OpenGL 4.3, and GLFW (https://www.glfw.org) to get an OpenGL context.
//
// Linux:   cc -O2 bake_gpu.c -o bake_gpu -lglfw -lm
// Windows: cl /O2 bake_gpu.c glfw3dll.lib (with the GLFW include and lib folders added)

#define SI_SSBUMP_GPU_IMPLEMENTATION
#include "../si_ssbump_gpu.h"
#include <GLFW/glfw3.h>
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

    // OpenGL needs a window, but it can stay hidden. Skip this if your program already has one
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    GLFWwindow *window = glfwCreateWindow(64, 64, "bake_gpu", NULL, NULL);
    if (!window) {
        printf("Could not get OpenGL 4.3\n");
        return 1;
    }
    glfwMakeContextCurrent(window);

    const char *error;
    sisb_gpu *gpu = sisb_gpu_create((sisb_gpu_loader)glfwGetProcAddress, &error);
    if (!gpu) {
        printf("%s\n", error);
        return 1;
    }

    sisb_options options = sisb_default_options();
    options.scale = 4.0f;          // How deep the bumps are. This is the one to play with
    options.edge = sisb_edge_wrap; // Only for textures that tile
    uint32_t *ssbump = sisb_gpu_ssbump_from_heights(gpu, heights, SIZE, SIZE, &options);
    if (!ssbump) {
        printf("%s\n", sisb_gpu_error(gpu));
        return 1;
    }

    // PPM is a tiny image format that GIMP and many image viewers can open
    FILE *file = fopen("bake_gpu.ppm", "wb");
    if (!file) return 1;
    fprintf(file, "P6 %d %d 255\n", SIZE, SIZE);
    for (int i = 0; i < SIZE * SIZE; ++i) fwrite(&ssbump[i], 1, 3, file); // Red, green and blue, without alpha
    fclose(file);

    free(ssbump);
    sisb_gpu_destroy(gpu);
    glfwTerminate();
    return 0;
}
