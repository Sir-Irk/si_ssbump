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
 *     2.0 A new search for shadows and ambient occlusion, sisb_search_sweep, is now the default. It follows every direction
 *         across the whole image instead of checking samples, so shadows are exact and no longer end at maxDistance.
 *         - The output changes. Deep maps and the ground below tall walls get darker, and slopes a little too, because the
 *           ground far away now blocks light as well. options.search = sisb_search_samples gives the output of 1.3.1 again.
 *         - "samples", "maxDistance" and "occlusionSamples" are only used when the search is with samples.
 *         - The shadows of sisb_shadow_valve, and ambient occlusion with an occlusionRadius above 0, still search with samples
 *           and are the same as in 1.3.1.
 *         - sisb_search_sweep allocates up to 24 bytes for each pixel while it bakes. Before, it was only a few rows.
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
#define SISB_VERSION_MAJOR 2
#define SISB_VERSION_MINOR 0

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

typedef enum
{
    sisb_search_sweep,   // Follows every direction across the whole image, so that shadows are exact and have no distance limit
    sisb_search_samples, // Checks "samples" heights up to "maxDistance" away, like versions before 2.0. Needs much less memory
} sisb_search_mode;

// Always start from sisb_default_options(). A zeroed struct is not valid.
typedef struct
{
    float scale;                     // Default 1, where white is 8 pixels above black. Negative sinks bright areas
    float blurRadius;                // Default 0. Radius for gaussian blurring the heights first. Below 1 is off
    float shadow;                    // Default 1. Strength of the shadows from 0 to 1. 0 is the same light as a normal map
    float brightness;                // Default 1, where flat is 147. 0.57735 makes the channels of a flat surface add up to 1
    int32_t directions;              // Default 16. Directions to search around each pixel. At least 1
    int32_t samples;                 // Default 16. Heights to check along each direction. At least 1. See "search" for when it is used
    int32_t maxDistance;             // Default 128. How far away in pixels something can cast a shadow. At least 1. See "search"
    sisb_height_source heightSource; // Default sisb_height_luminance. Not used when you pass in float heights
    sisb_edge_mode edge;             // Default sisb_edge_clamp. What lies past the border
    int occlusionInAlpha;            // Default 0, where alpha is 255. Non-zero writes ambient occlusion to alpha
    int flipY;                       // Default 0, where green is light from the bottom left. Non-zero swaps green and blue
    sisb_shadow_mode shadowMode;     // Default sisb_shadow_diffuse. How much light the blocked part of the sky takes away

    // These only change the ambient occlusion, so they do nothing without occlusionInAlpha or occlusionInColors
    float occlusionStrength;     // Default 1. 0 is no occlusion, and above 1 makes it darker. Open areas always stay white
    int32_t occlusionRadius;     // Default 0, which does not fade. Otherwise how far away in pixels occlusion fades out completely
    int32_t occlusionDirections; // Default 0, which uses directions. Directions to search around each pixel
    int32_t occlusionSamples;    // Default 0, which uses samples. Heights to check along each direction

    // Default 0. Non-zero multiplies red, green and blue by the ambient occlusion, for shaders that do not read it from alpha.
    // The shadows already block some of the same light, so low areas get darkened twice. Lower "shadow" if that is too dark.
    int occlusionInColors;

    // Default NULL, which finds the ambient occlusion from the heights. Otherwise w * h floats of your own to use instead, from
    // 0 for none of the light to 1 for all of it. Only occlusionStrength changes it. sisb_height_map_buffer converts 8 bit images
    const float *occlusionMap;

    // Default sisb_search_sweep. How shadows and ambient occlusion find what blocks the sky. sisb_search_sweep does not use
    // "samples", "maxDistance" and "occlusionSamples". sisb_shadow_valve and an "occlusionRadius" above 0 always search with
    // samples, whatever this says.
    sisb_search_mode search;
} sisb_options;

SISB_DEF sisb_options
sisb_default_options(void);

// Functions ending in _buffer write to a buffer that you pass in. Functions that return a buffer allocate it, and you
// free it with free() or with your own SISB_FREE.
// "options" can always be NULL for the defaults. Functions that return an int return 1 on success and 0 on failure, which
// means out of memory, a size that is not positive or an invalid option. Functions that return a buffer return NULL instead.
// While it bakes, sisb_search_sweep allocates up to 24 bytes for each pixel, and 16 with the default options: 12 for the light,
// 4 for a turned copy of the heights, 4 for ambient occlusion and 4 for a negative scale. sisb_search_samples allocates a few rows.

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
// "heights" and "out" are still the whole image. Only the chosen rows of "out" are written, with the same pixels as a whole bake
// Ignores "blurRadius". Call sisb_blur_height_map once before you start the threads
// With sisb_search_sweep every call also has to follow the heights around its rows, and makes its own copy of them. 4 threads
// are then about twice as fast as one, where sisb_search_samples splits the time evenly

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
#define sisb__simd_cmplt_ps(a, b) _mm256_cmp_ps(a, b, _CMP_LT_OQ)
#define sisb__simd_pick_ps(mask, a, b) _mm256_blendv_ps(b, a, mask) // "a" where the mask is set and "b" elsewhere
#else
#include <emmintrin.h>
#define SISB__SIMD_WIDTH 4
#define sisb__simd_float __m128
#define sisb__simd_op(name) _mm_##name
#define sisb__simd_cmpgt_ps(a, b) _mm_cmpgt_ps(a, b)
#define sisb__simd_cmplt_ps(a, b) _mm_cmplt_ps(a, b)
#define sisb__simd_pick_ps(mask, a, b) sisb__select_simd(mask, a, b)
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
#define sisb__simd_movemask_ps(a) sisb__simd_op(movemask_ps)(a)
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
           (options->shadowMode == sisb_shadow_diffuse || options->shadowMode == sisb_shadow_valve) &&
           (options->search == sisb_search_sweep || options->search == sisb_search_samples);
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
    result.search = sisb_search_sweep;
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
    int sweep;        // Uses sisb_search_sweep, which has no samples and no distances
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

// Finds the slope of the surface along a row and across the rows, for the pixels from "xs" to "xe" of a row that is "w" long.
// "above" and "below" are the rows next to it.
static void
sisb__slope_row(const float *row,
                const float *above,
                const float *below,
                float *slopeSide,
                float *slopeMain,
                int32_t xs,
                int32_t xe,
                int32_t w,
                float relief,
                sisb_edge_mode edge)
{
    for (int32_t x = xs; x < xe; ++x) {
        float left = row[sisb__edge_index(x - 1, w, edge)];
        float right = row[sisb__edge_index(x + 1, w, edge)];
        slopeSide[x] = sisb__clamp_slope((right - left) * 0.5f * relief);
        slopeMain[x] = sisb__clamp_slope((below[x] - above[x]) * 0.5f * relief);
    }
}

#if SISB_USE_SIMD
static void
sisb__slope_row_simd(const float *row,
                     const float *above,
                     const float *below,
                     float *slopeSide,
                     float *slopeMain,
                     int32_t xs,
                     int32_t xe,
                     int32_t w,
                     float relief,
                     sisb_edge_mode edge)
{
    // The first and last pixel have a neighbor beyond the row
    sisb__simd_float half = sisb__simd_set1_ps(0.5f);
    sisb__simd_float scale = sisb__simd_set1_ps(relief);
    int32_t x = sisb__max(xs, 1);
    sisb__slope_row(row, above, below, slopeSide, slopeMain, xs, sisb__min(x, xe), w, relief, edge);
    for (; x <= sisb__min(xe, w - 1) - SISB__SIMD_WIDTH; x += SISB__SIMD_WIDTH) {
        sisb__simd_float side = sisb__simd_sub_ps(sisb__simd_loadu_ps(row + x + 1), sisb__simd_loadu_ps(row + x - 1));
        sisb__simd_float down = sisb__simd_sub_ps(sisb__simd_loadu_ps(below + x), sisb__simd_loadu_ps(above + x));
        sisb__simd_storeu_ps(slopeSide + x, sisb__clamp_slope_simd(sisb__simd_mul_ps(sisb__simd_mul_ps(side, half), scale)));
        sisb__simd_storeu_ps(slopeMain + x, sisb__clamp_slope_simd(sisb__simd_mul_ps(sisb__simd_mul_ps(down, half), scale)));
    }
    sisb__slope_row(row, above, below, slopeSide, slopeMain, x, xe, w, relief, edge);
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
    sisb__fastest(sisb__slope_row)(row, above, below, rows->slopeX, rows->slopeY, 0, w, w, field->relief, field->edge);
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

// ---------------------------------------------------------------------------------------------------------------------
// The sweep search (sisb_search_sweep)
//
// For one direction, the image is covered by straight parallel tracks that are one pixel apart and advance one row at a time.
// A track passes between two pixels of each row and takes its height from them. The highest things that a track has passed
// form an upper convex hull, and the horizon of its next point is the tangent from that point to the hull. Each height enters
// and leaves the hull once, so a pixel costs the same however far the search reaches. A pixel lies between two tracks and
// mixes what both found, measured from its own height. The idea of the hulls is from "Scalable Height Field Self-Shadowing"
// by Timonen and Westerholm (2010).
//
// Directions that are closer to horizontal run over a transposed copy of the image, so that they also advance row by row.
// Directions that visit the rows in the same order advance together, so that the image and the sums pass through the cache
// once for all of them.
// ---------------------------------------------------------------------------------------------------------------------

#define SISB__HEIGHT_LIMIT 1.0e12f // Track heights stay inside this, so that the points under every hull are lower than all of them
#define SISB__MAX_SWEEP_SIZE (1 << 24) // Rows are counted in floats, which hold whole numbers up to here
#define SISB__STAGE 1024           // Pixels that go through one step of the light before the next step starts. A multiple of 8
#define SISB__TILE_ROWS 32         // Rows of the transposed image that wait to be added to the real one. A multiple of 8
#define SISB__SWEEP_BATCH 8        // Directions that go over the image together
#define SISB__LEVEL_BLOCK 16       // Levels of hull points that are allocated at once
#define SISB__DENSE_ROWS 64        // With sisb_edge_clamp: rows of repeated border before the image that are one apart
#define SISB__ROW_GROWTH 1.125     // With sisb_edge_clamp: how fast the rows before those get further apart
#define SISB__WRAP_ROWS 512        // With sisb_edge_wrap: tracks look back at least once around the image, and this far in a small one

#if SISB_USE_SIMD
#define SISB__LANES SISB__SIMD_WIDTH
#else
#define SISB__LANES 1
#endif

// The light of one direction for red, green and blue, without the search
typedef struct
{
    float across[3];     // A third of how much the light of each channel comes from this direction
    float up;            // A third of how much it comes from above
    float lowest[3];     // Below this slope the light of the channel would be negative
    float fixed[3];      // The light with the horizon at "lowest" is fixed - surface * perSurface
    float perSurface[3];
} sisb__direction_light;

// The parts of sisb__sky_light that only depend on the horizon, from its cosine and sine
static void
sisb__sky_parts(float c, float s, float *p, float *q, float *r)
{
    float rest = 1.0f - s;
    *p = c * c * c;
    *q = rest * (1.0f + s + s * s);
    *r = rest * rest * (2.0f + s);
}

static void
sisb__plan_direction_light(sisb__direction_light *light, float dirX, float dirY)
{
    light->up = sisb__basis[0][2] * (1.0f / 3.0f);
    for (int32_t c = 0; c < 3; ++c) {
        float across = dirX * sisb__basis[c][0] + dirY * sisb__basis[c][1];
        float lowest = -across / sisb__basis[c][2];
        float cosine = 1.0f / sqrtf(1.0f + lowest * lowest);
        float p, q, r;
        sisb__sky_parts(cosine, lowest * cosine, &p, &q, &r);
        light->across[c] = across * (1.0f / 3.0f);
        light->lowest[c] = lowest;
        light->fixed[c] = light->across[c] * p + light->up * q;
        light->perSurface[c] = light->up * p + light->across[c] * r;
    }
}

// One row of the image that the tracks run over, with one value for each pixel
typedef struct
{
    const float *center;       // The heights
    const float *foundHeight;  // The tangent point of the track left of each pixel. [x + 1] is that of the track right of it
    const float *foundDistance;
    const float *slopeSide;    // The slope of the surface along the row
    const float *slopeMain;    // The slope of the surface across the rows
    const float *nearSide;     // The step up to the next pixel in the row, on the side of the light
    const float *nearMain;     // The step up to the pixel in the next row toward the light
} sisb__lit_row;

// How a direction turns what its tracks found into the horizon of each pixel
typedef struct
{
    float left, right;        // How much the tracks left and right of a pixel count, times the slope of one height over one row
    float dirSide, dirMain;   // The direction along the rows and across them
    float nearSide, nearMain; // How much the steps to the next pixel and to the next row count for the slope toward the light
} sisb__mix;

// What the first step of the light leaves for the second, with one value for each pixel of a row. The horizon is rise / run.
// It stays in two parts until the square root, which saves a division.
typedef struct
{
    float *rises, *runs;
    float *slopes;   // The slope of the surface toward the light
    float *inverses; // 1 / sqrt(run * run + rise * rise)
} sisb__stage;

// The light of a row is worked out in two steps, for SISB__STAGE pixels at a time, because one long chain of operations for
// each pixel leaves the processor waiting: it can only look a few pixels ahead. This first step finds the horizon, and ends
// with the square root and the division, which then run beside its other work.
//
// Tracks only know the surface where they cross a row. So the horizon is also at least as steep as the surface right at the
// pixel: the slope between its neighbors, and the steps up to its neighbors toward the light. Without those steps, pixel noise
// and the foot of a wall come out too bright.
static void
sisb__sweep_rise_row(const sisb__mix *mix, const sisb__lit_row *row, const sisb__stage *stage, int32_t xs, int32_t xe)
{
    for (int32_t x = xs; x < xe; ++x) {
        float z = row->center[x];
        float da = row->foundDistance[x], db = row->foundDistance[x + 1];
        float rise = (row->foundHeight[x] - z) * db * mix->left + (row->foundHeight[x + 1] - z) * da * mix->right;
        float run = da * db;
        float slope = sisb__clamp_slope(mix->dirSide * row->slopeSide[x] + mix->dirMain * row->slopeMain[x]);
        float step = mix->nearSide * row->nearSide[x] + mix->nearMain * row->nearMain[x];
        rise = sisb__max(rise, 0.0f); // The world goes on forever, so nothing looks down past level. Also turns NaN into 0
        rise = sisb__max(slope * run, rise);
        rise = sisb__max(step * run, rise);
        rise = sisb__min(rise, SISB__MAX_SLOPE * run);
        stage->rises[x] = rise;
        stage->runs[x] = run;
        stage->slopes[x] = slope;
        stage->inverses[x] = 1.0f / sqrtf(run * run + rise * rise);
    }
}

// The second step: adds the light above the horizon of each pixel for one direction, like sisb__light_row does for "open"
static void
sisb__sweep_light_row(const sisb__direction_light *light, const sisb__stage *stage, float *const out[3], int32_t xs, int32_t xe)
{
    for (int32_t x = xs; x < xe; ++x) {
        float rise = stage->rises[x], run = stage->runs[x], slope = stage->slopes[x], inverse = stage->inverses[x];
        float p, q, r;
        sisb__sky_parts(run * inverse, rise * inverse, &p, &q, &r);
        float acrossPart = p - slope * r;
        float upPart = light->up * (q - slope * p);
        for (int32_t c = 0; c < 3; ++c) {
            float above = light->across[c] * acrossPart + upPart;
            float below = light->fixed[c] - slope * light->perSurface[c];
            out[c][x] += rise > light->lowest[c] * run ? above : below;
        }
    }
}

// Like sisb__ambient_row does for "open"
static void
sisb__sweep_ambient_row(const sisb__stage *stage, float *out, int32_t xs, int32_t xe)
{
    for (int32_t x = xs; x < xe; ++x) {
        out[x] += sisb__sky_ambient(stage->slopes[x], stage->rises[x] / stage->runs[x]);
    }
}

// Adds the light of one direction, and of the opposite one if it is given, with only the surface itself in the way, like
// sisb__light_row does for "all". Opposite directions share the square root. "slopes" and "cosines" are scratch rows.
static void
sisb__all_light_row(const sisb__direction_light *light,
                    const sisb__direction_light *opposite,
                    const float *slopeX,
                    const float *slopeY,
                    float *slopes,
                    float *cosines,
                    float *const out[3],
                    int32_t xs,
                    int32_t xe,
                    float dirX,
                    float dirY)
{
    (void)slopes;
    (void)cosines;
    for (int32_t x = xs; x < xe; ++x) {
        float slope = sisb__clamp_slope(dirX * slopeX[x] + dirY * slopeY[x]);
        float c = 1.0f / sqrtf(1.0f + slope * slope);
        float s = slope * c;
        float p, q, r;
        sisb__sky_parts(c, s, &p, &q, &r);
        for (int32_t ch = 0; ch < 3; ++ch) {
            float above = light->across[ch] * (p - slope * r) + light->up * (q - slope * p);
            float below = light->fixed[ch] - slope * light->perSurface[ch];
            out[ch][x] += slope > light->lowest[ch] ? above : below;
        }
        if (opposite) {
            sisb__sky_parts(c, -s, &p, &q, &r);
            for (int32_t ch = 0; ch < 3; ++ch) {
                float above = opposite->across[ch] * (p + slope * r) + opposite->up * (q + slope * p);
                float below = opposite->fixed[ch] + slope * opposite->perSurface[ch];
                out[ch][x] += -slope > opposite->lowest[ch] ? above : below;
            }
        }
    }
}

// Like sisb__ambient_row does for "all"
static void
sisb__all_ambient_row(const float *slopeX, const float *slopeY, float *out, int32_t xs, int32_t xe, float dirX, float dirY)
{
    for (int32_t x = xs; x < xe; ++x) {
        float slope = sisb__clamp_slope(dirX * slopeX[x] + dirY * slopeY[x]);
        out[x] += sisb__sky_ambient(slope, slope);
    }
}

// How far back each tangent point is
static void
sisb__distance_row(const float *times, float *distances, int32_t count, float t)
{
    for (int32_t i = 0; i < count; ++i) {
        distances[i] = t - times[i];
    }
}

// The height of each track in one row: track j runs between the pixels j - 1 and j, "fraction" of the way to the second.
// "before" and "after" are the pixels next to the row. Fills in the tracks 0 and w, and those from "first" to w - 1.
static void
sisb__track_row(const float *pixels, float *track, int32_t first, int32_t w, float fraction, float before, float after)
{
    track[0] = before + (pixels[0] - before) * fraction;
    track[0] = sisb__max(sisb__min(track[0], SISB__HEIGHT_LIMIT), -SISB__HEIGHT_LIMIT); // Also turns NaN into a number
    for (int32_t j = first; j < w; ++j) {
        float height = pixels[j - 1] + (pixels[j] - pixels[j - 1]) * fraction;
        track[j] = sisb__max(sisb__min(height, SISB__HEIGHT_LIMIT), -SISB__HEIGHT_LIMIT);
    }
    track[w] = pixels[w - 1] + (after - pixels[w - 1]) * fraction;
    track[w] = sisb__max(sisb__min(track[w], SISB__HEIGHT_LIMIT), -SISB__HEIGHT_LIMIT);
}

// The steps up from each pixel to the ones left and right of it and to the one in the row "toward", in pixels
static void
sisb__near_row(const float *row,
               const float *toward,
               float *nearLeft,
               float *nearRight,
               float *nearMain,
               int32_t xs,
               int32_t xe,
               int32_t w,
               float relief,
               sisb_edge_mode edge)
{
    for (int32_t x = xs; x < xe; ++x) {
        float z = row[x];
        nearLeft[x] = (row[sisb__edge_index(x - 1, w, edge)] - z) * relief;
        nearRight[x] = (row[sisb__edge_index(x + 1, w, edge)] - z) * relief;
        nearMain[x] = (toward[x] - z) * relief;
    }
}

#if SISB_USE_SIMD
static void
sisb__sweep_rise_row_simd(const sisb__mix *mix, const sisb__lit_row *row, const sisb__stage *stage, int32_t xs, int32_t xe)
{
    sisb__simd_float zero = sisb__simd_set1_ps(0.0f);
    sisb__simd_float one = sisb__simd_set1_ps(1.0f);
    sisb__simd_float maxSlope = sisb__simd_set1_ps(SISB__MAX_SLOPE);
    sisb__simd_float left = sisb__simd_set1_ps(mix->left), right = sisb__simd_set1_ps(mix->right);
    sisb__simd_float dirSide = sisb__simd_set1_ps(mix->dirSide), dirMain = sisb__simd_set1_ps(mix->dirMain);
    sisb__simd_float nearSide = sisb__simd_set1_ps(mix->nearSide), nearMain = sisb__simd_set1_ps(mix->nearMain);
    // Pointers of their own, because the compiler has to assume that a store of a register can change what "row" points to
    const float *center = row->center, *foundHeight = row->foundHeight, *foundDistance = row->foundDistance;
    const float *slopeSide = row->slopeSide, *slopeMain = row->slopeMain, *stepSide = row->nearSide, *stepMain = row->nearMain;
    float *rises = stage->rises, *runs = stage->runs, *slopes = stage->slopes, *inverses = stage->inverses;
    int32_t x = xs;
    for (; x <= xe - SISB__SIMD_WIDTH; x += SISB__SIMD_WIDTH) {
        sisb__simd_float z = sisb__simd_loadu_ps(center + x);
        sisb__simd_float da = sisb__simd_loadu_ps(foundDistance + x), db = sisb__simd_loadu_ps(foundDistance + x + 1);
        sisb__simd_float ha = sisb__simd_sub_ps(sisb__simd_loadu_ps(foundHeight + x), z);
        sisb__simd_float hb = sisb__simd_sub_ps(sisb__simd_loadu_ps(foundHeight + x + 1), z);
        sisb__simd_float rise = sisb__simd_add_ps(sisb__simd_mul_ps(sisb__simd_mul_ps(ha, db), left),
                                                  sisb__simd_mul_ps(sisb__simd_mul_ps(hb, da), right));
        sisb__simd_float run = sisb__simd_mul_ps(da, db);
        sisb__simd_float slope = sisb__simd_add_ps(sisb__simd_mul_ps(dirSide, sisb__simd_loadu_ps(slopeSide + x)),
                                                   sisb__simd_mul_ps(dirMain, sisb__simd_loadu_ps(slopeMain + x)));
        sisb__simd_float step = sisb__simd_add_ps(sisb__simd_mul_ps(nearSide, sisb__simd_loadu_ps(stepSide + x)),
                                                  sisb__simd_mul_ps(nearMain, sisb__simd_loadu_ps(stepMain + x)));
        slope = sisb__clamp_slope_simd(slope);
        rise = sisb__simd_max_ps(rise, zero);
        rise = sisb__simd_max_ps(sisb__simd_mul_ps(slope, run), rise);
        rise = sisb__simd_max_ps(sisb__simd_mul_ps(step, run), rise);
        rise = sisb__simd_min_ps(rise, sisb__simd_mul_ps(maxSlope, run));
        sisb__simd_float squares = sisb__simd_add_ps(sisb__simd_mul_ps(run, run), sisb__simd_mul_ps(rise, rise));
        sisb__simd_storeu_ps(rises + x, rise);
        sisb__simd_storeu_ps(runs + x, run);
        sisb__simd_storeu_ps(slopes + x, slope);
        sisb__simd_storeu_ps(inverses + x, sisb__simd_div_ps(one, sisb__simd_sqrt_ps(squares)));
    }
    sisb__sweep_rise_row(mix, row, stage, x, xe);
}

static void
sisb__sweep_light_row_simd(const sisb__direction_light *light, const sisb__stage *stage, float *const out[3], int32_t xs, int32_t xe)
{
    sisb__simd_float one = sisb__simd_set1_ps(1.0f);
    sisb__simd_float two = sisb__simd_set1_ps(2.0f);
    sisb__simd_float up = sisb__simd_set1_ps(light->up);
    sisb__simd_float across0 = sisb__simd_set1_ps(light->across[0]), across1 = sisb__simd_set1_ps(light->across[1]);
    sisb__simd_float across2 = sisb__simd_set1_ps(light->across[2]);
    sisb__simd_float fixed0 = sisb__simd_set1_ps(light->fixed[0]), fixed1 = sisb__simd_set1_ps(light->fixed[1]);
    sisb__simd_float fixed2 = sisb__simd_set1_ps(light->fixed[2]);
    sisb__simd_float per0 = sisb__simd_set1_ps(light->perSurface[0]), per1 = sisb__simd_set1_ps(light->perSurface[1]);
    sisb__simd_float per2 = sisb__simd_set1_ps(light->perSurface[2]);
    sisb__simd_float lowest0 = sisb__simd_set1_ps(light->lowest[0]), lowest1 = sisb__simd_set1_ps(light->lowest[1]);
    sisb__simd_float lowest2 = sisb__simd_set1_ps(light->lowest[2]);
    const float *rises = stage->rises, *runs = stage->runs, *slopes = stage->slopes, *inverses = stage->inverses;
    float *out0 = out[0], *out1 = out[1], *out2 = out[2];
    int32_t x = xs;
    for (; x <= xe - SISB__SIMD_WIDTH; x += SISB__SIMD_WIDTH) {
        sisb__simd_float rise = sisb__simd_loadu_ps(rises + x), run = sisb__simd_loadu_ps(runs + x);
        sisb__simd_float slope = sisb__simd_loadu_ps(slopes + x), inverse = sisb__simd_loadu_ps(inverses + x);
        sisb__simd_float c = sisb__simd_mul_ps(run, inverse);
        sisb__simd_float s = sisb__simd_mul_ps(rise, inverse);
        sisb__simd_float rest = sisb__simd_sub_ps(one, s);
        sisb__simd_float p = sisb__simd_mul_ps(sisb__simd_mul_ps(c, c), c);
        sisb__simd_float q = sisb__simd_mul_ps(rest, sisb__simd_add_ps(sisb__simd_add_ps(one, s), sisb__simd_mul_ps(s, s)));
        sisb__simd_float r = sisb__simd_mul_ps(sisb__simd_mul_ps(rest, rest), sisb__simd_add_ps(two, s));
        sisb__simd_float acrossPart = sisb__simd_sub_ps(p, sisb__simd_mul_ps(slope, r));
        sisb__simd_float upPart = sisb__simd_mul_ps(up, sisb__simd_sub_ps(q, sisb__simd_mul_ps(slope, p)));
        sisb__simd_float above0 = sisb__simd_add_ps(sisb__simd_mul_ps(across0, acrossPart), upPart);
        sisb__simd_float above1 = sisb__simd_add_ps(sisb__simd_mul_ps(across1, acrossPart), upPart);
        sisb__simd_float above2 = sisb__simd_add_ps(sisb__simd_mul_ps(across2, acrossPart), upPart);
        sisb__simd_float below0 = sisb__simd_sub_ps(fixed0, sisb__simd_mul_ps(slope, per0));
        sisb__simd_float below1 = sisb__simd_sub_ps(fixed1, sisb__simd_mul_ps(slope, per1));
        sisb__simd_float below2 = sisb__simd_sub_ps(fixed2, sisb__simd_mul_ps(slope, per2));
        sisb__simd_float open0 = sisb__simd_pick_ps(sisb__simd_cmpgt_ps(rise, sisb__simd_mul_ps(lowest0, run)), above0, below0);
        sisb__simd_float open1 = sisb__simd_pick_ps(sisb__simd_cmpgt_ps(rise, sisb__simd_mul_ps(lowest1, run)), above1, below1);
        sisb__simd_float open2 = sisb__simd_pick_ps(sisb__simd_cmpgt_ps(rise, sisb__simd_mul_ps(lowest2, run)), above2, below2);
        sisb__simd_storeu_ps(out0 + x, sisb__simd_add_ps(sisb__simd_loadu_ps(out0 + x), open0));
        sisb__simd_storeu_ps(out1 + x, sisb__simd_add_ps(sisb__simd_loadu_ps(out1 + x), open1));
        sisb__simd_storeu_ps(out2 + x, sisb__simd_add_ps(sisb__simd_loadu_ps(out2 + x), open2));
    }
    sisb__sweep_light_row(light, stage, out, x, xe);
}

static void
sisb__sweep_ambient_row_simd(const sisb__stage *stage, float *out, int32_t xs, int32_t xe)
{
    const float *rises = stage->rises, *runs = stage->runs, *slopes = stage->slopes;
    int32_t x = xs;
    for (; x <= xe - SISB__SIMD_WIDTH; x += SISB__SIMD_WIDTH) {
        sisb__simd_float horizon = sisb__simd_div_ps(sisb__simd_loadu_ps(rises + x), sisb__simd_loadu_ps(runs + x));
        sisb__simd_float light = sisb__sky_ambient_simd(sisb__simd_loadu_ps(slopes + x), horizon);
        sisb__simd_storeu_ps(out + x, sisb__simd_add_ps(sisb__simd_loadu_ps(out + x), light));
    }
    sisb__sweep_ambient_row(stage, out, x, xe);
}

// In two steps for SISB__STAGE pixels at a time, like the light of the sweep
static void
sisb__all_light_row_simd(const sisb__direction_light *light,
                         const sisb__direction_light *opposite,
                         const float *slopeX,
                         const float *slopeY,
                         float *slopes,
                         float *cosines,
                         float *const out[3],
                         int32_t xs,
                         int32_t xe,
                         float dirX,
                         float dirY)
{
    const sisb__direction_light *other = opposite ? opposite : light;
    sisb__simd_float zero = sisb__simd_set1_ps(0.0f);
    sisb__simd_float one = sisb__simd_set1_ps(1.0f);
    sisb__simd_float two = sisb__simd_set1_ps(2.0f);
    sisb__simd_float up = sisb__simd_set1_ps(light->up);
    sisb__simd_float vx = sisb__simd_set1_ps(dirX), vy = sisb__simd_set1_ps(dirY);
    sisb__simd_float across0 = sisb__simd_set1_ps(light->across[0]), across1 = sisb__simd_set1_ps(light->across[1]);
    sisb__simd_float across2 = sisb__simd_set1_ps(light->across[2]);
    sisb__simd_float fixed0 = sisb__simd_set1_ps(light->fixed[0]), fixed1 = sisb__simd_set1_ps(light->fixed[1]);
    sisb__simd_float fixed2 = sisb__simd_set1_ps(light->fixed[2]);
    sisb__simd_float per0 = sisb__simd_set1_ps(light->perSurface[0]), per1 = sisb__simd_set1_ps(light->perSurface[1]);
    sisb__simd_float per2 = sisb__simd_set1_ps(light->perSurface[2]);
    sisb__simd_float lowest0 = sisb__simd_set1_ps(light->lowest[0]), lowest1 = sisb__simd_set1_ps(light->lowest[1]);
    sisb__simd_float lowest2 = sisb__simd_set1_ps(light->lowest[2]);
    sisb__simd_float otherAcross0 = sisb__simd_set1_ps(other->across[0]), otherAcross1 = sisb__simd_set1_ps(other->across[1]);
    sisb__simd_float otherAcross2 = sisb__simd_set1_ps(other->across[2]);
    sisb__simd_float otherFixed0 = sisb__simd_set1_ps(other->fixed[0]), otherFixed1 = sisb__simd_set1_ps(other->fixed[1]);
    sisb__simd_float otherFixed2 = sisb__simd_set1_ps(other->fixed[2]);
    sisb__simd_float otherPer0 = sisb__simd_set1_ps(other->perSurface[0]), otherPer1 = sisb__simd_set1_ps(other->perSurface[1]);
    sisb__simd_float otherPer2 = sisb__simd_set1_ps(other->perSurface[2]);
    sisb__simd_float otherLowest0 = sisb__simd_set1_ps(other->lowest[0]), otherLowest1 = sisb__simd_set1_ps(other->lowest[1]);
    sisb__simd_float otherLowest2 = sisb__simd_set1_ps(other->lowest[2]);
    float *out0 = out[0], *out1 = out[1], *out2 = out[2];

    int32_t x = xs;
    while (x <= xe - SISB__SIMD_WIDTH) {
        int32_t end = x + sisb__min(xe - x, SISB__STAGE) / SISB__SIMD_WIDTH * SISB__SIMD_WIDTH;
        for (int32_t i = x; i < end; i += SISB__SIMD_WIDTH) {
            sisb__simd_float slope = sisb__simd_add_ps(sisb__simd_mul_ps(vx, sisb__simd_loadu_ps(slopeX + i)),
                                                       sisb__simd_mul_ps(vy, sisb__simd_loadu_ps(slopeY + i)));
            slope = sisb__clamp_slope_simd(slope);
            sisb__simd_float length = sisb__simd_sqrt_ps(sisb__simd_add_ps(one, sisb__simd_mul_ps(slope, slope)));
            sisb__simd_storeu_ps(slopes + i, slope);
            sisb__simd_storeu_ps(cosines + i, sisb__simd_div_ps(one, length));
        }
        for (int32_t i = x; i < end; i += SISB__SIMD_WIDTH) {
            sisb__simd_float slope = sisb__simd_loadu_ps(slopes + i), c = sisb__simd_loadu_ps(cosines + i);
            sisb__simd_float s = sisb__simd_mul_ps(slope, c);
            sisb__simd_float s2 = sisb__simd_mul_ps(s, s);
            sisb__simd_float p = sisb__simd_mul_ps(sisb__simd_mul_ps(c, c), c);
            sisb__simd_float slopeP = sisb__simd_mul_ps(slope, p);
            sisb__simd_float rest = sisb__simd_sub_ps(one, s);
            sisb__simd_float q = sisb__simd_mul_ps(rest, sisb__simd_add_ps(sisb__simd_add_ps(one, s), s2));
            sisb__simd_float r = sisb__simd_mul_ps(sisb__simd_mul_ps(rest, rest), sisb__simd_add_ps(two, s));
            sisb__simd_float acrossPart = sisb__simd_sub_ps(p, sisb__simd_mul_ps(slope, r));
            sisb__simd_float upPart = sisb__simd_mul_ps(up, sisb__simd_sub_ps(q, slopeP));
            sisb__simd_float above0 = sisb__simd_add_ps(sisb__simd_mul_ps(across0, acrossPart), upPart);
            sisb__simd_float above1 = sisb__simd_add_ps(sisb__simd_mul_ps(across1, acrossPart), upPart);
            sisb__simd_float above2 = sisb__simd_add_ps(sisb__simd_mul_ps(across2, acrossPart), upPart);
            sisb__simd_float below0 = sisb__simd_sub_ps(fixed0, sisb__simd_mul_ps(slope, per0));
            sisb__simd_float below1 = sisb__simd_sub_ps(fixed1, sisb__simd_mul_ps(slope, per1));
            sisb__simd_float below2 = sisb__simd_sub_ps(fixed2, sisb__simd_mul_ps(slope, per2));
            sisb__simd_float sum0 = sisb__simd_pick_ps(sisb__simd_cmpgt_ps(slope, lowest0), above0, below0);
            sisb__simd_float sum1 = sisb__simd_pick_ps(sisb__simd_cmpgt_ps(slope, lowest1), above1, below1);
            sisb__simd_float sum2 = sisb__simd_pick_ps(sisb__simd_cmpgt_ps(slope, lowest2), above2, below2);
            if (opposite) {
                sisb__simd_float turned = sisb__simd_sub_ps(zero, slope);
                rest = sisb__simd_add_ps(one, s);
                q = sisb__simd_mul_ps(rest, sisb__simd_add_ps(sisb__simd_sub_ps(one, s), s2));
                r = sisb__simd_mul_ps(sisb__simd_mul_ps(rest, rest), sisb__simd_sub_ps(two, s));
                acrossPart = sisb__simd_add_ps(p, sisb__simd_mul_ps(slope, r));
                upPart = sisb__simd_mul_ps(up, sisb__simd_add_ps(q, slopeP));
                above0 = sisb__simd_add_ps(sisb__simd_mul_ps(otherAcross0, acrossPart), upPart);
                above1 = sisb__simd_add_ps(sisb__simd_mul_ps(otherAcross1, acrossPart), upPart);
                above2 = sisb__simd_add_ps(sisb__simd_mul_ps(otherAcross2, acrossPart), upPart);
                below0 = sisb__simd_add_ps(otherFixed0, sisb__simd_mul_ps(slope, otherPer0));
                below1 = sisb__simd_add_ps(otherFixed1, sisb__simd_mul_ps(slope, otherPer1));
                below2 = sisb__simd_add_ps(otherFixed2, sisb__simd_mul_ps(slope, otherPer2));
                sum0 = sisb__simd_add_ps(sum0, sisb__simd_pick_ps(sisb__simd_cmpgt_ps(turned, otherLowest0), above0, below0));
                sum1 = sisb__simd_add_ps(sum1, sisb__simd_pick_ps(sisb__simd_cmpgt_ps(turned, otherLowest1), above1, below1));
                sum2 = sisb__simd_add_ps(sum2, sisb__simd_pick_ps(sisb__simd_cmpgt_ps(turned, otherLowest2), above2, below2));
            }
            sisb__simd_storeu_ps(out0 + i, sisb__simd_add_ps(sisb__simd_loadu_ps(out0 + i), sum0));
            sisb__simd_storeu_ps(out1 + i, sisb__simd_add_ps(sisb__simd_loadu_ps(out1 + i), sum1));
            sisb__simd_storeu_ps(out2 + i, sisb__simd_add_ps(sisb__simd_loadu_ps(out2 + i), sum2));
        }
        x = end;
    }
    sisb__all_light_row(light, opposite, slopeX, slopeY, slopes, cosines, out, x, xe, dirX, dirY);
}

static void
sisb__all_ambient_row_simd(const float *slopeX, const float *slopeY, float *out, int32_t xs, int32_t xe, float dirX, float dirY)
{
    sisb__simd_float vx = sisb__simd_set1_ps(dirX), vy = sisb__simd_set1_ps(dirY);
    int32_t x = xs;
    for (; x <= xe - SISB__SIMD_WIDTH; x += SISB__SIMD_WIDTH) {
        sisb__simd_float slope = sisb__simd_add_ps(sisb__simd_mul_ps(vx, sisb__simd_loadu_ps(slopeX + x)),
                                                   sisb__simd_mul_ps(vy, sisb__simd_loadu_ps(slopeY + x)));
        slope = sisb__clamp_slope_simd(slope);
        sisb__simd_storeu_ps(out + x, sisb__simd_add_ps(sisb__simd_loadu_ps(out + x), sisb__sky_ambient_simd(slope, slope)));
    }
    sisb__all_ambient_row(slopeX, slopeY, out, x, xe, dirX, dirY);
}

static void
sisb__distance_row_simd(const float *times, float *distances, int32_t count, float t)
{
    sisb__simd_float now = sisb__simd_set1_ps(t);
    int32_t i = 0;
    for (; i <= count - SISB__SIMD_WIDTH; i += SISB__SIMD_WIDTH) {
        sisb__simd_storeu_ps(distances + i, sisb__simd_sub_ps(now, sisb__simd_loadu_ps(times + i)));
    }
    sisb__distance_row(times + i, distances + i, count - i, t);
}

static void
sisb__track_row_simd(const float *pixels, float *track, int32_t first, int32_t w, float fraction, float before, float after)
{
    sisb__simd_float f = sisb__simd_set1_ps(fraction);
    sisb__simd_float high = sisb__simd_set1_ps(SISB__HEIGHT_LIMIT), low = sisb__simd_set1_ps(-SISB__HEIGHT_LIMIT);
    int32_t j = first;
    for (; j <= w - SISB__SIMD_WIDTH; j += SISB__SIMD_WIDTH) {
        sisb__simd_float a = sisb__simd_loadu_ps(pixels + j - 1), b = sisb__simd_loadu_ps(pixels + j);
        sisb__simd_float height = sisb__simd_add_ps(a, sisb__simd_mul_ps(sisb__simd_sub_ps(b, a), f));
        sisb__simd_storeu_ps(track + j, sisb__simd_max_ps(sisb__simd_min_ps(height, high), low));
    }
    sisb__track_row(pixels, track, j, w, fraction, before, after);
}

static void
sisb__near_row_simd(const float *row,
                    const float *toward,
                    float *nearLeft,
                    float *nearRight,
                    float *nearMain,
                    int32_t xs,
                    int32_t xe,
                    int32_t w,
                    float relief,
                    sisb_edge_mode edge)
{
    // The first and last pixel have a neighbor beyond the row
    sisb__simd_float scale = sisb__simd_set1_ps(relief);
    int32_t x = sisb__max(xs, 1);
    sisb__near_row(row, toward, nearLeft, nearRight, nearMain, xs, sisb__min(x, xe), w, relief, edge);
    for (; x <= sisb__min(xe, w - 1) - SISB__SIMD_WIDTH; x += SISB__SIMD_WIDTH) {
        sisb__simd_float z = sisb__simd_loadu_ps(row + x);
        sisb__simd_storeu_ps(nearLeft + x, sisb__simd_mul_ps(sisb__simd_sub_ps(sisb__simd_loadu_ps(row + x - 1), z), scale));
        sisb__simd_storeu_ps(nearRight + x, sisb__simd_mul_ps(sisb__simd_sub_ps(sisb__simd_loadu_ps(row + x + 1), z), scale));
        sisb__simd_storeu_ps(nearMain + x, sisb__simd_mul_ps(sisb__simd_sub_ps(sisb__simd_loadu_ps(toward + x), z), scale));
    }
    sisb__near_row(row, toward, nearLeft, nearRight, nearMain, x, xe, w, relief, edge);
}
#endif

typedef struct
{
    float h, t;
} sisb__point;

#if SISB_USE_SIMD
// For every set of lanes of a register, as a mask: which lanes those are, and how many
typedef struct
{
#if SISB__SIMD_WIDTH == 8
    uint64_t list[256]; // One lane in each byte, from the lowest one on
#else
    int32_t list[16][4];
#endif
    uint8_t count[256];
} sisb__lanes;

static void
sisb__lanes_init(sisb__lanes *lanes)
{
    for (int32_t mask = 0; mask < (1 << SISB__SIMD_WIDTH); ++mask) {
        int32_t count = 0;
#if SISB__SIMD_WIDTH == 8
        uint64_t packed = 0;
        for (int32_t lane = 0; lane < 8; ++lane) {
            if (mask >> lane & 1) {
                packed |= (uint64_t)lane << (8 * count++);
            }
        }
        lanes->list[mask] = packed;
#else
        for (int32_t lane = 0; lane < 4; ++lane) {
            lanes->list[mask][lane] = 0;
        }
        for (int32_t lane = 0; lane < 4; ++lane) {
            if (mask >> lane & 1) {
                lanes->list[mask][count++] = lane;
            }
        }
#endif
        lanes->count[mask] = (uint8_t)count;
    }
}
#endif

// The hulls of all tracks of one direction. A hull is a stack of points, with the newest on top. The top three of every hull
// are in arrays of their own, side by side, so that 4 or 8 hulls can advance at once. Most steps need nothing else. The older
// points of all hulls are stored level by level, and levels are allocated as hulls grow. Under the real points of every hull
// are four that are lower than any height, so that a hull never runs empty.
typedef struct
{
    float *h1;              // The newest point of each hull, which is from the row before
    float *h2, *t2;         // The point under it. After a step, that is the tangent point of the point that was added
    float *h3, *t3;
    float *savedH, *savedT; // The third point from before the step, for the hulls in "pushes"
    int32_t *top;           // How many older points each hull has in "levels"
    int32_t *pushes;        // Hulls that grew in this step, so that their third point has to go to "levels"
    int32_t *refills;       // Hulls that lost two or more points in this step, which have to look at "levels"
    sisb__point **levels;   // levels[n][i] is older point n of hull i, counted from the oldest
    int32_t levelCount;     // How many levels have memory. A multiple of SISB__LEVEL_BLOCK
    int32_t levelLimit;     // How many "levels" has room for
    int32_t deepest;        // No hull has more older points than this
    int32_t stride;         // How many hulls there are
#if SISB_USE_SIMD
    const sisb__lanes *lanes;
#endif
} sisb__hulls;

// Makes sure that the levels below "levels" have memory. Returns 0 if they cannot.
static int
sisb__hulls_reserve(sisb__hulls *hulls, int32_t levels)
{
    while (hulls->levelCount < levels) {
        if (hulls->levelCount + SISB__LEVEL_BLOCK > hulls->levelLimit) {
            return 0;
        }
        sisb__point *block = (sisb__point *)SISB_MALLOC((size_t)SISB__LEVEL_BLOCK * hulls->stride * sizeof(sisb__point));
        if (!block) {
            return 0;
        }
        for (int32_t n = 0; n < SISB__LEVEL_BLOCK; ++n) {
            hulls->levels[hulls->levelCount + n] = block + (size_t)n * hulls->stride;
        }
        hulls->levelCount += SISB__LEVEL_BLOCK;
    }
    return 1;
}

static void
sisb__hulls_free(sisb__hulls *hulls)
{
    for (int32_t n = 0; n < hulls->levelCount; n += SISB__LEVEL_BLOCK) {
        SISB_FREE(hulls->levels[n]);
    }
    hulls->levelCount = 0;
}

// Empties the first "count" hulls. "t" is before every point that will be added. Needs one level.
static void
sisb__hulls_clear(sisb__hulls *hulls, int32_t count, float t)
{
    for (int32_t i = 0; i < count; ++i) {
        hulls->levels[0][i].h = -8.0e24f;
        hulls->levels[0][i].t = t;
        hulls->h3[i] = -4.0e24f;
        hulls->t3[i] = t;
        hulls->h2[i] = -2.0e24f;
        hulls->t2[i] = t;
        hulls->h1[i] = -1.0e24f;
        hulls->top[i] = 1;
    }
    hulls->deepest = 1;
}

// Removes more than one point from hull "i", whose newest point is already (z, t), and fetches older points for the top three
static void
sisb__hull_refill(const sisb__hulls *hulls, int32_t i, float z, float t)
{
    float tangentH = hulls->h3[i], tangentT = hulls->t3[i];
    int32_t top = hulls->top[i];
    for (;;) {
        const sisb__point *under = &hulls->levels[top - 1][i];
        if (!((under->h - z) * (t - tangentT) >= (tangentH - z) * (t - under->t))) {
            break;
        }
        tangentH = under->h;
        tangentT = under->t;
        --top;
    }
    --top;
    hulls->h2[i] = tangentH;
    hulls->t2[i] = tangentT;
    hulls->h3[i] = hulls->levels[top][i].h;
    hulls->t3[i] = hulls->levels[top][i].t;
    hulls->top[i] = top;
}

// Adds the point (heights[n], t) to hull first + n, for "count" hulls. "before" is the t of the last step, which is where the
// newest point of every hull is. Needs a level of memory above the deepest hull, from sisb__hulls_reserve.
static void
sisb__hulls_advance(sisb__hulls *hulls, const float *heights, int32_t first, int32_t count, float t, float before)
{
    float d1 = t - before;
    int32_t deepest = hulls->deepest;
    for (int32_t n = 0; n < count; ++n) {
        int32_t i = first + n;
        float z = heights[n];
        float newest = hulls->h1[i];
        float a1 = newest - z, a2 = hulls->h2[i] - z;
        float d2 = t - hulls->t2[i];
        hulls->h1[i] = z;
        if (a2 * d1 < a1 * d2) {
            // The newest point is the tangent point, so the hull grows
            int32_t top = hulls->top[i];
            hulls->levels[top][i].h = hulls->h3[i];
            hulls->levels[top][i].t = hulls->t3[i];
            hulls->top[i] = top + 1;
            deepest = sisb__max(deepest, top + 1);
            hulls->h3[i] = hulls->h2[i];
            hulls->t3[i] = hulls->t2[i];
            hulls->h2[i] = newest;
            hulls->t2[i] = before;
        } else {
            float a3 = hulls->h3[i] - z, d3 = t - hulls->t3[i];
            if (!(a3 * d2 < a2 * d3)) {
                sisb__hull_refill(hulls, i, z, t);
            }
        }
    }
    hulls->deepest = deepest;
}

// The next functions fill the hulls of tracks that go around a wrapped image, with what they passed before the first row.
// Only points that are higher than everything after them can matter, and those are few. So the rows are visited backward,
// with the highest so far for each track in "savedH", and only points above that go to the hull. A hull is built in "levels"
// from its newest point up, until sisb__hull_turn puts it the right way around.

// Lists the hulls whose track is higher in this row than in all rows after it. The list is "pushes", which already has "found"
// hulls. Returns how many it has afterward.
static int32_t
sisb__records_row(const sisb__hulls *hulls, const float *heights, int32_t first, int32_t count, int32_t found)
{
    for (int32_t n = 0; n < count; ++n) {
        if (heights[n] > hulls->savedH[first + n]) {
            hulls->savedH[first + n] = heights[n];
            hulls->pushes[found++] = first + n;
        }
    }
    return found;
}

// Adds a point to hull "i" that is earlier and higher than all its points. Needs a level of memory above the deepest hull.
static void
sisb__hull_add_before(sisb__hulls *hulls, int32_t i, float z, float t)
{
    int32_t top = hulls->top[i];
    while (top >= 2) {
        const sisb__point *a = &hulls->levels[top - 1][i], *b = &hulls->levels[top - 2][i];
        if ((a->h - z) * (b->t - t) > (b->h - z) * (a->t - t)) {
            break; // "a" is above the line from the new point to "b", so it stays
        }
        --top;
    }
    hulls->levels[top][i].h = z;
    hulls->levels[top][i].t = t;
    hulls->top[i] = top + 1;
    hulls->deepest = sisb__max(hulls->deepest, top + 1);
}

// Turns hull "i" from the order of sisb__hull_add_before into the one that sisb__hulls_advance works with. "t" is before all
// its points, and "spare" has room for them. Needs a level of memory above the deepest hull.
static void
sisb__hull_turn(const sisb__hulls *hulls, int32_t i, float t, sisb__point *spare)
{
    static const float lowest[4] = {-8.0e24f, -4.0e24f, -2.0e24f, -1.0e24f};
    int32_t count = hulls->top[i];
    for (int32_t n = 0; n < count; ++n) {
        spare[n] = hulls->levels[n][i];
    }
    // From the bottom: the four lowest points, then the real ones from the earliest on. The top three have their own arrays.
    for (int32_t level = 0; level < count + 4; ++level) {
        sisb__point point;
        if (level < 4) {
            point.h = lowest[level];
            point.t = t;
        } else {
            point = spare[count + 3 - level];
        }
        if (level <= count) {
            hulls->levels[level][i] = point;
        } else if (level == count + 1) {
            hulls->h3[i] = point.h;
            hulls->t3[i] = point.t;
        } else if (level == count + 2) {
            hulls->h2[i] = point.h;
            hulls->t2[i] = point.t;
        } else {
            hulls->h1[i] = point.h;
        }
    }
    hulls->top[i] = count + 1;
}

static void
sisb__hull_copy(const sisb__hulls *hulls, int32_t to, int32_t from)
{
    hulls->h1[to] = hulls->h1[from];
    hulls->h2[to] = hulls->h2[from];
    hulls->t2[to] = hulls->t2[from];
    hulls->h3[to] = hulls->h3[from];
    hulls->t3[to] = hulls->t3[from];
    int32_t levels = hulls->top[from];
    for (int32_t level = 0; level < levels; ++level) {
        hulls->levels[level][to] = hulls->levels[level][from];
    }
    hulls->top[to] = levels;
}

// Adds rows of the transposed image to "sums" as columns: row n of the tile is column firstColumn + n - n0, for the rows n0
// to n1 and the pixels y0 to y1 of each. "sums" starts at row y0 of the real image.
static void
sisb__add_tile(const float *tile,
               float *sums,
               int32_t firstColumn,
               int32_t n0,
               int32_t n1,
               int32_t y0,
               int32_t y1,
               int32_t tileW,
               int32_t imageW)
{
    for (int32_t y = y0; y < y1; ++y) {
        float *row = sums + (size_t)(y - y0) * imageW + firstColumn;
        for (int32_t n = n0; n < n1; ++n) {
            row[n - n0] += tile[(size_t)n * tileW + y];
        }
    }
}

#if SISB_USE_SIMD
// Like sisb__hulls_advance. The loop has no branches: hulls that need "levels" are listed and done after it.
static void
sisb__hulls_advance_simd(sisb__hulls *hulls, const float *heights, int32_t first, int32_t count, float t, float before)
{
    float *h1 = hulls->h1, *h2 = hulls->h2, *t2 = hulls->t2, *h3 = hulls->h3, *t3 = hulls->t3;
    float *savedH = hulls->savedH, *savedT = hulls->savedT;
    int32_t *pushes = hulls->pushes, *refills = hulls->refills;
    const sisb__lanes *lanes = hulls->lanes;
    int32_t pushCount = 0, refillCount = 0;
    sisb__simd_float now = sisb__simd_set1_ps(t), last = sisb__simd_set1_ps(before);
    sisb__simd_float d1 = sisb__simd_set1_ps(t - before);
    int32_t n = 0;
    for (; n <= count - SISB__SIMD_WIDTH; n += SISB__SIMD_WIDTH) {
        int32_t i = first + n;
        sisb__simd_float z = sisb__simd_loadu_ps(heights + n);
        sisb__simd_float p1 = sisb__simd_loadu_ps(h1 + i), p2 = sisb__simd_loadu_ps(h2 + i), p3 = sisb__simd_loadu_ps(h3 + i);
        sisb__simd_float time2 = sisb__simd_loadu_ps(t2 + i), time3 = sisb__simd_loadu_ps(t3 + i);
        sisb__simd_float a1 = sisb__simd_sub_ps(p1, z), a2 = sisb__simd_sub_ps(p2, z), a3 = sisb__simd_sub_ps(p3, z);
        sisb__simd_float d2 = sisb__simd_sub_ps(now, time2), d3 = sisb__simd_sub_ps(now, time3);
        sisb__simd_float grows = sisb__simd_cmplt_ps(sisb__simd_mul_ps(a2, d1), sisb__simd_mul_ps(a1, d2));
        sisb__simd_float stops = sisb__simd_cmplt_ps(sisb__simd_mul_ps(a3, d2), sisb__simd_mul_ps(a2, d3));
        int32_t growMask = sisb__simd_movemask_ps(grows);
        int32_t refillMask = ~(growMask | sisb__simd_movemask_ps(stops)) & ((1 << SISB__SIMD_WIDTH) - 1);
        sisb__simd_storeu_ps(savedH + i, p3);
        sisb__simd_storeu_ps(savedT + i, time3);
        sisb__simd_storeu_ps(h3 + i, sisb__simd_pick_ps(grows, p2, p3));
        sisb__simd_storeu_ps(t3 + i, sisb__simd_pick_ps(grows, time2, time3));
        sisb__simd_storeu_ps(h2 + i, sisb__simd_pick_ps(grows, p1, p2));
        sisb__simd_storeu_ps(t2 + i, sisb__simd_pick_ps(grows, last, time2));
        sisb__simd_storeu_ps(h1 + i, z);
#if SISB__SIMD_WIDTH == 8
        __m256i base = _mm256_set1_epi32(i);
        __m256i growLanes = _mm256_cvtepu8_epi32(_mm_loadl_epi64((const __m128i *)(lanes->list + growMask)));
        __m256i refillLanes = _mm256_cvtepu8_epi32(_mm_loadl_epi64((const __m128i *)(lanes->list + refillMask)));
        _mm256_storeu_si256((__m256i *)(pushes + pushCount), _mm256_add_epi32(base, growLanes));
        _mm256_storeu_si256((__m256i *)(refills + refillCount), _mm256_add_epi32(base, refillLanes));
#else
        __m128i base = _mm_set1_epi32(i);
        __m128i growLanes = _mm_loadu_si128((const __m128i *)lanes->list[growMask]);
        __m128i refillLanes = _mm_loadu_si128((const __m128i *)lanes->list[refillMask]);
        _mm_storeu_si128((__m128i *)(pushes + pushCount), _mm_add_epi32(base, growLanes));
        _mm_storeu_si128((__m128i *)(refills + refillCount), _mm_add_epi32(base, refillLanes));
#endif
        pushCount += lanes->count[growMask];
        refillCount += lanes->count[refillMask];
    }

    sisb__point **levels = hulls->levels;
    int32_t *top = hulls->top;
    int32_t deepest = hulls->deepest;
    for (int32_t k = 0; k < pushCount; ++k) {
        int32_t i = pushes[k];
        int32_t at = top[i];
        levels[at][i].h = savedH[i];
        levels[at][i].t = savedT[i];
        top[i] = at + 1;
        deepest = sisb__max(deepest, at + 1);
    }
    hulls->deepest = deepest;
    for (int32_t k = 0; k < refillCount; ++k) {
        int32_t i = refills[k];
        sisb__hull_refill(hulls, i, heights[i - first], t);
    }
    sisb__hulls_advance(hulls, heights + n, first + n, count - n, t, before);
}

static int32_t
sisb__records_row_simd(const sisb__hulls *hulls, const float *heights, int32_t first, int32_t count, int32_t found)
{
    float *highest = hulls->savedH;
    int32_t *list = hulls->pushes;
    const sisb__lanes *lanes = hulls->lanes;
    int32_t n = 0;
    for (; n <= count - SISB__SIMD_WIDTH; n += SISB__SIMD_WIDTH) {
        int32_t i = first + n;
        sisb__simd_float z = sisb__simd_loadu_ps(heights + n);
        sisb__simd_float best = sisb__simd_loadu_ps(highest + i);
        int32_t mask = sisb__simd_movemask_ps(sisb__simd_cmpgt_ps(z, best));
        sisb__simd_storeu_ps(highest + i, sisb__simd_max_ps(z, best));
#if SISB__SIMD_WIDTH == 8
        __m256i records = _mm256_cvtepu8_epi32(_mm_loadl_epi64((const __m128i *)(lanes->list + mask)));
        _mm256_storeu_si256((__m256i *)(list + found), _mm256_add_epi32(_mm256_set1_epi32(i), records));
#else
        __m128i records = _mm_loadu_si128((const __m128i *)lanes->list[mask]);
        _mm_storeu_si128((__m128i *)(list + found), _mm_add_epi32(_mm_set1_epi32(i), records));
#endif
        found += lanes->count[mask];
    }
    return sisb__records_row(hulls, heights + n, first + n, count - n, found);
}

// In squares that are transposed in registers. That keeps several rows of "sums" on their way from memory at once, where one
// pixel at a time would wait for each.
static void
sisb__add_tile_simd(const float *tile,
                    float *sums,
                    int32_t firstColumn,
                    int32_t n0,
                    int32_t n1,
                    int32_t y0,
                    int32_t y1,
                    int32_t tileW,
                    int32_t imageW)
{
    int32_t wide = n0 + (n1 - n0) / SISB__SIMD_WIDTH * SISB__SIMD_WIDTH;
    int32_t tall = y0 + (y1 - y0) / SISB__SIMD_WIDTH * SISB__SIMD_WIDTH;
    for (int32_t y = y0; y < tall; y += SISB__SIMD_WIDTH) {
        float *rows = sums + (size_t)(y - y0) * imageW + firstColumn;
        for (int32_t n = n0; n < wide; n += SISB__SIMD_WIDTH) {
            const float *from = tile + (size_t)n * tileW + y;
            float *to = rows + (n - n0);
            size_t step = (size_t)tileW;
#if SISB__SIMD_WIDTH == 8
            __m256 r0 = _mm256_loadu_ps(from), r1 = _mm256_loadu_ps(from + step), r2 = _mm256_loadu_ps(from + 2 * step);
            __m256 r3 = _mm256_loadu_ps(from + 3 * step), r4 = _mm256_loadu_ps(from + 4 * step), r5 = _mm256_loadu_ps(from + 5 * step);
            __m256 r6 = _mm256_loadu_ps(from + 6 * step), r7 = _mm256_loadu_ps(from + 7 * step);
            __m256 t0 = _mm256_unpacklo_ps(r0, r1), t1 = _mm256_unpackhi_ps(r0, r1), t2 = _mm256_unpacklo_ps(r2, r3),
                   t3 = _mm256_unpackhi_ps(r2, r3);
            __m256 t4 = _mm256_unpacklo_ps(r4, r5), t5 = _mm256_unpackhi_ps(r4, r5), t6 = _mm256_unpacklo_ps(r6, r7),
                   t7 = _mm256_unpackhi_ps(r6, r7);
            __m256 u0 = _mm256_shuffle_ps(t0, t2, 0x44), u1 = _mm256_shuffle_ps(t0, t2, 0xEE), u2 = _mm256_shuffle_ps(t1, t3, 0x44);
            __m256 u3 = _mm256_shuffle_ps(t1, t3, 0xEE), u4 = _mm256_shuffle_ps(t4, t6, 0x44), u5 = _mm256_shuffle_ps(t4, t6, 0xEE);
            __m256 u6 = _mm256_shuffle_ps(t5, t7, 0x44), u7 = _mm256_shuffle_ps(t5, t7, 0xEE);
            __m256 c[8];
            c[0] = _mm256_permute2f128_ps(u0, u4, 0x20);
            c[1] = _mm256_permute2f128_ps(u1, u5, 0x20);
            c[2] = _mm256_permute2f128_ps(u2, u6, 0x20);
            c[3] = _mm256_permute2f128_ps(u3, u7, 0x20);
            c[4] = _mm256_permute2f128_ps(u0, u4, 0x31);
            c[5] = _mm256_permute2f128_ps(u1, u5, 0x31);
            c[6] = _mm256_permute2f128_ps(u2, u6, 0x31);
            c[7] = _mm256_permute2f128_ps(u3, u7, 0x31);
#else
            __m128 c[4];
            c[0] = _mm_loadu_ps(from);
            c[1] = _mm_loadu_ps(from + step);
            c[2] = _mm_loadu_ps(from + 2 * step);
            c[3] = _mm_loadu_ps(from + 3 * step);
            _MM_TRANSPOSE4_PS(c[0], c[1], c[2], c[3]);
#endif
            for (int32_t j = 0; j < SISB__SIMD_WIDTH; ++j) {
                sisb__simd_storeu_ps(to + (size_t)j * imageW, sisb__simd_add_ps(sisb__simd_loadu_ps(to + (size_t)j * imageW), c[j]));
            }
        }
    }
    sisb__add_tile(tile, sums, firstColumn + (wide - n0), wide, n1, y0, tall, tileW, imageW);
    sisb__add_tile(tile, sums + (size_t)(tall - y0) * imageW, firstColumn, n0, n1, tall, y1, tileW, imageW);
}
#endif

// One direction of a sweep
typedef struct
{
    double step;            // How far a track moves sideways from one row to the next one down, in the image that it runs over
    float dirX, dirY;       // The direction in the image that the caller gave
    float dirSide, dirMain; // The same in the image that the tracks run over
    float scale;            // The slope of one height over one row along a track
    int turned;             // Runs over the transposed image
    int32_t look;           // 1 if pixels look at later rows of that image, -1 for earlier ones
    sisb__direction_light light;
} sisb__sweep;

// Works out every direction of a search. "relief" is not negative.
static void
sisb__plan_sweeps(sisb__sweep *sweeps, int32_t directions, float relief)
{
    for (int32_t d = 0; d < directions; ++d) {
        sisb__sweep *sweep = &sweeps[d];
        if (directions % 2 == 0 && d >= directions / 2) {
            // Exactly the opposite of an earlier direction, so that the two can share work
            *sweep = sweeps[d - directions / 2];
            sweep->dirX = -sweep->dirX;
            sweep->dirY = -sweep->dirY;
            sweep->dirSide = -sweep->dirSide;
            sweep->dirMain = -sweep->dirMain;
            sweep->look = -sweep->look;
        } else {
            double angle = SISB__TWO_PI * (d + 0.5) / directions;
            double dx = cos(angle), dy = sin(angle);
            int turned = fabs(dx) > fabs(dy);
            double along = turned ? dx : dy, aside = turned ? dy : dx;
            double step = aside / along;
            double length = sqrt(1.0 + step * step);
            double mainPart = (along > 0.0 ? 1.0 : -1.0) / length, sidePart = mainPart * step;
            sweep->step = step;
            sweep->turned = turned;
            sweep->look = along > 0.0 ? 1 : -1;
            sweep->dirSide = (float)sidePart;
            sweep->dirMain = (float)mainPart;
            sweep->dirX = (float)(turned ? mainPart : sidePart);
            sweep->dirY = (float)(turned ? sidePart : mainPart);
            sweep->scale = (float)((double)relief / length);
        }
        sisb__plan_direction_light(&sweep->light, sweep->dirX, sweep->dirY);
    }
}

typedef struct
{
    int32_t row; // Not limited to the image
    float t;
} sisb__visit;

// What a sweep adds up, and where
typedef struct
{
    float *sums[4];             // Light for red, green, blue and ambient light for each pixel of the rows. NULL leaves one out
    int32_t firstRow, rowCount; // The rows of the image that "sums" is for
} sisb__sweep_target;

// Working memory for one pass over an image
typedef struct
{
    float *track, *foundHeight, *foundDistance, *slopeSide, *slopeMain;
    float *steps[3];     // The steps of the surface from each pixel to the left, to the right and to the row toward the light
    sisb__stage stage;
    float *tile;         // Rows of the transposed image that wait to be added to the sums of the real one, for each of the 4 sums
    sisb__point *spare;  // Room for the points of one hull
    sisb__visit *visits;
} sisb__pass_memory;

// With sisb_edge_wrap: how many rows before its first row a track looks back at, in an image of "h" rows. That is once around,
// and more for a small image, where once around is too close to hide everything that it could.
static int32_t
sisb__wrap_rows(int32_t h, float relief)
{
    float reach = 16.0f * relief;
    int32_t rows = reach < (float)SISB__WRAP_ROWS ? (int32_t)reach : SISB__WRAP_ROWS; // Also for NaN
    return sisb__max(h, rows);
}

// With sisb_edge_clamp: lists the rows before the image that stand for what lies beyond it, where every row repeats the border,
// from the furthest one on. Close rows one by one, then rows that are further and further apart, until nothing there can rise
// above level by much. Returns how many there are. The list needs room for SISB__DENSE_ROWS + 128.
static int32_t
sisb__rows_before(sisb__visit *visits, int32_t firstRow, int32_t rowStep, float relief)
{
    double reach = 200.0 * (double)relief;
    if (!(reach < (double)SISB__MAX_DISTANCE)) {
        reach = (double)SISB__MAX_DISTANCE;
    }
    int32_t count = 0;
    int32_t distance = 0;
    while (distance < SISB__DENSE_ROWS || (double)distance <= reach) {
        distance = distance < SISB__DENSE_ROWS ? distance + 1 : sisb__max(distance + 1, (int32_t)((double)distance * SISB__ROW_GROWTH));
        visits[count++].row = distance;
    }
    for (int32_t n = 0; n < count / 2; ++n) {
        int32_t swap = visits[n].row;
        visits[n].row = visits[count - 1 - n].row;
        visits[count - 1 - n].row = swap;
    }
    for (int32_t n = 0; n < count; ++n) {
        int32_t back = visits[n].row;
        visits[n].row = firstRow - rowStep * back;
        visits[n].t = (float)-back;
    }
    return count;
}

// Adds the light of "count" directions to the sums of "target". All of them run over "image" and visit its rows in the same
// order. If they are turned, "image" is the transposed copy and the sums are not. Returns 0 when out of memory.
static int
sisb__sweep_pass(const float *image,
                 int32_t w,
                 int32_t h,
                 float relief,
                 sisb_edge_mode edge,
                 const sisb__sweep *const *sweeps,
                 sisb__hulls *hullSets,
                 int32_t count,
                 const sisb__sweep_target *target,
                 const sisb__pass_memory *memory)
{
    int wrap = edge == sisb_edge_wrap;
    int turned = sweeps[0]->turned;
    // With clamp, the tracks from left of pixel 0 to right of the last pixel have a pixel of the image next to them
    int32_t slots = wrap ? w : w + 1;
    int32_t borderSlot = slots;       // With clamp: the track that runs along the border where new tracks come in
    int32_t firstTrack = wrap ? 1 : 0;
    int addLight = target->sums[0] != NULL, addAmbient = target->sums[3] != NULL;

    // Rows are visited from the far end of where the pixels look, so that everything a pixel can see was added before it
    int32_t rowStep = -sweeps[0]->look;
    int32_t firstRow = rowStep < 0 ? h - 1 : 0;

    // The rows and the pixels of each that get light. In a turned image the rows of the target are columns. Those start at a
    // multiple of the register width, so that every pixel goes through the same code whichever rows the target has.
    int32_t targetEnd = target->firstRow + target->rowCount;
    int32_t litFirst = target->firstRow, litEnd = targetEnd;
    int32_t xs = 0, xe = w;
    if (turned) {
        litFirst = 0;
        litEnd = h;
        xs = target->firstRow / SISB__LANES * SISB__LANES;
        xe = targetEnd / SISB__LANES * SISB__LANES;
        if (xe < targetEnd) {
            xe = w - xe > SISB__LANES ? xe + SISB__LANES : w;
        }
    }

    sisb__visit *visits = memory->visits;
    int32_t before = 0;
    if (wrap) {
        // Before the first row, backward, for the few points that can matter
        int32_t rowsBack = sisb__wrap_rows(h, relief);
        for (int32_t s = 0; s < count; ++s) {
            sisb__hulls *hulls = &hullSets[s];
            for (int32_t i = 0; i < slots; ++i) {
                hulls->top[i] = 0;
                hulls->savedH[i] = -3.0e38f;
            }
            hulls->deepest = 0;
        }
        for (int32_t back = 1; back <= rowsBack; ++back) {
            int32_t row = firstRow - rowStep * back;
            const float *pixels = image + (size_t)sisb__edge_index(row, h, edge) * w;
            for (int32_t s = 0; s < count; ++s) {
                sisb__hulls *hulls = &hullSets[s];
                if (!sisb__hulls_reserve(hulls, hulls->deepest + 1)) {
                    return 0;
                }
                double position = sweeps[s]->step * (double)row;
                double whole = floor(position);
                float *track = memory->track;
                sisb__fastest(sisb__track_row)(pixels, track, 1, w, (float)(position - whole), pixels[w - 1], pixels[0]);
                int32_t shift = (int32_t)(((-(int64_t)whole) % slots + slots) % slots);
                int32_t firstCount = slots - shift;
                int32_t found = sisb__fastest(sisb__records_row)(hulls, track + 1, shift, firstCount, 0);
                for (int32_t k = 0; k < found; ++k) {
                    int32_t i = hulls->pushes[k];
                    sisb__hull_add_before(hulls, i, track[1 + i - shift], (float)-back);
                }
                found = sisb__fastest(sisb__records_row)(hulls, track + 1 + firstCount, 0, shift, 0);
                for (int32_t k = 0; k < found; ++k) {
                    int32_t i = hulls->pushes[k];
                    sisb__hull_add_before(hulls, i, track[1 + firstCount + i], (float)-back);
                }
            }
        }
        for (int32_t s = 0; s < count; ++s) {
            sisb__hulls *hulls = &hullSets[s];
            if (!sisb__hulls_reserve(hulls, hulls->deepest + 2)) {
                return 0;
            }
            for (int32_t i = 0; i < slots; ++i) {
                sisb__hull_turn(hulls, i, (float)(-rowsBack - 2), memory->spare);
            }
            hulls->deepest += 1;
        }
    } else {
        before = sisb__rows_before(visits, firstRow, rowStep, relief);
        for (int32_t s = 0; s < count; ++s) {
            if (!sisb__hulls_reserve(&hullSets[s], 1)) {
                return 0;
            }
            sisb__hulls_clear(&hullSets[s], slots + 1, visits[0].t - 1.0f);
        }
    }

    // In an image that is not turned, the rows past the last one of the target change nothing
    int32_t rows = h;
    if (!turned) {
        rows = rowStep > 0 ? targetEnd : h - target->firstRow;
    }
    int32_t total = before + rows;
    for (int32_t n = 0; n < rows; ++n) {
        visits[before + n].row = firstRow + rowStep * n;
        visits[before + n].t = (float)n;
    }

    // The light of a row goes straight to its sums. For a turned image, rows wait in the tile, in the order of their columns.
    float *sum[4] = {NULL, NULL, NULL, NULL};
    int32_t lastOffset[SISB__SWEEP_BATCH] = {0};
    int32_t tileCount = 0;
    int32_t tileFirst = 0;
    sisb__lit_row lit;
    lit.center = image;
    lit.nearSide = memory->steps[0];
    lit.foundHeight = memory->foundHeight;
    lit.foundDistance = memory->foundDistance;
    lit.slopeSide = memory->slopeSide;
    lit.slopeMain = memory->slopeMain;
    lit.nearMain = memory->steps[2];

    for (int32_t n = 0; n < total; ++n) {
        int32_t row = visits[n].row;
        float t = visits[n].t;
        float last = n > 0 ? visits[n - 1].t : t - 1.0f;
        int32_t y = sisb__edge_index(row, h, edge);
        const float *pixels = image + (size_t)y * w;
        int isLit = n >= before && y >= litFirst && y < litEnd;
        if (isLit) {
            const float *above = image + (size_t)sisb__edge_index(y - 1, h, edge) * w;
            const float *below = image + (size_t)sisb__edge_index(y + 1, h, edge) * w;
            sisb__fastest(sisb__slope_row)(pixels, above, below, memory->slopeSide, memory->slopeMain, xs, xe, w, relief, edge);
            // The row that the tracks came from is the one toward the light
            sisb__fastest(sisb__near_row)(
                pixels, rowStep > 0 ? above : below, memory->steps[0], memory->steps[1], memory->steps[2], xs, xe, w, relief, edge);
            for (int32_t c = 0; c < 4; ++c) {
                if (!target->sums[c]) {
                    continue;
                }
                if (turned) {
                    int32_t tileRow = rowStep > 0 ? tileCount : SISB__TILE_ROWS - 1 - tileCount;
                    sum[c] = memory->tile + ((size_t)c * SISB__TILE_ROWS + tileRow) * w;
                    memset(sum[c] + xs, 0, (size_t)(xe - xs) * sizeof(float));
                } else {
                    sum[c] = target->sums[c] + (size_t)(y - target->firstRow) * w;
                }
            }
            lit.center = pixels;
        }

        for (int32_t s = 0; s < count; ++s) {
            const sisb__sweep *sweep = sweeps[s];
            sisb__hulls *hulls = &hullSets[s];
            if (!sisb__hulls_reserve(hulls, hulls->deepest + 1)) {
                return 0;
            }
            double position = sweep->step * (double)row;
            double whole = floor(position);
            int32_t offset = (int32_t)whole;
            float fraction = (float)(position - whole);

            // Track j runs between the pixels j - 1 and j
            float *track = memory->track;
            sisb__fastest(sisb__track_row)(
                pixels, track, 1, w, fraction, wrap ? pixels[w - 1] : pixels[0], wrap ? pixels[0] : pixels[w - 1]);

            // Tracks keep their hull while they move over the pixels. The hull of track j is "shift" places further, and
            // around the end.
            int32_t shift = (int32_t)(((-(int64_t)offset) % slots + slots) % slots);
            if (!wrap) {
                // Tracks that come in from the side were outside so far, where every row repeats its border pixel
                int32_t moved = n > 0 ? offset - lastOffset[s] : 0;
                int32_t entering = sisb__min(moved < 0 ? -moved : moved, slots);
                for (int32_t e = 0; e < entering; ++e) {
                    int32_t slot = moved > 0 ? (shift + e) % slots : (shift + w - e) % slots;
                    sisb__hull_copy(hulls, slot, borderSlot);
                }
            }
            int32_t firstCount = slots - shift;
            sisb__fastest(sisb__hulls_advance)(hulls, track + firstTrack, shift, firstCount, t, last);
            sisb__fastest(sisb__hulls_advance)(hulls, track + firstTrack + firstCount, 0, shift, t, last);
            if (!wrap) {
                // Tracks move right when the offset grows, so new ones come in on the left
                float borderHeight = sweep->step * (double)rowStep >= 0.0 ? pixels[0] : pixels[w - 1];
                borderHeight = sisb__max(sisb__min(borderHeight, SISB__HEIGHT_LIMIT), -SISB__HEIGHT_LIMIT);
                sisb__hulls_advance(hulls, &borderHeight, borderSlot, 1, t, last);
            }
            lastOffset[s] = offset;
            if (!isLit) {
                continue;
            }

            // What each track found, in the order of the pixels
            float *foundHeight = memory->foundHeight, *foundDistance = memory->foundDistance;
            memcpy(foundHeight + firstTrack, hulls->h2 + shift, (size_t)firstCount * sizeof(float));
            memcpy(foundHeight + firstTrack + firstCount, hulls->h2, (size_t)shift * sizeof(float));
            sisb__fastest(sisb__distance_row)(hulls->t2 + shift, foundDistance + firstTrack, firstCount, t);
            sisb__fastest(sisb__distance_row)(hulls->t2, foundDistance + firstTrack + firstCount, shift, t);
            if (wrap) {
                foundHeight[0] = foundHeight[w];
                foundDistance[0] = foundDistance[w];
            }

            sisb__mix mix;
            mix.left = fraction * sweep->scale;
            mix.right = (1.0f - fraction) * sweep->scale;
            mix.dirSide = sweep->dirSide;
            mix.dirMain = sweep->dirMain;
            mix.nearSide = fabsf(sweep->dirSide);
            mix.nearMain = fabsf(sweep->dirMain);
            lit.nearSide = memory->steps[sweep->dirSide > 0.0f ? 1 : 0];
            for (int32_t x = xs; x < xe;) {
                int32_t end = xe - x > SISB__STAGE ? x + SISB__STAGE : xe;
                sisb__fastest(sisb__sweep_rise_row)(&mix, &lit, &memory->stage, x, end);
                if (addLight) {
                    sisb__fastest(sisb__sweep_light_row)(&sweep->light, &memory->stage, sum, x, end);
                }
                if (addAmbient) {
                    sisb__fastest(sisb__sweep_ambient_row)(&memory->stage, sum[3], x, end);
                }
                x = end;
            }
        }

        if (isLit && turned) {
            if (tileCount == 0 || rowStep < 0) {
                tileFirst = y;
            }
            ++tileCount;
            if (tileCount == SISB__TILE_ROWS || n == total - 1) {
                int32_t n0 = rowStep > 0 ? 0 : SISB__TILE_ROWS - tileCount;
                for (int32_t c = 0; c < 4; ++c) {
                    if (target->sums[c]) {
                        sisb__fastest(sisb__add_tile)(memory->tile + (size_t)c * SISB__TILE_ROWS * w,
                                                      target->sums[c],
                                                      tileFirst,
                                                      n0,
                                                      n0 + tileCount,
                                                      target->firstRow,
                                                      targetEnd,
                                                      w,
                                                      h);
                    }
                }
                tileCount = 0;
            }
        }
    }
    return 1;
}

static void
sisb__transpose(const float *in, float *out, int32_t w, int32_t h)
{
    // In blocks, so that the columns being written stay in the cache
    for (int32_t ys = 0; ys < h; ys += 32) {
        int32_t ye = h - ys > 32 ? ys + 32 : h;
        for (int32_t x = 0; x < w; ++x) {
            for (int32_t y = ys; y < ye; ++y) {
                out[(size_t)x * h + y] = in[(size_t)y * w + x];
            }
        }
    }
}

// Adds the light above the horizon for every direction in "sweeps" to the sums of "target". A negative "relief" sinks bright
// areas, but "sweeps" is planned for the same relief without the sign. Returns 0 when out of memory or when the image is too
// large for this search.
static int
sisb__sweep_image(const float *heights,
                  int32_t w,
                  int32_t h,
                  float relief,
                  sisb_edge_mode edge,
                  const sisb__sweep *sweeps,
                  int32_t directions,
                  const sisb__sweep_target *target)
{
    int32_t longest = sisb__max(w, h);
    if (longest > SISB__MAX_SWEEP_SIZE) {
        return 0;
    }
    int32_t batch = sisb__min(SISB__SWEEP_BATCH, directions);
    int inverted = relief < 0.0f;
    int32_t rowsBefore = sisb__max(longest, SISB__WRAP_ROWS) + SISB__DENSE_ROWS + 128; // Enough for either edge mode
    int32_t stride = longest + 2;
    int32_t levelLimit = (rowsBefore + longest + 8 + SISB__LEVEL_BLOCK) / SISB__LEVEL_BLOCK * SISB__LEVEL_BLOCK;

    // Memory: a turned copy of the heights, rows, and the top of the hulls of "batch" directions
    size_t pixels = (size_t)w * h;
    size_t copies = inverted ? 2 : 1;
    size_t rowFloats = (size_t)longest + 32;
    size_t passRows = 12 + (size_t)SISB__TILE_ROWS * 4;
    size_t hullRows = 7, hullInts = 3;
    size_t limit = (size_t)-1 / sizeof(float) / 2;
    if (rowFloats > limit / (passRows + hullRows * SISB__SWEEP_BATCH) || pixels > limit / 2) {
        return 0;
    }
    float *memory = (float *)SISB_MALLOC((pixels * copies + rowFloats * (passRows + hullRows * batch)) * sizeof(float));
    int32_t *ints = (int32_t *)SISB_MALLOC(rowFloats * hullInts * batch * sizeof(int32_t));
    sisb__visit *visits = (sisb__visit *)SISB_MALLOC(((size_t)rowsBefore + longest) * sizeof(sisb__visit));
    sisb__point *spare = (sisb__point *)SISB_MALLOC(((size_t)rowsBefore + 8) * sizeof(sisb__point));
    sisb__point **levels = (sisb__point **)SISB_MALLOC((size_t)levelLimit * batch * sizeof(sisb__point *));
    int result = memory && ints && visits && spare && levels;

    sisb__hulls hullSets[SISB__SWEEP_BATCH];
#if SISB_USE_SIMD
    sisb__lanes lanes;
    sisb__lanes_init(&lanes);
#endif
    for (int32_t s = 0; s < SISB__SWEEP_BATCH; ++s) {
        hullSets[s].levelCount = 0;
    }

    if (result) {
        float *turnedHeights = memory;
        float *rowMemory = memory + pixels * copies;
        float *hullMemory = rowMemory + rowFloats * passRows;

        sisb__pass_memory pass;
        pass.track = rowMemory;
        pass.foundHeight = rowMemory + rowFloats;
        pass.foundDistance = rowMemory + rowFloats * 2;
        pass.slopeSide = rowMemory + rowFloats * 3;
        pass.slopeMain = rowMemory + rowFloats * 4;
        pass.steps[0] = rowMemory + rowFloats * 5;
        pass.steps[1] = rowMemory + rowFloats * 6;
        pass.steps[2] = rowMemory + rowFloats * 7;
        pass.stage.rises = rowMemory + rowFloats * 8;
        pass.stage.runs = rowMemory + rowFloats * 9;
        pass.stage.slopes = rowMemory + rowFloats * 10;
        pass.stage.inverses = rowMemory + rowFloats * 11;
        pass.tile = rowMemory + rowFloats * 12;
        pass.spare = spare;
        pass.visits = visits;

        for (int32_t s = 0; s < batch; ++s) {
            sisb__hulls *hulls = &hullSets[s];
            float *floats = hullMemory + rowFloats * hullRows * s;
            int32_t *hullInt = ints + rowFloats * hullInts * s;
            hulls->h1 = floats;
            hulls->h2 = floats + rowFloats;
            hulls->t2 = floats + rowFloats * 2;
            hulls->h3 = floats + rowFloats * 3;
            hulls->t3 = floats + rowFloats * 4;
            hulls->savedH = floats + rowFloats * 5;
            hulls->savedT = floats + rowFloats * 6;
            hulls->top = hullInt;
            hulls->pushes = hullInt + rowFloats;
            hulls->refills = hullInt + rowFloats * 2;
            hulls->levels = levels + (size_t)levelLimit * s;
            hulls->levelLimit = levelLimit;
            hulls->deepest = 0;
            hulls->stride = stride;
#if SISB_USE_SIMD
            hulls->lanes = &lanes;
#endif
        }

        // The hulls look for what is highest. With a negative relief that is the lowest height, so the heights are turned over
        // and the relief with them, which is the same surface.
        if (inverted) {
            float *flipped = memory + pixels;
            for (size_t i = 0; i < pixels; ++i) {
                flipped[i] = -heights[i];
            }
            heights = flipped;
            relief = -relief;
        }
        sisb__transpose(heights, turnedHeights, w, h);

        // The directions that run over the same image and visit its rows in the same order go together, a batch at a time
        for (int32_t kind = 0; kind < 4 && result; ++kind) {
            int turned = kind >> 1;
            int32_t look = (kind & 1) ? -1 : 1;
            const sisb__sweep *members[SISB__SWEEP_BATCH];
            int32_t count = 0;
            for (int32_t d = 0; d <= directions && result; ++d) {
                if (d < directions) {
                    if (sweeps[d].turned != turned || sweeps[d].look != look) {
                        continue;
                    }
                    members[count++] = &sweeps[d];
                }
                if (count == batch || (d == directions && count > 0)) {
                    if (turned) {
                        result = sisb__sweep_pass(turnedHeights, h, w, relief, edge, members, hullSets, count, target, &pass);
                    } else {
                        result = sisb__sweep_pass(heights, w, h, relief, edge, members, hullSets, count, target, &pass);
                    }
                    count = 0;
                }
            }
        }
    }

    for (int32_t s = 0; s < SISB__SWEEP_BATCH; ++s) {
        sisb__hulls_free(&hullSets[s]);
    }
    if (memory) {
        SISB_FREE(memory);
    }
    if (ints) {
        SISB_FREE(ints);
    }
    if (visits) {
        SISB_FREE(visits);
    }
    if (spare) {
        SISB_FREE(spare);
    }
    if (levels) {
        SISB_FREE(levels);
    }
    return result;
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
    int sweep = options->search == sisb_search_sweep;
    shadow->directions = options->directions;
    shadow->maxDistance = sisb__min(options->maxDistance, SISB__MAX_DISTANCE);
    shadow->samples = sisb__min(options->samples, shadow->maxDistance);
    shadow->distances = NULL;
    shadow->distanceCount = 0;
    shadow->fadeRadius = 0.0f;
    shadow->sweep = sweep && options->shadowMode != sisb_shadow_valve; // That mode looks from above the surface, and a hull cannot

    int faded = options->occlusionRadius > 0;
    ambient->directions = options->occlusionDirections > 0 ? options->occlusionDirections : options->directions;
    ambient->maxDistance = sisb__min(faded ? options->occlusionRadius : options->maxDistance, SISB__MAX_DISTANCE);
    ambient->samples = sisb__min(options->occlusionSamples > 0 ? options->occlusionSamples : options->samples, ambient->maxDistance);
    ambient->distances = NULL;
    ambient->distanceCount = 0;
    ambient->fadeRadius = faded ? (float)ambient->maxDistance + 1.0f : 0.0f; // One pixel more, so that the last height still counts
    ambient->sweep = sweep && !faded; // A fade needs to know how far away each thing is that hides the sky, and a hull does not

    int needsAmbient = (options->occlusionInAlpha || options->occlusionInColors) && !options->occlusionMap;
    int sameKind = shadow->sweep == ambient->sweep && (shadow->sweep || (!faded && ambient->samples == shadow->samples));
    int shared = sameKind && ambient->directions == shadow->directions;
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

// Adds the light that reaches each pixel of a row with only the surface itself in the way, for a search that uses the sweep.
// That is what "all" in "rows" is for.
static void
sisb__add_sweep_all(const sisb__sweep *sweeps, const sisb__search *search, const sisb__rows *rows, int32_t w)
{
    int32_t directions = search->directions;
    if (search->addLight) {
        // The second half of an even number of directions is the opposite of the first
        int paired = directions % 2 == 0;
        for (int32_t d = 0; d < (paired ? directions / 2 : directions); ++d) {
            const sisb__direction_light *opposite = paired ? &sweeps[d + directions / 2].light : NULL;
            sisb__fastest(sisb__all_light_row)(&sweeps[d].light,
                                               opposite,
                                               rows->slopeX,
                                               rows->slopeY,
                                               rows->surface,
                                               rows->horizon,
                                               rows->all,
                                               0,
                                               w,
                                               sweeps[d].dirX,
                                               sweeps[d].dirY);
        }
    }
    if (search->addAmbient) {
        for (int32_t d = 0; d < directions; ++d) {
            sisb__fastest(sisb__all_ambient_row)(rows->slopeX, rows->slopeY, rows->all[3], 0, w, sweeps[d].dirX, sweeps[d].dirY);
        }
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
    int valveMode = options->shadowMode == sisb_shadow_valve;
    int sweepsShadow = rowCount > 0 && shadowSearch.sweep && (shadowSearch.addLight || shadowSearch.addAmbient);
    int sweepsAmbient = rowCount > 0 && ambientSearch.sweep && ambientSearch.addAmbient;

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

    sisb__rows buffers;
    buffers.slopeX = memory;
    buffers.slopeY = memory + (size_t)w;
    buffers.horizon = memory + (size_t)w * 2;
    for (int32_t c = 0; c < 4; ++c) {
        buffers.open[c] = memory + (size_t)w * (3 + c);
        buffers.all[c] = memory + (size_t)w * (7 + c);
    }
    buffers.surface = memory + (size_t)w * 11;

    sisb__height_field field;
    field.heights = heights;
    field.w = w;
    field.h = h;
    field.edge = options->edge;
    field.relief = options->scale * 8.0f; // A scale of 1 makes the height range 8 pixels deep, like in si_normalmap

    // A sweep goes over the whole image for each direction, so its light is added up for all the rows before the first pixel
    // is written. That takes a sum for each pixel and channel.
    int result = 1;
    float *sums = NULL;
    sisb__sweep *sweeps = NULL;
    const sisb__sweep *shadowSweeps = NULL, *ambientSweeps = NULL;
    const float *openLight = NULL, *openAmbient = NULL;
    size_t sumPixels = (size_t)w * rowCount;
    if (sweepsShadow || sweepsAmbient) {
        size_t lightSums = sweepsShadow && shadowSearch.addLight ? 3 : 0;
        size_t sumCount = lightSums + (sweepsAmbient || shadowSearch.addAmbient ? 1 : 0);
        size_t shadowCount = sweepsShadow ? (size_t)shadowSearch.directions : 0;
        size_t sweepCount = shadowCount + (sweepsAmbient ? (size_t)ambientSearch.directions : 0);
        result = sumPixels <= (size_t)-1 / sizeof(float) / sumCount && sweepCount <= (size_t)-1 / sizeof(sisb__sweep);
        if (result) {
            sums = (float *)SISB_MALLOC(sumPixels * sumCount * sizeof(float));
            sweeps = (sisb__sweep *)SISB_MALLOC(sweepCount * sizeof(sisb__sweep));
            result = sums && sweeps;
        }
        if (result) {
            memset(sums, 0, sumPixels * sumCount * sizeof(float));
            float relief = field.relief < 0.0f ? -field.relief : field.relief;
            sisb__sweep_target target;
            target.firstRow = firstRow;
            target.rowCount = rowCount;
            if (lightSums) {
                openLight = sums;
            }
            if (sumCount > lightSums) {
                openAmbient = sums + sumPixels * lightSums;
            }
            if (sweepsShadow) {
                shadowSweeps = sweeps;
                sisb__plan_sweeps(sweeps, shadowSearch.directions, relief);
                for (int32_t c = 0; c < 3; ++c) {
                    target.sums[c] = shadowSearch.addLight ? sums + sumPixels * c : NULL;
                }
                target.sums[3] = shadowSearch.addAmbient ? sums + sumPixels * lightSums : NULL;
                result = sisb__sweep_image(heights, w, h, field.relief, options->edge, sweeps, shadowSearch.directions, &target);
            }
            if (sweepsAmbient && result) {
                ambientSweeps = sweeps + shadowCount;
                sisb__plan_sweeps(sweeps + shadowCount, ambientSearch.directions, relief);
                target.sums[0] = target.sums[1] = target.sums[2] = NULL;
                target.sums[3] = sums + sumPixels * lightSums;
                result = sisb__sweep_image(heights, w, h, field.relief, options->edge, ambientSweeps, ambientSearch.directions, &target);
            }
        }
    }

    for (int32_t y = firstRow; y < firstRow + rowCount && result; ++y) {
        size_t rowStart = (size_t)y * w;
        size_t sumStart = (size_t)(y - firstRow) * w;
        sisb__rows rows = buffers;
        sisb__slope_rows(&field, &rows, y);
        memset(rows.all[0], 0, (size_t)w * 4 * sizeof(float)); // Clears all of "all", which are next to each other
        for (int32_t c = 0; c < 4; ++c) {
            // The sums of a sweep take the place of the others
            int fromSweep = c < 3 ? sweepsShadow && shadowSearch.addLight : sweepsAmbient || (sweepsShadow && shadowSearch.addAmbient);
            if (!fromSweep) {
                memset(rows.open[c], 0, (size_t)w * sizeof(float));
            }
        }
        if (sweepsShadow) {
            sisb__add_sweep_all(shadowSweeps, &shadowSearch, &rows, w);
            for (int32_t c = 0; c < 3 && shadowSearch.addLight; ++c) {
                rows.open[c] = (float *)openLight + sumPixels * c + sumStart;
            }
            if (shadowSearch.addAmbient) {
                rows.open[3] = (float *)openAmbient + sumStart;
            }
        } else {
            sisb__add_search(&field, &shadowSearch, &rows, y, valveMode);
        }
        if (sweepsAmbient) {
            sisb__add_sweep_all(ambientSweeps, &ambientSearch, &rows, w);
            rows.open[3] = (float *)openAmbient + sumStart;
        } else {
            sisb__add_search(&field, &ambientSearch, &rows, y, valveMode);
        }
        sisb__write_row(&rows, options->occlusionMap ? options->occlusionMap + rowStart : NULL, out + rowStart, w, options);
    }

    if (sums) {
        SISB_FREE(sums);
    }
    if (sweeps) {
        SISB_FREE(sweeps);
    }
    SISB_FREE(memory);
    return result;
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
