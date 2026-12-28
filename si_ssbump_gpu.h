/* MIT license. The full text is at the end of this file. */

/***************************************************************************
 * The GPU version of Sir Irk's self-shadowing bump map (SSBUMP) baker
 *
 * Bakes the same maps as si_ssbump.h, with OpenGL 4.3 compute shaders. It takes the same options, and the results are normally
 * within 1 or 2 out of 255 of the CPU version. This is a separate file, so si_ssbump.h has nothing to do with OpenGL.
 *
 * Basic use:
 *     Put si_ssbump.h in the same folder, and #define SI_SSBUMP_GPU_IMPLEMENTATION in one file before including this header to
 *     get the implementation. Otherwise this acts as a regular header file.
 *         #define SI_SSBUMP_GPU_IMPLEMENTATION
 *         #include "si_ssbump_gpu.h"
 *
 *     That file gets the implementation of si_ssbump.h too. If the linker says that functions like sisb_ssbump are defined
 *     more than once, remove SI_SSBUMP_IMPLEMENTATION from your other file.
 *
 *     ...make a window with an OpenGL 4.3 context, and make the context current
 *     const char *error;
 *     sisb_gpu *gpu = sisb_gpu_create((sisb_gpu_loader)glfwGetProcAddress, &error);
 *     uint32_t *ssbump = sisb_gpu_ssbump(gpu, in, w, h, &options);
 *     ...
 *     free(ssbump);
 *     sisb_gpu_destroy(gpu);
 *
 * This does not need any OpenGL headers or libraries. It gets the functions from the loader that you pass in.
 *
 * Every function needs the context that sisb_gpu_create was called with to be current. They put back the OpenGL state that
 * they change, and clear errors that glGetError has not returned yet.
 *
 * SI_SSBUMP_STATIC, SISB_MALLOC and SISB_FREE work like in si_ssbump.h.
 *
 * Both searches of si_ssbump.h are here. For sisb_search_sweep, the default, the GPU keeps 16 bytes for each pixel, and 8
 * more for each pixel and each direction that it works on at once, or 16 with sisb_edge_wrap. It works on as many directions
 * as fit in about 290 MB, and at least on one. sisb_search_samples needs neither.
 *
 * A sweep comes out the same as on the CPU as long as both work with the same numbers. Where a pixel sees two tops at exactly
 * the same slope, the last digit of a height decides which of them its light is measured from. So a few pixels can differ by
 * more than 2 out of 255 after a blur on the GPU, with heights from an 8 bit texture, and next to a CPU version that the
 * compiler fused multiplies and adds for (-mfma, or ARM).
 *
 *
 * Changelog:
 *     1.2 For si_ssbump.h 2.0, and with its new search, sisb_search_sweep. That is the default, so the output changes like
 *         that of the CPU version, and a bake needs more memory on the GPU. options.search = sisb_search_samples bakes what
 *         1.1 did.
 *     1.1 Added sisb_gpu_set_heights_texture and sisb_gpu_blur_height_map_texture, for heights that are already on the GPU.
 *     1.0 First public version.
 *
 ***************************************************************************/

#ifndef SI_SSBUMP_GPU_H
#define SI_SSBUMP_GPU_H

#ifndef SI_SSBUMP_H
#ifdef __has_include
#if !__has_include("si_ssbump.h")
#error "si_ssbump_gpu.h also needs si_ssbump.h. Copy it from https://github.com/Sir-Irk/si_ssbump into the same folder"
#endif
#endif
#include "si_ssbump.h"
#endif

#if SISB_VERSION_MAJOR != 2
#error "si_ssbump_gpu.h needs si_ssbump.h 2.0 or a newer 2.x"
#endif

#define SISB_GPU_VERSION_MAJOR 1
#define SISB_GPU_VERSION_MINOR 2

#ifdef __cplusplus
extern "C" {
#endif

typedef struct sisb_gpu sisb_gpu;

// Returns the address of an OpenGL function, or NULL. glfwGetProcAddress and SDL_GL_GetProcAddress work with a cast.
// wglGetProcAddress does not work on its own, because it leaves out the functions from OpenGL 1.1.
typedef void *(*sisb_gpu_loader)(const char *name);

// Functions that return an int return 1 on success and 0 on failure, and functions that return a buffer return NULL on failure.
// sisb_gpu_error says what went wrong. Nothing falls back to the CPU on its own.
// "options" can always be NULL for the defaults. Images can be as large as the largest texture of the GPU, normally 16384.
// sisb_search_sweep stops before that, because what it keeps for one direction has to fit in one texture. With 16384 as the
// largest, it bakes up to about 16300x16300, or 11500x11500 with sisb_edge_wrap.

SISB_DEF sisb_gpu *
sisb_gpu_create(sisb_gpu_loader loader, const char **error);
// Loads the OpenGL functions and compiles the shaders. Returns NULL on failure
// "error" can be NULL. Otherwise it is set to the reason, or to NULL on success

SISB_DEF void
sisb_gpu_destroy(sisb_gpu *gpu);
// Frees everything, including textures that are kept between bakes. "gpu" can be NULL

SISB_DEF const char *
sisb_gpu_error(const sisb_gpu *gpu);
// Why the last call failed, or an empty string if it worked. Valid until the next call

// These work like the functions of the same name in si_ssbump.h

SISB_DEF uint32_t *
sisb_gpu_ssbump(sisb_gpu *gpu, const uint32_t *in, int32_t w, int32_t h, const sisb_options *options);

SISB_DEF int
sisb_gpu_ssbump_buffer(sisb_gpu *gpu, const uint32_t *in, uint32_t *out, int32_t w, int32_t h, const sisb_options *options);

SISB_DEF uint32_t *
sisb_gpu_ssbump_from_heights(sisb_gpu *gpu, const float *heights, int32_t w, int32_t h, const sisb_options *options);

SISB_DEF int
sisb_gpu_ssbump_from_heights_buffer(sisb_gpu *gpu, const float *heights, uint32_t *out, int32_t w, int32_t h, const sisb_options *options);

// Baking into a texture is quicker, because nothing has to come back from the GPU. Set the heights once, and then bake them
// again whenever the options change. The four functions above replace the heights.

SISB_DEF int
sisb_gpu_set_image(sisb_gpu *gpu, const uint32_t *in, int32_t w, int32_t h, sisb_height_source source);
// Copies an 8 bit image to the GPU for sisb_gpu_ssbump_texture

SISB_DEF int
sisb_gpu_set_heights(sisb_gpu *gpu, const float *heights, int32_t w, int32_t h);
// Copies float heights to the GPU for sisb_gpu_ssbump_texture

SISB_DEF int
sisb_gpu_ssbump_texture(sisb_gpu *gpu, uint32_t texture, const sisb_options *options);
// Bakes into the first level of your own 2D texture, which must be GL_RGBA8 and the same size as the heights
// Does not update mipmaps, and ignores "heightSource". An "occlusionMap" is copied to the GPU every time

// Heights that are already in a texture never have to leave the GPU. These read the red channel of the first level of your own
// 2D texture as heights. It can have any format that a shader reads as floats, like GL_R32F, GL_R16 or GL_RGBA8, and any filter.

SISB_DEF int
sisb_gpu_set_heights_texture(sisb_gpu *gpu, uint32_t texture);
// Copies the heights from a texture for sisb_gpu_ssbump_texture. Later changes to the texture do not change the copy

SISB_DEF int
sisb_gpu_blur_height_map_texture(sisb_gpu *gpu, uint32_t in, uint32_t out, float radius, sisb_edge_mode edge);
// Same as sisb_blur_height_map but with textures. "out" must be GL_R32F and the same size as "in", and can be the same texture
// A radius below 1 copies the heights. Does not change the heights that are kept for sisb_gpu_ssbump_texture

#ifdef __cplusplus
}
#endif

#endif // SI_SSBUMP_GPU_H

#if defined(SI_SSBUMP_GPU_IMPLEMENTATION) && !defined(SI_SSBUMP_GPU_IMPLEMENTATION_DONE)
#define SI_SSBUMP_GPU_IMPLEMENTATION_DONE

// This uses private code from si_ssbump.h, so it needs that implementation in the same file. The include works a second time,
// because the implementation is outside the include guard.
#ifndef SI_SSBUMP_IMPLEMENTATION_DONE
#ifndef SI_SSBUMP_IMPLEMENTATION
#define SI_SSBUMP_IMPLEMENTATION
#endif
#include "si_ssbump.h"
#endif

#include <stddef.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef _WIN32
#define SISB__GL_API __stdcall
#else
#define SISB__GL_API
#endif

#define SISB__GL_TEXTURE_2D 0x0DE1
#define SISB__GL_TEXTURE_BINDING_2D 0x8069
#define SISB__GL_TEXTURE0 0x84C0
#define SISB__GL_ACTIVE_TEXTURE 0x84E0
#define SISB__GL_SAMPLER_BINDING 0x8919
#define SISB__GL_TEXTURE_WIDTH 0x1000
#define SISB__GL_TEXTURE_HEIGHT 0x1001
#define SISB__GL_TEXTURE_INTERNAL_FORMAT 0x1003
#define SISB__GL_TEXTURE_RED_TYPE 0x8C10
#define SISB__GL_UNSIGNED_NORMALIZED 0x8C17
#define SISB__GL_SIGNED_NORMALIZED 0x8F9C
#define SISB__GL_TEXTURE_MAG_FILTER 0x2800
#define SISB__GL_TEXTURE_MIN_FILTER 0x2801
#define SISB__GL_TEXTURE_WRAP_S 0x2802
#define SISB__GL_TEXTURE_WRAP_T 0x2803
#define SISB__GL_NEAREST 0x2600
#define SISB__GL_REPEAT 0x2901
#define SISB__GL_CLAMP_TO_EDGE 0x812F
#define SISB__GL_MAX_TEXTURE_SIZE 0x0D33
#define SISB__GL_RED 0x1903
#define SISB__GL_RED_INTEGER 0x8D94
#define SISB__GL_RGBA 0x1908
#define SISB__GL_RGBA8 0x8058
#define SISB__GL_R32F 0x822E
#define SISB__GL_RG32F 0x8230
#define SISB__GL_RGBA32F 0x8814
#define SISB__GL_R32UI 0x8236
#define SISB__GL_FLOAT 0x1406
#define SISB__GL_UNSIGNED_INT 0x1405
#define SISB__GL_UNSIGNED_INT_8_8_8_8_REV 0x8367
#define SISB__GL_UNPACK_SWAP_BYTES 0x0CF0 // Followed by LSB_FIRST, ROW_LENGTH, SKIP_ROWS, SKIP_PIXELS and ALIGNMENT
#define SISB__GL_PACK_SWAP_BYTES 0x0D00   // Followed by the same ones
#define SISB__GL_PIXEL_PACK_BUFFER 0x88EB
#define SISB__GL_PIXEL_PACK_BUFFER_BINDING 0x88ED
#define SISB__GL_PIXEL_UNPACK_BUFFER 0x88EC
#define SISB__GL_PIXEL_UNPACK_BUFFER_BINDING 0x88EF
#define SISB__GL_UNIFORM_BUFFER 0x8A11
#define SISB__GL_UNIFORM_BUFFER_BINDING 0x8A28 // Followed by START and SIZE
#define SISB__GL_SHADER_STORAGE_BUFFER 0x90D2
#define SISB__GL_SHADER_STORAGE_BUFFER_BINDING 0x90D3 // Followed by START and SIZE
#define SISB__GL_MAX_SHADER_STORAGE_BLOCK_SIZE 0x90DE
#define SISB__GL_IMAGE_BINDING_NAME 0x8F3A // Followed by LEVEL, LAYERED, LAYER and ACCESS
#define SISB__GL_IMAGE_BINDING_FORMAT 0x906E
#define SISB__GL_STREAM_DRAW 0x88E0
#define SISB__GL_WRITE_ONLY 0x88B9
#define SISB__GL_READ_WRITE 0x88BA
#define SISB__GL_READ_ONLY 0x88B8
#define SISB__GL_ALL_BARRIER_BITS 0xFFFFFFFFu
#define SISB__GL_CURRENT_PROGRAM 0x8B8D
#define SISB__GL_COMPUTE_SHADER 0x91B9
#define SISB__GL_LINK_STATUS 0x8B82
#define SISB__GL_MAJOR_VERSION 0x821B
#define SISB__GL_MINOR_VERSION 0x821C
#define SISB__GL_OUT_OF_MEMORY 0x0505

// Every OpenGL function that this uses: the return type, the name without "gl" and the parameters
#define SISB__GL_FUNCTIONS(X)                                                                                                              \
    X(uint32_t, GetError, (void))                                                                                                          \
    X(void, GetIntegerv, (uint32_t name, int32_t *values))                                                                                 \
    X(void, GetInteger64v, (uint32_t name, int64_t *values))                                                                               \
    X(void, GetIntegeri_v, (uint32_t name, uint32_t index, int32_t *values))                                                               \
    X(void, GetInteger64i_v, (uint32_t name, uint32_t index, int64_t *values))                                                             \
    X(void, Flush, (void))                                                                                                                 \
    X(void, PixelStorei, (uint32_t name, int32_t value))                                                                                   \
    X(void, ActiveTexture, (uint32_t unit))                                                                                                \
    X(void, GenTextures, (int32_t count, uint32_t *textures))                                                                              \
    X(void, DeleteTextures, (int32_t count, const uint32_t *textures))                                                                     \
    X(void, BindTexture, (uint32_t target, uint32_t texture))                                                                              \
    X(void, BindSampler, (uint32_t unit, uint32_t sampler))                                                                                \
    X(void, GenSamplers, (int32_t count, uint32_t *samplers))                                                                              \
    X(void, DeleteSamplers, (int32_t count, const uint32_t *samplers))                                                                     \
    X(void, SamplerParameteri, (uint32_t sampler, uint32_t name, int32_t value))                                                           \
    X(void, TexParameteri, (uint32_t target, uint32_t name, int32_t value))                                                                \
    X(void, TexStorage2D, (uint32_t target, int32_t levels, uint32_t format, int32_t w, int32_t h))                                        \
    X(void,                                                                                                                                \
      TexSubImage2D,                                                                                                                       \
      (uint32_t target, int32_t level, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t format, uint32_t type, const void *pixels))    \
    X(void, GetTexImage, (uint32_t target, int32_t level, uint32_t format, uint32_t type, void *pixels))                                   \
    X(void, GetTexLevelParameteriv, (uint32_t target, int32_t level, uint32_t name, int32_t *values))                                      \
    X(void,                                                                                                                                \
      BindImageTexture,                                                                                                                    \
      (uint32_t unit, uint32_t texture, int32_t level, uint8_t layered, int32_t layer, uint32_t access, uint32_t format))                  \
    X(void, GenBuffers, (int32_t count, uint32_t *buffers))                                                                                \
    X(void, DeleteBuffers, (int32_t count, const uint32_t *buffers))                                                                       \
    X(void, BindBuffer, (uint32_t target, uint32_t buffer))                                                                                \
    X(void, BindBufferBase, (uint32_t target, uint32_t index, uint32_t buffer))                                                            \
    X(void, BindBufferRange, (uint32_t target, uint32_t index, uint32_t buffer, ptrdiff_t start, ptrdiff_t size))                          \
    X(void, BufferData, (uint32_t target, ptrdiff_t size, const void *data, uint32_t usage))                                               \
    X(uint32_t, CreateShader, (uint32_t type))                                                                                             \
    X(void, ShaderSource, (uint32_t shader, int32_t count, const char *const *strings, const int32_t *lengths))                            \
    X(void, CompileShader, (uint32_t shader))                                                                                              \
    X(void, GetShaderInfoLog, (uint32_t shader, int32_t size, int32_t *length, char *log))                                                 \
    X(void, DeleteShader, (uint32_t shader))                                                                                               \
    X(uint32_t, CreateProgram, (void))                                                                                                     \
    X(void, AttachShader, (uint32_t program, uint32_t shader))                                                                             \
    X(void, LinkProgram, (uint32_t program))                                                                                               \
    X(void, GetProgramiv, (uint32_t program, uint32_t name, int32_t *values))                                                              \
    X(void, GetProgramInfoLog, (uint32_t program, int32_t size, int32_t *length, char *log))                                               \
    X(void, DeleteProgram, (uint32_t program))                                                                                             \
    X(void, UseProgram, (uint32_t program))                                                                                                \
    X(void, Uniform1i, (int32_t location, int32_t x))                                                                                      \
    X(void, Uniform2i, (int32_t location, int32_t x, int32_t y))                                                                           \
    X(void, DispatchCompute, (uint32_t x, uint32_t y, uint32_t z))                                                                         \
    X(void, MemoryBarrier, (uint32_t barriers))

#define SISB__GL_TYPE(result, name, parameters) typedef result(SISB__GL_API *sisb__gl##name) parameters;
SISB__GL_FUNCTIONS(SISB__GL_TYPE)
#undef SISB__GL_TYPE

// The textures that are kept between bakes
enum
{
    sisb__gpu_image,     // The 8 bit image, before it turns into heights
    sisb__gpu_heights,   // The heights before the blur
    sisb__gpu_temp,      // Between the two directions of the blur
    sisb__gpu_blurred,   // The heights after the blur
    sisb__gpu_occlusion, // A copy of "occlusionMap"
    sisb__gpu_output,    // The SSBUMP, when it goes to memory
    sisb__gpu_sums,      // With sisb_search_sweep: the light above the horizon of each pixel, and ambient light in alpha
    sisb__gpu_nodes,     // With sisb_search_sweep: the points of the hulls of the directions that are being worked on
    sisb__gpu_texture_count,
};

struct sisb_gpu
{
    // With a prefix, because windows.h and OpenGL loaders have macros with the plain names
#define SISB__GL_MEMBER(result, name, parameters) sisb__gl##name gl_##name;
    SISB__GL_FUNCTIONS(SISB__GL_MEMBER)
#undef SISB__GL_MEMBER

    uint32_t convertProgram;
    uint32_t copyProgram;
    uint32_t blurProgram;
    uint32_t hullProgram;
    uint32_t lightProgram;
    uint32_t bakeProgram;
    uint32_t buffers[6]; // The settings, the three tables of the bake shader, and the two tables of a sweep
    uint32_t sampler;    // Reads single pixels from a texture of the caller, whatever its own filter is
    uint32_t textures[sisb__gpu_texture_count];
    int32_t sizes[sisb__gpu_texture_count][2];
    int32_t maxTextureSize;
    int64_t maxTableSize;
    int32_t taskSize;    // SISB__GPU_TASK_SIZE. The tests make it smaller
    int32_t sweepPoints; // SISB__GPU_SWEEP_POINTS. The tests make it smaller
    int hasHeights;
    char error[1024];
};

// The order matches "Settings" in the bake shader. The size has to be a multiple of 16 bytes.
typedef struct
{
    int32_t width, height, wrapEdge, valveMode;
    int32_t addLight, addAmbient, sharedSearch, fadedAmbient;
    int32_t useMap, occlusionInAlpha, occlusionInColors, green;
    int32_t blue, directionCount, distanceCount, ambientDirectionCount;
    int32_t ambientDistanceCount, sweepLight, sweepAmbient;
    float relief, shadow, brightness;
    float occlusionStrength;
    float unused;
} sisb__gpu_settings;

// Where to look in one direction at one distance: whole pixels, and how far it is to the next one
typedef struct
{
    int32_t x, y;
    float partX, partY;
} sisb__gpu_offset;

typedef struct
{
    float slopeScale;
    float lift;
    float weight; // How much the light above the horizon counts after this step, when ambient occlusion fades out
    float unused;
} sisb__gpu_distance;

// One direction of a sweep, which is what sisb__sweep and sisb__sweep_pass know about it. The order matches "Sweep" in the
// shaders. The size has to be a multiple of 16 bytes.
typedef struct
{
    int32_t turned, look;
    int32_t slots; // How many tracks have a pixel next to them
    int32_t firstTrack;
    int32_t before;      // How many visits come before the first row
    int32_t total;       // How many visits there are
    int32_t visitBase;   // Where its visits start in the table
    int32_t nodeBase;    // Where its points start in the texture
    int32_t borderBase;  // With sisb_edge_clamp: where the points of the track along its border start in the texture
    int32_t borderPixel; // With sisb_edge_clamp: the pixel of each row that the track along the border takes its height from
    int32_t unused[2];
    float firstTime; // Before every visit. That is where the points under every hull are
    float flip;      // -1 turns the heights over, for a negative relief
    float scale, relief;
    float dirSide, dirMain;
    float up, unusedFloat;
    float across[4], lowest[4], level[4], perSurface[4]; // From sisb__direction_light. "level" is "fixed", which shaders cannot say
} sisb__gpu_sweep;

// One row that the tracks of a direction visit. The order matches "Visit" in the shaders.
typedef struct
{
    int32_t y;     // The row of the image that the tracks run over
    int32_t shift; // The hull of track j is this many places further, and around the end
    int32_t enter; // With sisb_edge_clamp: how many tracks come in from the left, or minus how many from the right
    float t;
    float part; // How far the tracks are on the way from one pixel to the next
    float unused[3];
} sisb__gpu_visit;

// NOTE: the shaders are lists of lines, because compilers limit the length of a string.

// clang-format off
static const char *const sisb__convert_shader[] = {
    "#version 430 core\n",
    "layout(local_size_x = 8, local_size_y = 8) in;\n",
    "layout(binding = 0) uniform usampler2D image;\n",
    "layout(binding = 0, r32f) writeonly uniform image2D result;\n",
    "layout(location = 0) uniform int source;\n",
    "void main() {\n",
    "    ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);\n",
    "    if (any(greaterThanEqual(pixel, textureSize(image, 0)))) return;\n",
    "    uint c = texelFetch(image, pixel, 0).r;\n",
    "    vec3 color = vec3(c & 255u, (c >> 8) & 255u, (c >> 16) & 255u);\n",
    "    precise float height = 0.21 * color.r + 0.72 * color.g + 0.07 * color.b;\n",
    "    if (source == 1) height = color.r;\n",
    "    if (source == 2) height = float(c >> 24);\n",
    "    imageStore(result, pixel, vec4(height * (1.0 / 255.0)));\n",
    "}\n",
};
// clang-format on

// clang-format off
static const char *const sisb__copy_shader[] = {
    "#version 430 core\n",
    "layout(local_size_x = 8, local_size_y = 8) in;\n",
    "layout(binding = 0) uniform sampler2D heights;\n",
    "layout(binding = 0, r32f) writeonly uniform image2D result;\n",
    "void main() {\n",
    "    ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);\n",
    "    if (any(greaterThanEqual(pixel, textureSize(heights, 0)))) return;\n",
    "    imageStore(result, pixel, vec4(texelFetch(heights, pixel, 0).r));\n",
    "}\n",
};
// clang-format on

// clang-format off
static const char *const sisb__blur_shader[] = {
    "#version 430 core\n",
    "// One invocation walks a whole row or column with a running sum. The sum is two floats, \"sum\" and the small part that it\n",
    "// cannot hold, because not every GPU has fast doubles.\n",
    "layout(local_size_x = 64) in;\n",
    "layout(binding = 0) uniform sampler2D heights;\n",
    "layout(binding = 0, r32f) writeonly uniform image2D result;\n",
    "layout(location = 0) uniform int firstLine;\n",
    "layout(location = 1) uniform int radius;\n",
    "layout(location = 2) uniform int vertical;\n",
    "layout(location = 3) uniform int wrapEdge;\n",
    "precise float sum = 0.0;\n",
    "precise float rest = 0.0;\n",
    "float heightAt(int i, int line, int count) {\n",
    "    i = wrapEdge != 0 ? (i + count) % count : clamp(i, 0, count - 1);\n",
    "    return texelFetch(heights, vertical != 0 ? ivec2(line, i) : ivec2(i, line), 0).r;\n",
    "}\n",
    "void add(float value) {\n",
    "    precise float next = sum + value;\n",
    "    precise float added = next - sum;\n",
    "    precise float lost = (sum - (next - added)) + (value - added);\n",
    "    rest += lost;\n",
    "    precise float total = next + rest;\n",
    "    rest = rest - (total - next);\n",
    "    sum = total;\n",
    "}\n",
    "void main() {\n",
    "    ivec2 size = textureSize(heights, 0);\n",
    "    int line = firstLine + int(gl_GlobalInvocationID.x);\n",
    "    int count = vertical != 0 ? size.y : size.x;\n",
    "    if (line >= (vertical != 0 ? size.x : size.y)) return;\n",
    "    for (int i = -radius - 1; i < radius; ++i) add(heightAt(i, line, count));\n",
    "    for (int i = 0; i < count; ++i) {\n",
    "        add(heightAt(i + radius, line, count));\n",
    "        add(-heightAt(i - radius - 1, line, count));\n",
    "        float height = (sum + rest) * (1.0 / float(radius * 2 + 1));\n",
    "        imageStore(result, vertical != 0 ? ivec2(line, i) : ivec2(i, line), vec4(height));\n",
    "    }\n",
    "}\n",
};
// clang-format on

// clang-format off
#define SISB__GPU_SKY_LINES                                                                                                                \
    "const float MAX_SLOPE = 10000.0;\n",                                                                                                  \
    "\n",                                                                                                                                  \
    "float clampSlope(float slope) { return min(max(slope, -MAX_SLOPE), MAX_SLOPE); }\n",                                                  \
    "\n",                                                                                                                                  \
    "float angleFromUp(float slope) {\n",                                                                                                  \
    "    float size = abs(slope);\n",                                                                                                      \
    "    float z = min(size, 1.0) / max(size, 1.0);\n",                                                                                    \
    "    float z2 = z * z;\n",                                                                                                             \
    "    float p = 0.00737396;\n",                                                                                                         \
    "    p = p * z2 - 0.03551975;\n",                                                                                                      \
    "    p = p * z2 + 0.08216761;\n",                                                                                                      \
    "    p = p * z2 - 0.13398791;\n",                                                                                                      \
    "    p = p * z2 + 0.19861854;\n",                                                                                                      \
    "    p = p * z2 - 0.33325395;\n",                                                                                                      \
    "    float angle = z + z * z2 * p;\n",                                                                                                 \
    "    angle = size > 1.0 ? angle : 1.57079633 - angle;\n",                                                                              \
    "    return slope < 0.0 ? 3.14159265 - angle : angle;\n",                                                                              \
    "}\n",                                                                                                                                 \
    "\n",                                                                                                                                  \
    "float skyAmbient(float surface, float horizon) {\n",                                                                                  \
    "    float c2 = 1.0 / (1.0 + horizon * horizon);\n",                                                                                   \
    "    return 0.5 * (c2 - surface * (angleFromUp(horizon) - horizon * c2));\n",                                                          \
    "}\n"
// clang-format on

// clang-format off
static const char *const sisb__bake_shader[] = {
    "#version 430 core\n",
    "layout(local_size_x = 8, local_size_y = 8) in;\n",
    "layout(binding = 0) uniform sampler2D heights;\n",
    "layout(binding = 1) uniform sampler2D occlusionMap;\n",
    "layout(binding = 0, rgba8) writeonly uniform image2D result;\n",
    "layout(binding = 1, rgba32f) readonly uniform image2D sums;\n",
    "layout(location = 0) uniform ivec2 firstPixel;\n",
    "layout(location = 1) uniform ivec2 endPixel;\n",
    "// The same order as sisb__gpu_settings\n",
    "layout(std140, binding = 0) uniform Settings {\n",
    "    int width, height, wrapEdge, valveMode;\n",
    "    int addLight, addAmbient, sharedSearch, fadedAmbient;\n",
    "    int useMap, occlusionInAlpha, occlusionInColors, green;\n",
    "    int blue, directionCount, distanceCount, ambientDirectionCount;\n",
    "    int ambientDistanceCount, sweepLight, sweepAmbient;\n",
    "    float relief, shadow, brightness;\n",
    "    float occlusionStrength;\n",
    "};\n",
    "// Tables for both searches, with the one for ambient occlusion last. \"offsets\" has one for each distance in each direction.\n",
    "struct Offset { ivec2 pixels; vec2 part; };\n",
    "struct Distance { float slopeScale, lift, weight, unused; };\n",
    "layout(std430, binding = 0) readonly buffer Offsets { Offset offsets[]; };\n",
    "layout(std430, binding = 1) readonly buffer Distances { Distance distances[]; };\n",
    "layout(std430, binding = 2) readonly buffer Directions { vec2 directions[]; };\n",
    "\n",
    SISB__GPU_SKY_LINES,
    "\n",
    "const vec3 BASIS[3] = vec3[3](vec3(0.81649658, 0.0, 0.57735027),\n",
    "                              vec3(-0.40824829, 0.70710678, 0.57735027),\n",
    "                              vec3(-0.40824829, -0.70710678, 0.57735027));\n",
    "\n",
    "float skyLight(float across, float up, float surface, float horizon) {\n",
    "    float c = 1.0 / sqrt(1.0 + horizon * horizon);\n",
    "    float s = horizon * c;\n",
    "    float rest = s > 0.0 ? c * c / (1.0 + s) : 1.0 - s;\n",
    "    return ((across - surface * up) * c * c * c + up * rest * (1.0 + s + s * s) -\n",
    "            surface * across * rest * rest * (2.0 + s)) * (1.0 / 3.0);\n",
    "}\n",
    "\n",
    "float heightAt(ivec2 pixel) {\n",
    "    ivec2 size = ivec2(width, height);\n",
    "    pixel = wrapEdge != 0 ? (pixel + size) % size : clamp(pixel, ivec2(0), size - 1);\n",
    "    return texelFetch(heights, pixel, 0).r;\n",
    "}\n",
    "\n",
    "// The slope up to a height, blended from four pixels. The filter of the GPU is not exact enough for this. The texture\n",
    "// coordinate is the corner between the four, and the wrap mode of the texture takes care of the edges.\n",
    "float slopeTo(ivec2 pixel, float center, int index, float slopeScale) {\n",
    "    Offset offset = offsets[index];\n",
    "    vec4 four = textureGather(heights, vec2(pixel + offset.pixels + 1) / vec2(width, height));\n",
    "    vec2 b = offset.part;\n",
    "    vec2 a = 1.0 - b;\n",
    "    vec4 weights = vec4(a.x * b.y, b.x * b.y, b.x * a.y, a.x * a.y) * slopeScale;\n",
    "    return (four.w * weights.w + four.z * weights.z) + (four.x * weights.x + four.y * weights.y) - center * slopeScale;\n",
    "}\n",
    "\n",
    "void main() {\n",
    "    ivec2 pixel = firstPixel + ivec2(gl_GlobalInvocationID.xy);\n",
    "    if (any(greaterThanEqual(pixel, endPixel))) return;\n",
    "\n",
    "    float center = texelFetch(heights, pixel, 0).r;\n",
    "    vec2 slope = vec2(heightAt(pixel + ivec2(1, 0)) - heightAt(pixel - ivec2(1, 0)),\n",
    "                      heightAt(pixel + ivec2(0, 1)) - heightAt(pixel - ivec2(0, 1)));\n",
    "    slope.x = clampSlope(slope.x * 0.5 * relief);\n",
    "    slope.y = clampSlope(slope.y * 0.5 * relief);\n",
    "\n",
    "    // The light from the sky that nothing blocks, and what it would be with only the surface itself in the way.\n",
    "    // The last one is for ambient occlusion.\n",
    "    vec4 open = vec4(0.0);\n",
    "    vec4 all = vec4(0.0);\n",
    "\n",
    "    for (int d = 0; d < directionCount; ++d) {\n",
    "        vec2 direction = directions[d];\n",
    "        float horizon = -MAX_SLOPE;\n",
    "        float valveHorizon = -MAX_SLOPE;\n",
    "        for (int i = 0; i < distanceCount; ++i) {\n",
    "            float s = slopeTo(pixel, center, d * distanceCount + i, distances[i].slopeScale);\n",
    "            horizon = max(s, horizon);\n",
    "            valveHorizon = max(s - distances[i].lift, valveHorizon);\n",
    "        }\n",
    "        float surface = clampSlope(dot(direction, slope));\n",
    "        horizon = clampSlope(max(horizon, surface));\n",
    "\n",
    "        for (int c = 0; addLight != 0 && c < 3; ++c) {\n",
    "            float across = dot(direction, BASIS[c].xy);\n",
    "            float up = BASIS[c].z;\n",
    "            float lowest = -across / up;\n",
    "            if (valveMode != 0) {\n",
    "                float start = max(lowest, 0.0);\n",
    "                open[c] += up * skyAmbient(lowest, clampSlope(max(valveHorizon, start)));\n",
    "                all[c] += up * skyAmbient(lowest, start);\n",
    "            } else {\n",
    "                if (sweepLight == 0) open[c] += skyLight(across, up, surface, max(horizon, lowest));\n",
    "                all[c] += skyLight(across, up, surface, max(surface, lowest));\n",
    "            }\n",
    "        }\n",
    "        if (addAmbient != 0 && sharedSearch != 0) {\n",
    "            open.w += skyAmbient(surface, horizon);\n",
    "            all.w += skyAmbient(surface, surface);\n",
    "        }\n",
    "    }\n",
    "\n",
    "    // Ambient occlusion with a search of its own\n",
    "    for (int d = 0; d < ambientDirectionCount; ++d) {\n",
    "        float surface = clampSlope(dot(directions[directionCount + d], slope));\n",
    "        float horizon = surface;\n",
    "        float ambient = skyAmbient(surface, surface);\n",
    "        int last = distanceCount + ambientDistanceCount;\n",
    "        all.w += ambient;\n",
    "        if (fadedAmbient != 0) open.w += distances[last].weight * ambient;\n",
    "        for (int i = 0; i < ambientDistanceCount; ++i) {\n",
    "            Distance distance = distances[distanceCount + i];\n",
    "            int index = directionCount * distanceCount + d * ambientDistanceCount + i;\n",
    "            horizon = max(slopeTo(pixel, center, index, distance.slopeScale), horizon);\n",
    "            if (fadedAmbient != 0) open.w += distance.weight * skyAmbient(surface, clampSlope(horizon));\n",
    "        }\n",
    "        if (fadedAmbient == 0) open.w += skyAmbient(surface, clampSlope(horizon));\n",
    "    }\n",
    "\n",
    "    // With sisb_search_sweep the light above the horizon was added up before, and the loops above had no distances\n",
    "    if (sweepLight != 0) open.rgb = imageLoad(sums, pixel).rgb;\n",
    "    if (sweepAmbient != 0) open.w = imageLoad(sums, pixel).a;\n",
    "\n",
    "    float occlusion = 1.0;\n",
    "    if (occlusionInAlpha != 0 || occlusionInColors != 0) {\n",
    "        if (useMap != 0) occlusion = texelFetch(occlusionMap, pixel, 0).r;\n",
    "        else if (all.w > 0.0) occlusion = open.w / all.w;\n",
    "        occlusion = min(max(occlusion, 0.0), 1.0);\n",
    "        // pow is undefined for 0 to the power of 0, which has to be 1 here\n",
    "        if (occlusionStrength == 0.0) occlusion = 1.0;\n",
    "        else if (occlusionStrength != 1.0) occlusion = occlusion > 0.0 ? pow(occlusion, occlusionStrength) : 0.0;\n",
    "    }\n",
    "\n",
    "    float invLength = 1.0 / sqrt(1.0 + slope.x * slope.x + slope.y * slope.y);\n",
    "    vec3 color;\n",
    "    for (int c = 0; c < 3; ++c) {\n",
    "        float light = (BASIS[c].z - slope.x * BASIS[c].x - slope.y * BASIS[c].y) * invLength;\n",
    "        if (addLight != 0 && light > 0.0) {\n",
    "            float visible = all[c] > 0.0 ? min(open[c] / all[c], 1.0) : 1.0;\n",
    "            light *= 1.0 + shadow * (visible - 1.0);\n",
    "        }\n",
    "        if (occlusionInColors != 0) light *= occlusion;\n",
    "        color[c] = light * brightness;\n",
    "    }\n",
    "    vec4 pixelColor = vec4(color.r, color[green], color[blue], occlusionInAlpha != 0 ? occlusion : 1.0);\n",
    "    // Round like the CPU version, instead of leaving it to the GPU\n",
    "    imageStore(result, pixel, floor(min(max(pixelColor, 0.0), 1.0) * 255.0 + 0.5) / 255.0);\n",
    "}\n",
};
// clang-format on

// clang-format off
#define SISB__GPU_SWEEP_LINES                                                                                                              \
    "// The same order as sisb__gpu_sweep and sisb__gpu_visit\n",                                                                          \
    "struct Sweep {\n",                                                                                                                    \
    "    int turned, look, slots, firstTrack;\n",                                                                                          \
    "    int before, total, visitBase, nodeBase;\n",                                                                                       \
    "    int borderBase, borderPixel, unused0, unused1;\n",                                                                                \
    "    float firstTime, flip, scale, relief;\n",                                                                                         \
    "    float dirSide, dirMain, up, unused2;\n",                                                                                          \
    "    vec4 across, lowest, level, perSurface;\n",                                                                                       \
    "};\n",                                                                                                                                \
    "struct Visit { int y, shift, enter; float t, part, unused0, unused1, unused2; };\n",                                                  \
    "layout(std430, binding = 0) readonly buffer Sweeps { Sweep sweeps[]; };\n",                                                           \
    "layout(std430, binding = 1) readonly buffer Visits { Visit visits[]; };\n",                                                           \
    "layout(location = 0) uniform ivec2 nodeLayout; // Where a point is in the texture: a mask for x and a shift for y\n",                 \
    "layout(location = 1) uniform int wrapEdge;\n",                                                                                        \
    "layout(location = 2) uniform int firstSweep; // The first direction of this task\n",                                                  \
    "\n",                                                                                                                                  \
    "// A point of a hull is named by the visit that added it. Below zero it is one of the four points under every hull, and from\n",      \
    "// BORDER on it belongs to the track along the border.\n",                                                                            \
    "const int BORDER = 8388608;\n",                                                                                                       \
    "Sweep sweep;\n",                                                                                                                      \
    "\n",                                                                                                                                  \
    "// Where the point of a track and a visit is. The track along the border has the column after the last track, and its points\n",      \
    "// are in a place of their own, where they stay while the other tracks of its direction are walked.\n",                               \
    "ivec2 nodeAt(int visit, int column) {\n",                                                                                             \
    "    int index = column < sweep.slots ? sweep.nodeBase + visit * sweep.slots + column : sweep.borderBase + visit;\n",                  \
    "    return ivec2(index & nodeLayout.x, index >> nodeLayout.y);\n",                                                                    \
    "}\n",                                                                                                                                 \
    "\n",                                                                                                                                  \
    "float timeOf(int point) {\n",                                                                                                         \
    "    int visit = point & (BORDER - 1);\n",                                                                                             \
    "    if (point < 0) return sweep.firstTime;\n",                                                                                        \
    "    return visit >= sweep.before ? float(visit - sweep.before) : visits[sweep.visitBase + visit].t;\n",                               \
    "}\n"
// clang-format on

// clang-format off
static const char *const sisb__hull_shader[] = {
    "#version 430 core\n",
    "// The first half of sisb_search_sweep. One invocation walks one track of one direction over the rows and keeps its hull, like\n",
    "// sisb__hulls_advance. A point never changes once it is in a hull, so a hull is a chain here: \"nodes\" has for every track and\n",
    "// visit the height and the name of the point under the one that was added there. That is its tangent point, which is also what\n",
    "// the pixels need afterward.\n",
    "layout(local_size_x = 64) in;\n",
    "layout(binding = 0) uniform sampler2D heights;\n",
    "layout(binding = 1, rg32f) uniform image2D nodes;\n",
    SISB__GPU_SWEEP_LINES,
    "layout(location = 3) uniform ivec2 visitRange; // The visits of this task\n",
    "layout(location = 4) uniform ivec2 tracks;     // The first track of this task, and 1 for only the track along the border\n",
    "\n",
    "const float HEIGHT_LIMIT = 1.0e12;\n",
    "const float LOWEST[4] = float[4](-1.0e24, -2.0e24, -4.0e24, -8.0e24);\n",
    "struct Point { float h, t; int name; };\n",
    "int slot;\n",
    "\n",
    "float heightAt(int side, int row) {\n",
    "    return texelFetch(heights, sweep.turned != 0 ? ivec2(row, side) : ivec2(side, row), 0).r * sweep.flip;\n",
    "}\n",
    "\n",
    "// Also turns NaN into a number\n",
    "float limited(float height) {\n",
    "    height = height < HEIGHT_LIMIT ? height : HEIGHT_LIMIT;\n",
    "    return height > -HEIGHT_LIMIT ? height : -HEIGHT_LIMIT;\n",
    "}\n",
    "\n",
    "float borderHeight(Visit visit) { return limited(heightAt(sweep.borderPixel, visit.y)); }\n",
    "\n",
    "// The height of this track in one row, like sisb__track_row\n",
    "float trackHeight(Visit visit) {\n",
    "    if (slot == sweep.slots) return borderHeight(visit);\n",
    "    int track = slot - visit.shift;\n",
    "    track += (track < 0 ? sweep.slots : 0) + sweep.firstTrack;\n",
    "    int left = track - 1, right = track;\n",
    "    if (wrapEdge != 0) {\n",
    "        right = right == sweep.slots ? 0 : right;\n",
    "    } else {\n",
    "        left = max(left, 0);\n",
    "        right = min(right, sweep.slots - 2);\n",
    "    }\n",
    "    float a = heightAt(left, visit.y), b = heightAt(right, visit.y);\n",
    "    // The same number as on the CPU, see \"steeper\"\n",
    "    precise float height = a + (b - a) * visit.part;\n",
    "    return limited(height);\n",
    "}\n",
    "\n",
    "Point pointOf(vec2 node) { return Point(node.x, timeOf(int(node.y)), int(node.y)); }\n",
    "\n",
    "// The point under one in its hull\n",
    "Point under(Point point) {\n",
    "    if (point.name < 0) {\n",
    "        int next = min(-point.name, 3);\n",
    "        return Point(LOWEST[next], sweep.firstTime, -next - 1);\n",
    "    }\n",
    "    int column = point.name >= BORDER ? sweep.slots : slot;\n",
    "    return pointOf(imageLoad(nodes, nodeAt(point.name & (BORDER - 1), column)).xy);\n",
    "}\n",
    "\n",
    "// Whether the line from the height z at the time t up to the point a is steeper than the one up to the point b. \"precise\"\n",
    "// makes these the same numbers as on the CPU, because the last bit can decide which points stay in a hull.\n",
    "bool steeper(Point a, Point b, float z, float t) {\n",
    "    precise float left = (b.h - z) * (t - a.t);\n",
    "    precise float right = (a.h - z) * (t - b.t);\n",
    "    return left < right;\n",
    "}\n",
    "\n",
    "void store(int visit, Point point) { imageStore(nodes, nodeAt(visit, slot), vec4(point.h, float(point.name), 0.0, 0.0)); }\n",
    "\n",
    "void main() {\n",
    "    sweep = sweeps[firstSweep + int(gl_GlobalInvocationID.y)];\n",
    "    bool border = tracks.y != 0;\n",
    "    slot = border ? sweep.slots : tracks.x + int(gl_GlobalInvocationID.x);\n",
    "    if (border ? gl_GlobalInvocationID.x != 0u : slot >= sweep.slots) return;\n",
    "    int own = border ? BORDER : 0;\n",
    "    int n = visitRange.x;\n",
    "    int end = min(visitRange.y, sweep.total);\n",
    "\n",
    "    if (n == 0 && wrapEdge != 0) {\n",
    "        // What the track passed before the first row, like the start of sisb__sweep_pass: backward, and only the points that\n",
    "        // are higher than everything after them. Each one leads to the next newer one, like in sisb__hull_add_before.\n",
    "        float highest = -3.0e38;\n",
    "        Point top = Point(0.0, 0.0, -1);\n",
    "        int count = 0;\n",
    "        for (int i = sweep.before - 1; i >= 0; --i) {\n",
    "            Visit visit = visits[sweep.visitBase + i];\n",
    "            float z = trackHeight(visit);\n",
    "            if (!(z > highest)) continue;\n",
    "            highest = z;\n",
    "            while (count >= 2) {\n",
    "                Point below = pointOf(imageLoad(nodes, nodeAt(top.name, slot)).xy);\n",
    "                precise float left = (top.h - z) * (below.t - visit.t);\n",
    "                precise float right = (below.h - z) * (top.t - visit.t);\n",
    "                if (left > right) break;\n",
    "                top = below;\n",
    "                --count;\n",
    "            }\n",
    "            store(i, top);\n",
    "            top = Point(z, visit.t, i);\n",
    "            ++count;\n",
    "        }\n",
    "        // Like sisb__hull_turn: now each one leads to the one before it\n",
    "        Point older = Point(LOWEST[0], sweep.firstTime, -1);\n",
    "        for (int i = 0; i < count; ++i) {\n",
    "            Point newer = pointOf(imageLoad(nodes, nodeAt(top.name, slot)).xy);\n",
    "            store(top.name, older);\n",
    "            older = top;\n",
    "            top = newer;\n",
    "        }\n",
    "        n = sweep.before;\n",
    "    }\n",
    "\n",
    "    // The newest point of the hull, the one under it and the one under that\n",
    "    Point newest, tangent, third;\n",
    "    if (n == 0) {\n",
    "        newest = Point(LOWEST[0], sweep.firstTime, -1);\n",
    "    } else {\n",
    "        Visit visit = visits[sweep.visitBase + n - 1];\n",
    "        newest = Point(trackHeight(visit), visit.t, own + n - 1);\n",
    "    }\n",
    "    tangent = under(newest);\n",
    "    third = under(tangent);\n",
    "\n",
    "    for (; n < end; ++n) {\n",
    "        Visit visit = visits[sweep.visitBase + n];\n",
    "        if (visit.enter != 0 && !border) {\n",
    "            int track = slot - visit.shift;\n",
    "            track += track < 0 ? sweep.slots : 0;\n",
    "            if (visit.enter > 0 ? track < visit.enter : track >= sweep.slots + visit.enter) {\n",
    "                // This track comes in from the side, where every row repeats its border pixel. It takes over the hull of the\n",
    "                // track that runs along the border.\n",
    "                newest = Point(borderHeight(visits[sweep.visitBase + n - 1]), newest.t, BORDER + n - 1);\n",
    "                tangent = under(newest);\n",
    "                third = under(tangent);\n",
    "            }\n",
    "        }\n",
    "\n",
    "        float z = trackHeight(visit);\n",
    "        float t = visit.t;\n",
    "        if (steeper(newest, tangent, z, t)) {\n",
    "            // The newest point is the tangent point, so the hull grows\n",
    "            third = tangent;\n",
    "            tangent = newest;\n",
    "        } else if (!steeper(tangent, third, z, t)) {\n",
    "            // Like sisb__hull_refill\n",
    "            tangent = third;\n",
    "            for (int i = 0; i <= sweep.total; ++i) {\n",
    "                third = under(tangent);\n",
    "                if (steeper(tangent, third, z, t)) break;\n",
    "                tangent = third;\n",
    "            }\n",
    "        }\n",
    "        store(n, tangent);\n",
    "        newest = Point(z, t, own + n);\n",
    "    }\n",
    "}\n",
};
// clang-format on

// clang-format off
static const char *const sisb__light_shader[] = {
    "#version 430 core\n",
    "// The second half of sisb_search_sweep: adds the light above the horizon of each pixel to \"sums\" for some directions, from what\n",
    "// the tracks next to the pixel found. Like sisb__sweep_rise_row, sisb__sweep_light_row and sisb__sweep_ambient_row.\n",
    "layout(local_size_x = 8, local_size_y = 8) in;\n",
    "layout(binding = 0) uniform sampler2D heights;\n",
    "layout(binding = 0, rgba32f) uniform image2D sums;\n",
    "layout(binding = 1, rg32f) readonly uniform image2D nodes;\n",
    SISB__GPU_SWEEP_LINES,
    "layout(location = 3) uniform ivec2 firstPixel;\n",
    "layout(location = 4) uniform ivec2 endPixel;\n",
    "layout(location = 5) uniform ivec2 sweepCount; // How many directions, and 1 to add to the sums that are there\n",
    "layout(location = 6) uniform ivec2 adds;       // 1 for light in red, green and blue, and 1 for ambient light in alpha\n",
    "\n",
    SISB__GPU_SKY_LINES,
    "\n",
    "float heightAt(ivec2 pixel) {\n",
    "    ivec2 size = textureSize(heights, 0);\n",
    "    pixel = wrapEdge != 0 ? (pixel + size) % size : clamp(pixel, ivec2(0), size - 1);\n",
    "    return texelFetch(heights, pixel, 0).r;\n",
    "}\n",
    "\n",
    "// What a track found in one row: the height of its tangent point and its name\n",
    "vec2 found(int n, Visit visit, int track) {\n",
    "    int column = visit.shift + track - sweep.firstTrack;\n",
    "    return imageLoad(nodes, nodeAt(n, column >= sweep.slots ? column - sweep.slots : column)).xy;\n",
    "}\n",
    "\n",
    "void main() {\n",
    "    ivec2 pixel = firstPixel + ivec2(gl_GlobalInvocationID.xy);\n",
    "    if (any(greaterThanEqual(pixel, endPixel))) return;\n",
    "    ivec2 size = textureSize(heights, 0);\n",
    "    sweep = sweeps[firstSweep];\n",
    "    float relief = sweep.relief;\n",
    "\n",
    "    // The pixels left, right, above and below. \"steps\" is how far up it is to each.\n",
    "    float z = heightAt(pixel) * sweep.flip;\n",
    "    vec4 around = vec4(heightAt(pixel - ivec2(1, 0)), heightAt(pixel + ivec2(1, 0)),\n",
    "                       heightAt(pixel - ivec2(0, 1)), heightAt(pixel + ivec2(0, 1))) * sweep.flip;\n",
    "    vec2 slope = vec2(clampSlope((around.y - around.x) * 0.5 * relief), clampSlope((around.w - around.z) * 0.5 * relief));\n",
    "    vec4 steps = (around - z) * relief;\n",
    "\n",
    "    // Every direction is added on its own, so that the sums do not depend on how many directions go together\n",
    "    vec4 light = sweepCount.y != 0 ? imageLoad(sums, pixel) : vec4(0.0);\n",
    "    for (int i = 0; i < sweepCount.x; ++i) {\n",
    "        sweep = sweeps[firstSweep + i];\n",
    "        bool turned = sweep.turned != 0;\n",
    "        int side = turned ? pixel.y : pixel.x;\n",
    "        int row = turned ? pixel.x : pixel.y;\n",
    "        int sideCount = turned ? size.y : size.x;\n",
    "        int rowCount = turned ? size.x : size.y;\n",
    "        int n = sweep.before + (sweep.look > 0 ? rowCount - 1 - row : row);\n",
    "        Visit visit = visits[sweep.visitBase + n];\n",
    "\n",
    "        // The tracks left and right of the pixel. With sisb_edge_wrap the first one is also the last.\n",
    "        vec2 a = found(n, visit, wrapEdge != 0 && side == 0 ? sideCount : side);\n",
    "        vec2 b = found(n, visit, side + 1);\n",
    "        float da = visit.t - timeOf(int(a.y));\n",
    "        float db = visit.t - timeOf(int(b.y));\n",
    "        float rise = (a.x - z) * db * (visit.part * sweep.scale) + (b.x - z) * da * ((1.0 - visit.part) * sweep.scale);\n",
    "        float run = da * db;\n",
    "\n",
    "        // The horizon is at least as steep as the surface at the pixel, and as the steps to its neighbors toward the light:\n",
    "        // the one in the row, and the one in the row that the tracks came from\n",
    "        float surface = clampSlope(sweep.dirSide * (turned ? slope.y : slope.x) + sweep.dirMain * (turned ? slope.x : slope.y));\n",
    "        float sideStep = steps[(turned ? 2 : 0) + (sweep.dirSide > 0.0 ? 1 : 0)];\n",
    "        float mainStep = steps[(turned ? 0 : 2) + (sweep.look > 0 ? 1 : 0)];\n",
    "        float nearest = abs(sweep.dirSide) * sideStep + abs(sweep.dirMain) * mainStep;\n",
    "        rise = rise > 0.0 ? rise : 0.0; // Also turns NaN into 0\n",
    "        rise = max(surface * run, rise);\n",
    "        rise = max(nearest * run, rise);\n",
    "        rise = min(rise, MAX_SLOPE * run);\n",
    "\n",
    "        if (adds.x != 0) {\n",
    "            float toUnit = 1.0 / sqrt(run * run + rise * rise);\n",
    "            float c = run * toUnit;\n",
    "            float s = rise * toUnit;\n",
    "            float rest = 1.0 - s;\n",
    "            float p = c * c * c;\n",
    "            float q = rest * (1.0 + s + s * s);\n",
    "            float r = rest * rest * (2.0 + s);\n",
    "            vec3 above = sweep.across.xyz * (p - surface * r) + sweep.up * (q - surface * p);\n",
    "            vec3 below = sweep.level.xyz - surface * sweep.perSurface.xyz;\n",
    "            light.rgb += mix(below, above, greaterThan(vec3(rise), sweep.lowest.xyz * run));\n",
    "        }\n",
    "        if (adds.y != 0) light.a += skyAmbient(surface, rise / run);\n",
    "    }\n",
    "    imageStore(sums, pixel, light);\n",
    "}\n",
};
// clang-format on

static int
sisb__gpu_fail(sisb_gpu *gpu, const char *reason)
{
    snprintf(gpu->error, sizeof(gpu->error), "%s", reason);
    return 0;
}

// Limited, because a lost context can return errors forever
static void
sisb__gpu_clear_errors(sisb_gpu *gpu)
{
    for (int32_t i = 0; i < 32 && gpu->gl_GetError(); ++i) {
    }
}

static int
sisb__gpu_check(sisb_gpu *gpu)
{
    uint32_t error = gpu->gl_GetError();
    if (!error) {
        return 1;
    }
    sisb__gpu_clear_errors(gpu);
    if (error == SISB__GL_OUT_OF_MEMORY) {
        return sisb__gpu_fail(gpu, "Out of GPU memory");
    }
    snprintf(gpu->error, sizeof(gpu->error), "OpenGL error 0x%04X", (unsigned int)error);
    return 0;
}

// The OpenGL state that belongs to the caller
typedef struct
{
    int32_t program;
    int32_t activeTexture;
    int32_t textures[2];
    int32_t samplers[2];
    int32_t images[2][6]; // The name, level, layered, layer, access and format
    int32_t packBuffer;
    int32_t unpackBuffer;
    int32_t pack[6];
    int32_t unpack[6];
    int32_t uniformBuffer;
    int32_t storageBuffer;
    int32_t bound[4]; // The same slots as "buffers" in sisb_gpu
    int64_t ranges[4][2];
} sisb__gpu_state;

static void
sisb__gpu_begin(sisb_gpu *gpu, sisb__gpu_state *state)
{
    gpu->error[0] = 0;
    sisb__gpu_clear_errors(gpu);

    memset(state, 0, sizeof(*state));
    gpu->gl_GetIntegerv(SISB__GL_CURRENT_PROGRAM, &state->program);
    gpu->gl_GetIntegerv(SISB__GL_ACTIVE_TEXTURE, &state->activeTexture);
    for (uint32_t i = 0; i < 2; ++i) {
        gpu->gl_ActiveTexture(SISB__GL_TEXTURE0 + i);
        gpu->gl_GetIntegerv(SISB__GL_TEXTURE_BINDING_2D, &state->textures[i]);
        gpu->gl_GetIntegerv(SISB__GL_SAMPLER_BINDING, &state->samplers[i]);
        gpu->gl_BindSampler(i, 0);
    }
    gpu->gl_ActiveTexture(SISB__GL_TEXTURE0);
    for (uint32_t unit = 0; unit < 2; ++unit) {
        for (uint32_t i = 0; i < 5; ++i) {
            gpu->gl_GetIntegeri_v(SISB__GL_IMAGE_BINDING_NAME + i, unit, &state->images[unit][i]);
        }
        gpu->gl_GetIntegeri_v(SISB__GL_IMAGE_BINDING_FORMAT, unit, &state->images[unit][5]);
    }

    gpu->gl_GetIntegerv(SISB__GL_PIXEL_PACK_BUFFER_BINDING, &state->packBuffer);
    gpu->gl_GetIntegerv(SISB__GL_PIXEL_UNPACK_BUFFER_BINDING, &state->unpackBuffer);
    gpu->gl_BindBuffer(SISB__GL_PIXEL_PACK_BUFFER, 0);
    gpu->gl_BindBuffer(SISB__GL_PIXEL_UNPACK_BUFFER, 0);
    for (uint32_t i = 0; i < 6; ++i) {
        gpu->gl_GetIntegerv(SISB__GL_PACK_SWAP_BYTES + i, &state->pack[i]);
        gpu->gl_GetIntegerv(SISB__GL_UNPACK_SWAP_BYTES + i, &state->unpack[i]);
        gpu->gl_PixelStorei(SISB__GL_PACK_SWAP_BYTES + i, i == 5 ? 4 : 0);
        gpu->gl_PixelStorei(SISB__GL_UNPACK_SWAP_BYTES + i, i == 5 ? 4 : 0);
    }

    gpu->gl_GetIntegerv(SISB__GL_UNIFORM_BUFFER_BINDING, &state->uniformBuffer);
    gpu->gl_GetIntegerv(SISB__GL_SHADER_STORAGE_BUFFER_BINDING, &state->storageBuffer);
    for (uint32_t i = 0; i < 4; ++i) {
        uint32_t name = i == 0 ? SISB__GL_UNIFORM_BUFFER_BINDING : SISB__GL_SHADER_STORAGE_BUFFER_BINDING;
        uint32_t index = i == 0 ? 0 : i - 1;
        gpu->gl_GetIntegeri_v(name, index, &state->bound[i]);
        gpu->gl_GetInteger64i_v(name + 1, index, &state->ranges[i][0]);
        gpu->gl_GetInteger64i_v(name + 2, index, &state->ranges[i][1]);
    }
}

static void
sisb__gpu_end(sisb_gpu *gpu, const sisb__gpu_state *state)
{
    for (uint32_t i = 0; i < 4; ++i) {
        uint32_t target = i == 0 ? SISB__GL_UNIFORM_BUFFER : SISB__GL_SHADER_STORAGE_BUFFER;
        uint32_t index = i == 0 ? 0 : i - 1;
        if (state->bound[i] && state->ranges[i][1] > 0) {
            gpu->gl_BindBufferRange(
                target, index, (uint32_t)state->bound[i], (ptrdiff_t)state->ranges[i][0], (ptrdiff_t)state->ranges[i][1]);
        } else {
            gpu->gl_BindBufferBase(target, index, (uint32_t)state->bound[i]);
        }
    }
    gpu->gl_BindBuffer(SISB__GL_UNIFORM_BUFFER, (uint32_t)state->uniformBuffer);
    gpu->gl_BindBuffer(SISB__GL_SHADER_STORAGE_BUFFER, (uint32_t)state->storageBuffer);

    for (uint32_t i = 0; i < 6; ++i) {
        gpu->gl_PixelStorei(SISB__GL_PACK_SWAP_BYTES + i, state->pack[i]);
        gpu->gl_PixelStorei(SISB__GL_UNPACK_SWAP_BYTES + i, state->unpack[i]);
    }
    gpu->gl_BindBuffer(SISB__GL_PIXEL_PACK_BUFFER, (uint32_t)state->packBuffer);
    gpu->gl_BindBuffer(SISB__GL_PIXEL_UNPACK_BUFFER, (uint32_t)state->unpackBuffer);

    for (uint32_t unit = 0; unit < 2; ++unit) {
        const int32_t *image = state->images[unit];
        uint8_t layered = (uint8_t)(image[2] != 0);
        gpu->gl_BindImageTexture(unit, (uint32_t)image[0], image[1], layered, image[3], (uint32_t)image[4], (uint32_t)image[5]);
    }
    for (uint32_t i = 0; i < 2; ++i) {
        gpu->gl_ActiveTexture(SISB__GL_TEXTURE0 + i);
        gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, (uint32_t)state->textures[i]);
        gpu->gl_BindSampler(i, (uint32_t)state->samplers[i]);
    }
    gpu->gl_ActiveTexture((uint32_t)state->activeTexture);
    gpu->gl_UseProgram((uint32_t)state->program);
}

// Makes one of the kept textures the right size, and leaves it bound. The contents are undefined if the size changed.
static int
sisb__gpu_resize(sisb_gpu *gpu, int32_t which, uint32_t format, int32_t w, int32_t h)
{
    if (gpu->textures[which] && gpu->sizes[which][0] == w && gpu->sizes[which][1] == h) {
        gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, gpu->textures[which]);
        return 1;
    }
    gpu->gl_DeleteTextures(1, &gpu->textures[which]);
    gpu->textures[which] = 0;
    gpu->gl_GenTextures(1, &gpu->textures[which]);
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, gpu->textures[which]);
    gpu->gl_TexStorage2D(SISB__GL_TEXTURE_2D, 1, format, w, h);
    gpu->gl_TexParameteri(SISB__GL_TEXTURE_2D, SISB__GL_TEXTURE_MIN_FILTER, SISB__GL_NEAREST);
    gpu->gl_TexParameteri(SISB__GL_TEXTURE_2D, SISB__GL_TEXTURE_MAG_FILTER, SISB__GL_NEAREST);
    if (!sisb__gpu_check(gpu)) {
        gpu->gl_DeleteTextures(1, &gpu->textures[which]);
        gpu->textures[which] = 0;
        return 0;
    }
    gpu->sizes[which][0] = w;
    gpu->sizes[which][1] = h;
    return 1;
}

static uint32_t
sisb__gpu_compile(sisb_gpu *gpu, const char *const *lines, int32_t lineCount)
{
    uint32_t shader = gpu->gl_CreateShader(SISB__GL_COMPUTE_SHADER);
    uint32_t program = gpu->gl_CreateProgram();
    gpu->gl_ShaderSource(shader, lineCount, lines, NULL);
    gpu->gl_CompileShader(shader);
    gpu->gl_AttachShader(program, shader);
    gpu->gl_LinkProgram(program);

    int32_t linked = 0;
    gpu->gl_GetProgramiv(program, SISB__GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[900] = "";
        gpu->gl_GetShaderInfoLog(shader, sizeof(log), NULL, log);
        if (!log[0]) {
            gpu->gl_GetProgramInfoLog(program, sizeof(log), NULL, log);
        }
        snprintf(gpu->error, sizeof(gpu->error), "Could not compile a shader: %s", log);
        gpu->gl_DeleteProgram(program);
        program = 0;
    }
    gpu->gl_DeleteShader(shader);
    return program;
}

static int
sisb__gpu_valid_size(sisb_gpu *gpu, int32_t w, int32_t h)
{
    if (!sisb__valid_size(w, h)) {
        return sisb__gpu_fail(gpu, "The size is not valid");
    }
    if (w > gpu->maxTextureSize || h > gpu->maxTextureSize) {
        snprintf(gpu->error,
                 sizeof(gpu->error),
                 "%dx%d is larger than the largest texture of this GPU, which is %dx%d",
                 (int)w,
                 (int)h,
                 (int)gpu->maxTextureSize,
                 (int)gpu->maxTextureSize);
        return 0;
    }
    return 1;
}

static int
sisb__gpu_upload_heights(sisb_gpu *gpu, const float *heights, int32_t w, int32_t h)
{
    gpu->hasHeights = 0;
    if (!sisb__gpu_valid_size(gpu, w, h) || !sisb__gpu_resize(gpu, sisb__gpu_heights, SISB__GL_R32F, w, h)) {
        return 0;
    }
    gpu->gl_TexSubImage2D(SISB__GL_TEXTURE_2D, 0, 0, 0, w, h, SISB__GL_RED, SISB__GL_FLOAT, heights);
    gpu->hasHeights = sisb__gpu_check(gpu);
    return gpu->hasHeights;
}

// Does the same as sisb_height_map_buffer
static int
sisb__gpu_upload_image(sisb_gpu *gpu, const uint32_t *in, int32_t w, int32_t h, sisb_height_source source)
{
    gpu->hasHeights = 0;
    if (source != sisb_height_luminance && source != sisb_height_red && source != sisb_height_alpha) {
        return sisb__gpu_fail(gpu, "The height source is not valid");
    }
    if (!sisb__gpu_valid_size(gpu, w, h) || !sisb__gpu_resize(gpu, sisb__gpu_heights, SISB__GL_R32F, w, h) ||
        !sisb__gpu_resize(gpu, sisb__gpu_image, SISB__GL_R32UI, w, h)) {
        return 0;
    }
    gpu->gl_TexSubImage2D(SISB__GL_TEXTURE_2D, 0, 0, 0, w, h, SISB__GL_RED_INTEGER, SISB__GL_UNSIGNED_INT, in);
    gpu->gl_UseProgram(gpu->convertProgram);
    gpu->gl_Uniform1i(0, source == sisb_height_red ? 1 : source == sisb_height_alpha ? 2 : 0);
    gpu->gl_BindImageTexture(0, gpu->textures[sisb__gpu_heights], 0, 0, 0, SISB__GL_WRITE_ONLY, SISB__GL_R32F);
    gpu->gl_DispatchCompute((uint32_t)(w + 7) / 8, (uint32_t)(h + 7) / 8, 1);
    gpu->gl_MemoryBarrier(SISB__GL_ALL_BARRIER_BITS);
    gpu->hasHeights = sisb__gpu_check(gpu);
    return gpu->hasHeights;
}

// Reads the size and the format of the first level of a 2D texture of the caller, and leaves it bound. Returns 0 if it is not one.
static int
sisb__gpu_texture_info(sisb_gpu *gpu, uint32_t texture, int32_t *w, int32_t *h, int32_t *format)
{
    *w = *h = *format = 0;
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, texture);
    gpu->gl_GetTexLevelParameteriv(SISB__GL_TEXTURE_2D, 0, SISB__GL_TEXTURE_WIDTH, w);
    gpu->gl_GetTexLevelParameteriv(SISB__GL_TEXTURE_2D, 0, SISB__GL_TEXTURE_HEIGHT, h);
    gpu->gl_GetTexLevelParameteriv(SISB__GL_TEXTURE_2D, 0, SISB__GL_TEXTURE_INTERNAL_FORMAT, format);
    if (gpu->gl_GetError() || !texture) {
        sisb__gpu_clear_errors(gpu);
        return 0;
    }
    return 1;
}

// For a texture of the caller that heights are read from. Sets its size, and leaves it bound.
static int
sisb__gpu_height_texture(sisb_gpu *gpu, uint32_t texture, int32_t *w, int32_t *h)
{
    int32_t format;
    int32_t redType = 0;
    int isTexture = sisb__gpu_texture_info(gpu, texture, w, h, &format);
    gpu->gl_GetTexLevelParameteriv(SISB__GL_TEXTURE_2D, 0, SISB__GL_TEXTURE_RED_TYPE, &redType);
    if (!isTexture || (redType != SISB__GL_FLOAT && redType != SISB__GL_UNSIGNED_NORMALIZED && redType != SISB__GL_SIGNED_NORMALIZED)) {
        return sisb__gpu_fail(gpu, "The heights must be in a 2D texture with a red channel that shaders read as floats");
    }
    return sisb__gpu_valid_size(gpu, *w, *h);
}

// Copies the red channel of a texture to a GL_R32F texture of the same size
static int
sisb__gpu_copy(sisb_gpu *gpu, uint32_t from, uint32_t to, int32_t w, int32_t h)
{
    gpu->gl_UseProgram(gpu->copyProgram);
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, from);
    gpu->gl_BindSampler(0, gpu->sampler);
    gpu->gl_BindImageTexture(0, to, 0, 0, 0, SISB__GL_WRITE_ONLY, SISB__GL_R32F);
    gpu->gl_DispatchCompute((uint32_t)(w + 7) / 8, (uint32_t)(h + 7) / 8, 1);
    gpu->gl_MemoryBarrier(SISB__GL_ALL_BARRIER_BITS);
    gpu->gl_BindSampler(0, 0);
    return sisb__gpu_check(gpu);
}

// NOTE: Windows resets a GPU that is busy with one task for two seconds, so the work is split into tasks of at most this many
// height lookups. That takes about a millisecond on a fast GPU.
#define SISB__GPU_TASK_SIZE (1 << 28)

// Does the same as sisb_blur_height_map, with the red channel of the texture "in" as the heights. Writes to "out", which can be
// the same texture, or to a kept texture if "out" is 0. "result" is set to the texture that holds the blurred heights. That is
// "in" if there was nothing to blur, and then "out" is not written.
static int
sisb__gpu_blur(sisb_gpu *gpu, uint32_t in, uint32_t out, int32_t w, int32_t h, float radius, sisb_edge_mode edge, uint32_t *result)
{
    *result = in;
    if (!(radius >= 1.0f)) {
        return 1;
    }
    radius = sisb__min((float)(sisb__min(w, h) / 2), radius);
    int32_t boxes[3];
    sisb__generate_gaussian_box(boxes, 3, radius);
    int32_t maxBoxRadius = (sisb__min(w, h) - 1) / 2;

    gpu->gl_BindSampler(0, gpu->sampler);
    for (int32_t i = 0; i < 3; ++i) {
        int32_t boxRadius = sisb__min(boxes[i], maxBoxRadius);
        if (boxRadius <= 0) {
            continue;
        }
        if (!sisb__gpu_resize(gpu, sisb__gpu_temp, SISB__GL_R32F, w, h) ||
            (!out && !sisb__gpu_resize(gpu, sisb__gpu_blurred, SISB__GL_R32F, w, h))) {
            return 0;
        }
        uint32_t blurred = out ? out : gpu->textures[sisb__gpu_blurred];
        gpu->gl_UseProgram(gpu->blurProgram);
        gpu->gl_Uniform1i(1, boxRadius);
        gpu->gl_Uniform1i(3, edge == sisb_edge_wrap);
        for (int32_t vertical = 0; vertical < 2; ++vertical) {
            uint32_t from = vertical ? gpu->textures[sisb__gpu_temp] : *result;
            uint32_t to = vertical ? blurred : gpu->textures[sisb__gpu_temp];
            int32_t lines = vertical ? w : h;
            int32_t length = vertical ? h : w;
            gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, from);
            gpu->gl_BindImageTexture(0, to, 0, 0, 0, SISB__GL_WRITE_ONLY, SISB__GL_R32F);
            gpu->gl_Uniform1i(2, vertical);

            // A quarter of the size of the other tasks, because every line has to be walked in order
            int32_t taskLines = sisb__max(gpu->taskSize / 4 / (length * 4) / 64, 1) * 64;
            for (int32_t line = 0; line < lines; line += taskLines) {
                int32_t count = sisb__min(taskLines, lines - line);
                gpu->gl_Uniform1i(0, line);
                gpu->gl_DispatchCompute((uint32_t)(count + 63) / 64, 1, 1);
                gpu->gl_Flush();
            }
            gpu->gl_MemoryBarrier(SISB__GL_ALL_BARRIER_BITS);
        }
        *result = blurred;
    }
    gpu->gl_BindSampler(0, 0);
    return sisb__gpu_check(gpu);
}

// Fills the tables for one search
static void
sisb__gpu_fill_tables(sisb__gpu_offset *offsets,
                      sisb__gpu_distance *steps,
                      float *directions,
                      int32_t directionCount,
                      const float *distances,
                      int32_t distanceCount,
                      int32_t w,
                      int32_t h,
                      float relief,
                      sisb_edge_mode edge)
{
    for (int32_t i = 0; i < distanceCount; ++i) {
        steps[i].slopeScale = relief / distances[i];
        steps[i].lift = SISB__VALVE_LIFT / distances[i];
        steps[i].weight = 0.0f;
        steps[i].unused = 0.0f;
    }
    for (int32_t d = 0; d < directionCount; ++d) {
        double angle = SISB__TWO_PI * (d + 0.5) / directionCount;
        float dirX = (float)cos(angle);
        float dirY = (float)sin(angle);
        directions[(size_t)d * 2] = dirX;
        directions[(size_t)d * 2 + 1] = dirY;
        for (int32_t i = 0; i < distanceCount; ++i) {
            sisb__gpu_offset *offset = offsets + (size_t)d * distanceCount + i;
            float dx = dirX * distances[i];
            float dy = dirY * distances[i];
            float floorX = floorf(dx);
            float floorY = floorf(dy);
            offset->partX = dx - floorX;
            offset->partY = dy - floorY;
            offset->x = (int32_t)floorX;
            offset->y = (int32_t)floorY;
            // Small offsets keep the texture coordinates exact. Past the border, clamping gives the same pixel at any distance.
            if (edge == sisb_edge_wrap) {
                offset->x = sisb__edge_index(offset->x, w, edge);
                offset->y = sisb__edge_index(offset->y, h, edge);
            } else {
                offset->x = sisb__min(sisb__max(offset->x, -w - 1), w + 1);
                offset->y = sisb__min(sisb__max(offset->y, -h - 1), h + 1);
            }
        }
    }
}

// Works out the same things as the start of sisb_ssbump_rows_buffer, and copies them to the GPU. "shadow" and "ambient" are
// from sisb__plan_searches. "lookups" is set to how many heights the shader reads for each pixel.
static int
sisb__gpu_upload_settings(sisb_gpu *gpu,
                          int32_t w,
                          int32_t h,
                          const sisb_options *options,
                          const sisb__search *shadow,
                          const sisb__search *ambient,
                          double *lookups)
{
    int32_t maxDistance = sisb__min(options->maxDistance, SISB__MAX_DISTANCE);
    int32_t maxSamples = sisb__min(options->samples, maxDistance);
    int32_t ambientDirections = options->occlusionDirections > 0 ? options->occlusionDirections : options->directions;
    int32_t ambientDistance = options->occlusionRadius > 0 ? options->occlusionRadius : options->maxDistance;
    int32_t ambientSamples = options->occlusionSamples > 0 ? options->occlusionSamples : options->samples;
    ambientDistance = sisb__min(ambientDistance, SISB__MAX_DISTANCE);
    ambientSamples = sisb__min(ambientSamples, ambientDistance);

    sisb__gpu_settings settings;
    memset(&settings, 0, sizeof(settings));
    settings.width = w;
    settings.height = h;
    settings.wrapEdge = options->edge == sisb_edge_wrap;
    settings.valveMode = options->shadowMode == sisb_shadow_valve;
    settings.relief = options->scale * 8.0f;
    settings.shadow = sisb__min(sisb__max(options->shadow, 0.0f), 1.0f);
    settings.brightness = options->brightness;
    settings.occlusionStrength = sisb__max(options->occlusionStrength, 0.0f);
    settings.occlusionInAlpha = options->occlusionInAlpha != 0;
    settings.occlusionInColors = options->occlusionInColors != 0;
    settings.useMap = options->occlusionMap != NULL;
    settings.green = options->flipY ? 2 : 1;
    settings.blue = options->flipY ? 1 : 2;
    settings.addLight = settings.shadow > 0.0f;
    settings.addAmbient = (settings.occlusionInAlpha || settings.occlusionInColors) && !settings.useMap;
    settings.fadedAmbient = options->occlusionRadius > 0;
    settings.sharedSearch = shadow->addAmbient;
    settings.sweepLight = shadow->sweep && shadow->addLight;
    settings.sweepAmbient = (shadow->sweep && shadow->addAmbient) || (ambient->sweep && ambient->addAmbient);

    // The shader skips a search with no directions, and a sweep has no distances
    int firstSearch = shadow->addLight || shadow->addAmbient;
    int secondSearch = ambient->addAmbient;
    settings.directionCount = firstSearch ? options->directions : 0;
    settings.ambientDirectionCount = secondSearch ? ambientDirections : 0;

    float *distances = (float *)SISB_MALLOC(((size_t)maxSamples + (size_t)ambientSamples) * sizeof(float));
    if (!distances) {
        return sisb__gpu_fail(gpu, "Out of memory");
    }
    float *ambientDistances = distances + maxSamples;
    settings.distanceCount = firstSearch && !shadow->sweep ? sisb__sample_distances(distances, maxSamples, maxDistance) : 0;
    if (secondSearch && !ambient->sweep) {
        settings.ambientDistanceCount = sisb__sample_distances(ambientDistances, ambientSamples, ambientDistance);
    }

    double firstLookups = (double)settings.directionCount * settings.distanceCount;
    *lookups = firstLookups + (double)settings.ambientDirectionCount * settings.ambientDistanceCount;

    // One block of memory for the three tables. Each has room for one more, so that none of them are empty.
    double directionTotal = (double)settings.directionCount + settings.ambientDirectionCount + 1;
    double largestTable = sisb__max((*lookups + 1) * sizeof(sisb__gpu_offset), directionTotal * 2 * sizeof(float));
    double limit = sisb__min((double)gpu->maxTableSize, (double)(((size_t)-1 >> 1) / 4));
    if (largestTable > sisb__min(limit, 2147483647.0)) {
        SISB_FREE(distances);
        return sisb__gpu_fail(gpu, "Too many directions and samples for this GPU");
    }
    size_t firstOffsets = (size_t)settings.directionCount * settings.distanceCount;
    size_t sizes[3];
    sizes[0] = ((size_t)*lookups + 1) * sizeof(sisb__gpu_offset);
    sizes[1] = ((size_t)settings.distanceCount + settings.ambientDistanceCount + 1) * sizeof(sisb__gpu_distance);
    sizes[2] = (size_t)directionTotal * 2 * sizeof(float);
    char *tables = (char *)SISB_MALLOC(sizes[0] + sizes[1] + sizes[2]);
    if (!tables) {
        SISB_FREE(distances);
        return sisb__gpu_fail(gpu, "Out of memory");
    }
    memset(tables, 0, sizes[0] + sizes[1] + sizes[2]);
    sisb__gpu_offset *offsets = (sisb__gpu_offset *)tables;
    sisb__gpu_distance *steps = (sisb__gpu_distance *)(tables + sizes[0]);
    float *directions = (float *)(tables + sizes[0] + sizes[1]);

    sisb__gpu_fill_tables(
        offsets, steps, directions, settings.directionCount, distances, settings.distanceCount, w, h, settings.relief, options->edge);
    sisb__gpu_distance *ambientSteps = steps + settings.distanceCount;
    sisb__gpu_fill_tables(offsets + firstOffsets,
                          ambientSteps,
                          directions + (size_t)settings.directionCount * 2,
                          settings.ambientDirectionCount,
                          ambientDistances,
                          settings.ambientDistanceCount,
                          w,
                          h,
                          settings.relief,
                          options->edge);

    // The same fade as in sisb__faded_ambient_row. The weight for before the first step goes last.
    float radius = (float)ambientDistance + 1.0f;
    float fade = 1.0f;
    for (int32_t i = 0; secondSearch && i <= settings.ambientDistanceCount; ++i) {
        float t = i < settings.ambientDistanceCount ? ambientDistances[i] / radius : 1.0f;
        float nextFade = 1.0f - t * t;
        ambientSteps[i > 0 ? i - 1 : settings.ambientDistanceCount].weight = fade - nextFade;
        fade = nextFade;
    }

    gpu->gl_BindBufferBase(SISB__GL_UNIFORM_BUFFER, 0, gpu->buffers[0]);
    gpu->gl_BufferData(SISB__GL_UNIFORM_BUFFER, sizeof(settings), &settings, SISB__GL_STREAM_DRAW);
    const char *table = tables;
    for (uint32_t i = 0; i < 3; ++i) {
        gpu->gl_BindBufferBase(SISB__GL_SHADER_STORAGE_BUFFER, i, gpu->buffers[i + 1]);
        gpu->gl_BufferData(SISB__GL_SHADER_STORAGE_BUFFER, (ptrdiff_t)sizes[i], table, SISB__GL_STREAM_DRAW);
        table += sizes[i];
    }
    SISB_FREE(tables);
    SISB_FREE(distances);
    return sisb__gpu_check(gpu);
}

// NOTE: a sweep keeps a point for every track in every row that it visits, 8 bytes each, until the pixels have their light.
// Directions that go over the image together need those at once, and finish sooner, because a GPU is slow at one long walk and
// fast at many of them side by side. As many go together as fit in this many points, and at least one. That is about 290 MB,
// which holds 8 directions of a 2048x2048 image and 2 of a 4096x4096 image. It is not a power of two, because a direction of
// an image with such a size needs a little more than one.
#define SISB__GPU_SWEEP_POINTS 36000000

// Works out one direction of a sweep for the shaders, and its visits if "visits" is not NULL. That is what sisb__sweep_pass
// knows before it starts and at each row. "relief" is not negative. Returns how many visits there are.
static int32_t
sisb__gpu_plan_sweep(sisb__gpu_sweep *out,
                     sisb__gpu_visit *visits,
                     const sisb__sweep *sweep,
                     int32_t w,
                     int32_t h,
                     float relief,
                     sisb_edge_mode edge)
{
    int wrap = edge == sisb_edge_wrap;
    int32_t sideCount = sweep->turned ? h : w;
    int32_t rowCount = sweep->turned ? w : h;
    int32_t slots = wrap ? sideCount : sideCount + 1;
    int32_t rowStep = -sweep->look;
    int32_t firstRow = rowStep < 0 ? rowCount - 1 : 0;

    sisb__visit rowsBefore[SISB__DENSE_ROWS + 128];
    rowsBefore[0].t = 0.0f;
    int32_t before = wrap ? sisb__wrap_rows(rowCount, relief) : sisb__rows_before(rowsBefore, firstRow, rowStep, relief);

    memset(out, 0, sizeof(*out));
    out->turned = sweep->turned;
    out->look = sweep->look;
    out->slots = slots;
    out->firstTrack = wrap ? 1 : 0;
    out->before = before;
    out->total = before + rowCount;
    out->borderPixel = sweep->step * (double)rowStep >= 0.0 ? 0 : sideCount - 1;
    out->firstTime = wrap ? (float)(-before - 2) : rowsBefore[0].t - 1.0f;
    out->scale = sweep->scale;
    out->relief = relief;
    out->dirSide = sweep->dirSide;
    out->dirMain = sweep->dirMain;
    out->up = sweep->light.up;
    for (int32_t c = 0; c < 3; ++c) {
        out->across[c] = sweep->light.across[c];
        out->lowest[c] = sweep->light.lowest[c];
        out->level[c] = sweep->light.fixed[c];
        out->perSurface[c] = sweep->light.perSurface[c];
    }

    int32_t lastOffset = 0;
    for (int32_t n = 0; visits && n < out->total; ++n) {
        sisb__visit visit;
        if (n >= before) {
            visit.row = firstRow + rowStep * (n - before);
            visit.t = (float)(n - before);
        } else if (wrap) {
            visit.row = firstRow - rowStep * (before - n);
            visit.t = (float)(n - before);
        } else {
            visit = rowsBefore[n];
        }
        double position = sweep->step * (double)visit.row;
        double whole = floor(position);
        int32_t offset = (int32_t)whole;
        int32_t moved = n > 0 ? offset - lastOffset : 0;
        visits[n].y = sisb__edge_index(visit.row, rowCount, edge);
        visits[n].shift = (int32_t)(((-(int64_t)offset) % slots + slots) % slots);
        visits[n].enter = wrap ? 0 : sisb__min(sisb__max(moved, -slots), slots);
        visits[n].t = visit.t;
        visits[n].part = (float)(position - whole);
        visits[n].unused[0] = visits[n].unused[1] = visits[n].unused[2] = 0.0f;
        lastOffset = offset;
    }
    return out->total;
}

// Does the same as sisb__sweep_image with the heights in a texture: adds the light above the horizon for "directions"
// directions to the kept sums. "addLight" is for red, green and blue and "addAmbient" for ambient light in alpha. "keep" adds
// to the sums that are there, and otherwise they start at zero.
static int
sisb__gpu_sweep_image(sisb_gpu *gpu,
                      uint32_t heights,
                      int32_t w,
                      int32_t h,
                      float relief,
                      sisb_edge_mode edge,
                      int32_t directions,
                      int addLight,
                      int addAmbient,
                      int keep)
{
    int wrap = edge == sisb_edge_wrap;
    // The hulls look for what is highest. With a negative relief that is the lowest height, so the shaders turn the heights
    // over and the relief with them, which is the same surface.
    float flip = relief < 0.0f ? -1.0f : 1.0f;
    relief *= flip;

    sisb__sweep *sweeps = NULL;
    if ((size_t)directions <= (size_t)-1 / sizeof(sisb__sweep)) {
        sweeps = (sisb__sweep *)SISB_MALLOC((size_t)directions * sizeof(sisb__sweep));
    }
    if (!sweeps) {
        return sisb__gpu_fail(gpu, "Out of memory");
    }
    sisb__plan_sweeps(sweeps, directions, relief);

    // Directions that run over the turned image have other numbers of tracks and visits. Room is made for the larger ones.
    int32_t mostVisits = 0;
    double mostPoints = 0.0;
    for (int32_t d = 0; d < directions; ++d) {
        sisb__gpu_sweep plan;
        int32_t visits = sisb__gpu_plan_sweep(&plan, NULL, &sweeps[d], w, h, relief, edge);
        mostVisits = sisb__max(mostVisits, visits);
        mostPoints = sisb__max(mostPoints, (double)visits * plan.slots);
    }

    // The points of every track go into one texture, row after row. Its width is a power of two, so that the shaders find a
    // point with a mask and a shift. With sisb_edge_clamp the points of the track along the border of every direction come
    // first. "group" is how many directions have their tables in the buffers at once, which is normally all of them.
    int32_t widthShift = 0;
    while ((2 << widthShift) <= gpu->maxTextureSize) {
        ++widthShift;
    }
    double room = sisb__min((double)(1 << widthShift) * gpu->maxTextureSize, 1073741824.0);
    double tableRoom = sisb__min((double)gpu->maxTableSize, 1073741824.0) / ((double)mostVisits * sizeof(sisb__gpu_visit));
    int32_t group = (int32_t)sisb__min((double)directions, floor(tableRoom));
    double borderPoints = wrap ? 0.0 : (double)group * mostVisits;
    if (group < 1 || borderPoints + mostPoints > room || mostVisits >= (1 << 23)) {
        SISB_FREE(sweeps);
        return sisb__gpu_fail(gpu, "The image is too large for sisb_search_sweep on this GPU");
    }
    double together = sisb__max(floor((double)gpu->sweepPoints / mostPoints), 1.0);
    int32_t batch = (int32_t)sisb__min(sisb__min(together, (double)group), floor((room - borderPoints) / mostPoints));
    int32_t batches = (group + batch - 1) / batch;
    batch = (group + batches - 1) / batches; // The same number of times over the image, with less memory
    double points = borderPoints + (double)batch * mostPoints;

    // The texture of the last bake is kept if the points fit in it and fill at least half of it. A new one gets some room to
    // spare. Otherwise an option that changes the number of points a little, like "scale", would make a texture for every bake.
    int32_t width = gpu->sizes[sisb__gpu_nodes][0];
    int32_t rows = gpu->sizes[sisb__gpu_nodes][1];
    double kept = gpu->textures[sisb__gpu_nodes] ? (double)width * rows : 0.0;
    if (points > kept || points < kept * 0.5) {
        double wanted = sisb__min(points * 1.125, room);
        while (widthShift > 0 && (double)(1 << (widthShift - 1)) * (1 << (widthShift - 1)) >= wanted) {
            --widthShift;
        }
        width = 1 << widthShift;
        rows = (int32_t)ceil(wanted / width);
    }
    for (widthShift = 0; (1 << widthShift) < width;) {
        ++widthShift;
    }

    sisb__gpu_sweep *plans = (sisb__gpu_sweep *)SISB_MALLOC((size_t)group * sizeof(sisb__gpu_sweep));
    sisb__gpu_visit *visits = (sisb__gpu_visit *)SISB_MALLOC((size_t)group * mostVisits * sizeof(sisb__gpu_visit));
    int result = plans && visits;
    if (!result) {
        sisb__gpu_fail(gpu, "Out of memory");
    }
    result = result && sisb__gpu_resize(gpu, sisb__gpu_sums, SISB__GL_RGBA32F, w, h) &&
             sisb__gpu_resize(gpu, sisb__gpu_nodes, SISB__GL_RG32F, width, rows);
    if (result) {
        gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, heights);
        gpu->gl_BindImageTexture(0, gpu->textures[sisb__gpu_sums], 0, 0, 0, SISB__GL_READ_WRITE, SISB__GL_RGBA32F);
        gpu->gl_BindImageTexture(1, gpu->textures[sisb__gpu_nodes], 0, 0, 0, SISB__GL_READ_WRITE, SISB__GL_RG32F);
    }

    // A task of the hulls is a sixteenth of the size of other tasks, because a step of a hull reads and writes several times
    // and every track has to be walked in order
    double taskSteps = (double)(gpu->taskSize / 16);
    for (int32_t groupFirst = 0; groupFirst < directions && result; groupFirst += group) {
        int32_t groupCount = sisb__min(group, directions - groupFirst);
        int32_t slots = 0, before = 0, total = 0;
        for (int32_t s = 0; s < groupCount; ++s) {
            sisb__gpu_sweep *plan = &plans[s];
            sisb__gpu_plan_sweep(plan, visits + (size_t)s * mostVisits, &sweeps[groupFirst + s], w, h, relief, edge);
            plan->visitBase = s * mostVisits;
            plan->borderBase = s * mostVisits;
            plan->nodeBase = (int32_t)(borderPoints + (double)(s % batch) * mostPoints);
            plan->flip = flip;
            slots = sisb__max(slots, plan->slots);
            before = sisb__max(before, plan->before);
            total = sisb__max(total, plan->total);
        }
        ptrdiff_t plansSize = (ptrdiff_t)((size_t)groupCount * sizeof(sisb__gpu_sweep));
        ptrdiff_t visitsSize = (ptrdiff_t)((size_t)groupCount * mostVisits * sizeof(sisb__gpu_visit));
        gpu->gl_BindBufferBase(SISB__GL_SHADER_STORAGE_BUFFER, 0, gpu->buffers[4]);
        gpu->gl_BufferData(SISB__GL_SHADER_STORAGE_BUFFER, plansSize, plans, SISB__GL_STREAM_DRAW);
        gpu->gl_BindBufferBase(SISB__GL_SHADER_STORAGE_BUFFER, 1, gpu->buffers[5]);
        gpu->gl_BufferData(SISB__GL_SHADER_STORAGE_BUFFER, visitsSize, visits, SISB__GL_STREAM_DRAW);

        if (!wrap) {
            // The track along the border of every direction goes first, because the other tracks read what it left. A GPU is
            // slow at one long walk, and this way it waits for it once and not once for every few directions.
            int32_t taskVisits = (int32_t)sisb__min(sisb__max(taskSteps / groupCount, 256.0), (double)total);
            gpu->gl_UseProgram(gpu->hullProgram);
            gpu->gl_Uniform2i(0, width - 1, widthShift);
            gpu->gl_Uniform1i(1, wrap);
            gpu->gl_Uniform1i(2, 0);
            gpu->gl_Uniform2i(4, 0, 1);
            for (int32_t n = 0; n < total; n += taskVisits) {
                gpu->gl_Uniform2i(3, n, sisb__min(n + taskVisits, total));
                gpu->gl_DispatchCompute(1, (uint32_t)groupCount, 1);
                gpu->gl_MemoryBarrier(SISB__GL_ALL_BARRIER_BITS);
                gpu->gl_Flush(); // Ends the task
            }
        }

        // As many directions as there is room for go over the image together
        for (int32_t first = 0; first < groupCount && result; first += batch) {
            int32_t count = sisb__min(batch, groupCount - first);

            // The hulls. With sisb_edge_wrap the first task is everything before the first row, which the shader does at once.
            gpu->gl_UseProgram(gpu->hullProgram);
            gpu->gl_Uniform2i(0, width - 1, widthShift);
            gpu->gl_Uniform1i(1, wrap);
            gpu->gl_Uniform1i(2, first);
            int32_t taskVisits = (int32_t)sisb__min(sisb__max(taskSteps / ((double)count * slots), 256.0), (double)total);
            for (int32_t n = 0; n < total;) {
                int32_t end = wrap && n == 0 ? before : sisb__min(n + taskVisits, total);
                int32_t taskSlots = (int32_t)sisb__min(sisb__max(taskSteps / ((double)count * (end - n)) / 64.0, 1.0), 1.0e6) * 64;
                gpu->gl_Uniform2i(3, n, end);
                for (int32_t slot = 0; slot < slots; slot += taskSlots) {
                    gpu->gl_Uniform2i(4, slot, 0);
                    gpu->gl_DispatchCompute((uint32_t)(sisb__min(taskSlots, slots - slot) + 63) / 64, (uint32_t)count, 1);
                    gpu->gl_Flush(); // Ends the task
                }
                gpu->gl_MemoryBarrier(SISB__GL_ALL_BARRIER_BITS);
                n = end;
            }

            // The light of every pixel
            gpu->gl_UseProgram(gpu->lightProgram);
            gpu->gl_Uniform2i(0, width - 1, widthShift);
            gpu->gl_Uniform1i(1, wrap);
            gpu->gl_Uniform1i(2, first);
            gpu->gl_Uniform2i(5, count, keep);
            gpu->gl_Uniform2i(6, addLight, addAmbient);
            int32_t tile = 1 << 20;
            while (tile > 8 && (double)sisb__min(tile, w) * sisb__min(tile, h) * (3.0 * count + 6.0) > gpu->taskSize) {
                tile /= 2;
            }
            for (int32_t y = 0; y < h; y += tile) {
                for (int32_t x = 0; x < w; x += tile) {
                    int32_t tileW = sisb__min(tile, w - x);
                    int32_t tileH = sisb__min(tile, h - y);
                    gpu->gl_Uniform2i(3, x, y);
                    gpu->gl_Uniform2i(4, x + tileW, y + tileH);
                    gpu->gl_DispatchCompute((uint32_t)(tileW + 7) / 8, (uint32_t)(tileH + 7) / 8, 1);
                    gpu->gl_Flush();
                }
            }
            gpu->gl_MemoryBarrier(SISB__GL_ALL_BARRIER_BITS);
            keep = 1;
            result = sisb__gpu_check(gpu);
        }
    }

    if (plans) {
        SISB_FREE(plans);
    }
    if (visits) {
        SISB_FREE(visits);
    }
    SISB_FREE(sweeps);
    return result;
}

// Bakes the heights that are on the GPU into a texture of the same size
static int
sisb__gpu_bake(sisb_gpu *gpu, uint32_t texture, const sisb_options *options)
{
    int32_t w = gpu->sizes[sisb__gpu_heights][0];
    int32_t h = gpu->sizes[sisb__gpu_heights][1];
    uint32_t heights;
    double lookups = 0.0;
    sisb__search shadow, ambient;
    sisb__plan_searches(options, &shadow, &ambient);
    if (!sisb__gpu_blur(gpu, gpu->textures[sisb__gpu_heights], 0, w, h, options->blurRadius, options->edge, &heights) ||
        !sisb__gpu_upload_settings(gpu, w, h, options, &shadow, &ambient, &lookups)) {
        return 0;
    }

    // The searches that sweep add up their light first, like in sisb_ssbump_rows_buffer
    float relief = options->scale * 8.0f;
    int sweepsShadow = shadow.sweep && (shadow.addLight || shadow.addAmbient);
    int sweepsAmbient = ambient.sweep && ambient.addAmbient;
    if (sweepsShadow &&
        !sisb__gpu_sweep_image(gpu, heights, w, h, relief, options->edge, shadow.directions, shadow.addLight, shadow.addAmbient, 0)) {
        return 0;
    }
    if (sweepsAmbient && !sisb__gpu_sweep_image(gpu, heights, w, h, relief, options->edge, ambient.directions, 0, 1, sweepsShadow)) {
        return 0;
    }

    if (options->occlusionMap && (options->occlusionInAlpha || options->occlusionInColors)) {
        gpu->gl_ActiveTexture(SISB__GL_TEXTURE0 + 1);
        int ready = sisb__gpu_resize(gpu, sisb__gpu_occlusion, SISB__GL_R32F, w, h);
        if (ready) {
            gpu->gl_TexSubImage2D(SISB__GL_TEXTURE_2D, 0, 0, 0, w, h, SISB__GL_RED, SISB__GL_FLOAT, options->occlusionMap);
        }
        gpu->gl_ActiveTexture(SISB__GL_TEXTURE0);
        if (!ready) {
            return 0;
        }
    }

    int32_t wrap = options->edge == sisb_edge_wrap ? SISB__GL_REPEAT : SISB__GL_CLAMP_TO_EDGE;
    gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, heights);
    gpu->gl_TexParameteri(SISB__GL_TEXTURE_2D, SISB__GL_TEXTURE_WRAP_S, wrap);
    gpu->gl_TexParameteri(SISB__GL_TEXTURE_2D, SISB__GL_TEXTURE_WRAP_T, wrap);
    gpu->gl_BindImageTexture(0, texture, 0, 0, 0, SISB__GL_WRITE_ONLY, SISB__GL_RGBA8);
    if (sweepsShadow || sweepsAmbient) {
        // A sweep had its own tables where the first two of the bake shader go
        gpu->gl_BindImageTexture(1, gpu->textures[sisb__gpu_sums], 0, 0, 0, SISB__GL_READ_ONLY, SISB__GL_RGBA32F);
        gpu->gl_BindBufferBase(SISB__GL_SHADER_STORAGE_BUFFER, 0, gpu->buffers[1]);
        gpu->gl_BindBufferBase(SISB__GL_SHADER_STORAGE_BUFFER, 1, gpu->buffers[2]);
    }
    gpu->gl_UseProgram(gpu->bakeProgram);

    int32_t tile = 1 << 20;
    while (tile > 8 && (double)sisb__min(tile, w) * sisb__min(tile, h) * (lookups + 1.0) > gpu->taskSize) {
        tile /= 2;
    }
    for (int32_t y = 0; y < h; y += tile) {
        for (int32_t x = 0; x < w; x += tile) {
            int32_t tileW = sisb__min(tile, w - x);
            int32_t tileH = sisb__min(tile, h - y);
            gpu->gl_Uniform2i(0, x, y);
            gpu->gl_Uniform2i(1, x + tileW, y + tileH);
            gpu->gl_DispatchCompute((uint32_t)(tileW + 7) / 8, (uint32_t)(tileH + 7) / 8, 1);
            gpu->gl_Flush(); // Ends the task
        }
    }
    gpu->gl_MemoryBarrier(SISB__GL_ALL_BARRIER_BITS);
    return sisb__gpu_check(gpu);
}

// Bakes from "in", or from "heights" when "in" is NULL
static int
sisb__gpu_bake_to_memory(sisb_gpu *gpu,
                         const uint32_t *in,
                         const float *heights,
                         uint32_t *out,
                         int32_t w,
                         int32_t h,
                         const sisb_options *options)
{
    sisb_options defaults = sisb_default_options();
    if (!options) {
        options = &defaults;
    }
    if (!sisb__valid_options(options)) {
        return sisb__gpu_fail(gpu, "An option is not valid");
    }

    sisb__gpu_state state;
    sisb__gpu_begin(gpu, &state);
    int result = in ? sisb__gpu_upload_image(gpu, in, w, h, options->heightSource) : sisb__gpu_upload_heights(gpu, heights, w, h);
    result = result && sisb__gpu_resize(gpu, sisb__gpu_output, SISB__GL_RGBA8, w, h) &&
             sisb__gpu_bake(gpu, gpu->textures[sisb__gpu_output], options);
    if (result) {
        gpu->gl_BindTexture(SISB__GL_TEXTURE_2D, gpu->textures[sisb__gpu_output]);
        gpu->gl_GetTexImage(SISB__GL_TEXTURE_2D, 0, SISB__GL_RGBA, SISB__GL_UNSIGNED_INT_8_8_8_8_REV, out);
        result = sisb__gpu_check(gpu);
    }
    sisb__gpu_end(gpu, &state);
    return result;
}

static uint32_t *
sisb__gpu_bake_to_new_buffer(sisb_gpu *gpu, const uint32_t *in, const float *heights, int32_t w, int32_t h, const sisb_options *options)
{
    if (!sisb__gpu_valid_size(gpu, w, h)) {
        return NULL;
    }
    uint32_t *result = (uint32_t *)SISB_MALLOC((size_t)w * h * sizeof(uint32_t));
    if (!result) {
        sisb__gpu_fail(gpu, "Out of memory");
        return NULL;
    }
    if (!sisb__gpu_bake_to_memory(gpu, in, heights, result, w, h, options)) {
        SISB_FREE(result);
        return NULL;
    }
    return result;
}

SISB_DEF uint32_t *
sisb_gpu_ssbump(sisb_gpu *gpu, const uint32_t *in, int32_t w, int32_t h, const sisb_options *options)
{
    return sisb__gpu_bake_to_new_buffer(gpu, in, NULL, w, h, options);
}

SISB_DEF int
sisb_gpu_ssbump_buffer(sisb_gpu *gpu, const uint32_t *in, uint32_t *out, int32_t w, int32_t h, const sisb_options *options)
{
    return sisb__gpu_bake_to_memory(gpu, in, NULL, out, w, h, options);
}

SISB_DEF uint32_t *
sisb_gpu_ssbump_from_heights(sisb_gpu *gpu, const float *heights, int32_t w, int32_t h, const sisb_options *options)
{
    return sisb__gpu_bake_to_new_buffer(gpu, NULL, heights, w, h, options);
}

SISB_DEF int
sisb_gpu_ssbump_from_heights_buffer(sisb_gpu *gpu, const float *heights, uint32_t *out, int32_t w, int32_t h, const sisb_options *options)
{
    return sisb__gpu_bake_to_memory(gpu, NULL, heights, out, w, h, options);
}

SISB_DEF int
sisb_gpu_set_image(sisb_gpu *gpu, const uint32_t *in, int32_t w, int32_t h, sisb_height_source source)
{
    sisb__gpu_state state;
    sisb__gpu_begin(gpu, &state);
    int result = sisb__gpu_upload_image(gpu, in, w, h, source);
    sisb__gpu_end(gpu, &state);
    return result;
}

SISB_DEF int
sisb_gpu_set_heights(sisb_gpu *gpu, const float *heights, int32_t w, int32_t h)
{
    sisb__gpu_state state;
    sisb__gpu_begin(gpu, &state);
    int result = sisb__gpu_upload_heights(gpu, heights, w, h);
    sisb__gpu_end(gpu, &state);
    return result;
}

SISB_DEF int
sisb_gpu_ssbump_texture(sisb_gpu *gpu, uint32_t texture, const sisb_options *options)
{
    sisb_options defaults = sisb_default_options();
    if (!options) {
        options = &defaults;
    }
    if (!sisb__valid_options(options)) {
        return sisb__gpu_fail(gpu, "An option is not valid");
    }
    if (!gpu->hasHeights) {
        return sisb__gpu_fail(gpu, "Call sisb_gpu_set_image or sisb_gpu_set_heights first");
    }

    sisb__gpu_state state;
    sisb__gpu_begin(gpu, &state);
    int32_t w, h, format;
    int result;
    if (!sisb__gpu_texture_info(gpu, texture, &w, &h, &format) || format != SISB__GL_RGBA8 ||
        w != gpu->sizes[sisb__gpu_heights][0] || h != gpu->sizes[sisb__gpu_heights][1]) {
        result = sisb__gpu_fail(gpu, "The texture must be a GL_RGBA8 2D texture of the same size as the heights");
    } else {
        result = sisb__gpu_bake(gpu, texture, options);
    }
    sisb__gpu_end(gpu, &state);
    return result;
}

SISB_DEF int
sisb_gpu_set_heights_texture(sisb_gpu *gpu, uint32_t texture)
{
    sisb__gpu_state state;
    sisb__gpu_begin(gpu, &state);
    int32_t w, h;
    gpu->hasHeights = sisb__gpu_height_texture(gpu, texture, &w, &h) && sisb__gpu_resize(gpu, sisb__gpu_heights, SISB__GL_R32F, w, h) &&
                      sisb__gpu_copy(gpu, texture, gpu->textures[sisb__gpu_heights], w, h);
    sisb__gpu_end(gpu, &state);
    return gpu->hasHeights;
}

SISB_DEF int
sisb_gpu_blur_height_map_texture(sisb_gpu *gpu, uint32_t in, uint32_t out, float radius, sisb_edge_mode edge)
{
    if (edge != sisb_edge_clamp && edge != sisb_edge_wrap) {
        return sisb__gpu_fail(gpu, "The edge mode is not valid");
    }

    sisb__gpu_state state;
    sisb__gpu_begin(gpu, &state);
    int32_t w, h, outW, outH, format;
    int result = sisb__gpu_height_texture(gpu, in, &w, &h);
    if (result) {
        int isTexture = sisb__gpu_texture_info(gpu, out, &outW, &outH, &format);
        if (!isTexture || format != SISB__GL_R32F || outW != w || outH != h) {
            result = sisb__gpu_fail(gpu, "The output must be a GL_R32F 2D texture of the same size as the input");
        }
    }
    uint32_t blurred = out;
    result = result && sisb__gpu_blur(gpu, in, out, w, h, radius, edge, &blurred);
    if (result && blurred != out) {
        result = sisb__gpu_copy(gpu, in, out, w, h); // There was nothing to blur
    }
    sisb__gpu_end(gpu, &state);
    return result;
}

SISB_DEF const char *
sisb_gpu_error(const sisb_gpu *gpu)
{
    return gpu->error;
}

SISB_DEF void
sisb_gpu_destroy(sisb_gpu *gpu)
{
    if (!gpu) {
        return;
    }
    gpu->gl_DeleteTextures(sisb__gpu_texture_count, gpu->textures);
    gpu->gl_DeleteBuffers(6, gpu->buffers);
    gpu->gl_DeleteSamplers(1, &gpu->sampler);
    gpu->gl_DeleteProgram(gpu->convertProgram);
    gpu->gl_DeleteProgram(gpu->copyProgram);
    gpu->gl_DeleteProgram(gpu->blurProgram);
    gpu->gl_DeleteProgram(gpu->hullProgram);
    gpu->gl_DeleteProgram(gpu->lightProgram);
    gpu->gl_DeleteProgram(gpu->bakeProgram);
    SISB_FREE(gpu);
}

SISB_DEF sisb_gpu *
sisb_gpu_create(sisb_gpu_loader loader, const char **error)
{
    static char reason[1024]; // Outlives "gpu", which is freed on failure
    if (error) {
        *error = reason;
    }
    sisb_gpu *gpu = (sisb_gpu *)SISB_MALLOC(sizeof(sisb_gpu));
    if (!gpu) {
        snprintf(reason, sizeof(reason), "Out of memory");
        return NULL;
    }
    memset(gpu, 0, sizeof(*gpu));

    // Check the version first, because some drivers return an address for functions that they do not have.
    // memcpy, because C has no cast from a data pointer to a function pointer.
    void *address = loader("glGetIntegerv");
    int32_t major = 0, minor = 0;
    if (address) {
        memcpy(&gpu->gl_GetIntegerv, &address, sizeof(address));
        gpu->gl_GetIntegerv(SISB__GL_MAJOR_VERSION, &major);
        gpu->gl_GetIntegerv(SISB__GL_MINOR_VERSION, &minor);
    }
    if (major < 4 || (major == 4 && minor < 3)) {
        snprintf(reason, sizeof(reason), "Needs a current OpenGL 4.3 context, and found version %d.%d", (int)major, (int)minor);
        SISB_FREE(gpu);
        return NULL;
    }

    const char *missing = NULL;
#define SISB__GL_LOAD(result, name, parameters)                                                                                            \
    address = loader("gl" #name);                                                                                                          \
    memcpy(&gpu->gl_##name, &address, sizeof(address));                                                                                    \
    missing = address ? missing : "gl" #name;
    SISB__GL_FUNCTIONS(SISB__GL_LOAD)
#undef SISB__GL_LOAD
    if (missing) {
        snprintf(reason, sizeof(reason), "The loader did not find %s", missing);
        SISB_FREE(gpu);
        return NULL;
    }

    sisb__gpu_clear_errors(gpu);
    gpu->gl_GetIntegerv(SISB__GL_MAX_TEXTURE_SIZE, &gpu->maxTextureSize);
    gpu->gl_GetInteger64v(SISB__GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &gpu->maxTableSize);
    gpu->taskSize = SISB__GPU_TASK_SIZE;
    gpu->sweepPoints = SISB__GPU_SWEEP_POINTS;
    gpu->gl_GenBuffers(6, gpu->buffers);
    gpu->gl_GenSamplers(1, &gpu->sampler);
    gpu->gl_SamplerParameteri(gpu->sampler, SISB__GL_TEXTURE_MIN_FILTER, SISB__GL_NEAREST);
    gpu->gl_SamplerParameteri(gpu->sampler, SISB__GL_TEXTURE_MAG_FILTER, SISB__GL_NEAREST);
#define SISB__GPU_COMPILE(lines) sisb__gpu_compile(gpu, lines, (int32_t)(sizeof(lines) / sizeof((lines)[0])))
    gpu->convertProgram = SISB__GPU_COMPILE(sisb__convert_shader);
    gpu->copyProgram = gpu->convertProgram ? SISB__GPU_COMPILE(sisb__copy_shader) : 0;
    gpu->blurProgram = gpu->copyProgram ? SISB__GPU_COMPILE(sisb__blur_shader) : 0;
    gpu->hullProgram = gpu->blurProgram ? SISB__GPU_COMPILE(sisb__hull_shader) : 0;
    gpu->lightProgram = gpu->hullProgram ? SISB__GPU_COMPILE(sisb__light_shader) : 0;
    gpu->bakeProgram = gpu->lightProgram ? SISB__GPU_COMPILE(sisb__bake_shader) : 0;
#undef SISB__GPU_COMPILE
    if (!gpu->bakeProgram || !sisb__gpu_check(gpu)) {
        memcpy(reason, gpu->error, sizeof(reason));
        sisb_gpu_destroy(gpu);
        return NULL;
    }
    if (error) {
        *error = NULL;
    }
    return gpu;
}

#ifdef __cplusplus
}
#endif

#endif // SI_SSBUMP_GPU_IMPLEMENTATION

/*
Copyright (c) 2026 Jeremy Montgomery

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
