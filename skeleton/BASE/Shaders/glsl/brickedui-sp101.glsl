/*
 * BrickedUI — Backlit GBA SP (AGS-101) LCD Shader (Physical-Pixel-Locked 4x4 Grid)
 * Brighter, punchy backlit TFT with 100% uniform, crisp thicker gridlines at any scale.
 */

#pragma parameter SP_GRID_OPACITY "LCD Gridline Opacity" 0.48 0.00 1.00 0.02
#pragma parameter SP_GRID_BEVEL "LCD Gridline Thickness" 0.24 0.00 0.70 0.02

#if defined(VERTEX)

#if __VERSION__ >= 130
#define COMPAT_VARYING out
#define COMPAT_ATTRIBUTE in
#else
#define COMPAT_VARYING varying
#define COMPAT_ATTRIBUTE attribute
#endif

#ifdef GL_ES
#define COMPAT_PRECISION highp
#else
#define COMPAT_PRECISION
#endif

COMPAT_ATTRIBUTE vec4 VertexCoord;
COMPAT_ATTRIBUTE vec4 TexCoord;
COMPAT_VARYING vec2 pixel;
COMPAT_VARYING vec2 invscale;

uniform mat4 MVPMatrix;
uniform COMPAT_PRECISION vec2 OutputSize;
uniform COMPAT_PRECISION vec2 TextureSize;
uniform COMPAT_PRECISION vec2 InputSize;

void main() {
    gl_Position = MVPMatrix * VertexCoord;
    pixel = TexCoord.xy * OutputSize * TextureSize / InputSize;
    invscale = InputSize / OutputSize;
}

#elif defined(FRAGMENT)

#if __VERSION__ >= 130
#define COMPAT_VARYING in
#define COMPAT_TEXTURE texture
out vec4 FragColor;
#else
#define COMPAT_VARYING varying
#define FragColor gl_FragColor
#define COMPAT_TEXTURE texture2D
#endif

#ifdef GL_ES
precision highp float;
#define COMPAT_PRECISION highp
#else
#define COMPAT_PRECISION
#endif

uniform sampler2D Texture;
uniform COMPAT_PRECISION vec2 TextureSize;

#ifdef PARAMETER_UNIFORM
uniform COMPAT_PRECISION float SP_GRID_OPACITY;
uniform COMPAT_PRECISION float SP_GRID_BEVEL;
#else
#define SP_GRID_OPACITY 0.48
#define SP_GRID_BEVEL 0.24
#endif

COMPAT_VARYING vec2 pixel;
COMPAT_VARYING vec2 invscale;

void main() {
    vec2 p0 = (pixel - 0.5) * invscale;
    vec2 p1 = (pixel + 0.5) * invscale;
    vec2 t0 = floor(p0);
    vec2 t1 = floor(p1);
    vec2 frac_cross = clamp((p1 - t1) / max(invscale, vec2(0.0001)), 0.0, 1.0);
    vec2 blend_w = mix(vec2(0.0), frac_cross, step(t0 + 0.5, t1));
    vec3 curr = COMPAT_TEXTURE(Texture, (t0 + 0.5 + blend_w) / TextureSize).rgb;

    // Physical-pixel-locked 4x4 LCD grid (100% uniform on Full Width & Native 4x)
    vec2 cell = mod(floor(gl_FragCoord.xy), 4.0);
    vec2 is_core = step(cell, vec2(0.5));
    vec2 is_bevel = step(vec2(2.5), cell);
    vec2 axis_dark = clamp(is_core * SP_GRID_OPACITY + is_bevel * (SP_GRID_OPACITY * SP_GRID_BEVEL), 0.0, 0.90);
    vec2 axis_light = 1.0 - axis_dark;
    float grid_factor = axis_light.x * axis_light.y;

    // Bright backlit AGS-101 response (punchier & brighter than AGB-001)
    vec3 lin = pow(max(curr, vec3(0.0)), vec3(2.12));
    mat3 sp101_mat = mat3(
        0.950, 0.030, 0.035,
        0.045, 0.920, 0.035,
        0.005, 0.050, 0.930
    );
    lin = clamp(sp101_mat * lin, 0.0, 1.0);

    vec3 srgb = pow(clamp(lin, 0.0, 1.0), vec3(1.0 / 2.2));
    srgb = clamp(srgb * 1.16, 0.0, 1.0);
    FragColor = vec4(srgb * grid_factor, 1.0);
}
#endif
