# si_ssbump API

## Functions

```C
sisb_options sisb_default_options(void);

// Bake an 8 bit image. Pixels are 32 bit with red in the lowest byte.
uint32_t *sisb_ssbump(const uint32_t *in, int32_t w, int32_t h, const sisb_options *options);
int sisb_ssbump_buffer(const uint32_t *in, uint32_t *out, int32_t w, int32_t h, const sisb_options *options);

// Bake float heights, normally 0 to 1. Use these for 16 bit or float height maps.
uint32_t *sisb_ssbump_from_heights(const float *heights, int32_t w, int32_t h, const sisb_options *options);
int sisb_ssbump_from_heights_buffer(const float *heights, uint32_t *out, int32_t w, int32_t h, const sisb_options *options);

// Bake only some rows, to split the work over your own threads. Ignores blurRadius, so blur the heights first.
int sisb_ssbump_rows_buffer(const float *heights, uint32_t *out, int32_t w, int32_t h, int32_t firstRow, int32_t rowCount,
                            const sisb_options *options);

// Convert an 8 bit image to float heights, and blur heights in place. "temp" is w * h floats, or NULL.
int sisb_height_map_buffer(const uint32_t *in, float *heights, int32_t w, int32_t h, sisb_height_source source);
int sisb_blur_height_map(float *heights, float *temp, int32_t w, int32_t h, float radius, sisb_edge_mode edge);
```

Functions ending in `_buffer` write to a buffer that you pass in. Functions that return a buffer allocate it, and you free it. They return `NULL` on failure, and functions that return an `int` return 0. `options` can always be `NULL` for the defaults.

## Options

Always start from `sisb_default_options()` and change what you need. A zeroed struct is not valid.

| Option | Default | What it does |
| --- | --- | --- |
| `scale` | `1` | Depth. At 1, white is 8 pixels above black. Negative sinks bright areas |
| `blurRadius` | `0` | Blurs the heights before baking. Below 1 is off |
| `shadow` | `1` | Strength of the shadows, from 0 to 1. 0 gives the same light as a normal map |
| `brightness` | `1` | Multiplies red, green and blue. At 1, a flat surface is 147 in each. At 0.57735 they add up to 1, for shaders that add up three lightmaps directly |
| `directions` | `16` | Directions to search for shadows around each pixel. At least 1 |
| `samples` | `16` | Heights to check along each direction. At least 1. Only for a [search with samples](#searching-for-shadows) |
| `maxDistance` | `128` | How far away something can cast a shadow, in pixels. At least 1. Only for a search with samples |
| `heightSource` | `sisb_height_luminance` | Where an 8 bit image keeps its heights. `sisb_height_red` and `sisb_height_alpha` read one channel. Not used with float heights |
| `edge` | `sisb_edge_clamp` | What lies past the border. Use `sisb_edge_wrap` for textures that tile |
| `occlusionInAlpha` | `0` | Set to 1 to write ambient occlusion to alpha, which is 255 otherwise |
| `flipY` | `0` | Set to 1 to swap green and blue, for textures with y pointing up |
| `shadowMode` | `sisb_shadow_diffuse` | How light from low angles counts. `sisb_shadow_diffuse` counts it less, like a real matte surface. `sisb_shadow_valve` counts every angle the same, like Valve's `height2ssbump`, which gives darker and wider shadows. Does not change ambient occlusion |
| `occlusionStrength` | `1` | Strength of the ambient occlusion. 0 is none, and above 1 makes it darker. It is a power, so 2 squares the occlusion and open areas stay white |
| `occlusionRadius` | `0` | Occlusion gets weaker with distance and is gone this many pixels away. 0 is without the fade |
| `occlusionDirections` | `0` | Directions to search for ambient occlusion around each pixel. 0 uses `directions` |
| `occlusionSamples` | `0` | Heights to check along each of those directions. 0 uses `samples`. Only for a search with samples |
| `occlusionInColors` | `0` | Set to 1 to multiply red, green and blue by the ambient occlusion, for shaders that do not read it from alpha |
| `occlusionMap` | `NULL` | Your own ambient occlusion, as `w * h` floats from 0 for none of the light to 1 for all of it. `NULL` finds it from the heights |
| `search` | `sisb_search_sweep` | How shadows and ambient occlusion find what blocks the light. `sisb_search_sweep` has no distance limit. `sisb_search_samples` is the search of versions before 2.0. See [Searching for shadows](#searching-for-shadows) |

The `occlusion` options do nothing unless `occlusionInAlpha` or `occlusionInColors` is set. Red, green and blue only change with `occlusionInColors`.

Setting `occlusionRadius` or `occlusionDirections` makes baking slower, because ambient occlusion then needs a search of its own. So does `occlusionSamples` in a search with samples. The radius costs the most. With an `occlusionMap` there is no search, so these three do nothing. `occlusionStrength` still works.

The shadows in red, green and blue already block some of the same light as ambient occlusion, so `occlusionInColors` darkens low areas twice. If that is too dark, lower `shadow` or `occlusionStrength`. With `shadow` at 0, the colors are the light of a normal map times the ambient occlusion, and nothing counts twice. With both `occlusionInColors` and `occlusionInAlpha`, do not multiply by alpha in your shader as well.

`sisb_height_map_buffer` also converts an 8 bit ambient occlusion map to floats. Use `sisb_height_red`, which works for grey images and for packed textures with ambient occlusion in red.

## Searching for shadows

`sisb_search_sweep` is the default since 2.0. It goes over the image once for each direction and keeps the heights that can still block light further on. Every pixel gets its exact horizon that way, however far away the thing is that casts the shadow. `directions` is its only quality option. It does not use `samples`, `maxDistance` and `occlusionSamples`.

`sisb_search_samples` is the search of versions before 2.0, and bakes the same pixels as 1.3.1. It checks `samples` heights along each direction, up to `maxDistance` away. Shadows from further away are missing, which makes deep maps and the ground below tall walls too bright. Use it to keep the look of textures that you baked before, or when memory is short.

- **Always with samples:** the shadows of `sisb_shadow_valve`, and ambient occlusion with an `occlusionRadius` above 0. They are the same as in 1.3.1, whatever `search` says.
- **Different output:** next to 1.3.1, the sweep makes deep areas darker. Slopes get a little darker too, because ground far away now blocks light from below the horizontal. A slope of 45 degrees that faces away from the red light goes from 178 to 163 in green and blue.
- **Memory:** while it bakes, the sweep allocates up to 24 bytes for each pixel: 12 for the light, 4 for a turned copy of the heights, 4 for ambient occlusion and 4 for a negative `scale`. With the default options that is 16 bytes, or about 270 MB for 4096x4096. A search with samples only allocates a few rows.
- **Threads:** `sisb_ssbump_rows_buffer` bakes the same pixels as a whole bake with both searches. With the sweep, every call also has to follow the heights around its rows and makes its own copy of them, so 4 threads are only 2 to 2.5 times as fast as one. With samples, the time splits evenly.
- **Tiling:** with `sisb_edge_wrap` the result tiles without a seam. If you shift a tiling height map and bake it again, the sweep does not give exactly the shifted pixels. They differ by up to 2 out of 255 on smooth maps, and by more where single pixels stick out. A search with samples gives the same pixels.
- **Size:** the sweep fails for images with more than 16,777,216 pixels on a side.
- **Rounding:** where a pixel sees two tops at exactly the same slope, the last digit of a height decides which of them its light is measured from, and the two answers can be several levels apart. So a build that fuses multiplies and adds (`-mfma`, or ARM) differs from one that does not by more than 2 out of 255 at a few pixels, fewer than 1 in 10,000 in our tests. A search with samples differs by 1 at most.

## Baking on the GPU

These are in `si_ssbump_gpu.h`, which includes `si_ssbump.h` and needs it in the same folder. It takes the same options and has both searches. Its results are normally within 1 or 2 out of 255 of the CPU version.

```C
// "loader" returns the address of an OpenGL function, like glfwGetProcAddress or SDL_GL_GetProcAddress.
// Returns NULL on failure and sets "error" to the reason. "error" can be NULL.
sisb_gpu *sisb_gpu_create(sisb_gpu_loader loader, const char **error);
void sisb_gpu_destroy(sisb_gpu *gpu);

// Why the last call failed, or an empty string.
const char *sisb_gpu_error(const sisb_gpu *gpu);

// The same as the functions without "gpu" in the name.
uint32_t *sisb_gpu_ssbump(sisb_gpu *gpu, const uint32_t *in, int32_t w, int32_t h, const sisb_options *options);
int sisb_gpu_ssbump_buffer(sisb_gpu *gpu, const uint32_t *in, uint32_t *out, int32_t w, int32_t h, const sisb_options *options);
uint32_t *sisb_gpu_ssbump_from_heights(sisb_gpu *gpu, const float *heights, int32_t w, int32_t h, const sisb_options *options);
int sisb_gpu_ssbump_from_heights_buffer(sisb_gpu *gpu, const float *heights, uint32_t *out, int32_t w, int32_t h,
                                        const sisb_options *options);

// Copy the heights to the GPU once, and bake them into your own texture as often as you like.
int sisb_gpu_set_image(sisb_gpu *gpu, const uint32_t *in, int32_t w, int32_t h, sisb_height_source source);
int sisb_gpu_set_heights(sisb_gpu *gpu, const float *heights, int32_t w, int32_t h);
int sisb_gpu_ssbump_texture(sisb_gpu *gpu, uint32_t texture, const sisb_options *options);

// For heights that are already in a texture. The second one is sisb_blur_height_map with textures.
int sisb_gpu_set_heights_texture(sisb_gpu *gpu, uint32_t texture);
int sisb_gpu_blur_height_map_texture(sisb_gpu *gpu, uint32_t in, uint32_t out, float radius, sisb_edge_mode edge);
```

- **Context:** the one that you created `gpu` with has to be current for every call. The functions put back the OpenGL state that they change, and clear errors that you have not read with `glGetError` yet.
- **Failure:** nothing falls back to the CPU on its own. Call the CPU version yourself if you want that.
- **Your texture:** `GL_RGBA8`, 2D and the same size as the heights. Only the first level is written, so update the mipmaps after each bake.
- **Kept heights:** the four functions that bake to memory replace the heights from `sisb_gpu_set_image`, `sisb_gpu_set_heights` and `sisb_gpu_set_heights_texture`.
- **Height textures:** the red channel of the first level of a 2D texture, in any format that a shader reads as floats, like `GL_R32F`, `GL_R16` or `GL_RGBA8`. `sisb_gpu_set_heights_texture` copies it, so you can change or delete the texture afterwards. The blur writes to `out`, which must be `GL_R32F` and the same size as `in`, and can be the same texture. It leaves the kept heights alone, so you can blur and add up several layers of heights in your own textures and then bake the sum.
- **Size:** up to the largest texture of the GPU, normally 16384x16384. `sisb_gpu` keeps its textures for the next bake until you destroy it.
- **The sweep:** what it keeps for one direction has to fit in one texture, so with 16384 as the largest it bakes up to about 16300x16300, or 11500x11500 with `sisb_edge_wrap`. Larger images fail, and still bake with `sisb_search_samples`. On the GPU it keeps 16 bytes for each pixel, and 8 more for each pixel and each direction that it works on at once, or 16 with `sisb_edge_wrap`. It works on as many directions as fit in about 290 MB, and at least on one. For 2048x2048 that is about 380 MB in all, and for 4096x4096 about 580 MB. The more directions go together, the sooner it is done: 8 of a 2048x2048 image fit, and 2 of a 4096x4096 image. With `sisb_edge_wrap` it is half as many, so a 4096x4096 bake takes about twice as long as with `sisb_edge_clamp`.
- **Same pixels as the CPU:** a sweep comes out the same as long as both versions work with the same numbers. For the [reason above](#searching-for-shadows), a few pixels can differ by more than 2 out of 255 after a blur on the GPU, with heights from an 8 bit texture, and next to a CPU version that the compiler fused multiplies and adds for.
- **Heights:** NaN and infinity give undefined pixels, and so can slopes in the thousands. The CPU version is not accurate for those either.
- **Windows:** `wglGetProcAddress` is not enough as a loader, because it leaves out the functions of OpenGL 1.1. Get those from `opengl32.dll` with `GetProcAddress`.

## Defines

Set these before including `si_ssbump.h` or `si_ssbump_gpu.h`.

| Define | What it does |
| --- | --- |
| `SI_SSBUMP_IMPLEMENTATION` | Emits the code. Define it in one file only |
| `SI_SSBUMP_GPU_IMPLEMENTATION` | Emits the code of `si_ssbump_gpu.h`, and of `si_ssbump.h` with it. Define it in one file only |
| `SI_SSBUMP_STATIC` | Makes every function `static` |
| `SISB_USE_SIMD 0` | Only uses scalar code |
| `SISB_MALLOC(size)` and `SISB_FREE(ptr)` | Replace `malloc` and `free`. Define both |
