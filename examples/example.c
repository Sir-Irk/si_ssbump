// Bakes an SSBUMP from a generated rock wall and lights it with OpenGL 3.3. The lighting is in ssbump.frag.
// Needs GLFW (https://www.glfw.org). Run it from this directory so that it finds the shaders.
//
// Linux:   cc -O2 example.c -o example -lglfw -lGL -lm
// macOS:   cc -O2 example.c -o example $(pkg-config --cflags --libs glfw3) -framework OpenGL
// Windows: cl /O2 example.c glfw3dll.lib opengl32.lib (with the GLFW include and lib folders added)
//
// Both halves show the same wall and light. The left one is lit like a normal map and the right one with the SSBUMP.
//     Mouse  hold the left button to move the flashlight. It always points across the wall.
//     Scroll moves the flashlight closer to the wall or away from it. Shadows are longest close to the wall.
//     L      switches between the flashlight and baked lightmaps
//     C      switches color on and off

#define SI_SSBUMP_IMPLEMENTATION
#include "../si_ssbump.h"

#include "gl.h"
#include <stdio.h>

#define TEXTURE_SIZE 1024
#define ROCKS 5 // Along each side of the texture

typedef struct
{
    float lightHeight;
    int useLightmaps;
    int showColor;
} settings;

static float
random_unit(int32_t x, int32_t y, uint32_t seed)
{
    uint32_t n = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + seed * 2246822519u;
    n = (n ^ (n >> 13)) * 1274126177u;
    n = (n ^ (n >> 16)) * 2654435761u;
    return (float)((n ^ (n >> 15)) & 0xFFFFu) / 65535.0f;
}

// Smooth noise that repeats after "period" cells
static float
smooth_noise(float x, float y, int32_t period, uint32_t seed)
{
    int32_t ix = (int32_t)floorf(x), iy = (int32_t)floorf(y);
    float fx = x - (float)ix, fy = y - (float)iy;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    int32_t x0 = ix % period, x1 = (ix + 1) % period, y0 = iy % period, y1 = (iy + 1) % period;
    float top = random_unit(x0, y0, seed) * (1.0f - fx) + random_unit(x1, y0, seed) * fx;
    float bottom = random_unit(x0, y1, seed) * (1.0f - fx) + random_unit(x1, y1, seed) * fx;
    return top * (1.0f - fy) + bottom * fy;
}

// Adds up noise at finer and finer sizes, from 0 to 1. "x" and "y" go from 0 to "period" across the texture.
static float
rough_noise(float x, float y, int32_t period, int32_t layers, uint32_t seed)
{
    float sum = 0.0f, total = 0.0f, strength = 1.0f;
    for (int32_t i = 0; i < layers; ++i) {
        sum += strength * smooth_noise(x, y, period, seed + (uint32_t)i);
        total += strength;
        strength *= 0.5f;
        x *= 2.0f;
        y *= 2.0f;
        period *= 2;
    }
    return sum / total;
}

// Makes tiling ground with tall rocks that stand apart, so that there is room to see their shadows. You would load a height map
// and a color map here instead.
static void
make_rocks(float *heights, uint32_t *colors, int32_t size)
{
    for (int32_t py = 0; py < size; ++py) {
        for (int32_t px = 0; px < size; ++px) {
            float u = (float)px / (float)size, v = (float)py / (float)size;
            float x = u * ROCKS + 0.3f * rough_noise(u * 12.0f, v * 12.0f, 12, 4, 1);
            float y = v * ROCKS + 0.3f * rough_noise(u * 12.0f, v * 12.0f, 12, 4, 11);
            int32_t cellX = (int32_t)floorf(x), cellY = (int32_t)floorf(y);

            float rock = 0.0f, shade = 0.0f;
            for (int32_t cy = cellY - 1; cy <= cellY + 1; ++cy) {
                for (int32_t cx = cellX - 1; cx <= cellX + 1; ++cx) {
                    int32_t wx = (cx + ROCKS) % ROCKS, wy = (cy + ROCKS) % ROCKS;
                    float radius = 0.2f + 0.2f * random_unit(wx, wy, 5);
                    float dx = (x - (float)cx - 0.3f - 0.4f * random_unit(wx, wy, 3)) / radius;
                    float dy = (y - (float)cy - 0.3f - 0.4f * random_unit(wx, wy, 4)) / radius;
                    float inside = 1.0f - dx * dx - dy * dy;
                    float height = inside > 0.0f ? sqrtf(inside) * (0.35f + 0.6f * random_unit(wx, wy, 6)) : 0.0f;
                    if (height > rock) {
                        rock = height;
                        shade = 0.3f + 0.7f * random_unit(wx, wy, 7);
                    }
                }
            }

            float rough = rough_noise(u * 24.0f, v * 24.0f, 24, 5, 20);
            size_t i = (size_t)py * size + px;
            heights[i] = rock + 0.02f * rough;

            // No darkness next to the rocks. That is the job of the light.
            float grey = 110.0f + 45.0f * shade + 40.0f * rough;
            uint32_t r = (uint32_t)grey, g = (uint32_t)(grey * (0.9f + 0.05f * shade)), b = (uint32_t)(grey * (0.78f + 0.14f * shade));
            colors[i] = r | g << 8 | b << 16 | 255u << 24;
        }
    }
}

static GLuint
make_texture(const uint32_t *pixels, int32_t size)
{
    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    // Plain RGBA and not sRGB, because an SSBUMP holds amounts of light and not colors
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    exGlGenerateMipmap(GL_TEXTURE_2D); // Unlike a normal map, an SSBUMP can simply be averaged
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    return texture;
}

static int
add_shader(GLuint program, GLenum type, const char *path)
{
    static char text[16384];
    FILE *file = fopen(path, "rb");
    if (!file) {
        fprintf(stderr, "Cannot open %s. Run the example from its own directory.\n", path);
        return 0;
    }
    size_t length = fread(text, 1, sizeof(text) - 1, file);
    fclose(file);
    text[length] = 0;

    GLuint shader = exGlCreateShader(type);
    const char *source = text;
    exGlShaderSource(shader, 1, &source, NULL);
    exGlCompileShader(shader);
    GLint ok = 0;
    exGlGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        exGlGetShaderInfoLog(shader, sizeof(log), NULL, log);
        fprintf(stderr, "%s:\n%s\n", path, log);
        return 0;
    }
    exGlAttachShader(program, shader);
    return 1;
}

static GLuint
make_program(void)
{
    GLuint program = exGlCreateProgram();
    if (!add_shader(program, GL_VERTEX_SHADER, "ssbump.vert") || !add_shader(program, GL_FRAGMENT_SHADER, "ssbump.frag")) {
        return 0;
    }
    exGlLinkProgram(program);
    GLint ok = 0;
    exGlGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        exGlGetProgramInfoLog(program, sizeof(log), NULL, log);
        fprintf(stderr, "%s\n", log);
        return 0;
    }
    return program;
}

static void
on_key(GLFWwindow *window, int key, int scancode, int action, int mods)
{
    settings *s = (settings *)glfwGetWindowUserPointer(window);
    (void)scancode;
    (void)mods;
    if (action != GLFW_PRESS) {
        return;
    }
    if (key == GLFW_KEY_L) s->useLightmaps = !s->useLightmaps;
    if (key == GLFW_KEY_C) s->showColor = !s->showColor;
    if (key == GLFW_KEY_ESCAPE) glfwSetWindowShouldClose(window, 1);
}

static void
on_scroll(GLFWwindow *window, double x, double y)
{
    settings *s = (settings *)glfwGetWindowUserPointer(window);
    (void)x;
    s->lightHeight = sisb__min(sisb__max(s->lightHeight + (float)y * 0.02f, 0.06f), 1.5f);
}

// Bakes both textures. Returns 0 if out of memory.
static int
make_textures(GLuint *textures)
{
    size_t count = (size_t)TEXTURE_SIZE * TEXTURE_SIZE;
    float *heights = (float *)malloc(count * sizeof(float));
    uint32_t *colors = (uint32_t *)malloc(count * sizeof(uint32_t));
    uint32_t *ssbump = NULL, *plain = NULL;

    if (heights && colors) {
        make_rocks(heights, colors, TEXTURE_SIZE);

        sisb_options options = sisb_default_options();
        options.scale = 30.0f;         // 240 pixels deep
        options.directions = 32;       // Tall rocks need finer settings than the defaults
        options.samples = 48;
        options.maxDistance = 384;
        options.edge = sisb_edge_wrap; // The texture tiles
        options.occlusionInAlpha = 1;
        ssbump = sisb_ssbump_from_heights(heights, TEXTURE_SIZE, TEXTURE_SIZE, &options);

        // The same light without shadows, to compare with. A game would not need this one.
        options.shadow = 0.0f;
        options.occlusionInAlpha = 0;
        plain = sisb_ssbump_from_heights(heights, TEXTURE_SIZE, TEXTURE_SIZE, &options);
    }

    int ok = ssbump && plain;
    if (ok) {
        textures[0] = make_texture(colors, TEXTURE_SIZE);
        textures[1] = make_texture(ssbump, TEXTURE_SIZE);
        textures[2] = make_texture(plain, TEXTURE_SIZE);
    }
    free(heights);
    free(colors);
    free(ssbump);
    free(plain);
    return ok;
}

static int
run(GLFWwindow *window)
{
    settings s = {0.16f, 0, 1};
    glfwSetWindowUserPointer(window, &s);
    glfwSetKeyCallback(window, on_key);
    glfwSetScrollCallback(window, on_scroll);
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    GLuint textures[3];
    if (!load_gl() || !make_textures(textures)) {
        return 0;
    }
    GLuint program = make_program();
    if (!program) {
        return 0;
    }

    static const char *const names[3] = {"colorMap", "ssbumpMap", "plainMap"};
    exGlUseProgram(program);
    for (int i = 0; i < 3; ++i) {
        exGlActiveTexture(GL_TEXTURE0 + (GLenum)i);
        glBindTexture(GL_TEXTURE_2D, textures[i]);
        exGlUniform1i(exGlGetUniformLocation(program, names[i]), i);
    }

    GLuint vertexArray; // Empty, but OpenGL 3.3 wants one
    exGlGenVertexArrays(1, &vertexArray);
    exGlBindVertexArray(vertexArray);

    while (!glfwWindowShouldClose(window)) {
        int width, height, windowWidth, windowHeight;
        glfwGetFramebufferSize(window, &width, &height);
        glfwGetWindowSize(window, &windowWidth, &windowHeight);
        if (height < 1 || windowHeight < 1) { // Minimized
            glfwWaitEvents();
            continue;
        }

        // Positions on the wall go from -1 at the top to 1 at the bottom. In x, 0 is the middle of each half.
        double mouseX, mouseY;
        glfwGetCursorPos(window, &mouseX, &mouseY);
        double halfWidth = windowWidth * 0.5;
        double halfCenter = mouseX < halfWidth ? halfWidth * 0.5 : halfWidth * 1.5;
        float wallX = (float)((mouseX - halfCenter) * 2.0) / (float)windowHeight;
        float wallY = (float)(mouseY * 2.0 - windowHeight) / (float)windowHeight;
        float lightX = (float)cos(glfwGetTime() * 0.5);
        float lightY = (float)sin(glfwGetTime() * 0.5);
        if (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS) {
            lightX = wallX;
            lightY = wallY;
        }

        glViewport(0, 0, width, height);
        exGlUniform1f(exGlGetUniformLocation(program, "aspect"), (float)width / (float)height);
        exGlUniform3f(exGlGetUniformLocation(program, "flashlight"), lightX, lightY, s.lightHeight);
        exGlUniform1i(exGlGetUniformLocation(program, "useLightmaps"), s.useLightmaps);
        exGlUniform1i(exGlGetUniformLocation(program, "showColor"), s.showColor);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glfwSwapBuffers(window);
        glfwPollEvents();
    }
    return 1;
}

int
main(void)
{
    if (!glfwInit()) {
        fprintf(stderr, "Cannot start GLFW\n");
        return 1;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, 1);
    GLFWwindow *window = glfwCreateWindow(1200, 675, "SSBUMP: normal map lighting on the left, SSBUMP on the right", NULL, NULL);
    if (!window) {
        fprintf(stderr, "Cannot open a window with OpenGL 3.3\n");
        glfwTerminate();
        return 1;
    }
    int ok = run(window);
    glfwTerminate();
    return ok ? 0 : 1;
}
