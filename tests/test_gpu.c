// Tests si_ssbump_gpu.h against si_ssbump.h, as C or as C++. Returns 0 if everything passes.
//
//     cl /TC tests\test_gpu.c /link user32.lib gdi32.lib opengl32.lib          (or /TP for C++)
//     cc tests/test_gpu.c -lEGL -lm
//
// Without an OpenGL 4.3 context this only checks that it fails cleanly. Pass "need-gpu" to make that a failure.
// LIBGL_ALWAYS_SOFTWARE=1 runs it without a GPU on Linux with Mesa.
#include <stdio.h>
#include <stdlib.h>

// Counts allocations, and fails the one that "allocsUntilFailure" counts down to.
static int allocsMade = 0;
static int allocsLive = 0;
static int allocsUntilFailure = -1;

static void *
test_malloc(size_t size)
{
    if (allocsUntilFailure >= 0 && allocsUntilFailure-- == 0) return NULL;
    ++allocsMade;
    ++allocsLive;
    return malloc(size);
}

static void
test_free(void *ptr)
{
    if (ptr) --allocsLive;
    free(ptr);
}

#ifdef _WIN32
#include <windows.h> // Before the header, because its macros could get in the way
#endif

#define SISB_MALLOC(size) test_malloc(size)
#define SISB_FREE(ptr) test_free(ptr)
#define SI_SSBUMP_GPU_IMPLEMENTATION
#include "../si_ssbump_gpu.h"

// Whether the CPU version rounds after every multiply and add, like the shaders do. It does not when the compiler turns a
// multiply and an add into one step, which rounds once, or works with more digits than a float has.
static int
rounds_every_step(void)
{
    volatile float one = 1.0f, small = 1.0f / 4096.0f;
    float a = one + small;
    float sum = a * a + (-one - 2.0f * small); // The last digit of a * a is lost before the add, or not
    return sum == 0.0f;
}

// Makes a context without showing a window, and returns 0 if that fails
#ifdef _WIN32
static int
make_context(void)
{
    HWND window = CreateWindowA("STATIC", "test", WS_OVERLAPPEDWINDOW, 0, 0, 16, 16, NULL, NULL, NULL, NULL);
    HDC dc = GetDC(window);
    PIXELFORMATDESCRIPTOR format;
    memset(&format, 0, sizeof(format));
    format.nSize = sizeof(format);
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.cColorBits = 32;
    if (!SetPixelFormat(dc, ChoosePixelFormat(dc, &format), &format)) return 0;
    HGLRC context = wglCreateContext(dc);
    return context && wglMakeCurrent(dc, context);
}

static void *
load_gl(const char *name)
{
    void *result = NULL;
    PROC address = wglGetProcAddress(name);
    if (!address) address = (PROC)GetProcAddress(GetModuleHandleA("opengl32.dll"), name);
    memcpy(&result, &address, sizeof(result));
    return result;
}
#else
#include <EGL/egl.h>
#include <EGL/eglext.h>
static int
make_context(void)
{
    EGLDisplay display = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    if (!eglInitialize(display, NULL, NULL)) return 0;
    eglBindAPI(EGL_OPENGL_API);
    static const EGLint attributes[] = {EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 3, EGL_NONE};
    EGLContext context = eglCreateContext(display, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, attributes);
    return context && eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context);
}

static void *
load_gl(const char *name)
{
    void *result = NULL;
    __eglMustCastToProperFunctionPointerType address = eglGetProcAddress(name);
    memcpy(&result, &address, sizeof(result));
    return result;
}
#endif

static int failures = 0;
static sisb_gpu *gpu;

static void
expect(int ok, const char *what)
{
    if (!ok) {
        ++failures;
        printf("  FAIL %s\n", what);
    }
}

static uint32_t randomState = 1;

static float
random_float(float lo, float hi)
{
    randomState = randomState * 1664525u + 1013904223u;
    return lo + (hi - lo) * (float)(randomState >> 8) / 16777216.0f;
}

static int32_t
random_int(int32_t lo, int32_t hi)
{
    return lo + (int32_t)(random_float(0.0f, 0.99999f) * (float)(hi - lo + 1));
}

static void *
new_pixels(int32_t w, int32_t h)
{
    void *p = calloc((size_t)w * h, 4); // Both uint32_t and float are 4 bytes
    if (!p) exit(2);
    return p;
}

// Noise, spikes, smooth hills, steps or flat
static float *
make_heights(int32_t w, int32_t h, int32_t kind)
{
    float *p = (float *)new_pixels(w, h);
    for (int32_t y = 0; y < h; ++y) {
        for (int32_t x = 0; x < w; ++x) {
            float v = 0.5f;
            if (kind == 0) v = random_float(0.0f, 1.0f);
            if (kind == 1) v = random_float(0.0f, 1.0f) > 0.97f ? 1.0f : 0.0f;
            if (kind == 2) v = 0.5f + 0.5f * sinf((float)x * 0.1f) * cosf((float)y * 0.13f);
            if (kind == 3) v = (float)((x / 7 + y / 5) % 4) / 3.0f;
            p[(size_t)y * w + x] = v;
        }
    }
    return p;
}

typedef void(SISB__GL_API *tex_image_2d)(uint32_t, int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, const void *);

static uint32_t
new_texture(int32_t format, int32_t w, int32_t h)
{
    tex_image_2d texImage2D;
    void *address = load_gl("glTexImage2D");
    memcpy(&texImage2D, &address, sizeof(address));
    uint32_t texture = 0;
    gpu->gl_GenTextures(1, &texture);
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, texture);
    // Keeps the default filter, which needs mipmaps that are not there
    texImage2D(SISB__GL_TEXTURE_2D, 0, format, w, h, 0, SISB__GL_RGBA, SISB__GL_UNSIGNED_INT_8_8_8_8_REV, NULL);
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, 0);
    return texture;
}

static uint32_t
new_height_texture(const float *heights, int32_t w, int32_t h)
{
    uint32_t texture = new_texture(SISB__GL_R32F, w, h);
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, texture);
    gpu->gl_TexSubImage2D(SISB__GL_TEXTURE_2D, 0, 0, 0, w, h, SISB__GL_RED, SISB__GL_FLOAT, heights);
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, 0);
    return texture;
}

static void
read_texture(uint32_t texture, uint32_t format, uint32_t type, void *out)
{
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, texture);
    gpu->gl_GetTexImage(SISB__GL_TEXTURE_2D, 0, format, type, out);
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, 0);
}

static int32_t worst = 0;         // The largest difference between maps that have to be the same within 2
static size_t valuesApart = 0;    // How many values were further apart than that, where a few may be
static size_t valuesCompared = 0; // Out of this many
static int roundsEveryStep = 0;

// Expects a map from the GPU to be the same as the one from the CPU. With the sampled search that is always within 2 out of
// 255. So is the sweep, as long as both versions work with the same numbers. But where a pixel sees two tops at the same slope,
// the last digit of a height decides which of them it measures its light from, and the two answers can be far apart. So after
// "otherHeights", which are heights that the GPU blurred or read from 8 bits and that differ from the CPU's in the last digit,
// a few values of a sweep can be anything. The same goes for every sweep if the CPU version does not round at every step.
static void
expect_same(const char *what,
            const uint32_t *cpuOut,
            const uint32_t *gpuOut,
            int32_t w,
            int32_t h,
            const sisb_options *options,
            int otherHeights)
{
    if (!cpuOut || !gpuOut) {
        ++failures;
        printf("  FAIL %s: %s\n", what, cpuOut ? sisb_gpu_error(gpu) : "CPU");
        return;
    }
    size_t count = (size_t)w * h;
    size_t apart = 0;
    int32_t largest = 0;
    for (size_t i = 0; i < count; ++i) {
        for (int32_t shift = 0; shift < 32; shift += 8) {
            int32_t d = abs((int32_t)((cpuOut[i] >> shift) & 0xFFu) - (int32_t)((gpuOut[i] >> shift) & 0xFFu));
            largest = sisb__max(largest, d);
            apart += d > 2;
        }
    }
    int sweeps = !options || options->search == sisb_search_sweep;
    size_t allowed = 0;
    if (sweeps && (otherHeights || !roundsEveryStep)) {
        allowed = 16 + count * 4 / 500;
        valuesApart += apart;
        valuesCompared += count * 4;
    } else {
        worst = sisb__max(worst, largest);
    }
    if (apart > allowed) {
        ++failures;
        printf("  FAIL %s, %dx%d differs by %d, in %d values by more than 2\n", what, (int)w, (int)h, (int)largest, (int)apart);
    }
}

static void
compare(const char *what, const float *heights, int32_t w, int32_t h, const sisb_options *options)
{
    int blurs = options && options->blurRadius >= 1.0f;
    uint32_t *cpuOut = sisb_ssbump_from_heights(heights, w, h, options);
    uint32_t *gpuOut = sisb_gpu_ssbump_from_heights(gpu, heights, w, h, options);
    expect_same(what, cpuOut, gpuOut, w, h, options, blurs);

    // A sweep after a blur can still be compared closely: the CPU version gets the heights that the GPU blurred
    if (blurs && options->search == sisb_search_sweep && gpuOut) {
        float *blurred = (float *)new_pixels(w, h);
        uint32_t in = new_height_texture(heights, w, h);
        uint32_t out = new_height_texture(heights, w, h);
        expect(sisb_gpu_blur_height_map_texture(gpu, in, out, options->blurRadius, options->edge), "blur for a comparison");
        read_texture(out, SISB__GL_RED, SISB__GL_FLOAT, blurred);
        sisb_options plain = *options;
        plain.blurRadius = 0.0f;
        uint32_t *expected = sisb_ssbump_from_heights(blurred, w, h, &plain);
        expect_same(what, expected, gpuOut, w, h, &plain, 0);
        test_free(expected);
        gpu->gl_DeleteTextures(1, &in);
        gpu->gl_DeleteTextures(1, &out);
        free(blurred);
    }
    test_free(cpuOut);
    test_free(gpuOut);
}

static void
check_options(void)
{
    int32_t w = 203, h = 150;
    for (int32_t i = 0; i < 8; ++i) {
        float *heights = make_heights(w, h, i / 2);
        float *map = make_heights(w, h, 0);
        sisb_options base = sisb_default_options();
        base.search = i % 2 ? sisb_search_samples : sisb_search_sweep;
        compare("default options", heights, w, h, i % 2 ? &base : NULL);
        base.scale = 2.0f;
        base.occlusionInAlpha = 1;
        compare("ambient occlusion", heights, w, h, &base);
        sisb_options o;
#define TEST(change)                                                                                                        \
    o = base;                                                                                                               \
    change;                                                                                                                 \
    compare(#change, heights, w, h, &o)
        TEST(o.edge = sisb_edge_wrap);
        TEST(o.scale = -4.0f);
        TEST(o.scale = -4.0f; o.edge = sisb_edge_wrap);
        TEST(o.scale = 0.0f);
        TEST(o.shadow = 0.0f);
        TEST(o.shadow = 0.5f);
        TEST(o.brightness = 0.57735f);
        TEST(o.flipY = 1);
        TEST(o.shadowMode = sisb_shadow_valve);
        TEST(o.shadowMode = sisb_shadow_valve; o.occlusionInAlpha = 0);
        TEST(o.occlusionRadius = 32);
        TEST(o.occlusionRadius = 32; o.shadowMode = sisb_shadow_valve; o.edge = sisb_edge_wrap);
        TEST(o.occlusionDirections = 7);
        TEST(o.occlusionDirections = 7; o.edge = sisb_edge_wrap; o.shadow = 0.0f);
        TEST(o.occlusionSamples = 5);
        TEST(o.occlusionStrength = 0.0f);
        TEST(o.occlusionStrength = 0.4f);
        TEST(o.occlusionStrength = 2.5f);
        TEST(o.occlusionInColors = 1);
        TEST(o.occlusionInColors = 1; o.occlusionInAlpha = 0; o.occlusionRadius = 10);
        TEST(o.occlusionInColors = 1; o.occlusionMap = map);
        TEST(o.occlusionMap = map; o.shadow = 0.0f; o.occlusionStrength = 2.0f);
        TEST(o.occlusionMap = map; o.occlusionInAlpha = 0);
        TEST(o.blurRadius = 3.0f);
        TEST(o.blurRadius = 500.0f; o.edge = sisb_edge_wrap);
        TEST(o.directions = 1; o.samples = 1; o.maxDistance = 1);
        TEST(o.directions = 5; o.scale = 20.0f);
        TEST(o.directions = 33; o.edge = sisb_edge_wrap);
        TEST(o.samples = 40; o.maxDistance = 900; o.edge = sisb_edge_wrap);
        TEST(o.samples = 40; o.maxDistance = INT32_MAX);
#undef TEST
        free(heights);
        free(map);
    }
}

static void
check_random(void)
{
    for (int32_t i = 0; i < 2000; ++i) {
        int32_t w = random_int(1, i % 7 ? 90 : 4);
        int32_t h = random_int(1, i % 11 ? 90 : 4);
        float *heights = make_heights(w, h, i % 5);
        float *map = make_heights(w, h, 0);
        sisb_options o = sisb_default_options();
        o.search = i % 2 ? sisb_search_samples : sisb_search_sweep;
        o.scale = random_float(-5.0f, i % 13 ? 16.0f : 50.0f);
        o.blurRadius = random_int(0, 2) ? 0.0f : random_float(0.0f, 20.0f);
        o.shadow = random_float(0.0f, 1.3f);
        o.brightness = random_int(0, 1) ? 1.0f : random_float(0.0f, 1.5f);
        o.directions = random_int(1, 20);
        o.samples = random_int(1, 20);
        o.maxDistance = random_int(1, 200);
        o.edge = random_int(0, 1) ? sisb_edge_wrap : sisb_edge_clamp;
        o.shadowMode = random_int(0, 1) ? sisb_shadow_valve : sisb_shadow_diffuse;
        o.occlusionInAlpha = random_int(0, 2) != 0;
        o.occlusionInColors = random_int(0, 2) == 0;
        o.flipY = random_int(0, 1);
        o.occlusionStrength = random_int(0, 1) ? 1.0f : random_float(0.0f, 3.0f);
        o.occlusionRadius = random_int(0, 1) ? 0 : random_int(1, 100);
        o.occlusionDirections = random_int(0, 1) ? 0 : random_int(1, 20);
        o.occlusionSamples = random_int(0, 1) ? 0 : random_int(1, 20);
        o.occlusionMap = random_int(0, 4) ? NULL : map;
        char name[32];
        snprintf(name, sizeof(name), "random bake %d", (int)i);
        compare(name, heights, w, h, &o);
        free(heights);
        free(map);
    }
}

// Enough work that it has to be split into several tasks
static void
check_tasks(void)
{
    int32_t w = 700, h = 600;
    float *heights = make_heights(w, h, 3);
    sisb_options o = sisb_default_options();
    o.search = sisb_search_samples;
    o.directions = 24;
    o.samples = 40;
    compare("a bake in tiles", heights, w, h, &o);

    // A sweep in far more parts than it would get, which has to give the same map as in one piece
    for (int32_t i = 0; i < 2; ++i) {
        o = sisb_default_options();
        o.edge = i ? sisb_edge_wrap : sisb_edge_clamp;
        o.occlusionInAlpha = 1;
        o.occlusionDirections = 5;
        uint32_t *whole = sisb_gpu_ssbump_from_heights(gpu, heights, w, h, &o);
        gpu->taskSize = 1 << 14;
        gpu->sweepPoints = 1 << 20;
        uint32_t *parts = sisb_gpu_ssbump_from_heights(gpu, heights, w, h, &o);
        gpu->taskSize = SISB__GPU_TASK_SIZE;
        gpu->sweepPoints = SISB__GPU_SWEEP_POINTS;
        expect(whole && parts && !memcmp(whole, parts, (size_t)w * h * 4), "a sweep in parts is the same as in one piece");
        compare("a sweep in one piece", heights, w, h, &o);
        test_free(whole);
        test_free(parts);
    }
    free(heights);

    w = 8200;
    h = 2100;
    heights = make_heights(w, h, 3);
    o = sisb_default_options();
    o.search = sisb_search_samples;
    o.shadow = 0.0f; // Nothing to search for
    o.blurRadius = 30.0f;
    compare("a blur in parts", heights, w, h, &o);
    o = sisb_default_options();
    o.directions = 4;
    compare("a large sweep", heights, w, h, &o); // One direction alone has more points than are normally kept
    free(heights);
}

static void
check_images(void)
{
    int32_t w = 61, h = 47;
    size_t count = (size_t)w * h;
    uint32_t *in = (uint32_t *)new_pixels(w, h);
    for (size_t i = 0; i < count; ++i) {
        in[i] = (uint32_t)random_int(0, 0xFFFF) << 16 | (uint32_t)random_int(0, 0xFFFF);
    }
    sisb_options o = sisb_default_options();
    static const sisb_height_source sources[] = {sisb_height_luminance, sisb_height_red, sisb_height_alpha};
    for (int32_t i = 0; i < 6; ++i) {
        o.heightSource = sources[i / 2];
        o.search = i % 2 ? sisb_search_samples : sisb_search_sweep;
        uint32_t *a = sisb_ssbump(in, w, h, &o);
        uint32_t *b = sisb_gpu_ssbump(gpu, in, w, h, &o);
        expect_same("8 bit image", a, b, w, h, &o, 0);
        test_free(a);
        test_free(b);
    }
    uint32_t *expected = sisb_gpu_ssbump(gpu, in, w, h, &o);
    expect(sisb_gpu_ssbump_buffer(gpu, in, in, w, h, &o) && expected && !memcmp(expected, in, count * 4), "bake in place");
    test_free(expected);
    free(in);
}

static void
check_texture(void)
{
    int32_t w = 120, h = 77;
    size_t count = (size_t)w * h;
    float *heights = make_heights(w, h, 2);
    uint32_t *in = (uint32_t *)new_pixels(w, h);
    uint32_t *out = (uint32_t *)new_pixels(w, h);
    uint32_t texture = new_texture(SISB__GL_RGBA8, w, h);

    expect(sisb_gpu_set_heights(gpu, heights, w, h), "set heights");
    sisb_options o = sisb_default_options();
    for (int32_t i = 0; i < 6; ++i) {
        o.search = i < 3 ? sisb_search_sweep : sisb_search_samples;
        o.scale = 1.0f + (float)i;
        o.blurRadius = i % 3 == 1 ? 4.0f : 0.0f; // Must not change the heights that are kept
        uint32_t *expected = sisb_ssbump_from_heights(heights, w, h, &o);
        expect(sisb_gpu_ssbump_texture(gpu, texture, &o), "bake to a texture");
        read_texture(texture, SISB__GL_RGBA, SISB__GL_UNSIGNED_INT_8_8_8_8_REV, out);
        expect_same("texture is the same as the CPU version", expected, out, w, h, &o, o.blurRadius >= 1.0f);
        test_free(expected);
    }
    for (size_t i = 0; i < count; ++i) {
        in[i] = (uint32_t)random_int(0, 255) << 24;
    }
    o = sisb_default_options();
    o.heightSource = sisb_height_alpha;
    uint32_t *expected = sisb_ssbump(in, w, h, &o);
    expect(sisb_gpu_set_image(gpu, in, w, h, sisb_height_alpha) && sisb_gpu_ssbump_texture(gpu, texture, NULL), "set image");
    read_texture(texture, SISB__GL_RGBA, SISB__GL_UNSIGNED_INT_8_8_8_8_REV, out);
    expect_same("texture from an image", expected, out, w, h, &o, 0);
    test_free(expected);

    uint32_t smaller = new_texture(SISB__GL_RGBA8, w - 1, h);
    uint32_t floats = new_texture(SISB__GL_R32F, w, h);
    uint32_t cube = 0;
    gpu->gl_GenTextures(1, &cube);
    gpu->gl_BindTexture(0x8513, cube); // GL_TEXTURE_CUBE_MAP
    gpu->gl_BindTexture(0x8513, 0);
    expect(!sisb_gpu_ssbump_texture(gpu, smaller, NULL) && sisb_gpu_error(gpu)[0], "wrong size of texture");
    expect(!sisb_gpu_ssbump_texture(gpu, floats, NULL), "wrong format of texture");
    expect(!sisb_gpu_ssbump_texture(gpu, cube, NULL), "wrong kind of texture");
    expect(!sisb_gpu_ssbump_texture(gpu, 0, NULL), "no texture");
    expect(!gpu->gl_GetError(), "no errors left behind");
    expect(sisb_gpu_ssbump_texture(gpu, texture, NULL) && !sisb_gpu_error(gpu)[0], "works again after a failure");

    expect(!sisb_gpu_set_heights(gpu, heights, 0, h) && !sisb_gpu_ssbump_texture(gpu, texture, NULL), "no heights after a failure");
    gpu->gl_DeleteTextures(1, &texture);
    gpu->gl_DeleteTextures(1, &smaller);
    gpu->gl_DeleteTextures(1, &floats);
    gpu->gl_DeleteTextures(1, &cube);
    free(heights);
    free(in);
    free(out);
}

static float
largest_height_difference(const float *a, const float *b, size_t count)
{
    float largest = 0.0f;
    for (size_t i = 0; i < count; ++i) {
        largest = sisb__max(largest, fabsf(a[i] - b[i]));
    }
    return largest;
}

// Heights that come from a texture instead of from memory
static void
check_height_texture(void)
{
    int32_t w = 131, h = 90;
    size_t count = (size_t)w * h;
    float *heights = make_heights(w, h, 0);
    float *blurred = (float *)new_pixels(w, h);
    float *read = (float *)new_pixels(w, h);
    uint32_t *fromMemory = (uint32_t *)new_pixels(w, h);
    uint32_t *fromTexture = (uint32_t *)new_pixels(w, h);
    uint32_t in = new_height_texture(heights, w, h);
    uint32_t out = new_height_texture(heights, w, h);
    uint32_t result = new_texture(SISB__GL_RGBA8, w, h);

    sisb_options o = sisb_default_options();
    o.occlusionInAlpha = 1;
    expect(sisb_gpu_set_heights(gpu, heights, w, h) && sisb_gpu_ssbump_texture(gpu, result, &o), "bake heights from memory");
    read_texture(result, SISB__GL_RGBA, SISB__GL_UNSIGNED_INT_8_8_8_8_REV, fromMemory);
    expect(sisb_gpu_set_heights_texture(gpu, in) && !sisb_gpu_error(gpu)[0], "set heights from a texture");
    expect(sisb_gpu_ssbump_texture(gpu, result, &o), "bake heights from a texture");
    read_texture(result, SISB__GL_RGBA, SISB__GL_UNSIGNED_INT_8_8_8_8_REV, fromTexture);
    expect(!memcmp(fromMemory, fromTexture, count * 4), "heights from a texture bake the same map");

    // The kept heights are a copy
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, in);
    gpu->gl_TexSubImage2D(SISB__GL_TEXTURE_2D, 0, 0, 0, w, h, SISB__GL_RED, SISB__GL_FLOAT, blurred);
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, 0);
    expect(sisb_gpu_ssbump_texture(gpu, result, &o), "bake after the texture changed");
    read_texture(result, SISB__GL_RGBA, SISB__GL_UNSIGNED_INT_8_8_8_8_REV, fromTexture);
    expect(!memcmp(fromMemory, fromTexture, count * 4), "changing the texture does not change the heights");
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, in);
    gpu->gl_TexSubImage2D(SISB__GL_TEXTURE_2D, 0, 0, 0, w, h, SISB__GL_RED, SISB__GL_FLOAT, heights);
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, 0);

    // The blur, against the CPU version. A radius of 1 is a single box, and 200 is wider than fits.
    static const float radii[] = {1.0f, 3.0f, 17.5f, 200.0f};
    for (int32_t i = 0; i < 8; ++i) {
        float radius = radii[i / 2];
        sisb_edge_mode edge = i % 2 ? sisb_edge_wrap : sisb_edge_clamp;
        memcpy(blurred, heights, count * sizeof(float));
        sisb_blur_height_map(blurred, NULL, w, h, radius, edge);
        expect(sisb_gpu_blur_height_map_texture(gpu, in, out, radius, edge), "blur a texture");
        read_texture(out, SISB__GL_RED, SISB__GL_FLOAT, read);
        expect(largest_height_difference(blurred, read, count) < 1e-5f, "blurred texture is the same as the CPU version");
        read_texture(in, SISB__GL_RED, SISB__GL_FLOAT, read);
        expect(!memcmp(read, heights, count * sizeof(float)), "the blur leaves its input alone");

        // In place, and then baked
        uint32_t same = new_height_texture(heights, w, h);
        float *inPlace = (float *)new_pixels(w, h);
        expect(sisb_gpu_blur_height_map_texture(gpu, same, same, radius, edge), "blur a texture in place");
        read_texture(out, SISB__GL_RED, SISB__GL_FLOAT, read);
        read_texture(same, SISB__GL_RED, SISB__GL_FLOAT, inPlace);
        expect(!memcmp(read, inPlace, count * sizeof(float)), "the blur in place is the same");
        expect(sisb_gpu_ssbump_texture(gpu, result, &o), "bake after a blur");
        read_texture(result, SISB__GL_RGBA, SISB__GL_UNSIGNED_INT_8_8_8_8_REV, fromTexture);
        expect(!memcmp(fromMemory, fromTexture, count * 4), "the blur does not change the kept heights");

        sisb_options b = o;
        b.edge = edge;
        b.search = i % 4 < 2 ? sisb_search_sweep : sisb_search_samples;
        b.blurRadius = radius;
        uint32_t *expected = sisb_ssbump_from_heights(heights, w, h, &b);
        b.blurRadius = 0.0f;
        uint32_t *sameHeights = sisb_ssbump_from_heights(inPlace, w, h, &b);
        expect(sisb_gpu_set_heights_texture(gpu, same) && sisb_gpu_ssbump_texture(gpu, result, &b), "bake a blurred texture");
        read_texture(result, SISB__GL_RGBA, SISB__GL_UNSIGNED_INT_8_8_8_8_REV, fromTexture);
        expect_same("blurred texture bakes like the CPU version", expected, fromTexture, w, h, &b, 1);
        expect_same("blurred texture bakes like the CPU version with its heights", sameHeights, fromTexture, w, h, &b, 0);
        expect(sisb_gpu_set_heights_texture(gpu, in), "set the heights again");
        test_free(expected);
        test_free(sameHeights);
        free(inPlace);
        gpu->gl_DeleteTextures(1, &same);
    }

    // Nothing to blur is a copy
    memset(read, 0, count * sizeof(float));
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, out);
    gpu->gl_TexSubImage2D(SISB__GL_TEXTURE_2D, 0, 0, 0, w, h, SISB__GL_RED, SISB__GL_FLOAT, read);
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, 0);
    expect(sisb_gpu_blur_height_map_texture(gpu, in, out, 0.5f, sisb_edge_clamp), "blur with a radius below 1");
    read_texture(out, SISB__GL_RED, SISB__GL_FLOAT, read);
    expect(!memcmp(read, heights, count * sizeof(float)), "a radius below 1 copies the heights");
    expect(sisb_gpu_blur_height_map_texture(gpu, in, in, 0.0f, sisb_edge_wrap), "no blur in place");
    read_texture(in, SISB__GL_RED, SISB__GL_FLOAT, read);
    expect(!memcmp(read, heights, count * sizeof(float)), "no blur in place changes nothing");

    // An 8 bit texture is read like the red of an image
    uint32_t *image = (uint32_t *)new_pixels(w, h);
    for (size_t i = 0; i < count; ++i) {
        image[i] = (uint32_t)random_int(0, 0xFFFF) << 16 | (uint32_t)random_int(0, 0xFFFF);
    }
    uint32_t colors = new_texture(SISB__GL_RGBA8, w, h);
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, colors);
    gpu->gl_TexSubImage2D(SISB__GL_TEXTURE_2D, 0, 0, 0, w, h, SISB__GL_RGBA, SISB__GL_UNSIGNED_INT_8_8_8_8_REV, image);
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, 0);
    o.heightSource = sisb_height_red;
    uint32_t *expected = sisb_ssbump(image, w, h, &o);
    expect(sisb_gpu_set_heights_texture(gpu, colors) && sisb_gpu_ssbump_texture(gpu, result, &o), "heights from an 8 bit texture");
    read_texture(result, SISB__GL_RGBA, SISB__GL_UNSIGNED_INT_8_8_8_8_REV, fromTexture);
    expect_same("8 bit texture bakes like the CPU version", expected, fromTexture, w, h, &o, 1);
    expect(sisb_gpu_blur_height_map_texture(gpu, colors, out, 4.0f, sisb_edge_wrap), "blur from an 8 bit texture");
    test_free(expected);

    uint32_t smaller = new_texture(SISB__GL_R32F, w - 1, h);
    uint32_t integers = new_texture(SISB__GL_R32UI, w, h);
    uint32_t cube = 0;
    gpu->gl_GenTextures(1, &cube);
    gpu->gl_BindTexture(0x8513, cube); // GL_TEXTURE_CUBE_MAP
    gpu->gl_BindTexture(0x8513, 0);
    expect(!sisb_gpu_blur_height_map_texture(gpu, in, smaller, 2.0f, sisb_edge_clamp) && sisb_gpu_error(gpu)[0], "wrong size of output");
    expect(!sisb_gpu_blur_height_map_texture(gpu, in, colors, 2.0f, sisb_edge_clamp), "wrong format of output");
    expect(!sisb_gpu_blur_height_map_texture(gpu, in, 0, 2.0f, sisb_edge_clamp), "no output");
    expect(!sisb_gpu_blur_height_map_texture(gpu, integers, out, 2.0f, sisb_edge_clamp), "blur from integers");
    expect(!sisb_gpu_blur_height_map_texture(gpu, cube, out, 2.0f, sisb_edge_clamp), "blur from the wrong kind of texture");
    expect(!sisb_gpu_blur_height_map_texture(gpu, in, out, 2.0f, (sisb_edge_mode)7) && sisb_gpu_error(gpu)[0], "blur with a bad edge");
    expect(sisb_gpu_ssbump_texture(gpu, result, NULL), "a failed blur keeps the heights");
    expect(!sisb_gpu_set_heights_texture(gpu, integers) && sisb_gpu_error(gpu)[0], "heights from integers");
    expect(!sisb_gpu_ssbump_texture(gpu, result, NULL), "no heights after a failure");
    expect(!sisb_gpu_set_heights_texture(gpu, cube) && !sisb_gpu_set_heights_texture(gpu, 0), "heights from no 2D texture");
    expect(!gpu->gl_GetError(), "no errors left behind");
    expect(sisb_gpu_set_heights_texture(gpu, smaller) && !sisb_gpu_ssbump_texture(gpu, result, NULL), "heights of another size");

    uint32_t textures[] = {in, out, result, colors, smaller, integers, cube};
    gpu->gl_DeleteTextures(7, textures);
    free(heights);
    free(blurred);
    free(read);
    free(fromMemory);
    free(fromTexture);
    free(image);
}

// Sets everything that the header touches to something unusual, and expects to find it again
static void
check_state(void)
{
    typedef void(SISB__GL_API * gen_samplers)(int32_t, uint32_t *);
    gen_samplers genSamplers;
    void *address = load_gl("glGenSamplers");
    memcpy(&genSamplers, &address, sizeof(address));

    int32_t w = 40, h = 30;
    float *heights = make_heights(w, h, 0);
    uint32_t *expected = sisb_gpu_ssbump_from_heights(gpu, heights, w, h, NULL);
    uint32_t source = new_height_texture(heights, w, h);
    uint32_t mine[2], samplers[2], buffers[4];
    mine[0] = new_texture(SISB__GL_RGBA8, 8, 8);
    mine[1] = new_texture(SISB__GL_RGBA8, 8, 8);
    genSamplers(2, samplers);
    gpu->gl_GenBuffers(4, buffers);
    for (int32_t i = 0; i < 4; ++i) {
        gpu->gl_BindBuffer(SISB__GL_UNIFORM_BUFFER, buffers[i]);
        gpu->gl_BufferData(SISB__GL_UNIFORM_BUFFER, 4096, NULL, SISB__GL_STREAM_DRAW);
    }
    static const char *const lines[] = {"#version 430 core\nlayout(local_size_x = 1) in;\nvoid main() {}\n"};
    uint32_t program = sisb__gpu_compile(gpu, lines, 1);

    gpu->gl_UseProgram(program);
    for (uint32_t i = 0; i < 2; ++i) {
        gpu->gl_ActiveTexture(SISB__GL_TEXTURE0 + i);
        gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, mine[i]);
        gpu->gl_BindSampler(i, samplers[i]); // The default sampler would break the reads
    }
    gpu->gl_ActiveTexture(SISB__GL_TEXTURE0 + 5);
    gpu->gl_BindImageTexture(0, mine[1], 0, 1, 0, 0x88BA, SISB__GL_R32UI); // GL_READ_WRITE
    gpu->gl_BindImageTexture(1, mine[0], 0, 0, 0, 0x88B8, SISB__GL_RGBA8); // GL_READ_ONLY
    gpu->gl_BindBufferRange(SISB__GL_UNIFORM_BUFFER, 0, buffers[0], 1024, 512);
    gpu->gl_BindBufferBase(SISB__GL_SHADER_STORAGE_BUFFER, 0, buffers[1]);
    gpu->gl_BindBufferRange(SISB__GL_SHADER_STORAGE_BUFFER, 2, buffers[2], 256, 1024);
    gpu->gl_BindBuffer(SISB__GL_UNIFORM_BUFFER, buffers[1]);
    gpu->gl_BindBuffer(SISB__GL_SHADER_STORAGE_BUFFER, buffers[3]);
    gpu->gl_BindBuffer(SISB__GL_PIXEL_PACK_BUFFER, buffers[2]);
    gpu->gl_BindBuffer(SISB__GL_PIXEL_UNPACK_BUFFER, buffers[3]);
    for (uint32_t i = 0; i < 6; ++i) {
        int32_t value = i < 2 ? 1 : i == 5 ? 8 : 3;
        gpu->gl_PixelStorei(SISB__GL_PACK_SWAP_BYTES + i, value);
        gpu->gl_PixelStorei(SISB__GL_UNPACK_SWAP_BYTES + i, value);
    }
    expect(!gpu->gl_GetError(), "set up the state");

    // The query functions of the header itself read the state before and after
    sisb__gpu_state before, after;
    sisb__gpu_begin(gpu, &before);
    sisb__gpu_end(gpu, &before);
    sisb_options o = sisb_default_options();
    o.blurRadius = 2.0f;
    o.occlusionInAlpha = 1;
    o.occlusionMap = heights;
    expect(sisb_gpu_blur_height_map_texture(gpu, source, source, 3.0f, sisb_edge_wrap), "blur with unusual state");
    expect(sisb_gpu_blur_height_map_texture(gpu, source, source, 0.0f, sisb_edge_wrap), "copy with unusual state");
    expect(sisb_gpu_set_heights_texture(gpu, source), "heights from a texture with unusual state");
    uint32_t *other = sisb_gpu_ssbump(gpu, (const uint32_t *)(const void *)heights, w, h, &o);
    uint32_t *result = sisb_gpu_ssbump_from_heights(gpu, heights, w, h, NULL);
    expect(!gpu->gl_GetError(), "no errors while it puts the state back");
    sisb__gpu_begin(gpu, &after);
    sisb__gpu_end(gpu, &after);
    expect(!memcmp(&before, &after, sizeof(before)), "puts the state back");
    expect(before.program == (int32_t)program && before.activeTexture == SISB__GL_TEXTURE0 + 5 && before.textures[1] == (int32_t)mine[1] &&
               before.samplers[0] == (int32_t)samplers[0] && before.images[0][4] == 0x88BA && before.images[1][0] == (int32_t)mine[0] &&
               before.images[1][4] == 0x88B8 && before.ranges[0][0] == 1024 && before.ranges[3][1] == 1024 && before.unpack[2] == 3 &&
               before.pack[5] == 8 && before.packBuffer == (int32_t)buffers[2] && before.storageBuffer == (int32_t)buffers[3],
           "reads the state");
    expect(expected && result && !memcmp(expected, result, (size_t)w * h * 4), "the state does not change the result");
    test_free(expected);
    test_free(other);
    test_free(result);

    gpu->gl_UseProgram(0);
    gpu->gl_DeleteProgram(program);
    gpu->gl_DeleteTextures(2, mine);
    gpu->gl_DeleteTextures(1, &source);
    gpu->gl_DeleteBuffers(4, buffers);
    for (uint32_t i = 0; i < 2; ++i) {
        gpu->gl_BindSampler(i, 0);
    }
    for (uint32_t i = 0; i < 6; ++i) {
        gpu->gl_PixelStorei(SISB__GL_PACK_SWAP_BYTES + i, i == 5 ? 4 : 0);
        gpu->gl_PixelStorei(SISB__GL_UNPACK_SWAP_BYTES + i, i == 5 ? 4 : 0);
    }
    gpu->gl_ActiveTexture(SISB__GL_TEXTURE0);
    free(heights);
}

static void
check_failures(void)
{
    uint32_t in[4] = {0, 0xFFu, 0xFFFFu, 0xFFFFFFu};
    uint32_t out[4];
    float heights[4] = {0.0f, 1.0f, 0.5f, 0.0f};
    sisb_options good = sisb_default_options();
    sisb_options o;

    expect(!sisb_gpu_ssbump(gpu, in, 0, 2, NULL) && !sisb_gpu_ssbump_buffer(gpu, in, out, 2, -1, NULL), "bad size");
    expect(!sisb_gpu_ssbump(gpu, in, gpu->maxTextureSize + 1, 1, NULL) && strstr(sisb_gpu_error(gpu), "largest"), "too large");
    o = good; o.directions = 0;
    expect(!sisb_gpu_ssbump(gpu, in, 2, 2, &o) && sisb_gpu_error(gpu)[0], "no directions");
    o = good; o.edge = (sisb_edge_mode)7;
    expect(!sisb_gpu_ssbump_from_heights(gpu, heights, 2, 2, &o), "bad edge");
    o = good; o.heightSource = (sisb_height_source)7;
    expect(!sisb_gpu_ssbump(gpu, in, 2, 2, &o), "bad height source");
    expect(sisb_gpu_ssbump_from_heights_buffer(gpu, heights, out, 2, 2, &o), "float heights ignore the height source");
    o = good; o.search = (sisb_search_mode)7;
    expect(!sisb_gpu_ssbump_from_heights(gpu, heights, 2, 2, &o), "bad search");

    static const float scales[] = {1e-30f, 1e10f, 1e38f, -1e38f};
    for (int32_t s = 0; s < 2; ++s) {
        good.search = s ? sisb_search_samples : sisb_search_sweep;
        o = good; o.directions = INT32_MAX; o.samples = INT32_MAX; o.maxDistance = INT32_MAX;
        expect(!sisb_gpu_ssbump(gpu, in, 2, 2, &o) && strstr(sisb_gpu_error(gpu), "Too many"), "too many directions");
        o.shadow = 0.0f; // Now there is nothing to search for
        expect(sisb_gpu_ssbump_buffer(gpu, in, out, 2, 2, &o), "unused directions");

        o = good;
        o.occlusionInAlpha = 1;
        o.maxDistance = INT32_MAX;
        o.samples = 40;
        o.occlusionRadius = s ? INT32_MAX : 0;
        o.occlusionStrength = 1e38f;
        for (int32_t i = 0; i < 8; ++i) {
            o.scale = scales[i / 2];
            o.edge = i % 2 ? sisb_edge_wrap : sisb_edge_clamp;
            expect(sisb_gpu_ssbump_buffer(gpu, in, out, 2, 2, &o), "extreme scale");
        }

        // Fail each allocation in turn. A sweep also allocates its directions, and what the shaders need to know about them
        int live = allocsLive;
        allocsMade = 0;
        uint32_t *result = sisb_gpu_ssbump(gpu, in, 2, 2, &good);
        expect(result != NULL, "bake");
        test_free(result);
        int32_t total = allocsMade;
        for (int32_t i = 0; i < total; ++i) {
            allocsUntilFailure = i;
            expect(!sisb_gpu_ssbump(gpu, in, 2, 2, &good) && strstr(sisb_gpu_error(gpu), "memory"), "failed allocation returns NULL");
        }
        allocsUntilFailure = -1;
        expect(total == (s ? 3 : 6) && allocsLive == live, "no leaks");
    }

    // A sweep keeps the points of a direction in one texture, and here that is too small for them
    int32_t maxTextureSize = gpu->maxTextureSize;
    float *large = make_heights(60, 60, 2);
    gpu->maxTextureSize = 64;
    expect(!sisb_gpu_ssbump_from_heights(gpu, large, 60, 60, NULL) && strstr(sisb_gpu_error(gpu), "sisb_search_sweep"),
           "too large for a sweep");
    expect(!gpu->gl_GetError(), "no errors left behind");
    good.search = sisb_search_samples;
    uint32_t *sampled = sisb_gpu_ssbump_from_heights(gpu, large, 60, 60, &good);
    expect(sampled != NULL, "samples fit when a sweep does not");
    gpu->maxTextureSize = maxTextureSize;
    compare("a sweep after one that did not fit", large, 60, 60, NULL);
    test_free(sampled);
    free(large);
}

static const char *missingName;

static void *
load_with_gap(const char *name)
{
    return missingName && !strcmp(name, missingName) ? NULL : load_gl(name);
}

static void *
load_nothing(const char *name)
{
    (void)name;
    return NULL;
}

int
main(int argc, char **argv)
{
    const char *error = NULL;
    expect(!sisb_gpu_create(load_nothing, &error) && error && strstr(error, "4.3"), "no OpenGL");
    expect(!sisb_gpu_create(load_nothing, NULL), "no OpenGL, without asking why");
    sisb_gpu_destroy(NULL);

    int hasContext = make_context();
    gpu = hasContext ? sisb_gpu_create(load_gl, &error) : NULL;
    if (!gpu) {
        int needGpu = argc > 1 && !strcmp(argv[1], "need-gpu");
        printf("%s, nothing to bake with: %s\n", failures || needGpu ? "FAILED" : "skipped", hasContext ? error : "no context");
        return failures || needGpu;
    }
    expect(!error, "no error on success");
    roundsEveryStep = rounds_every_step();
    missingName = "glDispatchCompute";
    expect(!sisb_gpu_create(load_with_gap, &error) && strstr(error, missingName), "missing function");

    check_options();
    check_random();
    check_tasks();
    check_images();
    check_texture();
    check_height_texture();
    check_state();
    check_failures();
    sisb_gpu_destroy(gpu);
    expect(allocsLive == 0, "everything is freed");

    const char *(SISB__GL_API * getString)(uint32_t);
    void *address = load_gl("glGetString");
    memcpy(&getString, &address, sizeof(address));
    printf("%s, largest difference %d, %d bit, %s\n",
           failures ? "FAILED" : "passed",
           (int)worst,
           (int)sizeof(void *) * 8,
           getString(0x1F01)); // GL_RENDERER
    printf("%d of %.0f values of sweeps were further apart %s\n",
           (int)valuesApart,
           (double)valuesCompared,
           roundsEveryStep ? "after a blur or from 8 bits" : "because this build does not round like the shaders");
    return failures > 0;
}
