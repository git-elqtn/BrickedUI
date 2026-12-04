/*
 * BrickedUI — Realistic GBA LCD Shader (Shimmerless Area-Integrated Grid + Pokefan531 Color)
 * Calibrated for TrimUI Brick / TrimUI Brick Hammer (1024x682 full-width Aspect & 960x640 Native)
 *
 * Uses area-integrated sharp-shimmerless sampling + sRGB-space LCD gridlines so every GBA
 * pixel and inter-pixel gridline stays razor-sharp and uniform even at non-integer 4.27x scale.
 */

#pragma parameter AGB_GAMMA "GBA Native Gamma" 2.55 2.00 3.40 0.05
#pragma parameter AGB_GRID_RATIO "LCD Gridline Thickness" 0.25 0.00 0.50 0.01
#pragma parameter AGB_GRID_OPACITY "LCD Gridline Opacity" 0.44 0.00 0.85 0.02
#pragma parameter AGB_COLOR "GBA Color Correction" 0.85 0.00 1.00 0.05
#pragma parameter AGB_LIFT "LCD Black Floor Lift" 0.22 0.00 1.00 0.05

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
uniform COMPAT_PRECISION float AGB_LIFT;
#else
#define AGB_GAMMA 2.55
#define AGB_GRID_RATIO 0.25
#define AGB_GRID_OPACITY 0.44
#define AGB_COLOR 0.85
#define AGB_LIFT 0.22
#endif

COMPAT_VARYING vec2 pixel;
COMPAT_VARYING vec2 invscale;

void main() {
    // Area-integrated sharp-shimmerless coordinates + uniform LCD gridlines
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

    // Linearize using authentic GBA electro-optical gamma
    vec3 lin = pow(max(curr, vec3(0.0)), vec3(AGB_GAMMA));

    // Pokefan531 hardware-measured AGB-001 primaries (GLSL column-major)
    mat3 agb_mat = mat3(
         0.845, 0.090, 0.160,
         0.170, 0.680, 0.085,
        -0.015, 0.230, 0.755
    );
    vec3 gba_lin = clamp(agb_mat * lin, 0.0, 1.0);
    lin = mix(lin, gba_lin, AGB_COLOR);

    // Subtle reflective LCD black floor + clean warm-neutral white point
    vec3 black_floor = vec3(0.010, 0.011, 0.012) * AGB_LIFT;
    vec3 white_ceiling = mix(vec3(1.0), vec3(0.960, 0.965, 0.950), AGB_LIFT);
    lin = mix(black_floor, white_ceiling, lin);

    // Re-encode to sRGB, then apply crisp perceived LCD grid matrix
    vec3 srgb = pow(clamp(lin, 0.0, 1.0), vec3(1.0 / 2.2));
    FragColor = vec4(srgb * grid_factor, 1.0);
}
#endif
