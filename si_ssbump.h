/* MIT license. The full text is at the end of this file. */

/***************************************************************************
 * Sir Irk's self-shadowing bump map (SSBUMP) baker
 *
 * Basic use:
 *     #define SI_SSBUMP_IMPLEMENTATION in one file before including this header to get
 *     the implementation. Otherwise this acts as a regular header file.
 *
 *     uint32_t *in = ...load pixels from a height map or a color image
 *     sisb_options options = sisb_default_options();
 *     options.scale = 2.0f;
 *     uint32_t *ssbump = sisb_ssbump(in, w, h, &options); // or NULL for the default options
 *     ...write the SSBUMP to a file
 *     free(ssbump);
 *
 * Pixels are 32 bit with red in the lowest byte, then green, blue and alpha.
 *
 * What the output means:
 *     Each channel is the light that a pixel gets from one fixed direction, with x to the right, y down the image and
 *     z out of the surface. Light that nearby heights block is missing, which is the self-shadowing.
 *         Red:   from the right        ( 0.816497,  0.000000, 0.577350)
 *         Green: from the bottom left  (-0.408248,  0.707107, 0.577350)
 *         Blue:  from the top left     (-0.408248, -0.707107, 0.577350)
 *     A flat surface with nothing around it is 0.577 in each channel, or 147 in 8 bits.
 *     Without shadows, red * R + green * G + blue * B gives back the surface normal.
 *
 * Other defines you can use (before including this file):
 *     #define SI_SSBUMP_STATIC for static definitions (no extern functions)
 *     #define SISB_USE_SIMD 0 to only use scalar code
 *     #define SISB_MALLOC(size) and SISB_FREE(ptr) to replace malloc and free
 *
 *
 * Changelog:
 *     1.3.1 Cleaned up the internal code. The API and the output are the same as in 1.3.
 *     1.3 Added occlusionInColors to bake ambient occlusion into red, green and blue, and occlusionMap to use your own.
 *     1.2 Added occlusionStrength, occlusionRadius, occlusionDirections and occlusionSamples to control the ambient occlusion.
 *     1.1 Added the shadowMode option, which can match the shadows of Valve's height2ssbump.
 *     1.0 First public version.
 *
 ***************************************************************************/

#ifndef SI_SSBUMP_H
#define SI_SSBUMP_H

// From 1.0, a new major version can break existing code and a new minor version only adds to it.
// Releases like 1.3.1 change neither the API nor these numbers.
#define SISB_VERSION_MAJOR 1
#define SISB_VERSION_MINOR 3

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef SISB_DEF
#ifdef SI_SSBUMP_STATIC
#define SISB_DEF static
#else
#define SISB_DEF
#endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    sisb_height_luminance, // From color. Grey images keep their values
    sisb_height_red,       // From the red channel only
    sisb_height_alpha,     // From the alpha channel, where Valve's height2ssbump reads heights
} sisb_height_source;

typedef enum
{
    sisb_edge_clamp, // Repeat the border pixels
    sisb_edge_wrap,  // Continue from the opposite side, for tiling textures. Shadows cross the border too
} sisb_edge_mode;

typedef enum
{
    sisb_shadow_diffuse, // Light from low angles counts less, like on a real matte surface
    sisb_shadow_valve,   // Light from every angle counts the same, like Valve's height2ssbump. Darker and wider shadows
} sisb_shadow_mode;

// Always start from sisb_default_options(). A zeroed struct is not valid.
typedef struct
{
    float scale;                     // Default 1, where white is 8 pixels above black. Negative sinks bright areas
    float blurRadius;                // Default 0. Radius for gaussian blurring the heights first. Below 1 is off
    float shadow;                    // Default 1. Strength of the shadows from 0 to 1. 0 is the same light as a normal map
    float brightness;                // Default 1, where flat is 147. 0.57735 makes the channels of a flat surface add up to 1
    int32_t directions;              // Default 16. Directions to search around each pixel. At least 1
    int32_t samples;                 // Default 16. Heights to check along each direction. At least 1
    int32_t maxDistance;             // Default 128. How far away in pixels something can cast a shadow. At least 1
    sisb_height_source heightSource; // Default sisb_height_luminance. Not used when you pass in float heights
    sisb_edge_mode edge;             // Default sisb_edge_clamp. What lies past the border
    int occlusionInAlpha;            // Default 0, where alpha is 255. Non-zero writes ambient occlusion to alpha
    int flipY;                       // Default 0, where green is light from the bottom left. Non-zero swaps green and blue
    sisb_shadow_mode shadowMode;     // Default sisb_shadow_diffuse. How much light the blocked part of the sky takes away

    // These only change the ambient occlusion, so they do nothing without occlusionInAlpha or occlusionInColors
    float occlusionStrength;     // Default 1. 0 is no occlusion, and above 1 makes it darker. Open areas always stay white
    int32_t occlusionRadius;     // Default 0, which uses maxDistance. How far away in pixels occlusion fades out completely
    int32_t occlusionDirections; // Default 0, which uses directions. Directions to search around each pixel
    int32_t occlusionSamples;    // Default 0, which uses samples. Heights to check along each direction

    // Default 0. Non-zero multiplies red, green and blue by the ambient occlusion, for shaders that do not read it from alpha.
    // The shadows already block some of the same light, so low areas get darkened twice. Lower "shadow" if that is too dark.
    int occlusionInColors;

    // Default NULL, which finds the ambient occlusion from the heights. Otherwise w * h floats of your own to use instead, from
    // 0 for none of the light to 1 for all of it. Only occlusionStrength changes it. sisb_height_map_buffer converts 8 bit images
    const float *occlusionMap;
} sisb_options;

SISB_DEF sisb_options
sisb_default_options(void);

// Functions ending in _buffer write to a buffer that you pass in. Functions that return a buffer allocate it, and you
// free it with free() or with your own SISB_FREE.
// "options" can always be NULL for the defaults. Functions that return an int return 1 on success and 0 on failure, which
// means out of memory, a size that is not positive or an invalid option. Functions that return a buffer return NULL instead.

SISB_DEF uint32_t *
sisb_ssbump(const uint32_t *in, int32_t w, int32_t h, const sisb_options *options);
// Allocates a new buffer and bakes an 8 bit image into it

SISB_DEF int
sisb_ssbump_buffer(const uint32_t *in, uint32_t *out, int32_t w, int32_t h, const sisb_options *options);
// Same as sisb_ssbump but takes a pre-allocated buffer of w * h pixels for output, which can be the same as "in"

SISB_DEF uint32_t *
sisb_ssbump_from_heights(const float *heights, int32_t w, int32_t h, const sisb_options *options);
// Same as sisb_ssbump but from float heights, normally 0 to 1. Use this for 16 bit or float height maps

SISB_DEF int
sisb_ssbump_from_heights_buffer(const float *heights, uint32_t *out, int32_t w, int32_t h, const sisb_options *options);
// Same as sisb_ssbump_from_heights but takes a pre-allocated buffer of w * h pixels for output

SISB_DEF int
sisb_ssbump_rows_buffer(const float *heights,
                        uint32_t *out,
                        int32_t w,
                        int32_t h,
                        int32_t firstRow,
                        int32_t rowCount,
                        const sisb_options *options);
// Bakes only "rowCount" rows, starting at "firstRow", so that you can split an image over your own threads
// "heights" and "out" are still the whole image. Only the chosen rows of "out" are written
// Ignores "blurRadius". Call sisb_blur_height_map once before you start the threads

SISB_DEF int
sisb_height_map_buffer(const uint32_t *in, float *heights, int32_t w, int32_t h, sisb_height_source source);
// Converts an 8 bit image to heights from 0 to 1

SISB_DEF int
sisb_blur_height_map(float *heights, float *temp, int32_t w, int32_t h, float radius, sisb_edge_mode edge);
// Gaussian blurs "heights" in place. The radius is limited to half of the smaller side, and below 1 does nothing
// "temp" is scratch space for w * h floats. It can be NULL, which allocates and frees it for you
// "heights" is unchanged on failure

#ifdef __cplusplus
}
#endif

#endif // SI_SSBUMP_H

#if defined(SI_SSBUMP_IMPLEMENTATION) && !defined(SI_SSBUMP_IMPLEMENTATION_DONE)
#define SI_SSBUMP_IMPLEMENTATION_DONE

#if defined(SISB_MALLOC) != defined(SISB_FREE)
#error "Define both SISB_MALLOC and SISB_FREE, or neither"
#endif

#ifndef SISB_MALLOC
#define SISB_MALLOC(size) malloc(size)
#define SISB_FREE(ptr) free(ptr)
#endif

#ifndef SISB_USE_SIMD
// GCC and Clang do not enable SSE2 by default on 32 bit x86
#if defined(__x86_64__) || defined(_M_X64) || defined(__SSE2__) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#define SISB_USE_SIMD 1
#else
#define SISB_USE_SIMD 0
#endif
#endif

#if SISB_USE_SIMD
#ifdef __AVX2__
#include <immintrin.h>
#define SISB__SIMD_WIDTH 8
#define sisb__simd_float __m256
#define sisb__simd_op(name) _mm256_##name
#define sisb__simd_cmpgt_ps(a, b) _mm256_cmp_ps(a, b, _CMP_GT_OQ)
#else
#include <emmintrin.h>
#define SISB__SIMD_WIDTH 4
#define sisb__simd_float __m128
#define sisb__simd_op(name) _mm_##name
#define sisb__simd_cmpgt_ps(a, b) _mm_cmpgt_ps(a, b)
#endif
#define sisb__simd_loadu_ps(ptr) sisb__simd_op(loadu_ps)(ptr)
#define sisb__simd_storeu_ps(ptr, a) sisb__simd_op(storeu_ps)(ptr, a)
#define sisb__simd_set1_ps(a) sisb__simd_op(set1_ps)(a)
#define sisb__simd_add_ps(a, b) sisb__simd_op(add_ps)(a, b)
#define sisb__simd_sub_ps(a, b) sisb__simd_op(sub_ps)(a, b)
#define sisb__simd_mul_ps(a, b) sisb__simd_op(mul_ps)(a, b)
#define sisb__simd_div_ps(a, b) sisb__simd_op(div_ps)(a, b)
#define sisb__simd_sqrt_ps(a) sisb__simd_op(sqrt_ps)(a)
#define sisb__simd_min_ps(a, b) sisb__simd_op(min_ps)(a, b) // Like sisb__min, this gives "b" when either is NaN
#define sisb__simd_max_ps(a, b) sisb__simd_op(max_ps)(a, b) // Like sisb__max, this gives "b" when either is NaN
#define sisb__simd_and_ps(a, b) sisb__simd_op(and_ps)(a, b)
#define sisb__simd_andnot_ps(a, b) sisb__simd_op(andnot_ps)(a, b)
#define sisb__simd_or_ps(a, b) sisb__simd_op(or_ps)(a, b)
#define sisb__fastest(name) name##_simd // The version of a row function that this build should call
#else
#define sisb__fastest(name) name
#endif // SISB_USE_SIMD

#ifdef __cplusplus
extern "C" {
#endif

#define sisb__min(a, b) ((a) < (b) ? (a) : (b))
#define sisb__max(a, b) ((a) > (b) ? (a) : (b))

#define SISB__TWO_PI 6.28318530717958647692
#define SISB__MAX_SLOPE 10000.0f     // Keeps the float math finite for extreme heights
#define SISB__MAX_DISTANCE (1 << 20) // Keeps pixel offsets well inside an int32_t
#define SISB__VALVE_LIFT 0.5f        // How far above the surface sisb_shadow_valve looks from, in pixels. Fits Valve's output best

// Directions of the light for red, green and blue. They are at right angles to each other.
static const float sisb__basis[3][3] = {
    {0.81649658f, 0.0f, 0.57735027f},
    {-0.40824829f, 0.70710678f, 0.57735027f},
    {-0.40824829f, -0.70710678f, 0.57735027f},
};

static int
sisb__valid_size(int32_t w, int32_t h)
{
    return w > 0 && h > 0 && (size_t)w <= (size_t)-1 / sizeof(float) / (size_t)h;
}

static int
sisb__valid_options(const sisb_options *options)
{
    return options->directions > 0 && options->samples > 0 && options->maxDistance > 0 &&
           options->occlusionRadius >= 0 && options->occlusionDirections >= 0 && options->occlusionSamples >= 0 &&
           (options->edge == sisb_edge_clamp || options->edge == sisb_edge_wrap) &&
           (options->shadowMode == sisb_shadow_diffuse || options->shadowMode == sisb_shadow_valve);
}

static int32_t
sisb__edge_index(int32_t i, int32_t size, sisb_edge_mode edge)
{
    if (i >= 0 && i < size) {
        return i;
    }
    if (edge == sisb_edge_wrap) {
        i %= size;
        return i < 0 ? i + size : i;
    }
    return i < 0 ? 0 : size - 1;
}

SISB_DEF sisb_options
sisb_default_options(void)
{
    sisb_options result;
    result.scale = 1.0f;
    result.blurRadius = 0.0f;
    result.shadow = 1.0f;
    result.brightness = 1.0f;
    result.directions = 16;
    result.samples = 16;
    result.maxDistance = 128;
    result.heightSource = sisb_height_luminance;
    result.edge = sisb_edge_clamp;
    result.occlusionInAlpha = 0;
    result.flipY = 0;
    result.shadowMode = sisb_shadow_diffuse;
    result.occlusionStrength = 1.0f;
    result.occlusionRadius = 0;
    result.occlusionDirections = 0;
    result.occlusionSamples = 0;
    result.occlusionInColors = 0;
    result.occlusionMap = NULL;
    return result;
}

SISB_DEF int
sisb_height_map_buffer(const uint32_t *in, float *heights, int32_t w, int32_t h, sisb_height_source source)
{
    if (!sisb__valid_size(w, h)) {
        return 0;
    }

    size_t count = (size_t)w * h;
    switch (source) {
        case sisb_height_luminance: {
            for (size_t i = 0; i < count; ++i) {
                uint32_t c = in[i];
                float sum = 0.21f * (float)(c & 0xFFu) + 0.72f * (float)((c >> 8) & 0xFFu) + 0.07f * (float)((c >> 16) & 0xFFu);
                heights[i] = sum * (1.0f / 255.0f);
            }
        } break;

        case sisb_height_red: {
            for (size_t i = 0; i < count; ++i) {
                heights[i] = (float)(in[i] & 0xFFu) * (1.0f / 255.0f);
            }
        } break;

        case sisb_height_alpha: {
            for (size_t i = 0; i < count; ++i) {
                heights[i] = (float)(in[i] >> 24) * (1.0f / 255.0f);
            }
        } break;

        default: return 0;
    }
    return 1;
}

static void
sisb__generate_gaussian_box(int32_t *outRadii, int32_t n, float radius)
{
    float wIdeal = sqrtf((12.0f * radius * radius / (float)n) + 1.0f);
    int32_t wl = (int32_t)floorf(wIdeal);
    if (wl % 2 == 0) {
        --wl;
    }
    int32_t wu = wl + 2;

    float fn = (float)n;
    float fwl = (float)wl;
    float mIdeal = (12.0f * radius * radius - fn * fwl * fwl - 4.0f * fn * fwl - 3.0f * fn) / (-4.0f * fwl - 4.0f);
    int32_t m = (int32_t)roundf(mIdeal);

    for (int32_t i = 0; i < n; ++i) {
        outRadii[i] = (((i < m) ? wl : wu) - 1) / 2;
    }
}

// NOTE: three box blurs come close to a gaussian. Based on
// http://blog.ivank.net/fastest-gaussian-blur.html
// The running sums are doubles. Floats would collect rounding errors along the row, which show up as slopes in flat areas.
static void
sisb__box_blur_h(const float *in, float *out, int32_t w, int32_t h, int32_t r, sisb_edge_mode edge)
{
    double invSize = 1.0 / (r + r + 1);
    for (int32_t y = 0; y < h; ++y) {
        const float *inRow = in + (size_t)y * w;
        float *outRow = out + (size_t)y * w;

        // Start with the box centered one pixel left of the image
        double sum = 0.0;
        for (int32_t x = -r - 1; x < r; ++x) {
            sum += inRow[sisb__edge_index(x, w, edge)];
        }
        for (int32_t x = 0; x < w; ++x) {
            sum += (double)inRow[sisb__edge_index(x + r, w, edge)] - inRow[sisb__edge_index(x - r - 1, w, edge)];
            outRow[x] = (float)(sum * invSize);
        }
    }
}

#define SISB__BLUR_STRIP_WIDTH 1024

// NOTE: walking down one column at a time misses the cache on nearly every pixel, so this goes row by row
// and keeps a running sum per column. Working in strips keeps the sums in a small buffer on the stack.
static void
sisb__box_blur_v(const float *in, float *out, int32_t w, int32_t h, int32_t r, sisb_edge_mode edge)
{
    double sums[SISB__BLUR_STRIP_WIDTH];
    double invSize = 1.0 / (r + r + 1);

    for (int32_t xs = 0; xs < w; xs += SISB__BLUR_STRIP_WIDTH) {
        int32_t count = sisb__min(SISB__BLUR_STRIP_WIDTH, w - xs);

        // Start with the box centered one row above the image
        for (int32_t x = 0; x < count; ++x) {
            sums[x] = 0.0;
        }
        for (int32_t y = -r - 1; y < r; ++y) {
            const float *row = in + (size_t)sisb__edge_index(y, h, edge) * w + xs;
            for (int32_t x = 0; x < count; ++x) {
                sums[x] += row[x];
            }
        }

        for (int32_t y = 0; y < h; ++y) {
            const float *enter = in + (size_t)sisb__edge_index(y + r, h, edge) * w + xs;
            const float *leave = in + (size_t)sisb__edge_index(y - r - 1, h, edge) * w + xs;
            float *outRow = out + (size_t)y * w + xs;
            for (int32_t x = 0; x < count; ++x) {
                sums[x] += (double)enter[x] - leave[x];
                outRow[x] = (float)(sums[x] * invSize);
            }
        }
    }
}

SISB_DEF int
sisb_blur_height_map(float *heights, float *temp, int32_t w, int32_t h, float radius, sisb_edge_mode edge)
{
    if (!sisb__valid_size(w, h) || (edge != sisb_edge_clamp && edge != sisb_edge_wrap)) {
        return 0;
    }
    if (!(radius >= 1.0f)) {
        return 1;
    }

    float *allocated = NULL;
    if (!temp) {
        temp = allocated = (float *)SISB_MALLOC((size_t)w * h * sizeof(float));
        if (!temp) {
            return 0;
        }
    }

    radius = sisb__min((float)(sisb__min(w, h) / 2), radius);

    int32_t boxes[3];
    sisb__generate_gaussian_box(boxes, 3, radius);

    // A box can still come out wider than the image, so limit each one to what fits in both directions.
    int32_t maxBoxRadius = (sisb__min(w, h) - 1) / 2;

    for (int32_t i = 0; i < 3; ++i) {
        int32_t boxRadius = sisb__min(boxes[i], maxBoxRadius);
        if (boxRadius > 0) {
            sisb__box_blur_h(heights, temp, w, h, boxRadius, edge);
            sisb__box_blur_v(temp, heights, w, h, boxRadius, edge);
        }
    }

    if (allocated) {
        SISB_FREE(allocated);
    }
    return 1;
}

// Limits a slope and turns NaN into the lower limit
static float
sisb__clamp_slope(float slope)
{
    slope = slope > -SISB__MAX_SLOPE ? slope : -SISB__MAX_SLOPE;
    return slope < SISB__MAX_SLOPE ? slope : SISB__MAX_SLOPE;
}

// Fills "distances" with how far along a direction to look, and returns how many there are. The steps grow with the
// distance, because near heights matter most, but are never shorter than a pixel.
static int32_t
sisb__sample_distances(float *distances, int32_t samples, int32_t maxDistance)
{
    distances[0] = 1.0f;
    int32_t count = 1;
    for (; count < samples; ++count) {
        float previous = distances[count - 1];
        if (previous + 1.0f > (float)maxDistance) {
            break;
        }
        float distance = powf((float)maxDistance, (float)count / (float)(samples - 1));
        distance = sisb__max(distance, previous + 1.0f);
        distances[count] = sisb__min(distance, (float)maxDistance);
    }
    return count;
}

// The heights of a bake and how to look at them
typedef struct
{
    const float *heights;
    int32_t w, h;
    sisb_edge_mode edge;
    float relief; // How many pixels high a height of 1 is
} sisb__height_field;

// One way to look around each pixel, and which light to add up along the way
typedef struct
{
    int32_t directions;
    int32_t samples; // At most this many distances in each direction
    int32_t maxDistance;
    float *distances; // How far to look for each sample, from sisb__sample_distances
    int32_t distanceCount;
    int addLight;     // For red, green and blue
    int addAmbient;   // For ambient occlusion
    float fadeRadius; // Ambient occlusion fades out up to this distance. 0 means no fade
} sisb__search;

// Working memory with one value for each pixel in the current row. "open" is the light from the sky that nothing blocks, and
// "all" is what it would be with only the surface itself in the way. Index 3 of those is for ambient occlusion.
typedef struct
{
    float *slopeX, *slopeY;
    float *surface; // Slope of the surface in the current direction
    float *horizon; // Slope up to the horizon in the current direction
    float *open[4];
    float *all[4];
} sisb__rows;

#define SISB__ROW_COUNT 12 // How many rows sisb__rows points to

// The four pixels around an offset, where "row0" and "row1" already include it, and how much each one counts
typedef struct
{
    const float *row0;
    const float *row1;
    float w00, w10, w01, w11;
} sisb__sample;

// Raises "horizon" to the slope from each height in "center" to the sampled height, for the pixels from "xs" to "xe".
// "lift" lowers the slopes, for looking from a little above the surface.
static void
sisb__raise_row(const sisb__sample *sample,
                const float *center,
                float *horizon,
                int32_t xs,
                int32_t xe,
                float slopeScale,
                float lift)
{
    const float *a = sample->row0;
    const float *b = sample->row1;
    for (int32_t x = xs; x < xe; ++x) {
        float top = a[x] * sample->w00 + a[x + 1] * sample->w10;
        float bottom = b[x] * sample->w01 + b[x + 1] * sample->w11;
        float slope = (top + bottom) - center[x] * slopeScale - lift;
        horizon[x] = sisb__max(slope, horizon[x]);
    }
}

#if SISB_USE_SIMD
static void
sisb__raise_row_simd(const sisb__sample *sample,
                     const float *center,
                     float *horizon,
                     int32_t xs,
                     int32_t xe,
                     float slopeScale,
                     float lift)
{
    const float *a = sample->row0;
    const float *b = sample->row1;
    sisb__simd_float w00 = sisb__simd_set1_ps(sample->w00);
    sisb__simd_float w10 = sisb__simd_set1_ps(sample->w10);
    sisb__simd_float w01 = sisb__simd_set1_ps(sample->w01);
    sisb__simd_float w11 = sisb__simd_set1_ps(sample->w11);
    sisb__simd_float scale = sisb__simd_set1_ps(slopeScale);
    sisb__simd_float lower = sisb__simd_set1_ps(lift);

    int32_t x = xs;
    for (; x <= xe - SISB__SIMD_WIDTH; x += SISB__SIMD_WIDTH) {
        sisb__simd_float top = sisb__simd_add_ps(sisb__simd_mul_ps(sisb__simd_loadu_ps(a + x), w00),
                                                 sisb__simd_mul_ps(sisb__simd_loadu_ps(a + x + 1), w10));
        sisb__simd_float bottom = sisb__simd_add_ps(sisb__simd_mul_ps(sisb__simd_loadu_ps(b + x), w01),
                                                    sisb__simd_mul_ps(sisb__simd_loadu_ps(b + x + 1), w11));
        sisb__simd_float start = sisb__simd_mul_ps(sisb__simd_loadu_ps(center + x), scale);
        sisb__simd_float slope = sisb__simd_sub_ps(sisb__simd_sub_ps(sisb__simd_add_ps(top, bottom), start), lower);
        sisb__simd_storeu_ps(horizon + x, sisb__simd_max_ps(slope, sisb__simd_loadu_ps(horizon + x)));
    }
    sisb__raise_row(sample, center, horizon, x, xe, slopeScale, lift);
}
#endif

// Raises "horizon" to the slope from each pixel in row "y" to the height at a distance from it in the direction (dirX, dirY)
static void
sisb__raise_horizon(const sisb__height_field *field, float *horizon, int32_t y, float dirX, float dirY, float distance, float lift)
{
    int32_t w = field->w;
    int32_t h = field->h;
    sisb_edge_mode edge = field->edge;
    float slopeScale = field->relief / distance;
    float slopeLift = lift / distance;

    float dx = dirX * distance;
    float dy = dirY * distance;
    float floorX = floorf(dx);
    float floorY = floorf(dy);
    int32_t ix = (int32_t)floorX;
    int32_t iy = (int32_t)floorY;
    float fx = dx - floorX;
    float fy = dy - floorY;

    const float *center = field->heights + (size_t)y * w;
    const float *row0 = field->heights + (size_t)sisb__edge_index(y + iy, h, edge) * w;
    const float *row1 = field->heights + (size_t)sisb__edge_index(y + iy + 1, h, edge) * w;

    sisb__sample sample;
    sample.w00 = (1.0f - fx) * (1.0f - fy) * slopeScale;
    sample.w10 = fx * (1.0f - fy) * slopeScale;
    sample.w01 = (1.0f - fx) * fy * slopeScale;
    sample.w11 = fx * fy * slopeScale;

    // Pixels from "xs" to "xe" look at heights inside the row. The others need the edge mode.
    int32_t xs = sisb__min(sisb__max(-ix, 0), w);
    int32_t xe = sisb__max(sisb__min(w - 1 - ix, w), xs);

    if (xs < xe) {
        sample.row0 = row0 + ix;
        sample.row1 = row1 + ix;
        sisb__fastest(sisb__raise_row)(&sample, center, horizon, xs, xe, slopeScale, slopeLift);
    }

    for (int32_t x = 0; x < w; ++x) {
        if (x == xs) {
            x = xe; // The rest was done above
            if (x == w) {
                break;
            }
        }
        int32_t x0 = sisb__edge_index(x + ix, w, edge);
        int32_t x1 = sisb__edge_index(x + ix + 1, w, edge);
        float top = row0[x0] * sample.w00 + row0[x1] * sample.w10;
        float bottom = row1[x0] * sample.w01 + row1[x1] * sample.w11;
        float slope = (top + bottom) - center[x] * slopeScale - slopeLift;
        horizon[x] = sisb__max(slope, horizon[x]);
    }
}

static void
sisb__clear_horizon(float *horizon, int32_t w)
{
    for (int32_t x = 0; x < w; ++x) {
        horizon[x] = -SISB__MAX_SLOPE;
    }
}

// Fills "horizon" with the slope up to the highest thing in the direction (dirX, dirY), for each pixel in row "y"
static void
sisb__find_horizon(const sisb__height_field *field,
                   const sisb__search *search,
                   float *horizon,
                   int32_t y,
                   float dirX,
                   float dirY,
                   float lift)
{
    sisb__clear_horizon(horizon, field->w);
    for (int32_t i = 0; i < search->distanceCount; ++i) {
        sisb__raise_horizon(field, horizon, y, dirX, dirY, search->distances[i], lift);
    }
}

// Light that reaches a surface from the sky above a horizon, in one direction around the pixel.
//
// "surface" is the slope of the surface in that direction and "horizon" is the slope up to the horizon. With the angle v above
// the horizontal, this integrates light(v) * facing(v) * cos(v) from the horizon to straight up, where
//     light(v)  = across * cos(v) + up * sin(v), the falloff around the direction of the light
//     facing(v) = sin(v) - surface * cos(v), how much the surface faces the sky at v
static float
sisb__sky_light(float across, float up, float surface, float horizon)
{
    float c = 1.0f / sqrtf(1.0f + horizon * horizon);
    float s = horizon * c;
    float rest = s > 0.0f ? c * c / (1.0f + s) : 1.0f - s; // 1 - s, without losing precision when s is close to 1
    return ((across - surface * up) * c * c * c + up * rest * (1.0f + s + s * s) - surface * across * rest * rest * (2.0f + s)) *
           (1.0f / 3.0f);
}

// The angle between straight up and a slope, from 0 to pi. The polynomial is a fit of atan from 0 to 1, within 4e-7.
static float
sisb__angle_from_up(float slope)
{
    float size = slope < 0.0f ? -slope : slope;
    float z = sisb__min(size, 1.0f) / sisb__max(size, 1.0f);
    float z2 = z * z;
    float p = 0.00737396f;
    p = p * z2 - 0.03551975f;
    p = p * z2 + 0.08216761f;
    p = p * z2 - 0.13398791f;
    p = p * z2 + 0.19861854f;
    p = p * z2 - 0.33325395f;
    float angle = z + z * z2 * p;
    angle = size > 1.0f ? angle : 1.57079633f - angle;
    return slope < 0.0f ? 3.14159265f - angle : angle;
}

// Like sisb__sky_light, but for light that is equal from all sides. That gives ambient occlusion.
static float
sisb__sky_ambient(float surface, float horizon)
{
    float c2 = 1.0f / (1.0f + horizon * horizon);
    return 0.5f * (c2 - surface * (sisb__angle_from_up(horizon) - horizon * c2));
}

// Finds the slope of the surface in the direction (dirX, dirY), which also hides the sky below it from the horizon
static void
sisb__surface_row(const float *slopeX, const float *slopeY, float *surface, float *horizon, int32_t xs, int32_t xe, float dirX, float dirY)
{
    for (int32_t x = xs; x < xe; ++x) {
        surface[x] = sisb__clamp_slope(dirX * slopeX[x] + dirY * slopeY[x]);
        horizon[x] = sisb__clamp_slope(sisb__max(horizon[x], surface[x]));
    }
}

// Adds the light for one channel. "open" stops at the horizon and "all" stops at the surface itself.
static void
sisb__light_row(const float *surface, const float *horizon, float *open, float *all, int32_t xs, int32_t xe, float across, float up)
{
    float lowest = -across / up; // Below this slope the light would be negative
    for (int32_t x = xs; x < xe; ++x) {
        open[x] += sisb__sky_light(across, up, surface[x], sisb__max(horizon[x], lowest));
        all[x] += sisb__sky_light(across, up, surface[x], sisb__max(surface[x], lowest));
    }
}

// Like sisb__light_row, but without the facing(v) factor. That is the integral of light(v) * cos(v), which is "up" times
// sisb__sky_ambient for a surface with a slope of -across / up. Valve's tool only counts light from above the horizontal,
// even on a tilted surface, so "all" is the same for every pixel.
static void
sisb__even_light_row(const float *horizon, float *open, float *all, int32_t xs, int32_t xe, float across, float up)
{
    float lowest = -across / up;
    float start = sisb__max(lowest, 0.0f);
    float allLight = up * sisb__sky_ambient(lowest, start);
    for (int32_t x = xs; x < xe; ++x) {
        open[x] += up * sisb__sky_ambient(lowest, sisb__clamp_slope(sisb__max(horizon[x], start)));
        all[x] += allLight;
    }
}

static void
sisb__ambient_row(const float *surface, const float *horizon, float *open, float *all, int32_t xs, int32_t xe)
{
    for (int32_t x = xs; x < xe; ++x) {
        open[x] += sisb__sky_ambient(surface[x], horizon[x]);
        all[x] += sisb__sky_ambient(surface[x], surface[x]);
    }
}

// Adds only one of the two, multiplied by "weight"
static void
sisb__weighted_ambient_row(const float *surface, const float *horizon, float *light, int32_t xs, int32_t xe, float weight)
{
    for (int32_t x = xs; x < xe; ++x) {
        light[x] += weight * sisb__sky_ambient(surface[x], sisb__clamp_slope(horizon[x]));
    }
}

#if SISB_USE_SIMD
// Picks "a" where the mask is set and "b" elsewhere
static sisb__simd_float
sisb__select_simd(sisb__simd_float mask, sisb__simd_float a, sisb__simd_float b)
{
    return sisb__simd_or_ps(sisb__simd_and_ps(mask, a), sisb__simd_andnot_ps(mask, b));
}

static sisb__simd_float
sisb__clamp_slope_simd(sisb__simd_float slope)
{
    slope = sisb__simd_max_ps(slope, sisb__simd_set1_ps(-SISB__MAX_SLOPE));
    return sisb__simd_min_ps(slope, sisb__simd_set1_ps(SISB__MAX_SLOPE));
}

// This takes "across" and "up" as pointers because MSVC cannot pass more than three vectors by value on 32 bit x86
static sisb__simd_float
sisb__sky_light_simd(const sisb__simd_float *acrossPtr,
                     const sisb__simd_float *upPtr,
                     sisb__simd_float surface,
                     sisb__simd_float horizon)
{
    sisb__simd_float across = *acrossPtr;
    sisb__simd_float up = *upPtr;
    sisb__simd_float one = sisb__simd_set1_ps(1.0f);
    sisb__simd_float c = sisb__simd_div_ps(one, sisb__simd_sqrt_ps(sisb__simd_add_ps(one, sisb__simd_mul_ps(horizon, horizon))));
    sisb__simd_float s = sisb__simd_mul_ps(horizon, c);
    sisb__simd_float c2 = sisb__simd_mul_ps(c, c);
    sisb__simd_float rest = sisb__select_simd(sisb__simd_cmpgt_ps(s, sisb__simd_set1_ps(0.0f)),
                                              sisb__simd_div_ps(c2, sisb__simd_add_ps(one, s)),
                                              sisb__simd_sub_ps(one, s));

    sisb__simd_float a = sisb__simd_mul_ps(sisb__simd_sub_ps(across, sisb__simd_mul_ps(surface, up)), sisb__simd_mul_ps(c2, c));
    sisb__simd_float b = sisb__simd_mul_ps(sisb__simd_mul_ps(up, rest),
                                           sisb__simd_add_ps(sisb__simd_add_ps(one, s), sisb__simd_mul_ps(s, s)));
    sisb__simd_float d = sisb__simd_mul_ps(sisb__simd_mul_ps(sisb__simd_mul_ps(surface, across), sisb__simd_mul_ps(rest, rest)),
                                           sisb__simd_add_ps(sisb__simd_set1_ps(2.0f), s));
    return sisb__simd_mul_ps(sisb__simd_sub_ps(sisb__simd_add_ps(a, b), d), sisb__simd_set1_ps(1.0f / 3.0f));
}

static sisb__simd_float
sisb__angle_from_up_simd(sisb__simd_float slope)
{
    sisb__simd_float zero = sisb__simd_set1_ps(0.0f);
    sisb__simd_float one = sisb__simd_set1_ps(1.0f);
    sisb__simd_float size = sisb__simd_max_ps(slope, sisb__simd_sub_ps(zero, slope));
    sisb__simd_float z = sisb__simd_div_ps(sisb__simd_min_ps(size, one), sisb__simd_max_ps(size, one));
    sisb__simd_float z2 = sisb__simd_mul_ps(z, z);
    sisb__simd_float p = sisb__simd_set1_ps(0.00737396f);
    p = sisb__simd_add_ps(sisb__simd_mul_ps(p, z2), sisb__simd_set1_ps(-0.03551975f));
    p = sisb__simd_add_ps(sisb__simd_mul_ps(p, z2), sisb__simd_set1_ps(0.08216761f));
    p = sisb__simd_add_ps(sisb__simd_mul_ps(p, z2), sisb__simd_set1_ps(-0.13398791f));
    p = sisb__simd_add_ps(sisb__simd_mul_ps(p, z2), sisb__simd_set1_ps(0.19861854f));
    p = sisb__simd_add_ps(sisb__simd_mul_ps(p, z2), sisb__simd_set1_ps(-0.33325395f));
    sisb__simd_float angle = sisb__simd_add_ps(z, sisb__simd_mul_ps(sisb__simd_mul_ps(z, z2), p));
    angle = sisb__select_simd(sisb__simd_cmpgt_ps(size, one), angle, sisb__simd_sub_ps(sisb__simd_set1_ps(1.57079633f), angle));
    return sisb__select_simd(sisb__simd_cmpgt_ps(zero, slope), sisb__simd_sub_ps(sisb__simd_set1_ps(3.14159265f), angle), angle);
}

static sisb__simd_float
sisb__sky_ambient_simd(sisb__simd_float surface, sisb__simd_float horizon)
{
    sisb__simd_float one = sisb__simd_set1_ps(1.0f);
    sisb__simd_float c2 = sisb__simd_div_ps(one, sisb__simd_add_ps(one, sisb__simd_mul_ps(horizon, horizon)));
    sisb__simd_float rest = sisb__simd_sub_ps(sisb__angle_from_up_simd(horizon), sisb__simd_mul_ps(horizon, c2));
    return sisb__simd_mul_ps(sisb__simd_set1_ps(0.5f), sisb__simd_sub_ps(c2, sisb__simd_mul_ps(surface, rest)));
}

static void
sisb__surface_row_simd(const float *slopeX,
                       const float *slopeY,
                       float *surface,
                       float *horizon,
                       int32_t xs,
                       int32_t xe,
                       float dirX,
                       float dirY)
{
    sisb__simd_float dx = sisb__simd_set1_ps(dirX);
    sisb__simd_float dy = sisb__simd_set1_ps(dirY);
    int32_t x = xs;
    for (; x <= xe - SISB__SIMD_WIDTH; x += SISB__SIMD_WIDTH) {
        sisb__simd_float slope = sisb__simd_add_ps(sisb__simd_mul_ps(dx, sisb__simd_loadu_ps(slopeX + x)),
                                                   sisb__simd_mul_ps(dy, sisb__simd_loadu_ps(slopeY + x)));
        slope = sisb__clamp_slope_simd(slope);
        sisb__simd_storeu_ps(surface + x, slope);
        sisb__simd_storeu_ps(horizon + x, sisb__clamp_slope_simd(sisb__simd_max_ps(sisb__simd_loadu_ps(horizon + x), slope)));
    }
    sisb__surface_row(slopeX, slopeY, surface, horizon, x, xe, dirX, dirY);
}

static void
sisb__light_row_simd(const float *surface, const float *horizon, float *open, float *all, int32_t xs, int32_t xe, float across, float up)
{
    sisb__simd_float a = sisb__simd_set1_ps(across);
    sisb__simd_float u = sisb__simd_set1_ps(up);
    sisb__simd_float lowest = sisb__simd_set1_ps(-across / up);
    int32_t x = xs;
    for (; x <= xe - SISB__SIMD_WIDTH; x += SISB__SIMD_WIDTH) {
        sisb__simd_float slope = sisb__simd_loadu_ps(surface + x);
        sisb__simd_float top = sisb__simd_loadu_ps(horizon + x);
        sisb__simd_float openLight = sisb__sky_light_simd(&a, &u, slope, sisb__simd_max_ps(top, lowest));
        sisb__simd_float allLight = sisb__sky_light_simd(&a, &u, slope, sisb__simd_max_ps(slope, lowest));
        sisb__simd_storeu_ps(open + x, sisb__simd_add_ps(sisb__simd_loadu_ps(open + x), openLight));
        sisb__simd_storeu_ps(all + x, sisb__simd_add_ps(sisb__simd_loadu_ps(all + x), allLight));
    }
    sisb__light_row(surface, horizon, open, all, x, xe, across, up);
}

static void
sisb__even_light_row_simd(const float *horizon, float *open, float *all, int32_t xs, int32_t xe, float across, float up)
{
    float lowestSlope = -across / up;
    float startSlope = sisb__max(lowestSlope, 0.0f);
    sisb__simd_float u = sisb__simd_set1_ps(up);
    sisb__simd_float lowest = sisb__simd_set1_ps(lowestSlope);
    sisb__simd_float start = sisb__simd_set1_ps(startSlope);
    sisb__simd_float allLight = sisb__simd_set1_ps(up * sisb__sky_ambient(lowestSlope, startSlope));
    int32_t x = xs;
    for (; x <= xe - SISB__SIMD_WIDTH; x += SISB__SIMD_WIDTH) {
        sisb__simd_float top = sisb__clamp_slope_simd(sisb__simd_max_ps(sisb__simd_loadu_ps(horizon + x), start));
        sisb__simd_float openLight = sisb__simd_mul_ps(u, sisb__sky_ambient_simd(lowest, top));
        sisb__simd_storeu_ps(open + x, sisb__simd_add_ps(sisb__simd_loadu_ps(open + x), openLight));
        sisb__simd_storeu_ps(all + x, sisb__simd_add_ps(sisb__simd_loadu_ps(all + x), allLight));
    }
    sisb__even_light_row(horizon, open, all, x, xe, across, up);
}

static void
sisb__ambient_row_simd(const float *surface, const float *horizon, float *open, float *all, int32_t xs, int32_t xe)
{
    int32_t x = xs;
    for (; x <= xe - SISB__SIMD_WIDTH; x += SISB__SIMD_WIDTH) {
        sisb__simd_float slope = sisb__simd_loadu_ps(surface + x);
        sisb__simd_float openLight = sisb__sky_ambient_simd(slope, sisb__simd_loadu_ps(horizon + x));
        sisb__simd_float allLight = sisb__sky_ambient_simd(slope, slope);
        sisb__simd_storeu_ps(open + x, sisb__simd_add_ps(sisb__simd_loadu_ps(open + x), openLight));
        sisb__simd_storeu_ps(all + x, sisb__simd_add_ps(sisb__simd_loadu_ps(all + x), allLight));
    }
    sisb__ambient_row(surface, horizon, open, all, x, xe);
}

static void
sisb__weighted_ambient_row_simd(const float *surface, const float *horizon, float *light, int32_t xs, int32_t xe, float weight)
{
    sisb__simd_float scale = sisb__simd_set1_ps(weight);
    int32_t x = xs;
    for (; x <= xe - SISB__SIMD_WIDTH; x += SISB__SIMD_WIDTH) {
        sisb__simd_float top = sisb__clamp_slope_simd(sisb__simd_loadu_ps(horizon + x));
        sisb__simd_float added = sisb__simd_mul_ps(scale, sisb__sky_ambient_simd(sisb__simd_loadu_ps(surface + x), top));
        sisb__simd_storeu_ps(light + x, sisb__simd_add_ps(sisb__simd_loadu_ps(light + x), added));
    }
    sisb__weighted_ambient_row(surface, horizon, light, x, xe, weight);
}
#endif

// Finds the slope of the surface at each pixel in row "y"
static void
sisb__slope_rows(const sisb__height_field *field, const sisb__rows *rows, int32_t y)
{
    int32_t w = field->w;
    const float *row = field->heights + (size_t)y * w;
    const float *above = field->heights + (size_t)sisb__edge_index(y - 1, field->h, field->edge) * w;
    const float *below = field->heights + (size_t)sisb__edge_index(y + 1, field->h, field->edge) * w;
    for (int32_t x = 0; x < w; ++x) {
        float left = row[sisb__edge_index(x - 1, w, field->edge)];
        float right = row[sisb__edge_index(x + 1, w, field->edge)];
        rows->slopeX[x] = sisb__clamp_slope((right - left) * 0.5f * field->relief);
        rows->slopeY[x] = sisb__clamp_slope((below[x] - above[x]) * 0.5f * field->relief);
    }
}

// Adds ambient light for one direction, where things block less of it the further away they are and nothing from "fadeRadius" on.
// Heights are added to the horizon from near to far. The light above it after each step counts for as much as the fade drops
// until the next one, so everything ends up fading by the distance at which it first blocks the sky.
static void
sisb__add_faded_ambient(const sisb__height_field *field,
                        const sisb__search *search,
                        const sisb__rows *rows,
                        int32_t y,
                        float dirX,
                        float dirY)
{
    int32_t w = field->w;
    sisb__clear_horizon(rows->horizon, w);
    sisb__fastest(sisb__surface_row)(rows->slopeX, rows->slopeY, rows->surface, rows->horizon, 0, w, dirX, dirY);
    sisb__fastest(sisb__weighted_ambient_row)(rows->surface, rows->surface, rows->all[3], 0, w, 1.0f);

    float fade = 1.0f;
    for (int32_t i = 0; i <= search->distanceCount; ++i) {
        // The first step only has the surface itself in the way
        if (i > 0) {
            sisb__raise_horizon(field, rows->horizon, y, dirX, dirY, search->distances[i - 1], 0.0f);
        }
        float t = i < search->distanceCount ? search->distances[i] / search->fadeRadius : 1.0f;
        float nextFade = 1.0f - t * t;
        sisb__fastest(sisb__weighted_ambient_row)(rows->surface, rows->horizon, rows->open[3], 0, w, fade - nextFade);
        fade = nextFade;
    }
}

// Adds the light for red, green and blue in one direction, like Valve's height2ssbump
static void
sisb__add_valve_light(const sisb__height_field *field,
                      const sisb__search *search,
                      const sisb__rows *rows,
                      int32_t y,
                      float dirX,
                      float dirY)
{
    sisb__find_horizon(field, search, rows->horizon, y, dirX, dirY, SISB__VALVE_LIFT);
    for (int32_t c = 0; c < 3; ++c) {
        const float *basis = sisb__basis[c];
        float across = dirX * basis[0] + dirY * basis[1];
        sisb__fastest(sisb__even_light_row)(rows->horizon, rows->open[c], rows->all[c], 0, field->w, across, basis[2]);
    }
}

// Adds the light for red, green and blue, ambient light or both in one direction, from the same horizon
static void
sisb__add_diffuse_light(const sisb__height_field *field,
                        const sisb__search *search,
                        const sisb__rows *rows,
                        int32_t y,
                        float dirX,
                        float dirY,
                        int addLight)
{
    int32_t w = field->w;
    sisb__find_horizon(field, search, rows->horizon, y, dirX, dirY, 0.0f);
    sisb__fastest(sisb__surface_row)(rows->slopeX, rows->slopeY, rows->surface, rows->horizon, 0, w, dirX, dirY);
    for (int32_t c = 0; addLight && c < 3; ++c) {
        const float *basis = sisb__basis[c];
        float across = dirX * basis[0] + dirY * basis[1];
        sisb__fastest(sisb__light_row)(rows->surface, rows->horizon, rows->open[c], rows->all[c], 0, w, across, basis[2]);
    }
    if (search->addAmbient) {
        sisb__fastest(sisb__ambient_row)(rows->surface, rows->horizon, rows->open[3], rows->all[3], 0, w);
    }
}

// Adds up the light from all directions for each pixel in row "y"
static void
sisb__add_search(const sisb__height_field *field, const sisb__search *search, const sisb__rows *rows, int32_t y, int valveMode)
{
    if (!search->addLight && !search->addAmbient) {
        return;
    }
    for (int32_t d = 0; d < search->directions; ++d) {
        double angle = SISB__TWO_PI * (d + 0.5) / search->directions;
        float dirX = (float)cos(angle);
        float dirY = (float)sin(angle);

        if (search->fadeRadius > 0.0f) {
            sisb__add_faded_ambient(field, search, rows, y, dirX, dirY);
            continue;
        }
        if (search->addLight && valveMode) {
            sisb__add_valve_light(field, search, rows, y, dirX, dirY);
        }
        int addDiffuse = search->addLight && !valveMode;
        if (addDiffuse || search->addAmbient) {
            sisb__add_diffuse_light(field, search, rows, y, dirX, dirY, addDiffuse);
        }
    }
}

static uint32_t
sisb__to_byte(float value)
{
    value = value > 0.0f ? value : 0.0f; // Also turns NaN into 0
    value = value < 1.0f ? value : 1.0f;
    return (uint32_t)(value * 255.0f + 0.5f);
}

// Works out both searches from the options, except for the distances, which need memory. Ambient occlusion can use its own
// search. When that is the same as the one for the shadows, both share the first and the second has nothing to add.
static void
sisb__plan_searches(const sisb_options *options, sisb__search *shadow, sisb__search *ambient)
{
    shadow->directions = options->directions;
    shadow->maxDistance = sisb__min(options->maxDistance, SISB__MAX_DISTANCE);
    shadow->samples = sisb__min(options->samples, shadow->maxDistance);
    shadow->distances = NULL;
    shadow->distanceCount = 0;
    shadow->fadeRadius = 0.0f;

    int faded = options->occlusionRadius > 0;
    ambient->directions = options->occlusionDirections > 0 ? options->occlusionDirections : options->directions;
    ambient->maxDistance = sisb__min(faded ? options->occlusionRadius : options->maxDistance, SISB__MAX_DISTANCE);
    ambient->samples = sisb__min(options->occlusionSamples > 0 ? options->occlusionSamples : options->samples, ambient->maxDistance);
    ambient->distances = NULL;
    ambient->distanceCount = 0;
    ambient->fadeRadius = faded ? (float)ambient->maxDistance + 1.0f : 0.0f; // One pixel more, so that the last height still counts

    int needsAmbient = (options->occlusionInAlpha || options->occlusionInColors) && !options->occlusionMap;
    int shared = !faded && ambient->directions == shadow->directions && ambient->samples == shadow->samples;
    shadow->addLight = options->shadow > 0.0f;
    shadow->addAmbient = needsAmbient && shared;
    ambient->addLight = 0;
    ambient->addAmbient = needsAmbient && !shared;
}

// Turns the light in "rows" into pixels. "occlusionMap" is this row of the caller's own map, or NULL to use the light in "rows".
static void
sisb__write_row(const sisb__rows *rows, const float *occlusionMap, uint32_t *out, int32_t w, const sisb_options *options)
{
    float shadow = sisb__min(sisb__max(options->shadow, 0.0f), 1.0f);
    float occlusionStrength = sisb__max(options->occlusionStrength, 0.0f);
    int needsOcclusion = options->occlusionInAlpha || options->occlusionInColors;
    int32_t green = options->flipY ? 2 : 1;
    int32_t blue = options->flipY ? 1 : 2;

    for (int32_t x = 0; x < w; ++x) {
        float occlusion = 1.0f;
        if (needsOcclusion) {
            if (occlusionMap) {
                occlusion = occlusionMap[x];
            } else if (rows->all[3][x] > 0.0f) {
                occlusion = rows->open[3][x] / rows->all[3][x];
            }
            occlusion = sisb__min(sisb__max(occlusion, 0.0f), 1.0f);
            if (occlusionStrength != 1.0f) {
                occlusion = powf(occlusion, occlusionStrength);
            }
        }

        float slopeX = rows->slopeX[x];
        float slopeY = rows->slopeY[x];
        float invLength = 1.0f / sqrtf(1.0f + slopeX * slopeX + slopeY * slopeY);
        uint32_t bytes[3];
        for (int32_t c = 0; c < 3; ++c) {
            const float *basis = sisb__basis[c];
            float light = (basis[2] - slopeX * basis[0] - slopeY * basis[1]) * invLength;
            if (shadow > 0.0f && light > 0.0f) {
                float all = rows->all[c][x];
                float visible = all > 0.0f ? sisb__min(rows->open[c][x] / all, 1.0f) : 1.0f;
                light *= 1.0f + shadow * (visible - 1.0f);
            }
            if (options->occlusionInColors) {
                light *= occlusion;
            }
            bytes[c] = sisb__to_byte(light * options->brightness);
        }

        uint32_t alpha = options->occlusionInAlpha ? sisb__to_byte(occlusion) : 255u;
        out[x] = bytes[0] | bytes[green] << 8 | bytes[blue] << 16 | alpha << 24;
    }
}

SISB_DEF int
sisb_ssbump_rows_buffer(const float *heights,
                        uint32_t *out,
                        int32_t w,
                        int32_t h,
                        int32_t firstRow,
                        int32_t rowCount,
                        const sisb_options *options)
{
    sisb_options defaults = sisb_default_options();
    if (!options) {
        options = &defaults;
    }
    if (!sisb__valid_size(w, h) || !sisb__valid_options(options) || firstRow < 0 || rowCount < 0 || rowCount > h - firstRow) {
        return 0;
    }

    sisb__search shadowSearch, ambientSearch;
    sisb__plan_searches(options, &shadowSearch, &ambientSearch);

    // One block of memory for the rows, then the distances for both searches
    size_t distancesSize = (size_t)shadowSearch.samples + (size_t)ambientSearch.samples;
    if ((size_t)w > ((size_t)-1 / sizeof(float) - distancesSize) / SISB__ROW_COUNT) {
        return 0;
    }
    float *memory = (float *)SISB_MALLOC(((size_t)w * SISB__ROW_COUNT + distancesSize) * sizeof(float));
    if (!memory) {
        return 0;
    }
    shadowSearch.distances = memory + (size_t)w * SISB__ROW_COUNT;
    ambientSearch.distances = shadowSearch.distances + shadowSearch.samples;
    shadowSearch.distanceCount = sisb__sample_distances(shadowSearch.distances, shadowSearch.samples, shadowSearch.maxDistance);
    ambientSearch.distanceCount = sisb__sample_distances(ambientSearch.distances, ambientSearch.samples, ambientSearch.maxDistance);

    sisb__rows rows;
    rows.slopeX = memory;
    rows.slopeY = memory + (size_t)w;
    rows.horizon = memory + (size_t)w * 2;
    for (int32_t c = 0; c < 4; ++c) {
        rows.open[c] = memory + (size_t)w * (3 + c);
        rows.all[c] = memory + (size_t)w * (7 + c);
    }
    rows.surface = memory + (size_t)w * 11;

    sisb__height_field field;
    field.heights = heights;
    field.w = w;
    field.h = h;
    field.edge = options->edge;
    field.relief = options->scale * 8.0f; // A scale of 1 makes the height range 8 pixels deep, like in si_normalmap

    int valveMode = options->shadowMode == sisb_shadow_valve;
    for (int32_t y = firstRow; y < firstRow + rowCount; ++y) {
        size_t rowStart = (size_t)y * w;
        sisb__slope_rows(&field, &rows, y);
        memset(rows.open[0], 0, (size_t)w * 8 * sizeof(float)); // Clears all of "open" and "all", which are next to each other
        sisb__add_search(&field, &shadowSearch, &rows, y, valveMode);
        sisb__add_search(&field, &ambientSearch, &rows, y, valveMode);
        sisb__write_row(&rows, options->occlusionMap ? options->occlusionMap + rowStart : NULL, out + rowStart, w, options);
    }

    SISB_FREE(memory);
    return 1;
}

SISB_DEF int
sisb_ssbump_from_heights_buffer(const float *heights, uint32_t *out, int32_t w, int32_t h, const sisb_options *options)
{
    sisb_options defaults = sisb_default_options();
    if (!options) {
        options = &defaults;
    }
    if (!sisb__valid_size(w, h) || !sisb__valid_options(options)) {
        return 0;
    }
    if (!(options->blurRadius >= 1.0f)) {
        return sisb_ssbump_rows_buffer(heights, out, w, h, 0, h, options);
    }

    size_t size = (size_t)w * h * sizeof(float);
    float *blurred = (float *)SISB_MALLOC(size);
    if (!blurred) {
        return 0;
    }
    memcpy(blurred, heights, size);
    int result = sisb_blur_height_map(blurred, NULL, w, h, options->blurRadius, options->edge) &&
                 sisb_ssbump_rows_buffer(blurred, out, w, h, 0, h, options);
    SISB_FREE(blurred);
    return result;
}

SISB_DEF uint32_t *
sisb_ssbump_from_heights(const float *heights, int32_t w, int32_t h, const sisb_options *options)
{
    if (!sisb__valid_size(w, h)) {
        return NULL;
    }
    uint32_t *result = (uint32_t *)SISB_MALLOC((size_t)w * h * sizeof(uint32_t));
    if (result && !sisb_ssbump_from_heights_buffer(heights, result, w, h, options)) {
        SISB_FREE(result);
        result = NULL;
    }
    return result;
}

SISB_DEF int
sisb_ssbump_buffer(const uint32_t *in, uint32_t *out, int32_t w, int32_t h, const sisb_options *options)
{
    sisb_options defaults = sisb_default_options();
    if (!options) {
        options = &defaults;
    }
    if (!sisb__valid_size(w, h) || !sisb__valid_options(options)) {
        return 0;
    }
    float *heights = (float *)SISB_MALLOC((size_t)w * h * sizeof(float));
    if (!heights) {
        return 0;
    }
    int result = sisb_height_map_buffer(in, heights, w, h, options->heightSource) &&
                 sisb_blur_height_map(heights, NULL, w, h, options->blurRadius, options->edge) &&
                 sisb_ssbump_rows_buffer(heights, out, w, h, 0, h, options);
    SISB_FREE(heights);
    return result;
}

SISB_DEF uint32_t *
sisb_ssbump(const uint32_t *in, int32_t w, int32_t h, const sisb_options *options)
{
    if (!sisb__valid_size(w, h)) {
        return NULL;
    }
    uint32_t *result = (uint32_t *)SISB_MALLOC((size_t)w * h * sizeof(uint32_t));
    if (result && !sisb_ssbump_buffer(in, result, w, h, options)) {
        SISB_FREE(result);
        result = NULL;
    }
    return result;
}

#ifdef __cplusplus
}
#endif

#endif // SI_SSBUMP_IMPLEMENTATION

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
