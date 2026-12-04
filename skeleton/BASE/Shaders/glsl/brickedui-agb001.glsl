/*
 * BrickedUI — Realistic GBA LCD Shader (Texel-Locked 4x Integer Grid + Pokefan531 Color)
 * Calibrated for TrimUI Brick / TrimUI Brick Hammer (3.2" 1024x768, 400 PPI IPS)
 *
 * Uses fract(vTexCoord * TextureSize) so the LCD grid and BGR subpixel triad are
 * 100% locked to each GBA pixel (zero OutputSize mismatch or diagonal moire).
 */

#pragma parameter AGB_GAMMA "GBA Native Gamma" 2.55 2.00 3.40 0.05
#pragma parameter AGB_GRID "LCD Pixel Grid Strength" 0.24 0.00 0.50 0.02
#pragma parameter AGB_SUBPIXEL "Subpixel Triad Mix" 0.16 0.00 0.50 0.02
#pragma parameter AGB_COLOR "GBA Color Correction" 0.85 0.00 1.00 0.05
#pragma parameter AGB_LIFT "LCD Black Floor Lift" 0.25 0.00 1.00 0.05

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
COMPAT_VARYING vec2 vTexCoord;

uniform mat4 MVPMatrix;

void main() {
    gl_Position = MVPMatrix * VertexCoord;
    vTexCoord = TexCoord.xy;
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
uniform COMPAT_PRECISION vec2 InputSize;

#ifdef PARAMETER_UNIFORM
uniform COMPAT_PRECISION float AGB_GAMMA;
uniform COMPAT_PRECISION float AGB_GRID;
uniform COMPAT_PRECISION float AGB_SUBPIXEL;
uniform COMPAT_PRECISION float AGB_COLOR;
uniform COMPAT_PRECISION float AGB_LIFT;
#else
#define AGB_GAMMA 2.55
#define AGB_GRID 0.24
#define AGB_SUBPIXEL 0.16
#define AGB_COLOR 0.85
#define AGB_LIFT 0.25
#endif

COMPAT_VARYING vec2 vTexCoord;

void main() {
    // Exact GBA texel coordinates (0..240, 0..160) — immune to OutputSize != 960x640
    vec2 texel_pos = vTexCoord * TextureSize;
    vec2 f = fract(texel_pos);

    // Sample crisp nearest-neighbor GBA pixel
    vec3 curr = COMPAT_TEXTURE(Texture, vTexCoord).rgb;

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

    // Subtle LCD black floor + clean crisp white ceiling (no milky haze)
    vec3 black_floor = vec3(0.010, 0.011, 0.012) * AGB_LIFT;
    vec3 white_ceiling = mix(vec3(1.0), vec3(0.955, 0.960, 0.945), AGB_LIFT);
    lin = mix(black_floor, white_ceiling, lin);

    // Texel-locked 4x LCD cell:
    //   f.x in [0.00, 0.25) -> B subpixel
    //   f.x in [0.25, 0.50) -> G subpixel
    //   f.x in [0.50, 0.75) -> R subpixel
    //   f.x in [0.75, 1.00) -> 1px vertical inter-pixel grid gap
    //   f.y in [0.75, 1.00) -> 1px horizontal inter-pixel grid gap
    vec3 mask = vec3(1.0);
    if (f.x < 0.25)      mask = mix(vec3(1.0), vec3(0.86, 0.88, 1.24), AGB_SUBPIXEL);
    else if (f.x < 0.50) mask = mix(vec3(1.0), vec3(0.88, 1.24, 0.88), AGB_SUBPIXEL);
    else if (f.x < 0.75) mask = mix(vec3(1.0), vec3(1.24, 0.88, 0.86), AGB_SUBPIXEL);
    else                 mask = vec3(1.0 - AGB_GRID);

    if (f.y >= 0.75)     mask *= (1.0 - AGB_GRID * 0.90);

    lin *= mask;

    // Re-encode to sRGB display gamma
    FragColor = vec4(pow(clamp(lin, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
}
#endif
