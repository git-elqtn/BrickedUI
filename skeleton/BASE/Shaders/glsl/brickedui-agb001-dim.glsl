/* BrickedUI — AGB-001 Dim Room Preset (gamma 3.10, lift 1.00, ambient 0.10) */
#pragma parameter AGB_GAMMA "AGB Native Gamma (Dim Room)" 3.10 2.20 3.80 0.05
#pragma parameter AGB_GRID "4x Pixel Grid Darkness" 0.24 0.00 0.55 0.02
#pragma parameter AGB_SUBPIXEL "BGR Subpixel Triad Mix" 0.26 0.00 0.75 0.02
#pragma parameter AGB_LIFT "Reflective Substrate Lift" 1.00 0.00 1.40 0.05
#pragma parameter AGB_AMBIENT "Overhead Ambient Falloff" 0.10 0.00 0.25 0.01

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
uniform COMPAT_PRECISION float AGB_GAMMA, AGB_GRID, AGB_SUBPIXEL, AGB_LIFT, AGB_AMBIENT;
#else
#define AGB_GAMMA 3.10
#define AGB_GRID 0.24
#define AGB_SUBPIXEL 0.26
#define AGB_LIFT 1.00
#define AGB_AMBIENT 0.10
#endif
COMPAT_VARYING vec2 vTexCoord;
void main() {
    vec2 gba_uv = vTexCoord * (TextureSize / max(InputSize, vec2(1.0)));
    vec2 out_px = gba_uv * OutputSize;
    vec3 lin = pow(max(COMPAT_TEXTURE(Texture, vTexCoord).rgb, vec3(0.0)), vec3(AGB_GAMMA));
    mat3 agb_mat = mat3(0.845, 0.090, 0.160, 0.170, 0.680, 0.085, -0.015, 0.230, 0.755);
    lin = clamp(agb_mat * lin, 0.0, 1.0);
    lin = mix(vec3(0.044, 0.046, 0.048) * AGB_LIFT, mix(vec3(1.0), vec3(0.855, 0.862, 0.852), min(AGB_LIFT, 1.0)), lin);
    vec2 c_uv = gba_uv - vec2(0.5, 0.32);
    lin *= clamp(1.0 - dot(c_uv, c_uv) * (AGB_AMBIENT * 2.4), 0.84, 1.04);
    vec2 sub = floor(mod(out_px, 4.0));
    vec3 mask = vec3(1.0);
    if (sub.x < 0.5)      mask = mix(vec3(1.0), vec3(0.80, 0.82, 1.38), AGB_SUBPIXEL);
    else if (sub.x < 1.5) mask = mix(vec3(1.0), vec3(0.82, 1.36, 0.82), AGB_SUBPIXEL);
    else if (sub.x < 2.5) mask = mix(vec3(1.0), vec3(1.38, 0.82, 0.80), AGB_SUBPIXEL);
    else                  mask = vec3(1.0 - AGB_GRID);
    if (sub.y > 2.5) mask *= (1.0 - AGB_GRID * 0.85);
    lin *= mask * mix(0.76, 1.0, min(smoothstep(0.0, 5.0, out_px.x), smoothstep(0.0, 5.0, out_px.y)));
    FragColor = vec4(pow(clamp(lin, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
}
#endif
