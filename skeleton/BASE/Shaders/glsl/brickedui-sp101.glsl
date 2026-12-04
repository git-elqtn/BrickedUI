/*
 * BrickedUI — Backlit GBA SP (AGS-101) LCD Shader
 * Bright, punchy backlit TFT with crisp dark pixel grid at any scale.
 */

#pragma parameter SP_GRID_RATIO "LCD Gridline Thickness" 0.25 0.00 0.50 0.01
#pragma parameter SP_GRID_OPACITY "LCD Gridline Opacity" 0.68 0.00 1.00 0.02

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
uniform COMPAT_PRECISION float SP_GRID_RATIO;
uniform COMPAT_PRECISION float SP_GRID_OPACITY;
#else
#define SP_GRID_RATIO 0.25
#define SP_GRID_OPACITY 0.68
#endif

COMPAT_VARYING vec2 pixel;
COMPAT_VARYING vec2 invscale;

void main() {
    vec2 pixel_tl = invscale * floor(pixel);
    vec2 pixel_br = invscale * ceil(pixel);
    vec2 texel_tl = floor(pixel_tl);
    vec2 texel_br = floor(pixel_br);

    vec2 grid_ratio = vec2(1.0 - SP_GRID_RATIO);
    vec2 grid_alpha = vec2(1.0 - SP_GRID_OPACITY);

    vec2 area_tl = mix(
        grid_ratio - fract(pixel_tl) + grid_alpha * (1.0 - grid_ratio),
        grid_alpha * (1.0 - grid_ratio),
        step(grid_ratio, fract(pixel_tl)));
    vec2 area_br = mix(
        fract(pixel_br),
        grid_ratio + grid_alpha * (fract(pixel_br) - grid_ratio),
        step(grid_ratio, fract(pixel_br)));
    vec2 interp_ratio = area_br / max(area_tl + area_br, vec2(0.0001));
    interp_ratio = mix(interp_ratio, vec2(1.0, 1.0), step(texel_br, texel_tl));

    vec2 scanline_factor = (fract(pixel_br) + clamp(grid_ratio - fract(pixel_tl), 0.0, 1.0)) / invscale;
    scanline_factor = mix(scanline_factor, grid_ratio / invscale, step(grid_ratio, fract(pixel_br)));
    scanline_factor = mix(scanline_factor, clamp((grid_ratio - fract(pixel_tl)) / invscale, 0.0, 1.0), step(texel_br, texel_tl));
    scanline_factor = grid_alpha + (1.0 - grid_alpha) * scanline_factor;
    float grid_factor = scanline_factor.x * scanline_factor.y;

    vec2 mod_texel = texel_br - vec2(0.5, 0.5) + interp_ratio;
    vec3 curr = COMPAT_TEXTURE(Texture, mod_texel / TextureSize).rgb;

    // Bright AGS-101 backlit gamma & clean vibrant color matrix
    vec3 lin = pow(max(curr, vec3(0.0)), vec3(2.20));
    mat3 sp101_mat = mat3(
        0.920, 0.045, 0.055,
        0.075, 0.875, 0.045,
        0.005, 0.080, 0.900
    );
    lin = clamp(sp101_mat * lin, 0.0, 1.0);

    vec3 srgb = pow(clamp(lin, 0.0, 1.0), vec3(1.0 / 2.2));
    srgb = clamp(srgb * 1.10, 0.0, 1.0);
    FragColor = vec4(srgb * grid_factor, 1.0);
}
#endif
