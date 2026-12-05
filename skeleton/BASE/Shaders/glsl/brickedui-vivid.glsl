/*
 * BrickedUI — Vivid / Saturated Modern IPS Shader (Moire-Free Box-Integral Grid)
 * Punchy saturation & contrast with shimmerless sharp pixels and ultra-subtle IPS micro-grid.
 */

#pragma parameter VIVID_GRID_RATIO "IPS Gridline Thickness" 0.16 0.00 0.40 0.01
#pragma parameter VIVID_GRID_OPACITY "IPS Gridline Opacity" 0.20 0.00 0.60 0.02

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
uniform COMPAT_PRECISION float VIVID_GRID_RATIO;
uniform COMPAT_PRECISION float VIVID_GRID_OPACITY;
#else
#define VIVID_GRID_RATIO 0.16
#define VIVID_GRID_OPACITY 0.20
#endif

COMPAT_VARYING vec2 pixel;
COMPAT_VARYING vec2 invscale;

vec2 gapIntegral(vec2 x, float g) {
    return floor(x) * g + max(vec2(0.0), fract(x) - (1.0 - g));
}

void main() {
    vec2 p0 = (pixel - 0.5) * invscale;
    vec2 p1 = (pixel + 0.5) * invscale;

    vec2 t0 = floor(p0);
    vec2 t1 = floor(p1);
    vec2 frac_cross = clamp((p1 - t1) / max(invscale, vec2(0.0001)), 0.0, 1.0);
    vec2 blend_w = mix(vec2(0.0), frac_cross, step(t0 + 0.5, t1));
    vec3 curr = COMPAT_TEXTURE(Texture, (t0 + 0.5 + blend_w) / TextureSize).rgb;

    vec2 gap_cov = clamp((gapIntegral(p1, VIVID_GRID_RATIO) - gapIntegral(p0, VIVID_GRID_RATIO)) / max(invscale, vec2(0.0001)), 0.0, 1.0);
    vec2 axis_light = 1.0 - VIVID_GRID_OPACITY * gap_cov;
    float grid_factor = axis_light.x * axis_light.y;

    // Punchy modern IPS saturation (+28%) & crisp contrast
    float luma = dot(curr, vec3(0.299, 0.587, 0.114));
    vec3 sat = mix(vec3(luma), curr, 1.28);
    sat = clamp((sat - 0.5) * 1.08 + 0.5, 0.0, 1.0);

    FragColor = vec4(sat * grid_factor, 1.0);
}
#endif
