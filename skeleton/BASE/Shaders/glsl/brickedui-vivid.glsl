/*
 * BrickedUI — Vivid / Saturated Modern IPS Shader
 * Punchy saturation & contrast with ultra-fine micro-grid for modern IPS clarity.
 */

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

COMPAT_VARYING vec2 vTexCoord;

void main() {
    vec2 f = fract(vTexCoord * TextureSize);
    vec3 curr = COMPAT_TEXTURE(Texture, vTexCoord).rgb;

    // Gentle saturation boost (+18%) with crisp contrast
    float luma = dot(curr, vec3(0.299, 0.587, 0.114));
    vec3 sat = mix(vec3(luma), curr, 1.18);
    sat = clamp((sat - 0.5) * 1.06 + 0.5, 0.0, 1.0);

    // Ultra-light micro-grid (8% subtlety)
    float grid = (f.x >= 0.75 || f.y >= 0.75) ? 0.92 : 1.0;
    FragColor = vec4(sat * grid, 1.0);
}
#endif
