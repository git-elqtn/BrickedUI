/* BrickedUI — Game Boy Color (CGB-001) Reflective TFT Shader (Pokefan531 sRGB matrix + 5x grid) */
#pragma parameter GBC_GRID "Pixel Grid Darkness" 0.22 0.00 0.55 0.02
#pragma parameter GBC_LIFT "Reflective Silver Lift" 0.85 0.00 1.40 0.05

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
uniform COMPAT_PRECISION float GBC_GRID, GBC_LIFT;
#else
#define GBC_GRID 0.22
#define GBC_LIFT 0.85
#endif
COMPAT_VARYING vec2 vTexCoord;
void main() {
    vec2 uv = vTexCoord * (TextureSize / max(InputSize, vec2(1.0)));
    vec2 out_px = uv * OutputSize;
    vec3 lin = pow(max(COMPAT_TEXTURE(Texture, vTexCoord).rgb, vec3(0.0)), vec3(2.2));
    // Pokefan531 GBC_sRGB matrix (libretro/slang-shaders gbc-color.slang)
    mat3 gbc_mat = mat3(0.905, 0.195, -0.100, 0.100, 0.650, 0.250, 0.1575, 0.1425, 0.700);
    lin = clamp((gbc_mat * lin) * 0.91, 0.0, 1.0);
    lin = mix(vec3(0.048, 0.052, 0.044) * GBC_LIFT, mix(vec3(1.0), vec3(0.88, 0.895, 0.855), min(GBC_LIFT, 1.0)), lin);
    vec2 sub = floor(mod(out_px, 5.0));
    float grid = (sub.x > 3.5 || sub.y > 3.5) ? (1.0 - GBC_GRID) : 1.0;
    FragColor = vec4(pow(clamp(lin * grid, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
}
#endif
