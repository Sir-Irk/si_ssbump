// Tests si_ssbump.h, as C or as C++. Returns 0 if everything passes.
//
//     cl /TC tests\test.c          (or /TP for C++)
//     cc tests/test.c -lm
//
// Compares the baker with values worked out by hand and with a ray caster, and walks awkward image sizes.
// Buffers are exact-size heap blocks so that a sanitizer build catches any overrun.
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

#define SISB_MALLOC(size) test_malloc(size)
#define SISB_FREE(ptr) test_free(ptr)
#define SI_SSBUMP_IMPLEMENTATION
#include "../si_ssbump.h"

static int failures = 0;

static void
expect(int ok, const char *what)
{
    if (!ok) {
        ++failures;
        printf("  FAIL %s\n", what);
    }
}

static int32_t
channel(uint32_t pixel, int32_t c)
{
    return (int32_t)((pixel >> (c * 8)) & 0xFFu);
}

static int
near_rgb(uint32_t pixel, int32_t r, int32_t g, int32_t b, int32_t slack)
{
    return abs(channel(pixel, 0) - r) <= slack && abs(channel(pixel, 1) - g) <= slack && abs(channel(pixel, 2) - b) <= slack;
}

static float *
new_floats(int32_t w, int32_t h)
{
    float *p = (float *)calloc((size_t)w * h, sizeof(float));
    if (!p) exit(2);
    return p;
}

static uint32_t *
bake(const float *heights, int32_t w, int32_t h, const sisb_options *options)
{
    uint32_t *out = (uint32_t *)malloc((size_t)w * h * sizeof(uint32_t));
    if (!out || !sisb_ssbump_from_heights_buffer(heights, out, w, h, options)) {
        printf("  FAIL bake %dx%d\n", (int)w, (int)h);
        exit(1);
    }
    return out;
}

static float *
make_noise(int32_t w, int32_t h, float blur)
{
    float *p = new_floats(w, h);
    uint32_t s = 1;
    for (int32_t i = 0; i < w * h; ++i) {
        s = s * 1664525u + 1013904223u;
        p[i] = (float)((s >> 8) & 0xFFFFu) / 65535.0f;
    }
    sisb_blur_height_map(p, NULL, w, h, blur, sisb_edge_wrap);
    float lo = p[0], hi = p[0];
    for (int32_t i = 0; i < w * h; ++i) {
        lo = sisb__min(lo, p[i]);
        hi = sisb__max(hi, p[i]);
    }
    for (int32_t i = 0; hi > lo && i < w * h; ++i) {
        p[i] = (p[i] - lo) / (hi - lo);
    }
    return p;
}

static void
check_known_values(void)
{
    int32_t n = 33;
    float *flat = new_floats(n, n);
    sisb_options o = sisb_default_options();
    o.occlusionInAlpha = 1;
    uint32_t *out = bake(flat, n, n, &o);
    int ok = 1;
    for (int32_t i = 0; i < n * n; ++i) {
        ok = ok && out[i] == (147u | 147u << 8 | 147u << 16 | 255u << 24);
    }
    expect(ok, "flat is 147 and fully open");
    free(out);

    o.brightness = 0.57735027f;
    out = bake(flat, n, n, &o);
    expect(near_rgb(out[0], 85, 85, 85, 0), "flat is 85 at brightness 0.577");
    free(out);

    // A ramp that rises 1 pixel per pixel to the right has the normal (-1, 0, 1) / sqrt(2).
    // Red: (0.57735 - 0.81650) / sqrt(2) < 0. Green and blue: (0.57735 + 0.40825) / sqrt(2) = 0.69692, or 178.
    // A search that stops after 8 pixels finds nothing in the way of that. The sweep has no such limit. Past the border the
    // ground is level forever, so no light comes from below the horizontal, which the ramp would otherwise get from the left.
    // Summed over the sphere, apart from the library, that is 8.2% of the light of green and blue, which leaves 163.
    o = sisb_default_options();
    float *ramp = new_floats(n, n);
    for (int32_t i = 0; i < n * n; ++i) {
        ramp[i] = (float)(i % n) / 8.0f;
    }
    out = bake(ramp, n, n, &o);
    expect(near_rgb(out[16 * n + 16], 0, 163, 163, 1), "ramp to the right");
    free(out);
    o.search = sisb_search_samples;
    o.maxDistance = 8;
    out = bake(ramp, n, n, &o);
    expect(near_rgb(out[16 * n + 16], 0, 178, 178, 1), "ramp to the right, searched for 8 pixels");
    free(out);

    // Rising down the image: (0, -1, 1) / sqrt(2). Red 0.40825 or 104, green < 0, blue 0.90825 or 232.
    // Without the light from below the horizontal, red keeps 95.1% of that and blue 89.2%: 99 and 207.
    for (int32_t i = 0; i < n * n; ++i) {
        ramp[i] = (float)(i / n) / 8.0f;
    }
    out = bake(ramp, n, n, &o);
    expect(near_rgb(out[16 * n + 16], 104, 0, 232, 1), "ramp down the image, searched for 8 pixels");
    free(out);
    o.flipY = 1;
    out = bake(ramp, n, n, &o);
    expect(near_rgb(out[16 * n + 16], 104, 232, 0, 1), "flipY swaps green and blue, searched for 8 pixels");
    free(out);
    o = sisb_default_options();
    out = bake(ramp, n, n, &o);
    expect(near_rgb(out[16 * n + 16], 99, 0, 207, 1), "ramp down the image");
    free(out);
    o.flipY = 1;
    out = bake(ramp, n, n, &o);
    expect(near_rgb(out[16 * n + 16], 99, 207, 0, 1), "flipY swaps green and blue");
    free(out);
    free(ramp);

    // A cliff that is very high compared to its distance hides half of the sky.
    // It is on the right, so red loses the most.
    float *cliff = new_floats(n, n);
    for (int32_t i = 0; i < n * n; ++i) {
        cliff[i] = i % n >= 20 ? 1000.0f : 0.0f;
    }
    o = sisb_default_options();
    o.occlusionInAlpha = 1;
    o.samples = 128;
    o.directions = 64;
    out = bake(cliff, n, n, &o);
    uint32_t p = out[16 * n + 16];
    expect(abs(channel(p, 3) - 128) <= 3, "a high cliff hides half of the sky");
    expect(channel(p, 0) * 2 < channel(p, 1) && channel(p, 1) < 147 && channel(p, 1) == channel(p, 2), "a cliff on the right darkens red");
    free(out);

    o.shadow = 0.0f;
    out = bake(cliff, n, n, &o);
    expect(near_rgb(out[16 * n + 16], 147, 147, 147, 0), "shadow 0 has no shadows");
    expect(abs(channel(out[16 * n + 16], 3) - 128) <= 3, "shadow 0 keeps the ambient occlusion");
    free(out);
    free(cliff);
    free(flat);

    // A straight cliff of 400 pixels, seen from 230 and from 100 pixels away. The sweep finds it at any distance. In the
    // direction "a" from the one straight at it, the sky is hidden up to the slope 400 * cos(a) / distance. Summed over the sphere,
    // apart from the library, that leaves 78.5, 131.8, 131.8 and 191.1 of 255, and 48.2, 115.9, 115.9 and 158.4.
    int32_t w = 300, h = 9;
    cliff = new_floats(w, h);
    for (int32_t i = 0; i < w * h; ++i) {
        cliff[i] = i % w >= 250 ? 1.0f : 0.0f;
    }
    o = sisb_default_options();
    o.scale = 50.0f;
    o.occlusionInAlpha = 1;
    out = bake(cliff, w, h, &o);
    p = out[4 * w + 20];
    expect(near_rgb(p, 79, 132, 132, 3) && abs(channel(p, 3) - 191) <= 3, "a cliff 230 pixels away");
    p = out[4 * w + 150];
    expect(near_rgb(p, 48, 116, 116, 3) && abs(channel(p, 3) - 158) <= 3, "a cliff 100 pixels away");
    free(out);
    o.search = sisb_search_samples;
    out = bake(cliff, w, h, &o);
    expect(out[4 * w + 20] == 0xFF939393u, "samples stop at maxDistance");
    free(out);
    free(cliff);
}

static float
height_at(const float *heights, int32_t n, float x, float y)
{
    int32_t ix = (int32_t)floorf(x), iy = (int32_t)floorf(y);
    float fx = x - (float)ix, fy = y - (float)iy;
    int32_t x0 = sisb__edge_index(ix, n, sisb_edge_wrap), x1 = sisb__edge_index(ix + 1, n, sisb_edge_wrap);
    int32_t y0 = sisb__edge_index(iy, n, sisb_edge_wrap), y1 = sisb__edge_index(iy + 1, n, sisb_edge_wrap);
    float top = heights[y0 * n + x0] * (1.0f - fx) + heights[y0 * n + x1] * fx;
    float bottom = heights[y1 * n + x0] * (1.0f - fx) + heights[y1 * n + x1] * fx;
    return top * (1.0f - fy) + bottom * fy;
}

// Casts rays evenly over the sphere from one pixel. Shares no code with the horizon search, only the definition of the output.
// With a radius, what a ray hits blocks less of the ambient light the further away it is.
static void
ray_cast(const float *heights, int32_t n, float relief, int32_t px, int32_t py, sisb_shadow_mode mode, float radius, float *result)
{
    static const float basis[3][3] = {
        {0.8164966f, 0, 0.5773503f}, {-0.4082483f, 0.7071068f, 0.5773503f}, {-0.4082483f, -0.7071068f, 0.5773503f}};
    float start = heights[py * n + px];
    float gx = (height_at(heights, n, (float)px + 1, (float)py) - height_at(heights, n, (float)px - 1, (float)py)) * 0.5f * relief;
    float gy = (height_at(heights, n, (float)px, (float)py + 1) - height_at(heights, n, (float)px, (float)py - 1)) * 0.5f * relief;
    double open[4] = {0}, all[4] = {0};
    int32_t steps = 48;
    for (int32_t i = 0; i < steps * steps; ++i) {
        float z = 2.0f * ((float)(i % steps) + 0.5f) / (float)steps - 1.0f;
        float angle = 6.2831853f * ((float)(i / steps) + 0.5f) / (float)steps;
        float across = sqrtf(1.0f - z * z);
        float cx = cosf(angle), cy = sinf(angle);
        float facing = z - (gx * cx + gy * cy) * across;

        // Valve mode looks from half a pixel up, and only above the horizontal. Alpha is the same in both modes.
        int visible[2] = {1, 1};
        float hit = 1.0f;
        for (int32_t k = 0; k < 2; ++k) {
            for (float d = 1.0f; visible[k] && d < 256.0f; d += 0.5f) {
                float ray = start * relief + d * z / across + (k ? 0.5f : 0.0f);
                if (ray > relief) break; // Heights are 0 to 1, so nothing is above this
                visible[k] = height_at(heights, n, (float)px + cx * d, (float)py + cy * d) * relief <= ray;
                if (k == 0) hit = d;
            }
        }
        for (int32_t c = 0; c < 4; ++c) {
            int valve = c < 3 && mode == sisb_shadow_valve;
            float weight = valve ? (z > 0.0f ? 1.0f : 0.0f) : sisb__max(facing, 0.0f);
            if (c < 3) weight *= sisb__max((cx * basis[c][0] + cy * basis[c][1]) * across + z * basis[c][2], 0.0f);
            all[c] += weight;
            if (visible[valve]) open[c] += weight;
            else if (c == 3 && radius > 0.0f) open[c] += weight * sisb__min(hit * hit / (radius * radius), 1.0f);
        }
    }
    float length = sqrtf(1.0f + gx * gx + gy * gy);
    for (int32_t c = 0; c < 4; ++c) {
        float light = c < 3 ? sisb__max((basis[c][2] - gx * basis[c][0] - gy * basis[c][1]) / length, 0.0f) : 1.0f;
        result[c] = all[c] > 0.0 ? (float)(255.0 * light * open[c] / all[c]) : 0.0f;
    }
}

static void
check_against_rays(void)
{
    enum { n = 64 };
    float *smooth = make_noise(n, n, 4.0f);
    float *blocks = new_floats(n, n);
    for (int32_t y = 0; y < n; ++y) {
        for (int32_t x = 0; x < n; ++x) {
            blocks[y * n + x] = (x > 10 && x < 30 && y > 12 && y < 28) ? 1.0f : (x > 40 && y > 35 && x < 58 && y < 60) ? 0.5f : 0.0f;
        }
    }

    // Limits are RMS and worst errors in 8 bit levels. The sweep has no samples. Valve mode and an occlusion radius use samples
    // with either search.
    sisb_search_mode sweep = sisb_search_sweep, samples = sisb_search_samples;
    struct { const char *name; const float *heights; float scale, rms, worst;
             int32_t directions, samples; sisb_shadow_mode mode; int32_t radius; sisb_search_mode search; } tests[] = {
        {"smooth, defaults", smooth, 1.0f, 0.7f, 2.5f, 16, 16, sisb_shadow_diffuse, 0, sweep},
        {"smooth and deep, defaults", smooth, 2.0f, 1.2f, 5.0f, 16, 16, sisb_shadow_diffuse, 0, sweep},
        {"smooth and deep, 64 directions", smooth, 2.0f, 0.7f, 2.5f, 64, 16, sisb_shadow_diffuse, 0, sweep},
        {"blocks, 64 directions", blocks, 1.0f, 1.2f, 7.0f, 64, 16, sisb_shadow_diffuse, 0, sweep},
        {"samples, smooth, defaults", smooth, 1.0f, 1.0f, 5.0f, 16, 16, sisb_shadow_diffuse, 0, samples},
        {"samples, smooth and deep, defaults", smooth, 2.0f, 2.5f, 8.0f, 16, 16, sisb_shadow_diffuse, 0, samples},
        {"samples, smooth and deep, fine settings", smooth, 2.0f, 1.0f, 4.0f, 64, 128, sisb_shadow_diffuse, 0, samples},
        {"samples, blocks, fine settings", blocks, 1.0f, 2.0f, 10.0f, 64, 128, sisb_shadow_diffuse, 0, samples},
        {"valve mode, smooth, defaults", smooth, 1.0f, 1.5f, 5.0f, 16, 16, sisb_shadow_valve, 0, sweep},
        {"valve mode, smooth and deep, fine settings", smooth, 2.0f, 1.0f, 4.0f, 64, 128, sisb_shadow_valve, 0, sweep},
        {"valve mode, blocks, fine settings", blocks, 1.0f, 2.0f, 10.0f, 64, 128, sisb_shadow_valve, 0, sweep},
        {"samples, valve mode, blocks, fine settings", blocks, 1.0f, 2.0f, 10.0f, 64, 128, sisb_shadow_valve, 0, samples},
        {"occlusion radius, smooth and deep, fine settings", smooth, 2.0f, 1.0f, 4.0f, 64, 128, sisb_shadow_diffuse, 12, sweep},
        {"occlusion radius, blocks, fine settings", blocks, 1.0f, 2.0f, 10.0f, 64, 128, sisb_shadow_valve, 12, sweep},
    };
    for (size_t t = 0; t < sizeof(tests) / sizeof(tests[0]); ++t) {
        sisb_options o = sisb_default_options();
        o.scale = tests[t].scale;
        o.directions = tests[t].directions;
        o.samples = tests[t].samples;
        o.search = tests[t].search;
        o.edge = sisb_edge_wrap;
        o.occlusionInAlpha = 1;
        o.shadowMode = tests[t].mode;
        o.occlusionRadius = tests[t].radius;
        float fadeEnd = o.occlusionRadius > 0 ? (float)o.occlusionRadius + 1.0f : 0.0f;
        uint32_t *out = bake(tests[t].heights, n, n, &o);
        double sum = 0.0, worst = 0.0;
        int32_t count = 0;
        for (int32_t y = 1; y < n; y += 5) {
            for (int32_t x = 2; x < n; x += 5) {
                float expected[4];
                ray_cast(tests[t].heights, n, o.scale * 8.0f, x, y, o.shadowMode, fadeEnd, expected);
                for (int32_t c = 0; c < 4; ++c) {
                    double error = fabs(channel(out[y * n + x], c) - (double)expected[c]);
                    sum += error * error;
                    worst = sisb__max(worst, error);
                    ++count;
                }
            }
        }
        double rms = sqrt(sum / count);
        int ok = rms <= tests[t].rms && worst <= tests[t].worst;
        printf("  %s ray cast, %s: rms %.2f, worst %.1f\n", ok ? "ok  " : "FAIL", tests[t].name, rms, worst);
        failures += !ok;
        free(out);
    }
    free(smooth);
    free(blocks);
}

static int
same_within(const uint32_t *a, const uint32_t *b, int32_t count, int32_t slack)
{
    for (int32_t i = 0; i < count; ++i) {
        for (int32_t c = 0; c < 4; ++c) {
            if (abs(channel(a[i], c) - channel(b[i], c)) > slack) return 0;
        }
    }
    return 1;
}

static void
check_occlusion_options(void)
{
    int32_t n = 48;
    float *heights = make_noise(n, n, 2.0f);
    for (int32_t mode = 0; mode < 4; ++mode) {
        sisb_options o = sisb_default_options();
        o.scale = 2.0f;
        o.occlusionInAlpha = 1;
        o.shadowMode = mode & 1 ? sisb_shadow_valve : sisb_shadow_diffuse;
        o.search = mode & 2 ? sisb_search_samples : sisb_search_sweep;
        uint32_t *normal = bake(heights, n, n, &o);

        // The same search written out in full changes nothing
        sisb_options changed = o;
        changed.occlusionDirections = o.directions;
        changed.occlusionSamples = o.samples;
        uint32_t *out = bake(heights, n, n, &changed);
        expect(same_within(normal, out, n * n, 0), "occlusion with the settings of the shadows");
        free(out);

        // Changing the search gives the alpha of a bake that uses it for the shadows too, and leaves the colors alone.
        // The last one also has a radius.
        for (int32_t k = 0; k < 4; ++k) {
            sisb_options all = o;
            changed = o;
            if (k == 3) all.occlusionRadius = changed.occlusionRadius = 6;
            if (k == 0 || k >= 2) all.directions = changed.occlusionDirections = 40;
            if (k >= 1) all.samples = changed.occlusionSamples = 5;
            uint32_t *expected = bake(heights, n, n, &all);
            out = bake(heights, n, n, &changed);
            int ok = 1, differs = 0;
            for (int32_t i = 0; i < n * n; ++i) {
                ok = ok && out[i] == ((normal[i] & 0xFFFFFFu) | (expected[i] & 0xFF000000u));
                differs = differs || out[i] != normal[i];
            }
            expect(ok, "occlusion search only changes alpha");
            // The sweep has no samples, so the second one changes nothing there
            int changes = !(o.search == sisb_search_sweep && k == 1);
            expect(differs == changes, changes ? "occlusion search changes alpha" : "the sweep does not use occlusionSamples");
            changed.shadow = 0.0f;
            uint32_t *unlit = bake(heights, n, n, &changed);
            for (int32_t i = 0; i < n * n; ++i) {
                ok = ok && unlit[i] >> 24 == out[i] >> 24;
            }
            expect(ok, "occlusion search without shadows");
            changed.occlusionInAlpha = 0;
            free(unlit);
            free(out);
            changed.shadow = 1.0f;
            out = bake(heights, n, n, &changed);
            for (int32_t i = 0; i < n * n; ++i) {
                ok = ok && out[i] == (normal[i] | 0xFF000000u);
            }
            expect(ok, "occlusion options do nothing without occlusionInAlpha");
            free(expected);
            free(out);
        }

        static const float strengths[] = {0.0f, 0.5f, 2.0f, -1.0f, NAN};
        for (int32_t k = 0; k < 5; ++k) {
            float power = strengths[k] > 0.0f ? strengths[k] : 0.0f;
            changed = o;
            changed.occlusionStrength = strengths[k];
            out = bake(heights, n, n, &changed);
            int ok = 1;
            for (int32_t i = 0; i < n * n; ++i) {
                // "normal" is already rounded to 8 bits, so allow for what the power does to that
                float low = powf(sisb__max((float)channel(normal[i], 3) - 0.51f, 0.0f) / 255.0f, power) * 255.0f;
                float high = powf(sisb__min((float)channel(normal[i], 3) + 0.51f, 255.0f) / 255.0f, power) * 255.0f;
                float alpha = (float)channel(out[i], 3);
                ok = ok && (out[i] & 0xFFFFFFu) == (normal[i] & 0xFFFFFFu) && alpha >= low - 0.51f && alpha <= high + 0.51f;
            }
            expect(ok, "occlusion strength is a power");
            free(out);
        }
        free(normal);
    }
    free(heights);

    // A cliff 4 pixels away only counts when the radius reaches it
    n = 33;
    float *cliff = new_floats(n, n);
    for (int32_t i = 0; i < n * n; ++i) {
        cliff[i] = i % n >= 20 ? 1.0f : 0.0f;
    }
    sisb_options o = sisb_default_options();
    o.occlusionInAlpha = 1;
    o.occlusionRadius = 3;
    uint32_t *out = bake(cliff, n, n, &o);
    expect(channel(out[16 * n + 16], 3) == 255 && channel(out[16 * n + 16], 0) < 147, "occlusion radius short of a cliff");
    free(out);
    int32_t last = 255;
    for (int32_t radius = 5; radius <= 80; radius *= 2) {
        o.occlusionRadius = radius;
        out = bake(cliff, n, n, &o);
        int32_t alpha = channel(out[16 * n + 16], 3);
        expect(alpha < last, "a larger occlusion radius is darker");
        last = alpha;
        free(out);
    }
    o.occlusionRadius = 0;
    out = bake(cliff, n, n, &o);
    expect(channel(out[16 * n + 16], 3) <= last && last < 215, "a large occlusion radius comes close to no fade");
    free(out);
    free(cliff);
}

static void
check_occlusion_in_colors(void)
{
    int32_t n = 48;
    float *heights = make_noise(n, n, 2.0f);
    float *map = make_noise(n, n, 5.0f);
    map[0] = -1.0f;
    map[1] = 2.0f;
    map[2] = NAN;
    for (int32_t k = 0; k < 8; ++k) {
        int useMap = k & 1;
        sisb_options o = sisb_default_options();
        o.scale = 2.0f;
        o.shadowMode = k & 2 ? sisb_shadow_valve : sisb_shadow_diffuse;
        o.flipY = k & 2;
        if (k & 4) {
            o.occlusionRadius = 9;
            o.occlusionStrength = 1.7f;
            o.brightness = 1.5f; // Bright areas clip, and only after the occlusion
        }
        uint32_t *plain = bake(heights, n, n, &o);
        sisb_options changed = o;
        changed.occlusionMap = map;
        uint32_t *out = bake(heights, n, n, &changed);
        expect(same_within(plain, out, n * n, 0), "an occlusion map does nothing on its own");
        free(out);

        if (useMap) o.occlusionMap = map;
        changed = o;
        changed.occlusionInAlpha = 1;
        uint32_t *inAlpha = bake(heights, n, n, &changed);
        changed.occlusionInColors = 1;
        uint32_t *inBoth = bake(heights, n, n, &changed);
        changed.occlusionInAlpha = 0;
        uint32_t *inColors = bake(heights, n, n, &changed);
        int separate = 1, multiplied = 1, fromMap = 1, darker = 0;
        for (int32_t i = 0; i < n * n; ++i) {
            separate = separate && (inAlpha[i] & 0xFFFFFFu) == (plain[i] & 0xFFFFFFu) && inBoth[i] >> 24 == inAlpha[i] >> 24 &&
                       inColors[i] == (inBoth[i] | 0xFF000000u);
            for (int32_t c = 0; c < 3; ++c) {
                // Both factors are already rounded to 8 bits. A clipped color could have been any amount brighter.
                float a = (float)channel(inAlpha[i], 3), light = (float)channel(plain[i], c), value = (float)channel(inColors[i], c);
                float low = sisb__max(light - 0.51f, 0.0f) * sisb__max(a - 0.51f, 0.0f) / 255.0f - 0.51f;
                float high = (light + 0.51f) * (a + 0.51f) / 255.0f + 0.51f;
                multiplied = multiplied && value >= low && (value <= high || light == 255.0f);
                darker = darker || value < light - 10.0f;
            }
            float expected = map[i] > 0.0f ? sisb__min(map[i], 1.0f) : 0.0f;
            fromMap = fromMap && abs(channel(inAlpha[i], 3) - (int32_t)(powf(expected, o.occlusionStrength) * 255.0f + 0.5f)) <= 1;
        }
        expect(separate, "occlusion in colors and in alpha are separate");
        expect(multiplied && darker, "colors are multiplied by the occlusion");
        expect(!useMap || fromMap, "occlusion comes from the map");
        free(plain); free(inAlpha); free(inBoth); free(inColors);
    }
    free(heights);
    free(map);

    // A flat surface shows the map itself. The clipped one is 0.57735 * 2 * 0.5 and not 1 * 0.5.
    float flat[2] = {0.0f, 0.0f}, half[2] = {1.0f, 0.5f};
    uint32_t out[2];
    sisb_options o = sisb_default_options();
    o.occlusionInColors = 1;
    o.occlusionMap = half;
    expect(sisb_ssbump_from_heights_buffer(flat, out, 2, 1, &o) && out[0] == 0xFF939393u && near_rgb(out[1], 74, 74, 74, 0), "map on a flat surface");
    o.brightness = 2.0f;
    expect(sisb_ssbump_from_heights_buffer(flat, out, 2, 1, &o) && near_rgb(out[0], 255, 255, 255, 0) && near_rgb(out[1], 147, 147, 147, 0),
           "brightness clips after the occlusion");
}

static void
check_wrap(void)
{
    // Moving a tiling height map must only move the output
    int32_t w = 40, h = 27, sx = 13, sy = 9;
    float *a = make_noise(w, h, 2.0f), *b = new_floats(w, h);
    for (int32_t i = 0; i < w * h; ++i) {
        b[(i / w + sy) % h * w + (i % w + sx) % w] = a[i];
    }
    for (int32_t search = 0; search < 2; ++search) {
        sisb_options o = sisb_default_options();
        o.edge = sisb_edge_wrap;
        o.occlusionInAlpha = 1;
        o.search = search ? sisb_search_samples : sisb_search_sweep;
        // The sweep follows lines that run between the pixels, and where they run depends on the place in the image. So
        // moving a map also changes its output a little: by 2 levels at most on this smooth map.
        int32_t slack = search ? 1 : 3;
        uint32_t *outA = bake(a, w, h, &o), *outB = bake(b, w, h, &o);
        int ok = 1;
        for (int32_t i = 0; i < w * h; ++i) {
            ok = ok && same_within(&outA[i], &outB[(i / w + sy) % h * w + (i % w + sx) % w], 1, slack);
        }
        expect(ok, search ? "wrapped output has no seam, with samples" : "wrapped output has no seam");
        free(outA);
        free(outB);
    }
    free(a);
    free(b);
}

static void
check_sizes(void)
{
    static const int32_t sizes[] = {1, 2, 3, 5, 7, 8, 9, 17, 33};
    int32_t count = (int32_t)(sizeof(sizes) / sizeof(sizes[0]));
    for (int32_t i = 0; i < count * count * 4; ++i) {
        int32_t w = sizes[i % count], h = sizes[i / count % count];
        sisb_options o = sisb_default_options();
        o.edge = i / (count * count) % 2 ? sisb_edge_wrap : sisb_edge_clamp;
        o.search = i >= count * count * 2 ? sisb_search_samples : sisb_search_sweep;
        o.occlusionInAlpha = 1;
        o.directions = 7;
        o.samples = 9;
        if (i & 1) {
            o.occlusionStrength = 1.5f;
            o.occlusionRadius = i & 2 ? 20 : 0;
            o.occlusionDirections = 5;
            o.occlusionSamples = 11;
        }
        float *heights = make_noise(w, h, 0.0f);
        float *map = make_noise(w, h, 1.0f);
        o.occlusionInColors = i % 3 > 0;
        o.occlusionMap = i % 3 > 1 ? map : NULL;
        uint32_t *whole = bake(heights, w, h, &o);

        // Rows baked in pieces match the whole image, and other rows stay as they were
        uint32_t *rows = (uint32_t *)malloc((size_t)w * h * sizeof(uint32_t));
        int32_t split = h / 2;
        for (int32_t j = 0; j < w * h; ++j) rows[j] = 0x12345678u;
        int ok = sisb_ssbump_rows_buffer(heights, rows, w, h, split, h - split, &o);
        for (int32_t j = 0; j < split * w; ++j) ok = ok && rows[j] == 0x12345678u;
        ok = ok && sisb_ssbump_rows_buffer(heights, rows, w, h, 0, split, &o) && same_within(whole, rows, w * h, 0);
        expect(ok, "rows match the whole image");

        o.blurRadius = 3.0f;
        uint32_t *image = sisb_ssbump(whole, w, h, &o);
        ok = image && sisb_ssbump_buffer(whole, whole, w, h, &o) && same_within(image, whole, w * h, 0);
        expect(ok, "in place matches a new buffer");
        test_free(image);
        free(heights);
        free(map);
        free(whole);
        free(rows);
    }
}

// Parts of any size, in any order, give the same pixels as the whole image
static void
check_parts(void)
{
    static const int32_t cuts[] = {0, 3, 11, 12, 20, 29};
    int32_t count = (int32_t)(sizeof(cuts) / sizeof(cuts[0])) - 1;
    for (int32_t i = 0; i < 16; ++i) {
        int32_t w = i & 1 ? 29 : 37, h = 29;
        sisb_options o = sisb_default_options();
        o.edge = i & 2 ? sisb_edge_wrap : sisb_edge_clamp;
        o.search = i & 4 ? sisb_search_samples : sisb_search_sweep;
        o.scale = i & 8 ? -3.0f : 2.0f;
        o.directions = i & 8 ? 9 : 16;
        o.occlusionInAlpha = 1;
        o.occlusionDirections = i & 1 ? 6 : 0;
        float *heights = make_noise(w, h, 1.5f);
        uint32_t *whole = bake(heights, w, h, &o);
        uint32_t *rows = (uint32_t *)malloc((size_t)w * h * sizeof(uint32_t));
        int ok = rows != NULL;
        for (int32_t k = 0; ok && k < count; ++k) {
            int32_t part = (k * 3 + i) % count; // Every part once, since 3 and the number of parts share no factor
            ok = sisb_ssbump_rows_buffer(heights, rows, w, h, cuts[part], cuts[part + 1] - cuts[part], &o);
        }
        expect(ok && same_within(whole, rows, w * h, 0), "parts match the whole image");
        free(heights);
        free(whole);
        free(rows);
    }
}

static void
check_sources_and_blur(void)
{
    uint32_t pixel = 51u | 102u << 8 | 153u << 16 | 204u << 24;
    float v;
    expect(sisb_height_map_buffer(&pixel, &v, 1, 1, sisb_height_luminance) && fabsf(v - 0.372f) < 1e-5f, "luminance heights");
    expect(sisb_height_map_buffer(&pixel, &v, 1, 1, sisb_height_red) && fabsf(v - 0.2f) < 1e-6f, "red heights");
    expect(sisb_height_map_buffer(&pixel, &v, 1, 1, sisb_height_alpha) && fabsf(v - 0.8f) < 1e-6f, "alpha heights");

    // A blurred dot keeps its sum and its center, and its spread matches the radius
    int32_t n = 65;
    float *dot = new_floats(n, n);
    dot[32 * n + 32] = 1.0f;
    expect(sisb_blur_height_map(dot, NULL, n, n, 5.0f, sisb_edge_clamp), "blur runs");
    double sum = 0.0, mean = 0.0, variance = 0.0;
    for (int32_t i = 0; i < n * n; ++i) {
        sum += dot[i];
        mean += dot[i] * (i % n - 32);
        variance += dot[i] * (i % n - 32) * (i % n - 32);
    }
    expect(fabs(sum - 1.0) < 1e-3 && fabs(mean) < 1e-3 && fabs(sqrt(variance) - 5.0) < 0.3, "blur is a centered gaussian");
    free(dot);
}

#if SISB_USE_SIMD
static int
close_floats(const float *a, const float *b, int32_t count, float slack)
{
    for (int32_t i = 0; i < count; ++i) {
        if (!(fabsf(a[i] - b[i]) <= slack * (1.0f + fabsf(a[i])))) return 0;
    }
    return 1;
}

static float *
copy_floats(const float *in, int32_t count)
{
    float *out = new_floats(count, 1);
    memcpy(out, in, (size_t)count * sizeof(float));
    return out;
}

// Runs each row function next to its scalar version, on slopes from nearly flat to the steepest allowed.
static void
check_simd(void)
{
    static const float steepness[] = {0.01f, 1.0f, 30.0f, 2.0f * SISB__MAX_SLOPE};
    for (int32_t count = 1; count <= 3 * SISB__SIMD_WIDTH + 1; ++count) {
        for (int32_t k = 0; k < 4; ++k) {
            // The samples read one pixel past "count"
            float *noise = make_noise(count + 1, 5, 0.0f);
            for (int32_t i = 0; i < (count + 1) * 5; ++i) {
                noise[i] = (noise[i] * 2.0f - 1.0f) * steepness[k];
            }
            float *slopeX = copy_floats(noise, count), *slopeY = copy_floats(noise + count + 1, count);
            float *center = copy_floats(noise + 2 * (count + 1), count);
            float *row0 = copy_floats(noise + 3 * (count + 1), count + 1), *row1 = copy_floats(noise + 4 * (count + 1), count + 1);
            float *horizonA = copy_floats(slopeY, count), *horizonB = copy_floats(slopeY, count);
            float *surfaceA = new_floats(count, 1), *surfaceB = new_floats(count, 1);

            sisb__sample sample = {row0, row1, 0.1f, 0.2f, 0.3f, 0.4f};
            sisb__raise_row(&sample, center, horizonA, 0, count, 0.9f, 0.05f);
            sisb__raise_row_simd(&sample, center, horizonB, 0, count, 0.9f, 0.05f);
            expect(close_floats(horizonA, horizonB, count, 1e-5f), "SIMD raise row");

            sisb__surface_row(slopeX, slopeY, surfaceA, horizonA, 0, count, 0.6f, -0.8f);
            sisb__surface_row_simd(slopeX, slopeY, surfaceB, horizonB, 0, count, 0.6f, -0.8f);
            expect(close_floats(surfaceA, surfaceB, count, 1e-5f) && close_floats(horizonA, horizonB, count, 1e-5f), "SIMD surface row");

            for (int32_t light = 0; light < 8; ++light) {
                float *openA = copy_floats(center, count), *openB = copy_floats(center, count);
                float *allA = copy_floats(center, count), *allB = copy_floats(center, count);
                // The same input for both, so that this only measures the light
                if (light < 3) {
                    float across = 0.7f * (float)(light - 1);
                    sisb__light_row(surfaceA, horizonA, openA, allA, 0, count, across, 0.57735f);
                    sisb__light_row_simd(surfaceA, horizonA, openB, allB, 0, count, across, 0.57735f);
                } else if (light < 6) {
                    float across = 0.7f * (float)(light - 4);
                    sisb__even_light_row(horizonA, openA, allA, 0, count, across, 0.57735f);
                    sisb__even_light_row_simd(horizonA, openB, allB, 0, count, across, 0.57735f);
                } else if (light < 7) {
                    sisb__ambient_row(surfaceA, horizonA, openA, allA, 0, count);
                    sisb__ambient_row_simd(surfaceA, horizonA, openB, allB, 0, count);
                } else {
                    sisb__weighted_ambient_row(surfaceA, horizonA, openA, 0, count, 0.7f);
                    sisb__weighted_ambient_row_simd(surfaceA, horizonA, openB, 0, count, 0.7f);
                }
                // Terms cancel out on steep surfaces, so the error grows with the slope
                float slack = 1e-5f * sisb__max(1.0f, sisb__min(steepness[k], SISB__MAX_SLOPE) * 0.1f);
                expect(close_floats(openA, openB, count, slack) && close_floats(allA, allB, count, slack),
                       light < 3 ? "SIMD light row" : light < 6 ? "SIMD even light row" : "SIMD ambient row");
                free(openA); free(openB); free(allA); free(allB);
            }
            free(noise); free(slopeX); free(slopeY); free(center); free(row0); free(row1);
            free(horizonA); free(horizonB); free(surfaceA); free(surfaceB);
        }
    }
}

// The same for the row functions of the sweep
static void
check_sweep_rows(void)
{
    static const float steepness[] = {0.01f, 1.0f, 30.0f, 2.0f * SISB__MAX_SLOPE};
    for (int32_t count = 1; count <= 3 * SISB__SIMD_WIDTH + 1; ++count) {
        for (int32_t k = 0; k < 4; ++k) {
            // Rows of "count" pixels. Tracks have one more value.
            int32_t size = count + 1;
            float relief = steepness[k];
            float *noise = make_noise(size, 6, 0.0f);
            const float *row = noise, *above = noise + size, *below = noise + 2 * size, *found = noise + 3 * size;
            float *distances = copy_floats(noise + 4 * size, size);
            for (int32_t i = 0; i < size; ++i) {
                distances[i] = 1.0f + 20.0f * distances[i];
            }
            float *a[9], *b[9];
            for (int32_t j = 0; j < 9; ++j) {
                a[j] = new_floats(size, 1);
                b[j] = new_floats(size, 1);
            }

            // Slopes, steps to the next pixels, track heights and distances are single operations, so they barely differ
            for (int32_t edge = 0; edge < 2; ++edge) {
                sisb_edge_mode mode = edge ? sisb_edge_wrap : sisb_edge_clamp;
                sisb__slope_row(row, above, below, a[0], a[1], 0, count, count, relief, mode);
                sisb__slope_row_simd(row, above, below, b[0], b[1], 0, count, count, relief, mode);
                sisb__near_row(row, above, a[2], a[3], a[4], 0, count, count, relief, mode);
                sisb__near_row_simd(row, above, b[2], b[3], b[4], 0, count, count, relief, mode);
                sisb__track_row(row, a[5], 1, count, 0.3f, above[0], below[0]);
                sisb__track_row_simd(row, b[5], 1, count, 0.3f, above[0], below[0]);
                sisb__distance_row(distances, a[6], count, 30.0f);
                sisb__distance_row_simd(distances, b[6], count, 30.0f);
                int same = close_floats(a[5], b[5], size, 1e-6f);
                for (int32_t j = 0; j < 7; ++j) {
                    same = same && close_floats(a[j], b[j], count, 1e-6f);
                }
                expect(same, "SIMD slope, near, track and distance rows");
            }

            // The horizon of each pixel from what its two tracks found
            sisb__mix mix = {0.3f * relief, 0.7f * relief, 0.6f, -0.8f, 0.6f, 0.8f};
            sisb__lit_row lit = {row, found, distances, a[0], a[1], a[2], a[4]};
            sisb__stage stageA = {a[5], a[6], a[7], a[8]}, stageB = {b[5], b[6], b[7], b[8]};
            sisb__sweep_rise_row(&mix, &lit, &stageA, 0, count);
            sisb__sweep_rise_row_simd(&mix, &lit, &stageB, 0, count);
            // Two large terms can cancel out in the rise and in the slope, so their errors grow with the relief
            float riseSlack = 1e-5f * sisb__max(1.0f, relief * 20.0f);
            float slopeSlack = 1e-6f * sisb__max(1.0f, sisb__min(relief, SISB__MAX_SLOPE));
            expect(close_floats(a[5], b[5], count, riseSlack) && close_floats(a[6], b[6], count, 1e-6f) &&
                   close_floats(a[7], b[7], count, slopeSlack) && close_floats(a[8], b[8], count, riseSlack),
                   "SIMD rise row of the sweep");

            // The light above that horizon, and the light with nothing in the way. The same horizon for both versions.
            float slack = 1e-5f * sisb__max(1.0f, sisb__min(relief, SISB__MAX_SLOPE) * 0.1f);
            sisb__direction_light light, opposite;
            sisb__plan_direction_light(&light, 0.6f, -0.8f);
            sisb__plan_direction_light(&opposite, -0.6f, 0.8f);
            for (int32_t kind = 0; kind < 4; ++kind) {
                float *outA[3], *outB[3];
                for (int32_t c = 0; c < 3; ++c) {
                    outA[c] = copy_floats(row, count);
                    outB[c] = copy_floats(row, count);
                }
                if (kind == 0) {
                    sisb__sweep_light_row(&light, &stageA, outA, 0, count);
                    sisb__sweep_light_row_simd(&light, &stageA, outB, 0, count);
                } else if (kind == 1) {
                    sisb__sweep_ambient_row(&stageA, outA[0], 0, count);
                    sisb__sweep_ambient_row_simd(&stageA, outB[0], 0, count);
                } else if (kind == 2) {
                    sisb__all_ambient_row(a[0], a[1], outA[0], 0, count, 0.6f, -0.8f);
                    sisb__all_ambient_row_simd(a[0], a[1], outB[0], 0, count, 0.6f, -0.8f);
                } else {
                    // Alone, and together with the opposite direction
                    sisb__all_light_row(&light, NULL, a[0], a[1], a[2], a[3], outA, 0, count, 0.6f, -0.8f);
                    sisb__all_light_row_simd(&light, NULL, a[0], a[1], b[2], b[3], outB, 0, count, 0.6f, -0.8f);
                    sisb__all_light_row(&light, &opposite, a[0], a[1], a[2], a[3], outA, 0, count, 0.6f, -0.8f);
                    sisb__all_light_row_simd(&light, &opposite, a[0], a[1], b[2], b[3], outB, 0, count, 0.6f, -0.8f);
                }
                int same = 1;
                for (int32_t c = 0; c < 3; ++c) {
                    same = same && close_floats(outA[c], outB[c], count, slack);
                    free(outA[c]);
                    free(outB[c]);
                }
                expect(same,
                       kind == 0   ? "SIMD light row of the sweep"
                       : kind == 3 ? "SIMD light row without a horizon"
                                   : "SIMD ambient row of the sweep");
            }
            for (int32_t j = 0; j < 9; ++j) {
                free(a[j]);
                free(b[j]);
            }
            free(noise);
            free(distances);
        }
    }

    // Rows of a tile are added to columns of the sums. Only additions, so both versions give the same.
    for (int32_t k = 0; k < 24; ++k) {
        int32_t tileW = 5 + k * 3, imageW = SISB__TILE_ROWS + 7;
        int32_t n0 = k % 5, n1 = SISB__TILE_ROWS - k % 3, y0 = k % 4, y1 = tileW - k % 2;
        float *tile = make_noise(tileW, SISB__TILE_ROWS, 0.0f);
        float *sumsA = make_noise(imageW, y1 - y0, 0.0f), *sumsB = copy_floats(sumsA, imageW * (y1 - y0));
        sisb__add_tile(tile, sumsA, 3, n0, n1, y0, y1, tileW, imageW);
        sisb__add_tile_simd(tile, sumsB, 3, n0, n1, y0, y1, tileW, imageW);
        expect(memcmp(sumsA, sumsB, (size_t)imageW * (y1 - y0) * sizeof(float)) == 0, "SIMD tile");
        free(tile);
        free(sumsA);
        free(sumsB);
    }
}

// Hulls advance next to their scalar version. The heights and times are small whole numbers, which leave nothing to round, so
// both must make the same choices and end up with the same points.
static void
check_sweep_hulls(void)
{
    enum { rows = 72, levelLimit = 96 };
    sisb__lanes lanes;
    sisb__lanes_init(&lanes);
    for (int32_t count = 1; count <= 3 * SISB__SIMD_WIDTH + 1; ++count) {
        // Room for a whole register of indices past the last hull
        size_t room = (size_t)count + SISB__SIMD_WIDTH;
        sisb__hulls hulls[2];
        float *floats[2];
        int32_t *ints[2];
        sisb__point **levels[2];
        int same = 1;
        for (int32_t v = 0; v < 2; ++v) {
            floats[v] = new_floats((int32_t)room * 7, 1);
            ints[v] = (int32_t *)calloc(room * 3, sizeof(int32_t));
            levels[v] = (sisb__point **)calloc(levelLimit, sizeof(sisb__point *));
            if (!ints[v] || !levels[v]) exit(2);
            hulls[v].h1 = floats[v];
            hulls[v].h2 = floats[v] + room;
            hulls[v].t2 = floats[v] + room * 2;
            hulls[v].h3 = floats[v] + room * 3;
            hulls[v].t3 = floats[v] + room * 4;
            hulls[v].savedH = floats[v] + room * 5;
            hulls[v].savedT = floats[v] + room * 6;
            hulls[v].top = ints[v];
            hulls[v].pushes = ints[v] + room;
            hulls[v].refills = ints[v] + room * 2;
            hulls[v].levels = levels[v];
            hulls[v].levelCount = 0;
            hulls[v].levelLimit = levelLimit;
            hulls[v].deepest = 0;
            hulls[v].stride = count;
            hulls[v].lanes = &lanes;
            same = same && sisb__hulls_reserve(&hulls[v], 1);
            sisb__hulls_clear(&hulls[v], count, -1.0f);
        }

        float *heights = new_floats(count, 1);
        uint32_t s = (uint32_t)count;
        float last = -1.0f;
        for (int32_t row = 0; row < rows && same; ++row) {
            for (int32_t i = 0; i < count; ++i) {
                s = s * 1664525u + 1013904223u;
                uint32_t noise = (s >> 16) % (row % 7 == 3 ? 40u : 6u);
                if (row >= 40 && row < 64 && i % 2 == 0) {
                    // A dome, where every point stays on the hull, so that it grows deep
                    heights[i] = (float)(600 - (row - 52) * (row - 52));
                } else if (row == 66 && i % 4 == 0) {
                    heights[i] = 2000.0f; // Higher than everything, which empties the hull
                } else {
                    heights[i] = (float)noise;
                }
            }
            float t = (float)(row < 20 ? row : 2 * row - 20); // Later rows are further apart
            same = sisb__hulls_reserve(&hulls[0], hulls[0].deepest + 1) && sisb__hulls_reserve(&hulls[1], hulls[1].deepest + 1);
            if (!same) break;
            sisb__hulls_advance(&hulls[0], heights, 0, count, t, last);
            sisb__hulls_advance_simd(&hulls[1], heights, 0, count, t, last);
            last = t;
            same = hulls[0].deepest == hulls[1].deepest && memcmp(hulls[0].top, hulls[1].top, (size_t)count * sizeof(int32_t)) == 0;
            for (int32_t j = 0; j < 5; ++j) {
                same = same && memcmp(floats[0] + room * j, floats[1] + room * j, (size_t)count * sizeof(float)) == 0;
            }
        }
        int deep = 0;
        for (int32_t i = 0; i < count && same; ++i) {
            for (int32_t n = 0; n < hulls[0].top[i]; ++n) {
                same = same && hulls[0].levels[n][i].h == hulls[1].levels[n][i].h && hulls[0].levels[n][i].t == hulls[1].levels[n][i].t;
            }
        }
        deep = hulls[0].deepest > SISB__LEVEL_BLOCK;
        expect(same && deep, "SIMD hulls");

        // The list of tracks that are higher than before
        for (int32_t i = 0; i < count; ++i) {
            s = s * 1664525u + 1013904223u;
            heights[i] = (float)((s >> 16) % 6u);
            hulls[0].savedH[i] = hulls[1].savedH[i] = (float)((s >> 8) % 6u);
        }
        int32_t foundA = sisb__records_row(&hulls[0], heights, 0, count, 0);
        int32_t foundB = sisb__records_row_simd(&hulls[1], heights, 0, count, 0);
        expect(foundA == foundB && memcmp(hulls[0].pushes, hulls[1].pushes, (size_t)foundA * sizeof(int32_t)) == 0 &&
               memcmp(hulls[0].savedH, hulls[1].savedH, (size_t)count * sizeof(float)) == 0, "SIMD records row");

        for (int32_t v = 0; v < 2; ++v) {
            sisb__hulls_free(&hulls[v]);
            free(floats[v]);
            free(ints[v]);
            free(levels[v]);
        }
        free(heights);
    }
}
#endif

static void
check_angle(void)
{
    float worst = 0.0f;
    for (int32_t i = -2000; i <= 2000; ++i) {
        float slope = sinhf((float)i * 0.005f);
        worst = sisb__max(worst, fabsf(sisb__angle_from_up(slope) - atan2f(1.0f, slope)));
    }
    expect(worst < 1e-6f, "angle polynomial");
}

static void
check_failures(void)
{
    float heights[4] = {0, 1, 0, 1};
    uint32_t in[4] = {0}, out[4];
    sisb_options good = sisb_default_options(), o;
    expect(!sisb_ssbump_from_heights_buffer(heights, out, 0, 2, NULL) && !sisb_ssbump(in, 2, -1, NULL), "bad sizes fail");
    o = good; o.directions = 0;
    expect(!sisb_ssbump_from_heights_buffer(heights, out, 2, 2, &o), "0 directions fail");
    o = good; o.samples = 0;
    expect(!sisb_ssbump_from_heights_buffer(heights, out, 2, 2, &o), "0 samples fail");
    o = good; o.maxDistance = 0;
    expect(!sisb_ssbump_from_heights_buffer(heights, out, 2, 2, &o), "0 distance fails");
    o = good; o.occlusionRadius = -1;
    expect(!sisb_ssbump_from_heights_buffer(heights, out, 2, 2, &o), "negative occlusion radius fails");
    o = good; o.occlusionDirections = -1;
    expect(!sisb_ssbump_from_heights_buffer(heights, out, 2, 2, &o), "negative occlusion directions fail");
    o = good; o.occlusionSamples = -1;
    expect(!sisb_ssbump_from_heights_buffer(heights, out, 2, 2, &o), "negative occlusion samples fail");
    o = good; o.shadowMode = (sisb_shadow_mode)2;
    expect(!sisb_ssbump_from_heights_buffer(heights, out, 2, 2, &o), "unknown shadow mode fails");
    o = good; o.search = (sisb_search_mode)2;
    expect(!sisb_ssbump_from_heights_buffer(heights, out, 2, 2, &o), "unknown search fails");
    expect(!sisb_ssbump_rows_buffer(heights, out, 2, 2, 1, 2, NULL) && !sisb_ssbump_rows_buffer(heights, out, 2, 2, -1, 1, NULL),
           "rows outside the image fail");
    expect(sisb_ssbump_rows_buffer(heights, out, 2, 2, 2, 0, NULL), "no rows is fine");

    // Extreme values must stay finite. The sanitizers catch bad float to int conversions.
    o = good;
    o.occlusionInAlpha = 1;
    o.occlusionInColors = 1;
    o.maxDistance = INT32_MAX;
    o.samples = 40;
    o.occlusionRadius = INT32_MAX;
    o.occlusionSamples = INT32_MAX;
    o.occlusionDirections = 1;
    o.occlusionStrength = 1e38f;
    static const float scales[] = {0.0f, -1.0f, 1e-30f, 1e10f, 1e38f, -1e38f, NAN, INFINITY};
    o.search = sisb_search_samples; // Only this search uses the huge numbers for the shadows as well
    for (int32_t i = 0; i < 12; ++i) {
        o.scale = scales[i % 6];
        o.shadowMode = i < 6 ? sisb_shadow_diffuse : sisb_shadow_valve;
        o.edge = i & 1 ? sisb_edge_wrap : sisb_edge_clamp;
        expect(sisb_ssbump_from_heights_buffer(heights, out, 2, 2, &o), "extreme scale");
    }
    // Both searches, also on a larger image, without the huge numbers of samples, which would take minutes there
    float *noise = make_noise(9, 7, 0.0f);
    uint32_t *noiseOut = (uint32_t *)malloc(9 * 7 * sizeof(uint32_t));
    if (!noiseOut) exit(2);
    for (int32_t i = 0; i < 64; ++i) {
        o = good;
        o.scale = scales[i % 8];
        o.edge = i / 8 % 2 ? sisb_edge_wrap : sisb_edge_clamp;
        o.shadowMode = i / 16 % 2 ? sisb_shadow_valve : sisb_shadow_diffuse;
        o.search = i / 32 ? sisb_search_samples : sisb_search_sweep;
        o.occlusionInAlpha = 1;
        o.occlusionDirections = i % 3 * 5;
        expect(sisb_ssbump_from_heights_buffer(heights, out, 2, 2, &o), "extreme scale with either search");
        expect(sisb_ssbump_from_heights_buffer(noise, noiseOut, 9, 7, &o), "extreme scale on a larger image");
    }
    float bad[4] = {NAN, INFINITY, -INFINITY, 0};
    for (int32_t i = 0; i < 8; ++i) {
        o = good;
        o.occlusionInAlpha = 1;
        o.edge = i & 1 ? sisb_edge_wrap : sisb_edge_clamp;
        o.shadowMode = i & 2 ? sisb_shadow_valve : sisb_shadow_diffuse;
        o.search = i & 4 ? sisb_search_samples : sisb_search_sweep;
        expect(sisb_ssbump_from_heights_buffer(bad, out, 2, 2, &o), "NaN and infinity");
        // One bad height in a larger image
        float kept = noise[i * 7];
        noise[i * 7] = bad[i % 3];
        expect(sisb_ssbump_from_heights_buffer(noise, noiseOut, 9, 7, &o), "NaN and infinity in a larger image");
        noise[i * 7] = kept;
    }
    free(noise);
    free(noiseOut);

    // Fail each allocation in turn
    o = good;
    o.blurRadius = 1.0f;
    allocsMade = 0;
    uint32_t *result = sisb_ssbump(in, 2, 2, &o);
    test_free(result);
    int32_t total = allocsMade;
    for (int32_t i = 0; i < total; ++i) {
        allocsUntilFailure = i;
        expect(!sisb_ssbump(in, 2, 2, &o), "failed allocation returns NULL");
    }
    allocsUntilFailure = -1;
    expect(total >= 4 && allocsLive == 0, "no leaks");

    // The sweep allocates more as its hulls grow, and every point of a dome stays on a hull. Upside down it is a bowl, which
    // goes through a copy of the heights.
    enum { size = 40 };
    float *dome = new_floats(size, size), *level = new_floats(size, size);
    uint32_t *domeOut = (uint32_t *)malloc(size * size * sizeof(uint32_t));
    if (!domeOut) exit(2);
    for (int32_t i = 0; i < size * size; ++i) {
        float dx = (float)(i % size) - 19.5f, dy = (float)(i / size) - 19.5f;
        dome[i] = 1.0f - (dx * dx + dy * dy) / 800.0f;
    }
    for (int32_t k = 0; k < 4; ++k) {
        o = good;
        o.edge = k & 1 ? sisb_edge_wrap : sisb_edge_clamp;
        o.scale = k & 2 ? -4.0f : 4.0f;
        o.occlusionInAlpha = 1;
        o.occlusionDirections = k & 2 ? 6 : 0;
        allocsMade = 0;
        expect(sisb_ssbump_from_heights_buffer(level, domeOut, size, size, &o), "level ground bakes");
        int32_t fewest = allocsMade;
        allocsMade = 0;
        expect(sisb_ssbump_from_heights_buffer(dome, domeOut, size, size, &o), "a dome bakes");
        total = allocsMade;
        for (int32_t i = 0; i < total; ++i) {
            allocsUntilFailure = i;
            expect(!sisb_ssbump_from_heights_buffer(dome, domeOut, size, size, &o), "failed allocation in the sweep returns 0");
        }
        allocsUntilFailure = -1;
        expect(k & 2 || total > fewest, "the hulls of a dome grow");
        expect(allocsLive == 0, "no leaks in the sweep");
    }
    free(dome);
    free(level);
    free(domeOut);
}

int
main(void)
{
    check_known_values();
    check_against_rays();
    check_occlusion_options();
    check_occlusion_in_colors();
    check_wrap();
    check_sizes();
    check_parts();
    check_sources_and_blur();
    check_angle();
#if SISB_USE_SIMD
    check_simd();
    check_sweep_rows();
    check_sweep_hulls();
#endif
    check_failures();

#if SISB_USE_SIMD
    printf("%s, SIMD width %d, %d bit\n", failures ? "FAILED" : "passed", SISB__SIMD_WIDTH, (int)sizeof(void *) * 8);
#else
    printf("%s, scalar, %d bit\n", failures ? "FAILED" : "passed", (int)sizeof(void *) * 8);
#endif
    return failures > 0;
}
