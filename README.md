# si_ssbump

A single header library for C and C++ that bakes self-shadowing bump maps (SSBUMP) from height maps, on the CPU. A second header does the same [on the GPU](#baking-on-the-gpu).

![The same rocks lit like a normal map and with an SSBUMP](examples/lighting.jpg)

A flashlight shines across the rocks from the bottom right. Left: lit like a normal map. Right: lit with an SSBUMP and its ambient occlusion, so the rocks cast shadows on the ground.

An SSBUMP does the job of a normal map, but nearby heights also cast soft shadows on each other. The shadows are baked into the texture, so they cost nothing extra to render. The Source engine supports them, and your own shader needs [one line](#lighting-with-an-ssbump).

Here is a CLI tool using this library to bake SSBUMP maps [ssbump_cli](https://github.com/Sir-Irk/ssbump_cli). You do not need to write any code to use it, and there is a [Windows download](https://github.com/Sir-Irk/ssbump_cli/releases/latest).

The technique comes from [Valve's white paper by Chris Green](https://cdn.akamai.steamstatic.com/apps/valve/2007/SIGGRAPH2007_EfficientSelfShadowedRadiosityNormalMapping.pdf).

Features:
 - Heights from an 8 bit height map or color texture, or float heights for 16 bit and float height maps
 - Ambient occlusion in the alpha channel or baked into the colors, with its own strength, radius and quality
 - Can bake in an ambient occlusion map that you already have
 - Wrap-around edges for textures that tile
 - Shadows have no distance limit, so deep maps and tall walls come out right
 - No random rays, so no noise
 - A mode that matches the shadows of Valve's `height2ssbump`
 - SSE2 and AVX2 code paths, with a scalar fallback for other CPUs
 - No dependencies besides the C standard library
 - Can bake rows separately, to split the work over your own threads
 - An optional GPU version in its own header, fast enough to change options live

The output has the same channel order and brightness as Valve's `height2ssbump`. See [Matching Valve's height2ssbump](#matching-valves-height2ssbump).

### Basic usage

Copy `si_ssbump.h` into your project. This is a whole program that uses [stb_image](https://github.com/nothings/stb) to read and write the files:

```C
#define SI_SSBUMP_IMPLEMENTATION
#include "si_ssbump.h"

// https://github.com/nothings/stb
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

int main(void)
{
    int w, h;
    uint32_t *image = (uint32_t *)stbi_load("height.png", &w, &h, NULL, 4); // Always 4 channels
    if (!image) return 1;

    sisb_options options = sisb_default_options();
    options.scale = 2.0f;          // White is 16 pixels above black
    options.edge = sisb_edge_wrap; // Only for textures that tile
    options.occlusionInAlpha = 1;  // Ambient occlusion in alpha
    uint32_t *ssbump = sisb_ssbump(image, w, h, &options);
    if (!ssbump) return 1;

    stbi_write_png("ssbump.png", w, h, 4, ssbump, w * 4);

    free(ssbump);
    stbi_image_free(image);
    return 0;
}
```

On Linux, build it with `cc -O2 bake.c -o bake -lm`. Define `SI_SSBUMP_IMPLEMENTATION` in one file only, and include the header normally everywhere else.

To try it without stb_image or a height map, build [examples/bake_cpu.c](examples/bake_cpu.c). It makes its own heights.

`scale` is the depth, and the option you will change the most. At 1, white is 8 pixels above black.

Functions ending in `_buffer` write to a buffer that you pass in. Functions that return a buffer allocate it, and you free it. [API.md](API.md) lists all of the functions and options.

### Height maps and color textures

A height map is a grey image where white is high and black is low. It gives the best results. For 16 bit or float height maps, use `sisb_ssbump_from_heights`, because 8 bits can leave visible steps on smooth slopes.

Without a height map, you can pass in a color texture. Its brightness becomes the height, and a little blur keeps the grain from turning into bumps:

```C
options.blurRadius = 2.0f;
```

Brightness is not really height, so check the result. Dark paint and shadows in a photo become dents, and bright spots become bumps. It works best when the low parts are also the dark parts, like the gaps between bricks.

Do not pass in a normal map. Its colors are directions and not heights.

### Using it in the Source engine

Bake the texture with [ssbump_cli](https://github.com/Sir-Irk/ssbump_cli) or your own code, convert it to a VTF, and set `$ssbump` in the material:

```
LightmappedGeneric
{
    "$basetexture" "mymod/wall"
    "$bumpmap"     "mymod/wall-ssbump"
    "$ssbump"      "1"
}
```

In the Source SDK 2013, `$ssbump` works in `LightmappedGeneric` and `WorldVertexTransition`, which are for brushes and displacements. The model shader, `VertexLitGeneric`, does not have it.

Its shaders add up the three lightmaps directly, which makes flat surfaces brighter than with a normal map. If that is a problem, set `brightness` to 0.57735. They also do not use ambient occlusion from alpha, but you can [bake it into the colors](#ambient-occlusion).

### What the channels mean

| Channel | Light from |
| --- | --- |
| Red | the right |
| Green | the bottom left |
| Blue | the top left |
| Alpha | 255, or ambient occlusion |

A flat surface with nothing around it is 147 in red, green and blue. If your shader adds up three lightmaps directly, set `brightness` to 0.57735 so that flat surfaces keep their brightness.

### Lighting with an SSBUMP

This is the SSBUMP of the rocks at the top of the page. The picture leaves out the ambient occlusion, which is in the alpha channel.

<img src="examples/ssbump.png" width="512" alt="The SSBUMP of the rocks">

Load the texture as plain RGBA and not as sRGB, because it holds amounts of light and not colors. Normal mipmaps work.

For a lamp or the sun, with the light direction in tangent space:

```GLSL
const mat3 BASIS = mat3(0.81649658, 0.0, 0.57735027, -0.40824829, 0.70710678, 0.57735027, -0.40824829, -0.70710678, 0.57735027);

float diffuse = max(dot(texture(ssbumpMap, uv).rgb, lightDirection * BASIS), 0.0);
```

Without shadows this is the same as `dot(normal, lightDirection)`. Do not turn the SSBUMP into a normal and normalize it, because that throws the shadows away.

The shadows are soft and approximate, because only three directions are stored. Low areas also get darker when the light comes straight at them, where a real shadow would not reach.

`examples/example.c` bakes a wall of rocks and lights it with OpenGL, with a flashlight and with baked lightmaps. It only needs [GLFW](https://www.glfw.org). [examples/ssbump.frag](examples/ssbump.frag) has all of the lighting, with comments.

### Ambient occlusion

Set `occlusionInAlpha` to write ambient occlusion to alpha. By default it has no distance limit, like the shadows. `occlusionStrength` and `occlusionRadius` change how dark it is and how far it reaches, without changing the shadows in red, green and blue:

```C
options.occlusionInAlpha = 1;
options.occlusionStrength = 1.5f; // 0 is none, 1 is the real amount, and above 1 is darker
options.occlusionRadius = 32;     // Fades out over this many pixels
```

For shaders that ignore alpha, like those of the Source engine, `occlusionInColors` multiplies red, green and blue by the ambient occlusion instead. You can also bake in a map that you already have:

```C
float *occlusion = malloc(w * h * sizeof(float));
sisb_height_map_buffer(aoImage, occlusion, w, h, sisb_height_red); // The same size as the height map
options.occlusionInColors = 1;
options.occlusionMap = occlusion; // Leave this out to use the ambient occlusion of the heights
```

The shadows already block some of the same light, so this darkens low areas twice. If that is too dark, lower `shadow` or `occlusionStrength`.

This library does not cast rays, so there is no ray count. `occlusionDirections` takes its place, and with a radius `occlusionSamples` too. [API.md](API.md#options) explains them.

### Matching Valve's height2ssbump

By default, light from low angles counts less, like on a real matte surface. Valve's tool counts light from every angle the same, which gives darker and wider shadows. This gets close to its output:

```C
options.shadowMode = sisb_shadow_valve;
options.scale = bumpscale / 8.0f;         // The bumpscale you would give to height2ssbump
options.edge = sisb_edge_wrap;            // Valve's tool always wraps
options.heightSource = sisb_height_alpha; // Valve's tool reads heights from alpha
```

This mode still finds its shadows with `samples` and `maxDistance`, like every bake before version 2.0.

This was compared with the version of the tool from Portal 2. Some differences remain. Valve's output is shifted half a pixel up and to the left, has some noise because it casts a limited number of rays, and keeps the heights in alpha. This library lines up with the height map, and its alpha is 255 or ambient occlusion. Valve's smoothing filter (`-f`) is not included either.

### Baking on the GPU

`si_ssbump_gpu.h` bakes with OpenGL 4.3 compute shaders. It takes the same options, but it does not have the [new search](#quality-and-speed) of version 2.0 yet and always searches with samples. Its results are normally within 1 or 2 out of 255 of the CPU version with `options.search = sisb_search_samples`. You only need it if you want it: `si_ssbump.h` has no OpenGL in it.

Copy **BOTH** headers into your project, and include this one:

```C
#define SI_SSBUMP_GPU_IMPLEMENTATION // In one file only. Also turns on the implementation of si_ssbump.h
#include "si_ssbump_gpu.h" //you don't need to #include si_ssbump.h

// With an OpenGL 4.3 context current. This is for GLFW, and other libraries have a function like it
const char *error;
sisb_gpu *gpu = sisb_gpu_create((sisb_gpu_loader)glfwGetProcAddress, &error);
if (!gpu) printf("%s\n", error);

// Bake to memory, like sisb_ssbump
uint32_t *ssbump = sisb_gpu_ssbump(gpu, image, w, h, &options);

// Or bake into your own GL_RGBA8 texture. Call the second line again whenever the options change
sisb_gpu_set_image(gpu, image, w, h, sisb_height_luminance);
sisb_gpu_ssbump_texture(gpu, texture, &options);
```

[examples/bake_gpu.c](examples/bake_gpu.c) is a whole program that bakes to memory, using GLFW.

There is nothing extra to link. If the linker says that functions like `sisb_ssbump` are defined more than once, remove `SI_SSBUMP_IMPLEMENTATION` from your other file.

It is far faster than the CPU version, as [the table below](#quality-and-speed) shows. macOS stops at OpenGL 4.1, so use the CPU version there. [API.md](API.md#baking-on-the-gpu) has the details.

### Quality and speed

Shadows are found by following each direction across the whole image. That is exact along a direction, however far away the thing is that casts the shadow, so `directions` is the only option left that trades speed for accuracy. The default of 16 suits most textures. Around tall, thin things on flat ground the directions can show as faint rays, and 24 or 32 directions smooth those out for about 1.4 or 1.7 times the time.

Versions before 2.0 checked `samples` heights along each direction, up to `maxDistance` pixels away, and missed the shadows of everything further away. `options.search = sisb_search_samples` still does that. It bakes the same pixels as 1.3.1 and needs much less memory. [API.md](API.md#searching-for-shadows) compares the two.

Compile with optimizations. SSE2 is used by default on x86, and AVX2 (`-mavx2`, or `/arch:AVX2` with MSVC) is faster. These are times for a 2048x2048 height map:

| Options | CPU, SSE2 | CPU, AVX2 | GPU |
| --- | --- | --- | --- |
| Defaults | 0.47 s | 0.33 s | 5 ms |
| `occlusionInAlpha` | 0.72 s | 0.47 s | 5 ms |
| and `occlusionRadius` 32 | 2.79 s | 1.55 s | 11 ms |
| and 8 occlusion directions and samples | 1.12 s | 0.68 s | 6 ms |
| Defaults with `sisb_search_samples` | 0.87 s | 0.49 s | 5 ms |

The CPU is one core of a Ryzen 5 5600X, and the GPU is a Radeon RX 6800 XT that bakes into a texture. Getting the result back into memory adds about 4 ms. The GPU always searches with samples. On the CPU, the default search takes a third to a half longer for a height map with grain on every pixel.

### License

MIT. See [LICENSE](LICENSE).
