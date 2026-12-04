/*
 * BrickedUI — AGB-001 Non-Backlit Reflective TFT LCD Shader
 * Calibrated for TrimUI Brick / TrimUI Brick Hammer (3.2" 1024x768, 400 PPI IPS)
 *
 * Color primaries: Pokefan531 hardware-measured AGB-001 matrix (libretro/common-shaders gba-color.cg)
 * Subpixel layout: Energy-conserving 4x BGR vertical triad + 1px dark reflective TFT grid
 * White/Black floor: Neutral silver-slate calibrated for Brick Hammer's bright cool-leaning IPS
 *                    (Pair with NextUI Display Color Temp = 26, Saturation = 0, Contrast = 0)
 */

#pragma parameter AGB_GAMMA "AGB Native Gamma (2.70 Daylight / 3.10 Dim)" 2.70 2.20 3.80 0.05
#pragma parameter AGB_GRID "4x Pixel Grid Darkness" 0.22 0.00 0.55 0.02
#pragma parameter AGB_SUBPIXEL "BGR Subpixel Triad Mix" 0.24 0.00 0.75 0.02
#pragma parameter AGB_LIFT "Reflective Substrate Lift" 0.85 0.00 1.40 0.05
#pragma parameter AGB_AMBIENT "Overhead Ambient Falloff" 0.06 0.00 0.25 0.01

#if defined(VERTEX)

#if __VERSION__ >= 130
#define COMPAT_VARYING out
#define COMPAT_ATTRIBUTE in
#else
#define COMPAT_VARYING varying
#define COMPAT_ATTRIBUTE attribute
#endif

#ifdef GL_ES
#define COMPAT_PRECISION mediump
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
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
#define COMPAT_PRECISION mediump
#else
#define COMPAT_PRECISION
#endif

uniform sampler2D Texture;
uniform COMPAT_PRECISION vec2 OutputSize;
uniform COMPAT_PRECISION vec2 TextureSize;
uniform COMPAT_PRECISION vec2 InputSize;

#ifdef PARAMETER_UNIFORM
uniform COMPAT_PRECISION float AGB_GAMMA;
uniform COMPAT_PRECISION float AGB_GRID;
uniform COMPAT_PRECISION float AGB_SUBPIXEL;
uniform COMPAT_PRECISION float AGB_LIFT;
uniform COMPAT_PRECISION float AGB_AMBIENT;
#else
#define AGB_GAMMA 2.70
#define AGB_GRID 0.22
#define AGB_SUBPIXEL 0.24
#define AGB_LIFT 0.85
#define AGB_AMBIENT 0.06
#endif

COMPAT_VARYING vec2 vTexCoord;

void main() {
    // Active UV in [0..1] across the 240x160 GBA viewport
    vec2 gba_uv = vTexCoord * (TextureSize / max(InputSize, vec2(1.0)));
    vec2 out_px = gba_uv * OutputSize;

    // Sample crisp nearest-neighbor GBA texel
    vec3 curr = COMPAT_TEXTURE(Texture, vTexCoord).rgb;

    // Linearize using AGB-001 reflective electro-optical gamma
    vec3 lin = pow(max(curr, vec3(0.0)), vec3(AGB_GAMMA));

    // Pokefan531 hardware-measured AGB-001 primaries (GLSL column-major: agb_mat * lin)
    // Output R = 0.845*R + 0.170*G - 0.015*B
    // Output G = 0.090*R + 0.680*G + 0.230*B
    // Output B = 0.160*R + 0.085*G + 0.755*B
    mat3 agb_mat = mat3(
         0.845, 0.090, 0.160,
         0.170, 0.680, 0.085,
        -0.015, 0.230, 0.755
    );
    lin = clamp(agb_mat * lin, 0.0, 1.0);

    // Neutral silver-slate reflective floor & ceiling (calibrated for Brick Hammer IPS)
    vec3 black_floor = vec3(0.044, 0.046, 0.048) * AGB_LIFT;
    vec3 white_ceiling = mix(vec3(1.0), vec3(0.855, 0.862, 0.852), min(AGB_LIFT, 1.0));
    lin = mix(black_floor, white_ceiling, lin);

    // Overhead ambient light falloff (reflective off-axis brightness drop)
    vec2 c_uv = gba_uv - vec2(0.5, 0.32);
    lin *= clamp(1.0 - dot(c_uv, c_uv) * (AGB_AMBIENT * 2.4), 0.86, 1.04);

    // Energy-conserving 4x BGR subpixel triad + 1px dark reflective TFT grid (400 PPI)
    vec2 sub = floor(mod(out_px, 4.0));
    vec3 mask = vec3(1.0);
    if (sub.x < 0.5)      mask = mix(vec3(1.0), vec3(0.80, 0.82, 1.38), AGB_SUBPIXEL);
    else if (sub.x < 1.5) mask = mix(vec3(1.0), vec3(0.82, 1.36, 0.82), AGB_SUBPIXEL);
    else if (sub.x < 2.5) mask = mix(vec3(1.0), vec3(1.38, 0.82, 0.80), AGB_SUBPIXEL);
    else                  mask = vec3(1.0 - AGB_GRID);

    if (sub.y > 2.5) mask *= (1.0 - AGB_GRID * 0.85);
    lin *= mask;

    // Subtle recessed non-laminated plastic lens top/left inner drop shadow
    lin *= mix(0.76, 1.0, min(smoothstep(0.0, 5.0, out_px.x), smoothstep(0.0, 5.0, out_px.y)));

    // Re-encode to standard sRGB display gamma
    FragColor = vec4(pow(clamp(lin, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
}
#endif
