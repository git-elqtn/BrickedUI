/* BrickedUI — Game Boy (DMG-01) Olive Reflective Dot-Matrix Shader */
#pragma parameter DMG_GRID "Dot Matrix Grid" 0.26 0.00 0.55 0.02

#if defined(VERTEX)
#if __VERSION__ >= 130
#define COMPAT_VARYING out
#define COMPAT_ATTRIBUTE in
#else
#define COMPAT_VARYING varying
#define COMPAT_ATTRIBUTE attribute
#endif
COMPAT_ATTRIBUTE vec4 VertexCoord;
COMPAT_ATTRIBUTE vec4 TexCoord;
COMPAT_VARYING vec2 vTexCoord;
uniform mat4 MVPMatrix;
void main() { gl_Position = MVPMatrix * VertexCoord; vTexCoord = TexCoord.xy; }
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
#define COMPAT_PRECISION mediump
#else
#define COMPAT_PRECISION
#endif
uniform sampler2D Texture;
uniform COMPAT_PRECISION vec2 OutputSize, TextureSize, InputSize;
#ifdef PARAMETER_UNIFORM
uniform COMPAT_PRECISION float DMG_GRID;
#else
#define DMG_GRID 0.26
#endif
COMPAT_VARYING vec2 vTexCoord;
void main() {
    vec2 uv = vTexCoord * (TextureSize / max(InputSize, vec2(1.0)));
    vec2 out_px = uv * OutputSize;
    vec3 c = COMPAT_TEXTURE(Texture, vTexCoord).rgb;
    float luma = dot(c, vec3(0.299, 0.587, 0.114));
    vec3 dmg_dark = vec3(0.11, 0.22, 0.10);
    vec3 dmg_lite = vec3(0.62, 0.72, 0.24);
    vec3 col = mix(dmg_dark, dmg_lite, clamp(luma, 0.0, 1.0));
    vec2 sub = floor(mod(out_px, 5.0));
    float grid = (sub.x > 3.5 || sub.y > 3.5) ? (1.0 - DMG_GRID) : 1.0;
    FragColor = vec4(col * grid, 1.0);
}
#endif
