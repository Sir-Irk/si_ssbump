/* MIT license. The full text is at the end of this file. */

/***************************************************************************
 * The GPU version of Sir Irk's self-shadowing bump map (SSBUMP) baker
 *
 * Bakes the same maps as si_ssbump.h does with sisb_search_samples, with OpenGL 4.3 compute shaders. It takes the same options
 * and always searches with samples, whatever "search" says. The results are normally within 1 or 2 out of 255 of the CPU
 * version with that search. This is a separate file, so si_ssbump.h has nothing to do with OpenGL.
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
 *
 * Changelog:
 *     1.2 For si_ssbump.h 2.0. Does not have its new search yet, and keeps searching with samples.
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
    uint32_t bakeProgram;
    uint32_t buffers[4]; // The settings, then the three tables of the bake shader
    uint32_t sampler;    // Reads single pixels from a texture of the caller, whatever its own filter is
    uint32_t textures[sisb__gpu_texture_count];
    int32_t sizes[sisb__gpu_texture_count][2];
    int32_t maxTextureSize;
    int64_t maxTableSize;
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
    int32_t ambientDistanceCount;
    float relief, shadow, brightness;
    float occlusionStrength;
    float unused[3];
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
    "    float height = 0.21 * color.r + 0.72 * color.g + 0.07 * color.b;\n",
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
static const char *const sisb__bake_shader[] = {
    "#version 430 core\n",
    "layout(local_size_x = 8, local_size_y = 8) in;\n",
    "layout(binding = 0) uniform sampler2D heights;\n",
    "layout(binding = 1) uniform sampler2D occlusionMap;\n",
    "layout(binding = 0, rgba8) writeonly uniform image2D result;\n",
    "layout(location = 0) uniform ivec2 firstPixel;\n",
    "layout(location = 1) uniform ivec2 endPixel;\n",
    "// The same order as sisb__gpu_settings\n",
    "layout(std140, binding = 0) uniform Settings {\n",
    "    int width, height, wrapEdge, valveMode;\n",
    "    int addLight, addAmbient, sharedSearch, fadedAmbient;\n",
    "    int useMap, occlusionInAlpha, occlusionInColors, green;\n",
    "    int blue, directionCount, distanceCount, ambientDirectionCount;\n",
    "    int ambientDistanceCount;\n",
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
    "const float MAX_SLOPE = 10000.0;\n",
    "const vec3 BASIS[3] = vec3[3](vec3(0.81649658, 0.0, 0.57735027),\n",
    "                              vec3(-0.40824829, 0.70710678, 0.57735027),\n",
    "                              vec3(-0.40824829, -0.70710678, 0.57735027));\n",
    "\n",
    "float clampSlope(float slope) { return min(max(slope, -MAX_SLOPE), MAX_SLOPE); }\n",
    "\n",
    "float skyLight(float across, float up, float surface, float horizon) {\n",
    "    float c = 1.0 / sqrt(1.0 + horizon * horizon);\n",
    "    float s = horizon * c;\n",
    "    float rest = s > 0.0 ? c * c / (1.0 + s) : 1.0 - s;\n",
    "    return ((across - surface * up) * c * c * c + up * rest * (1.0 + s + s * s) -\n",
    "            surface * across * rest * rest * (2.0 + s)) * (1.0 / 3.0);\n",
    "}\n",
    "\n",
    "float angleFromUp(float slope) {\n",
    "    float size = abs(slope);\n",
    "    float z = min(size, 1.0) / max(size, 1.0);\n",
    "    float z2 = z * z;\n",
    "    float p = 0.00737396;\n",
    "    p = p * z2 - 0.03551975;\n",
    "    p = p * z2 + 0.08216761;\n",
    "    p = p * z2 - 0.13398791;\n",
    "    p = p * z2 + 0.19861854;\n",
    "    p = p * z2 - 0.33325395;\n",
    "    float angle = z + z * z2 * p;\n",
    "    angle = size > 1.0 ? angle : 1.57079633 - angle;\n",
    "    return slope < 0.0 ? 3.14159265 - angle : angle;\n",
    "}\n",
    "\n",
    "float skyAmbient(float surface, float horizon) {\n",
    "    float c2 = 1.0 / (1.0 + horizon * horizon);\n",
    "    return 0.5 * (c2 - surface * (angleFromUp(horizon) - horizon * c2));\n",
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
    "                open[c] += skyLight(across, up, surface, max(horizon, lowest));\n",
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
    int32_t image[6]; // The name, level, layered, layer, access and format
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
    for (uint32_t i = 0; i < 5; ++i) {
        gpu->gl_GetIntegeri_v(SISB__GL_IMAGE_BINDING_NAME + i, 0, &state->image[i]);
    }
    gpu->gl_GetIntegeri_v(SISB__GL_IMAGE_BINDING_FORMAT, 0, &state->image[5]);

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

    gpu->gl_BindImageTexture(0,
                             (uint32_t)state->image[0],
                             state->image[1],
                             (uint8_t)(state->image[2] != 0),
                             state->image[3],
                             (uint32_t)state->image[4],
                             (uint32_t)state->image[5]);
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
            int32_t taskLines = sisb__max(SISB__GPU_TASK_SIZE / 4 / (length * 4) / 64, 1) * 64;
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

// Works out the same things as the start of sisb_ssbump_rows_buffer, and copies them to the GPU. "lookups" is set to how many
// heights the shader reads for each pixel.
static int
sisb__gpu_upload_settings(sisb_gpu *gpu, int32_t w, int32_t h, const sisb_options *options, double *lookups)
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
    settings.sharedSearch = !settings.fadedAmbient && ambientDirections == options->directions && ambientSamples == maxSamples;

    // The shader skips a search with no directions
    int firstSearch = settings.addLight || (settings.addAmbient && settings.sharedSearch);
    int secondSearch = settings.addAmbient && !settings.sharedSearch;
    settings.directionCount = firstSearch ? options->directions : 0;
    settings.ambientDirectionCount = secondSearch ? ambientDirections : 0;

    float *distances = (float *)SISB_MALLOC(((size_t)maxSamples + (size_t)ambientSamples) * sizeof(float));
    if (!distances) {
        return sisb__gpu_fail(gpu, "Out of memory");
    }
    float *ambientDistances = distances + maxSamples;
    settings.distanceCount = firstSearch ? sisb__sample_distances(distances, maxSamples, maxDistance) : 0;
    settings.ambientDistanceCount = secondSearch ? sisb__sample_distances(ambientDistances, ambientSamples, ambientDistance) : 0;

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

// Bakes the heights that are on the GPU into a texture of the same size
static int
sisb__gpu_bake(sisb_gpu *gpu, uint32_t texture, const sisb_options *options)
{
    int32_t w = gpu->sizes[sisb__gpu_heights][0];
    int32_t h = gpu->sizes[sisb__gpu_heights][1];
    uint32_t heights;
    double lookups;
    if (!sisb__gpu_blur(gpu, gpu->textures[sisb__gpu_heights], 0, w, h, options->blurRadius, options->edge, &heights) ||
        !sisb__gpu_upload_settings(gpu, w, h, options, &lookups)) {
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
    gpu->gl_UseProgram(gpu->bakeProgram);

    int32_t tile = 1 << 20;
    while (tile > 8 && (double)sisb__min(tile, w) * sisb__min(tile, h) * (lookups + 1.0) > SISB__GPU_TASK_SIZE) {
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
    gpu->gl_DeleteBuffers(4, gpu->buffers);
    gpu->gl_DeleteSamplers(1, &gpu->sampler);
    gpu->gl_DeleteProgram(gpu->convertProgram);
    gpu->gl_DeleteProgram(gpu->copyProgram);
    gpu->gl_DeleteProgram(gpu->blurProgram);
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
    gpu->gl_GenBuffers(4, gpu->buffers);
    gpu->gl_GenSamplers(1, &gpu->sampler);
    gpu->gl_SamplerParameteri(gpu->sampler, SISB__GL_TEXTURE_MIN_FILTER, SISB__GL_NEAREST);
    gpu->gl_SamplerParameteri(gpu->sampler, SISB__GL_TEXTURE_MAG_FILTER, SISB__GL_NEAREST);
#define SISB__GPU_COMPILE(lines) sisb__gpu_compile(gpu, lines, (int32_t)(sizeof(lines) / sizeof((lines)[0])))
    gpu->convertProgram = SISB__GPU_COMPILE(sisb__convert_shader);
    gpu->copyProgram = gpu->convertProgram ? SISB__GPU_COMPILE(sisb__copy_shader) : 0;
    gpu->blurProgram = gpu->copyProgram ? SISB__GPU_COMPILE(sisb__blur_shader) : 0;
    gpu->bakeProgram = gpu->blurProgram ? SISB__GPU_COMPILE(sisb__bake_shader) : 0;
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
