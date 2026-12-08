/*
 * BrickedUI GBA LCD: Original (AGB-001, no light)
 *
 * The first GBA had no light: room light passes through the liquid-crystal
 * layer, bounces off a reflector behind it and comes back. Colours use
 * Pokefan531's measured GBA colour profile (libretro gba-color); black is a grey-olive because the
 * reflector always shows; the gaps between pixels show the reflector too, so
 * they look lighter than dark pixels and darker than bright ones; and because
 * the pixel layer sits above the reflector, each pixel casts a faint shadow
 * down and to the right.
 *
 * The pixel grid follows the GAME's pixels, not the screen's: every screen
 * pixel works out which GBA pixel it shows and whether it is that pixel's
 * last column/row. So each GBA pixel gets exactly one gap line at integer
 * 4x, at full-width (about 4.27x, cells 4 or 5 screen pixels wide) and when
 * stretched, with no drifting or doubled lines.
 */
#pragma parameter AGB_BRIGHT "Brightness" 1.0 0.6 1.4 0.02
#pragma parameter AGB_DARKEN "Darken (profile)" 1.0 -0.25 1.0 0.05
#pragma parameter AGB_GRID "Pixel gap strength" 0.8 0.0 1.0 0.05
#pragma parameter AGB_SHADOW "Pixel shadow" 0.55 0.0 1.0 0.05
#pragma parameter AGB_AMBIENT "Room light falloff" 0.1 0.0 0.4 0.02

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
COMPAT_VARYING vec2 vTex;

uniform mat4 MVPMatrix;

void main() {
    gl_Position = MVPMatrix * VertexCoord;
    vTex = TexCoord.xy;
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
uniform COMPAT_PRECISION vec2 OutputSize;

#ifdef PARAMETER_UNIFORM
uniform COMPAT_PRECISION float AGB_BRIGHT;
uniform COMPAT_PRECISION float AGB_DARKEN;
uniform COMPAT_PRECISION float AGB_GRID;
uniform COMPAT_PRECISION float AGB_SHADOW;
uniform COMPAT_PRECISION float AGB_AMBIENT;
#else
#define AGB_BRIGHT 1.0
#define AGB_DARKEN 1.0
#define AGB_GRID 0.8
#define AGB_SHADOW 0.55
#define AGB_AMBIENT 0.1
#endif

COMPAT_VARYING vec2 vTex;

vec3 texel(vec2 cell) {
    return COMPAT_TEXTURE(Texture, (cell + 0.5) / TextureSize).rgb;
}

float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

void main() {
    // position in GBA pixels, and how many GBA pixels one screen pixel covers
    vec2 pos  = vTex * TextureSize;
    vec2 stp  = TextureSize / max(OutputSize, vec2(1.0));
    vec2 cell = floor(pos);

    // screen up = +y in texture space here (top of the quad has v = 1)
    float last_col  = step(cell.x + 0.5, floor(pos.x + stp.x));   // right-most screen column of this GBA pixel
    float last_row  = step(floor(pos.y - stp.y) + 0.5, cell.y);   // bottom screen row
    float first_col = step(floor(pos.x - stp.x) + 0.5, cell.x);   // left-most column
    float first_row = step(cell.y + 0.5, floor(pos.y + stp.y));   // top row
    float gap = max(last_col, last_row);

    vec3 src = texel(cell);

    // GBA colour response: Pokefan531's measured profile (libretro gba-color):
    // target gamma 2.2 + darken, luminance 0.94, colour-bleed matrix
    float g_in = 2.2 + AGB_DARKEN;
    vec3 lin = pow(src, vec3(g_in));
    mat3 gba = mat3( 0.82,  0.125, 0.195,
                     0.24,  0.665, 0.075,
                    -0.06,  0.21,  0.73);
    lin = clamp(gba * clamp(lin * 0.94, 0.0, 1.0), 0.0, 1.0);

    // reflective panel: the reflector always shows, so black is a grey-olive,
    // and white is slightly warm
    vec3 blk = vec3(0.022, 0.025, 0.018);
    vec3 wht = vec3(0.92, 0.93, 0.86);
    vec3 col = blk + lin * (wht - blk);

    // shadow cast by the pixel up-left onto this pixel's first column/row
    float l = luma(lin);
    float sh_l = max(0.0, l - luma(pow(texel(cell - vec2(1.0, 0.0)), vec3(g_in)))) * first_col;
    float sh_u = max(0.0, l - luma(pow(texel(cell + vec2(0.0, 1.0)), vec3(g_in)))) * first_row;
    col *= 1.0 - AGB_SHADOW * 0.55 * max(sh_l, sh_u);

    // gaps: the reflector shows through, darkened by this pixel's own shadow
    vec3 refl = blk * 1.9 + vec3(0.018, 0.019, 0.014);
    vec3 gap_col = mix(refl, col, 0.30) * (1.0 - AGB_SHADOW * 0.35 * (1.0 - l));
    col = mix(col, gap_col, gap * AGB_GRID);

    // room light: a little brighter at the top of the screen
    col *= 1.0 + AGB_AMBIENT * (vTex.y - 0.5);

    FragColor = vec4(pow(clamp(col * AGB_BRIGHT, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
}
#endif
