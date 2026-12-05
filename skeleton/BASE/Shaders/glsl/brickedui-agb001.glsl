/*
 * BrickedUI — Authentic GBA LCD Shader (AGB-001 Color + Moire-Free Box-Integral Grid)
 * Exact 1D box-integrated LCD grid + sharp-bilinear sampling:
 * razor-sharp and 100% uniform on Full-Width (1024x682), Native 4x (960x640), and Fullscreen.
 */

#pragma parameter AGB_GAMMA "GBA Native Gamma" 2.40 1.80 3.00 0.05
#pragma parameter AGB_GRID_RATIO "LCD Gridline Thickness" 0.22 0.00 0.45 0.01
#pragma parameter AGB_GRID_OPACITY "LCD Gridline Opacity" 0.58 0.00 1.00 0.02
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
uniform COMPAT_PRECISION float AGB_GRID_RATIO;
uniform COMPAT_PRECISION float AGB_GRID_OPACITY;
uniform COMPAT_PRECISION float AGB_COLOR;
#else
#define AGB_GAMMA 2.40
#define AGB_GRID_RATIO 0.22
#define AGB_GRID_OPACITY 0.58
#define AGB_COLOR 0.85
#endif

COMPAT_VARYING vec2 pixel;
COMPAT_VARYING vec2 invscale;

vec2 gapIntegral(vec2 x, float g) {
    return floor(x) * g + max(vec2(0.0), fract(x) - (1.0 - g));
}

void main() {
    // Exact physical pixel footprint [p0, p1] in source-texel coordinates
    vec2 p0 = (pixel - 0.5) * invscale;
    vec2 p1 = (pixel + 0.5) * invscale;

    // Shimmer-free sharp-bilinear texel sampling (exact area weight across boundary)
    vec2 t0 = floor(p0);
    vec2 t1 = floor(p1);
    vec2 frac_cross = clamp((p1 - t1) / max(invscale, vec2(0.0001)), 0.0, 1.0);
    vec2 blend_w = mix(vec2(0.0), frac_cross, step(t0 + 0.5, t1));
    vec3 curr = COMPAT_TEXTURE(Texture, (t0 + 0.5 + blend_w) / TextureSize).rgb;

    // Exact box-integral LCD grid coverage (zero moire at any non-integer scale)
    vec2 gap_cov = clamp((gapIntegral(p1, AGB_GRID_RATIO) - gapIntegral(p0, AGB_GRID_RATIO)) / max(invscale, vec2(0.0001)), 0.0, 1.0);
    vec2 axis_light = 1.0 - AGB_GRID_OPACITY * gap_cov;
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
    srgb = clamp(srgb * 1.12, 0.0, 1.0);
    FragColor = vec4(srgb * grid_factor, 1.0);
}
#endif
