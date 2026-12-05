/*
 * BrickedUI — Authentic GBA LCD Shader (AGB-001 Color + Physical-Pixel-Locked 4x4 Grid)
 * Locks the LCD matrix to exact 1:1 physical screen pixels (like Soft LCD's grid-4),
 * with a thicker crisp core + bevel shoulder so every line is 100% equal and sharp
 * on both Full Width (1024x682) and Native 4x (960x640).
 */

#pragma parameter AGB_GAMMA "GBA Native Gamma" 2.40 1.80 3.00 0.05
#pragma parameter AGB_GRID_OPACITY "LCD Gridline Opacity" 0.64 0.00 1.00 0.02
#pragma parameter AGB_GRID_BEVEL "LCD Gridline Thickness" 0.30 0.00 0.70 0.02
#pragma parameter AGB_COLOR "GBA Color Correction" 0.85 0.00 1.00 0.05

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
uniform COMPAT_PRECISION float AGB_GAMMA;
uniform COMPAT_PRECISION float AGB_GRID_OPACITY;
uniform COMPAT_PRECISION float AGB_GRID_BEVEL;
uniform COMPAT_PRECISION float AGB_COLOR;
#else
#define AGB_GAMMA 2.40
#define AGB_GRID_OPACITY 0.64
#define AGB_GRID_BEVEL 0.30
#define AGB_COLOR 0.85
#endif

COMPAT_VARYING vec2 pixel;
COMPAT_VARYING vec2 invscale;

void main() {
    // Shimmer-free sharp-bilinear texel sampling (crisp sprites at Full Width & Native 4x)
    vec2 p0 = (pixel - 0.5) * invscale;
    vec2 p1 = (pixel + 0.5) * invscale;
    vec2 t0 = floor(p0);
    vec2 t1 = floor(p1);
    vec2 frac_cross = clamp((p1 - t1) / max(invscale, vec2(0.0001)), 0.0, 1.0);
    vec2 blend_w = mix(vec2(0.0), frac_cross, step(t0 + 0.5, t1));
    vec3 curr = COMPAT_TEXTURE(Texture, (t0 + 0.5 + blend_w) / TextureSize).rgb;

    // Physical-pixel-locked 4x4 LCD grid (100% equal thickness, zero blur/moire at any scale)
    // cell==0 is the crisp dark core; cell==3 adds a subtle shoulder for slightly thicker lines
    vec2 cell = mod(floor(gl_FragCoord.xy), 4.0);
    vec2 is_core = step(cell, vec2(0.5));
    vec2 is_bevel = step(vec2(2.5), cell);
    vec2 axis_dark = clamp(is_core * AGB_GRID_OPACITY + is_bevel * (AGB_GRID_OPACITY * AGB_GRID_BEVEL), 0.0, 0.92);
    vec2 axis_light = 1.0 - axis_dark;
    float grid_factor = axis_light.x * axis_light.y;

    // Authentic warm AGB-001 color response
    vec3 lin = pow(max(curr, vec3(0.0)), vec3(AGB_GAMMA));
    mat3 agb_mat = mat3(
         0.845, 0.090, 0.160,
         0.170, 0.680, 0.085,
        -0.015, 0.230, 0.755
    );
    vec3 gba_lin = clamp(agb_mat * lin, 0.0, 1.0);
    lin = mix(lin, gba_lin, AGB_COLOR);

    vec3 srgb = pow(clamp(lin, 0.0, 1.0), vec3(1.0 / 2.2));
    srgb = clamp(srgb * 1.15, 0.0, 1.0);
    FragColor = vec4(srgb * grid_factor, 1.0);
}
#endif
