/*
 * BrickedUI — Backlit GBA SP (AGS-101) LCD Shader
 * Bright, crisp backlit TFT with balanced 2.25 gamma and clean texel-locked grid.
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

    // Bright AGS-101 backlit gamma & clean vibrant color matrix
    vec3 lin = pow(max(curr, vec3(0.0)), vec3(2.25));
    mat3 sp101_mat = mat3(
        0.920, 0.045, 0.055,
        0.075, 0.875, 0.045,
        0.005, 0.080, 0.900
    );
    lin = clamp(sp101_mat * lin, 0.0, 1.0);

    // Crisp subtle pixel grid (15% inter-pixel lines, light subpixel tint)
    vec3 mask = vec3(1.0);
    if (f.x < 0.25)      mask = vec3(0.96, 0.97, 1.04);
    else if (f.x < 0.50) mask = vec3(0.97, 1.04, 0.97);
    else if (f.x < 0.75) mask = vec3(1.04, 0.97, 0.96);
    else                 mask = vec3(0.85);
    if (f.y >= 0.75)     mask *= 0.87;

    lin *= mask;
    FragColor = vec4(pow(clamp(lin, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
}
#endif
