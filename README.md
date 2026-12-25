# si_ssbump

A single header library that bakes self-shadowing bump maps (SSBUMP) from height maps, on the CPU.

An SSBUMP does the job of a normal map, but nearby heights also cast soft shadows on each other. The shadows are baked in, so they cost nothing extra to render.

Here is a CLI tool using this library to bake SSBUMP maps [ssbump_cli](https://github.com/Sir-Irk/ssbump_cli).

[Valve's white paper by Chris Green](https://cdn.akamai.steamstatic.com/apps/valve/2007/SIGGRAPH2007_EfficientSelfShadowedRadiosityNormalMapping.pdf)

Features:
 - Heights from an 8 bit image, or float heights for 16 bit and float height maps
 - Ambient occlusion in the alpha channel, with its own strength, radius and quality
 - Wrap-around edges for textures that tile
 - No random rays, so no noise
 - A mode that matches the shadows of Valve's `height2ssbump`
 - SSE2 and AVX2 code paths, with a scalar fallback for other CPUs
 - Can bake rows separately, to split the work over your own threads

The output has the same channel order and brightness as Valve's `height2ssbump`. See [Matching Valve's height2ssbump](#matching-valves-height2ssbump).

### Basic Usage:

```C
#define SI_SSBUMP_IMPLEMENTATION
#include "si_ssbump.h"

int main()
{
    uint32_t *image = //...load pixels from a height map;

    sisb_options options = sisb_default_options();
    options.scale = 2.0f;
    options.edge = sisb_edge_wrap; // The texture tiles
    options.occlusionInAlpha = 1;
    uint32_t *ssbump = sisb_ssbump(image, imageWidth, imageHeight, &options);

    //... write the SSBUMP to a file

    free(ssbump);
    return 0;
}
```

Functions ending in `_buffer` write to a buffer that you pass in. Functions that return a buffer allocate it, and you free it. [API.md](API.md) lists all of the functions and options.

### What the channels mean

| Channel | Light from |
| --- | --- |
| Red | the right |
| Green | the bottom left |
| Blue | the top left |
| Alpha | 255, or ambient occlusion |

A flat surface with nothing around it is 147 in red, green and blue. If your shader adds up three lightmaps directly, set `brightness` to 0.57735 so that flat surfaces keep their brightness.

### Lighting with an SSBUMP

![The same rocks lit like a normal map and with an SSBUMP](examples/lighting.jpg)

A flashlight shines across the rocks from the bottom right. Left: lit like a normal map. Right: lit with the SSBUMP and its ambient occlusion, so the rocks cast shadows on the ground.

This is the SSBUMP on the right side, baked by the example. The picture leaves out the ambient occlusion, which is in the alpha channel.

<img src="examples/ssbump.png" width="512" alt="The SSBUMP of the rocks">

For a lamp or the sun, with the light direction in tangent space:

```GLSL
const mat3 BASIS = mat3(0.81649658, 0.0, 0.57735027, -0.40824829, 0.70710678, 0.57735027, -0.40824829, -0.70710678, 0.57735027);

float diffuse = max(dot(texture(ssbumpMap, uv).rgb, lightDirection * BASIS), 0.0);
```

Without shadows this is the same as `dot(normal, lightDirection)`. Do not turn the SSBUMP into a normal and normalize it, because that throws the shadows away.

The shadows are soft and approximate, because only three directions are stored. Low areas also get darker when the light comes straight at them, where a real shadow would not reach.

`examples/example.c` bakes a wall of rocks and lights it with OpenGL, with a flashlight and with baked lightmaps. It only needs [GLFW](https://www.glfw.org). [examples/ssbump.frag](examples/ssbump.frag) has all of the lighting, with comments.

### Ambient occlusion

Set `occlusionInAlpha` to write ambient occlusion to alpha. By default it searches the same area as the shadows. These options change it without changing the shadows in red, green and blue:

```C
options.occlusionInAlpha = 1;
options.occlusionStrength = 1.5f;  // 0 is none, 1 is the real amount, and above 1 is darker
options.occlusionRadius = 32;      // Fades out over this many pixels
options.occlusionDirections = 32;  // Directions to search around each pixel
options.occlusionSamples = 24;     // Heights to check along each direction
```

This library does not cast rays, so there is no ray count. `occlusionDirections` and `occlusionSamples` take its place, and higher values are more accurate but slower.

The shadows have their own versions of these options: `shadow`, `maxDistance`, `directions` and `samples`.

### Matching Valve's height2ssbump

By default, light from low angles counts less, like on a real matte surface. Valve's tool counts light from every angle the same, which gives darker and wider shadows. This gets close to its output:

```C
options.shadowMode = sisb_shadow_valve;
options.scale = bumpscale / 8.0f;         // The bumpscale you would give to height2ssbump
options.edge = sisb_edge_wrap;            // Valve's tool always wraps
options.heightSource = sisb_height_alpha; // Valve's tool reads heights from alpha
```

This was compared with the version of the tool from Portal 2. Some differences remain. Valve's output is shifted half a pixel up and to the left, has some noise because it casts a limited number of rays, and keeps the heights in alpha. This library lines up with the height map, and its alpha is 255 or ambient occlusion. Valve's smoothing filter (`-f`) is not included either.

### Quality and speed

`directions`, `samples` and `maxDistance` trade speed for accuracy. The defaults suit most textures. Tall vertical walls need more, for example 32 samples and a distance of 256.

Compile with optimizations. SSE2 is used by default on x86. AVX2 (`-mavx2`, or `/arch:AVX2` with MSVC) can be a little faster.

### License

MIT. See [LICENSE](LICENSE).
