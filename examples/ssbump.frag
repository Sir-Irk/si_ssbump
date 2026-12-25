#version 330 core

// How to light a surface with an SSBUMP.
//
// Directions here are in tangent space: x is where u grows, y is where v grows and z points out of the surface.
// This example draws a flat wall that faces the camera, so tangent space is the same everywhere. On a mesh, turn the light and
// view directions into tangent space first, like you would for a normal map.
//
// The texture is uploaded with its top row first, so v grows down the image. If your loader flips images vertically, bake with
// flipY = 1.

in vec2 screen;
out vec4 fragColor;

uniform sampler2D colorMap;
uniform sampler2D ssbumpMap;
uniform sampler2D plainMap; // Baked with shadow = 0, which holds the same light as a normal map

uniform vec3 flashlight; // Position
uniform bool useLightmaps;
uniform bool showColor;
uniform float aspect;

// The directions of the light that the red, green and blue channels stand for
const mat3 BASIS = mat3(0.81649658, 0.0, 0.57735027,          // Red
                        -0.40824829, 0.70710678, 0.57735027,  // Green
                        -0.40824829, -0.70710678, 0.57735027); // Blue

// Light from a lamp or the sun.
//
// Find how much the light comes from each of the three directions, and weight the channels by that. Without shadows this is
// exactly dot(normal, light). Two things are easy to get wrong:
//     - Clamp only the final sum. Clamping each direction makes low lights far too bright.
//     - Do not turn the SSBUMP into a normal and normalize it. The shadows are in its length, so that throws them away.
float dynamic_light(vec3 ssbump, vec3 lightDirection)
{
    vec3 weights = lightDirection * BASIS; // The dot product with each direction
    return max(dot(ssbump, weights), 0.0);
}

// Baked light, which is what SSBUMP was made for. The game stores three lightmaps, one for each direction, and each channel
// says how much of its lightmap reaches the pixel. There is no light direction and no normal, so this is very cheap.
// The channels of a flat surface add up to 1.73, so this scales by 0.577 to keep flat surfaces as bright as their lightmaps.
vec3 lightmap_light(vec3 ssbump, vec3 lightmap0, vec3 lightmap1, vec3 lightmap2)
{
    return (ssbump.r * lightmap0 + ssbump.g * lightmap1 + ssbump.b * lightmap2) * 0.57735027;
}

// For highlights you do need a normal. The length of the sum says how open the pixel is, so use it to dim the highlight.
float highlight(vec3 ssbump, vec3 lightDirection, vec3 viewDirection)
{
    vec3 sum = BASIS * ssbump;
    float open = min(length(sum), 1.0);
    vec3 normal = sum / max(length(sum), 0.0001);
    vec3 halfway = normalize(lightDirection + viewDirection);
    return pow(max(dot(normal, halfway), 0.0), 40.0) * open;
}

void main()
{
    // Both halves show the same piece of wall with the same light. The left one is lit like a normal map.
    bool left = screen.x < 0.0;
    vec2 position = vec2(screen.x + (left ? 0.5 : -0.5) * aspect, screen.y);

    vec2 uv = position * 0.5;
    vec4 baked = left ? texture(plainMap, uv) : texture(ssbumpMap, uv);
    vec3 ssbump = baked.rgb;      // Use it as it is. It is not packed like a normal map and must not be loaded as sRGB
    float occlusion = baked.a;    // Ambient occlusion

    vec3 color = showColor ? pow(texture(colorMap, uv).rgb, vec3(2.2)) : vec3(0.5);

    vec3 light;
    float shine = 0.0;
    if (useLightmaps) {
        // Made up for this example: a warm window on the right and a dim blue sky from the top left.
        // A game would read these from its three lightmap textures.
        light = lightmap_light(ssbump, vec3(2.6, 2.0, 1.3), vec3(0.15, 0.15, 0.2), vec3(0.3, 0.45, 0.8));
    } else {
        vec3 toLight = flashlight - vec3(position, 0.0);
        vec3 lightDirection = normalize(toLight);
        vec3 viewDirection = normalize(vec3(0.0, 0.0, 3.0) - vec3(position, 0.0));
        float falloff = 1.0 / (0.3 + dot(toLight, toLight));

        // The flashlight points across the wall, to a spot past the middle. This gives it a soft round beam.
        vec3 beam = normalize(vec3(-0.5 * flashlight.xy, 0.0) - flashlight);
        falloff *= smoothstep(0.5, 0.95, dot(-lightDirection, beam));

        light = vec3(1.0, 0.95, 0.85) * dynamic_light(ssbump, lightDirection) * falloff * 6.0;
        light += vec3(0.02, 0.025, 0.035) * occlusion; // Ambient light only needs the occlusion
        shine = highlight(ssbump, lightDirection, viewDirection) * falloff * 0.08;
    }

    fragColor = abs(screen.x) < fwidth(screen.x) ? vec4(1.0) : vec4(pow(1.0 - exp(-color * light - shine), vec3(1.0 / 2.2)), 1.0);
}
