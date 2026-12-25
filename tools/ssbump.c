// Command line tool that bakes SSBUMPs from height map images with si_ssbump.h.
//
// Linux:   cc -O2 tools/ssbump.c -o ssbump -lm
// macOS:   cc -O2 tools/ssbump.c -o ssbump
// Windows: cl /O2 tools\ssbump.c
//
// Images are read and written with stb_image.h and stb_image_write.h (https://github.com/nothings/stb).

#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif

#define SI_SSBUMP_IMPLEMENTATION
#include "../si_ssbump.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_FAILURE_USERMSG
#include "stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"

#include <stdio.h>

static const char *helpText =
    "Bakes self-shadowing bump maps (SSBUMP) from height maps.\n"
    "\n"
    "Usage: ssbump [options] <height map>...\n"
    "\n"
    "Reads PNG, TGA, JPG, BMP, PSD, HDR and more, with 8 or 16 bits. \"wall.png\" is baked to \"wall-ssbump.tga\".\n"
    "\n"
    "  -o, --output <file>   Where to write the SSBUMP, as .tga or .png. Only for a single height map\n"
    "\n"
    "  --scale <number>      Depth. At 1, white is 8 pixels above black. Negative sinks bright areas. Default 1\n"
    "  --heights <source>    Where the image keeps its heights: luminance, red or alpha. Default luminance\n"
    "  --wrap                The texture tiles, so continue past the border from the opposite side\n"
    "  --blur <pixels>       Blur the heights first. Below 1 is off. Default 0\n"
    "  --ao                  Write ambient occlusion to the alpha channel. Without it there is no alpha channel\n"
    "  --flip-y              Swap green and blue, for textures with y pointing up\n"
    "  --shadow <0 to 1>     Strength of the shadows. 0 gives the same light as a normal map. Default 1\n"
    "  --brightness <number> Multiplies red, green and blue. At 1, a flat surface is 147. Default 1\n"
    "\n"
    "  --valve <bumpscale>   Bake like Valve's height2ssbump, with the bumpscale you would give to it. Uses its darker and\n"
    "                        wider shadows, wraps, and reads heights from alpha. Options after this one can change that\n"
    "\n"
    "  --directions <count>  Directions to search for shadows around each pixel. Default 16\n"
    "  --samples <count>     Heights to check along each direction. Default 16\n"
    "  --distance <pixels>   How far away something can cast a shadow. Default 128\n"
    "\n"
    "  -h, --help            Show this text\n"
    "  --version             Show the version\n";

static int
parse_float(const char *text, float min, float max, float *result)
{
    char *end;
    double value = strtod(text, &end);
    // Written so that NaN fails
    if (end == text || *end || !(value >= min && value <= max)) {
        return 0;
    }
    *result = (float)value;
    return 1;
}

static int
parse_count(const char *text, int32_t *result)
{
    char *end;
    long value = strtol(text, &end, 10);
    if (end == text || *end || value < 1 || value > 1000000) {
        return 0;
    }
    *result = (int32_t)value;
    return 1;
}

static int
parse_source(const char *text, sisb_height_source *result)
{
    if (!strcmp(text, "luminance")) {
        *result = sisb_height_luminance;
    } else if (!strcmp(text, "red")) {
        *result = sisb_height_red;
    } else if (!strcmp(text, "alpha")) {
        *result = sisb_height_alpha;
    } else {
        return 0;
    }
    return 1;
}

// Returns the last "." of the file name, or its end if it has none
static const char *
find_extension(const char *path)
{
    const char *end = path + strlen(path);
    for (const char *c = end; c > path; --c) {
        if (c[-1] == '/' || c[-1] == '\\') {
            break;
        }
        if (c[-1] == '.') {
            return c - 1;
        }
    }
    return end;
}

static int
has_extension(const char *path, const char *lowercase)
{
    const char *extension = find_extension(path);
    for (; *extension && *lowercase; ++extension, ++lowercase) {
        char c = *extension;
        if ((c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c) != *lowercase) {
            return 0;
        }
    }
    return *extension == *lowercase;
}

static float
pick_height(const float *rgba, sisb_height_source source)
{
    switch (source) {
        case sisb_height_red: return rgba[0];
        case sisb_height_alpha: return rgba[3];
        default: return 0.21f * rgba[0] + 0.72f * rgba[1] + 0.07f * rgba[2]; // The same weights as si_ssbump.h
    }
}

// Returns heights that you free with free(), or NULL after printing why
static float *
load_heights(const char *path, sisb_height_source source, int32_t *width, int32_t *height)
{
    int w = 0, h = 0, channels = 0;
    float *hdr = NULL;
    stbi_us *deep = NULL;
    stbi_uc *pixels = NULL;
    if (stbi_is_hdr(path)) {
        hdr = stbi_loadf(path, &w, &h, &channels, 4);
    } else if (stbi_is_16_bit(path)) {
        deep = stbi_load_16(path, &w, &h, &channels, 4);
    } else {
        pixels = stbi_load(path, &w, &h, &channels, 4);
    }

    float *heights = NULL;
    if (!hdr && !deep && !pixels) {
        fprintf(stderr, "%s: cannot read the image (%s)\n", path, stbi_failure_reason());
    } else if (source == sisb_height_alpha && channels != 2 && channels != 4) {
        fprintf(stderr, "%s: has no alpha channel to read heights from\n", path);
    } else if (!(heights = (float *)malloc((size_t)w * h * sizeof(float)))) {
        fprintf(stderr, "%s: out of memory\n", path);
    } else {
        size_t count = (size_t)w * h;
        for (size_t i = 0; i < count; ++i) {
            float rgba[4];
            for (int32_t c = 0; c < 4; ++c) {
                size_t at = i * 4 + c;
                rgba[c] = hdr ? hdr[at] : deep ? (float)deep[at] * (1.0f / 65535.0f) : (float)pixels[at] * (1.0f / 255.0f);
            }
            heights[i] = pick_height(rgba, source);
        }
        *width = w;
        *height = h;
    }
    stbi_image_free(hdr);
    stbi_image_free(deep);
    stbi_image_free(pixels);
    return heights;
}

static void
write_bytes(void *file, void *data, int size)
{
    fwrite(data, 1, (size_t)size, (FILE *)file);
}

// Returns 0 after printing why it failed. Changes "pixels".
static int
save_image(const char *path, uint32_t *pixels, int32_t w, int32_t h, int keepAlpha)
{
    int isTga = has_extension(path, ".tga");
    if (isTga && (w > 65535 || h > 65535)) {
        fprintf(stderr, "%s: too large for a TGA. Write a PNG instead\n", path);
        return 0;
    }

    int channels = keepAlpha ? 4 : 3;
    unsigned char *bytes = (unsigned char *)pixels;
    size_t count = (size_t)w * h;
    for (size_t i = 0; i < count; ++i) {
        uint32_t pixel = pixels[i];
        for (int32_t c = 0; c < channels; ++c) {
            bytes[i * channels + c] = (unsigned char)(pixel >> (c * 8));
        }
    }

    FILE *file = fopen(path, "wb");
    if (!file) {
        fprintf(stderr, "%s: cannot create the file\n", path);
        return 0;
    }
    stbi_write_tga_with_rle = 0; // Some tools only read uncompressed files
    int ok = isTga ? stbi_write_tga_to_func(write_bytes, file, w, h, channels, bytes)
                   : stbi_write_png_to_func(write_bytes, file, w, h, channels, bytes, w * channels);
    ok = !ferror(file) && ok;
    ok = !fclose(file) && ok;
    if (!ok) {
        fprintf(stderr, "%s: cannot write the file\n", path);
    }
    return ok;
}

static int
bake_file(const char *input, const char *output, const sisb_options *options)
{
    int32_t w = 0, h = 0;
    float *heights = load_heights(input, options->heightSource, &w, &h);
    if (!heights) {
        return 0;
    }

    size_t count = (size_t)w * h, same = 1;
    while (same < count && heights[same] == heights[0]) {
        ++same;
    }
    if (same == count) {
        fprintf(stderr, "%s: warning: every height is the same, so the result is flat. Try another --heights\n", input);
    }

    int ok = 0;
    uint32_t *ssbump = sisb_ssbump_from_heights(heights, w, h, options);
    if (!ssbump) {
        fprintf(stderr, "%s: out of memory\n", input);
    } else if (save_image(output, ssbump, w, h, options->occlusionInAlpha)) {
        printf("%s -> %s (%dx%d)\n", input, output, (int)w, (int)h);
        ok = 1;
    }
    free(ssbump);
    free(heights);
    return ok;
}

// Bakes "wall.png" to "wall-ssbump.tga", like Valve's height2ssbump
static int
bake_to_default_name(const char *input, const sisb_options *options)
{
    static const char suffix[] = "-ssbump.tga";
    size_t length = (size_t)(find_extension(input) - input);
    char *output = (char *)malloc(length + sizeof(suffix));
    if (!output) {
        fprintf(stderr, "%s: out of memory\n", input);
        return 0;
    }
    memcpy(output, input, length);
    memcpy(output + length, suffix, sizeof(suffix));
    int ok = bake_file(input, output, options);
    free(output);
    return ok;
}

int
main(int argc, char **argv)
{
    sisb_options options = sisb_default_options();
    const char *output = NULL;
    int inputCount = 0; // Inputs are moved to the front of argv

    for (int i = 1; i < argc; ++i) {
        const char *name = argv[i];
        if (name[0] != '-') {
            argv[inputCount++] = argv[i];
            continue;
        }

        // Options without a value
        if (!strcmp(name, "-h") || !strcmp(name, "--help")) {
            fputs(helpText, stdout);
            return 0;
        } else if (!strcmp(name, "--version")) {
            printf("ssbump %d.%d\n", SISB_VERSION_MAJOR, SISB_VERSION_MINOR);
            return 0;
        } else if (!strcmp(name, "--wrap")) {
            options.edge = sisb_edge_wrap;
            continue;
        } else if (!strcmp(name, "--ao")) {
            options.occlusionInAlpha = 1;
            continue;
        } else if (!strcmp(name, "--flip-y")) {
            options.flipY = 1;
            continue;
        }

        const char *value = i + 1 < argc ? argv[i + 1] : NULL;
        int ok = 0;
        if (!strcmp(name, "-o") || !strcmp(name, "--output")) {
            output = value;
            ok = value && (has_extension(value, ".tga") || has_extension(value, ".png"));
        } else if (!strcmp(name, "--scale")) {
            ok = value && parse_float(value, -1e6f, 1e6f, &options.scale);
        } else if (!strcmp(name, "--valve")) {
            ok = value && parse_float(value, -8e6f, 8e6f, &options.scale);
            options.scale /= 8.0f;
            options.shadowMode = sisb_shadow_valve;
            options.edge = sisb_edge_wrap;
            options.heightSource = sisb_height_alpha;
        } else if (!strcmp(name, "--heights")) {
            ok = value && parse_source(value, &options.heightSource);
        } else if (!strcmp(name, "--blur")) {
            ok = value && parse_float(value, 0.0f, 1e6f, &options.blurRadius);
        } else if (!strcmp(name, "--shadow")) {
            ok = value && parse_float(value, 0.0f, 1.0f, &options.shadow);
        } else if (!strcmp(name, "--brightness")) {
            ok = value && parse_float(value, 0.0f, 1e6f, &options.brightness);
        } else if (!strcmp(name, "--directions")) {
            ok = value && parse_count(value, &options.directions);
        } else if (!strcmp(name, "--samples")) {
            ok = value && parse_count(value, &options.samples);
        } else if (!strcmp(name, "--distance")) {
            ok = value && parse_count(value, &options.maxDistance);
        } else {
            fprintf(stderr, "Unknown option %s. Try ssbump --help\n", name);
            return 1;
        }
        if (!value) {
            fprintf(stderr, "%s needs a value. Try ssbump --help\n", name);
            return 1;
        }
        if (!ok) {
            fprintf(stderr, "%s cannot be \"%s\". Try ssbump --help\n", name, value);
            return 1;
        }
        ++i;
    }

    if (inputCount == 0) {
        fputs(helpText, stderr);
        return 1;
    }
    if (output && inputCount > 1) {
        fprintf(stderr, "--output only works with a single height map\n");
        return 1;
    }
    if (output && !strcmp(output, argv[0])) {
        fprintf(stderr, "--output would replace the height map\n");
        return 1;
    }

    int failed = 0;
    for (int i = 0; i < inputCount; ++i) {
        failed |= output ? !bake_file(argv[i], output, &options) : !bake_to_default_name(argv[i], &options);
    }
    return failed;
}
