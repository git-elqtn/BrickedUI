/*
 * BrickedUI — Realistic GBA LCD Shader (Crisp Dark Pixel Grid + Authentic AGB-001 Color)
 * Calibrated for TrimUI Brick / TrimUI Brick Hammer (1024x682 Full-Width Aspect & 960x640 Native)
 *
 * Combines area-integrated sharp-shimmerless pixel sampling with a high-contrast dark LCD
 * pixel matrix (matching the crispness of Soft LCD's grid) and accurate GBA color correction.
 */

#pragma parameter AGB_GAMMA "GBA Native Gamma" 2.35 1.80 3.00 0.05
#pragma parameter AGB_GRID_RATIO "LCD Gridline Thickness" 0.25 0.00 0.50 0.01
#pragma parameter AGB_GRID_OPACITY "LCD Gridline Opacity" 0.78 0.00 1.00 0.02
#pragma parameter AGB_COLOR "GBA Color Correction" 0.80 0.00 1.00 0.05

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
uniform COMPAT_PRECISION float AGB_GRID_RATIO;
uniform COMPAT_PRECISION float AGB_GRID_OPACITY;
uniform COMPAT_PRECISION float AGB_COLOR;
#else
#define AGB_GAMMA 2.35
#define AGB_GRID_RATIO 0.25
#define AGB_GRID_OPACITY 0.78
#define AGB_COLOR 0.80
#endif

COMPAT_VARYING vec2 pixel;
COMPAT_VARYING vec2 invscale;

void main() {
    // Area-integrated sharp-shimmerless coordinates + crisp dark LCD pixel grid
    vec2 pixel_tl = invscale * floor(pixel);
    vec2 pixel_br = invscale * ceil(pixel);
    vec2 texel_tl = floor(pixel_tl);
    vec2 texel_br = floor(pixel_br);

    vec2 grid_ratio = vec2(1.0 - AGB_GRID_RATIO);
    vec2 grid_alpha = vec2(1.0 - AGB_GRID_OPACITY);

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

    // Authentic GBA color correction with clean blacks (zero milky haze)
    vec3 lin = pow(max(curr, vec3(0.0)), vec3(AGB_GAMMA));
    mat3 agb_mat = mat3(
         0.845, 0.090, 0.160,
         0.170, 0.680, 0.085,
        -0.015, 0.230, 0.755
    );
    vec3 gba_lin = clamp(agb_mat * lin, 0.0, 1.0);
    lin = mix(lin, gba_lin, AGB_COLOR);

    vec3 srgb = pow(clamp(lin, 0.0, 1.0), vec3(1.0 / 2.2));
    // Gentle brightness compensation for dark pixel gridlines so image stays vivid
    srgb = clamp(srgb * 1.12, 0.0, 1.0);
    FragColor = vec4(srgb * grid_factor, 1.0);
}
#endif
