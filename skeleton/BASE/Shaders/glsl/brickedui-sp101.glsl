/*
 * BrickedUI GBA LCD: Backlit (AGS-101)
 *
 * The later GBA SP model with a real backlight: near-black blacks, much
 * fuller colour than the original screen but still slightly cool and softer
 * than modern panels, and a dark grid between pixels. No reflector, so no
 * pixel shadow.
 *
 * The pixel grid follows the GAME's pixels, not the screen's: every screen
 * pixel works out which GBA pixel it shows and whether it is that pixel's
 * last column/row. So each GBA pixel gets exactly one gap line at integer
 * 4x, at full-width (about 4.27x, cells 4 or 5 screen pixels wide) and when
 * stretched, with no drifting or doubled lines.
 */
#pragma parameter SP_BRIGHT "Brightness" 1.0 0.6 1.4 0.02
#pragma parameter SP_GRID "Pixel gap strength" 0.45 0.0 1.0 0.05
#pragma parameter SP_COLOR "Colour correction" 0.55 0.0 1.0 0.05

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
uniform COMPAT_PRECISION float SP_BRIGHT;
uniform COMPAT_PRECISION float SP_GRID;
uniform COMPAT_PRECISION float SP_COLOR;
#else
#define SP_BRIGHT 1.0
#define SP_GRID 0.45
#define SP_COLOR 0.55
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

    vec3 lin = pow(src, vec3(2.2));
    // half-way between the raw colours and the GBA colour profile, slightly cool
    mat3 gba = mat3( 0.82,  0.125, 0.195,
                     0.24,  0.665, 0.075,
                    -0.06,  0.21,  0.73);
    lin = clamp(mix(lin, gba * lin, SP_COLOR), 0.0, 1.0);
    vec3 col = vec3(0.006, 0.006, 0.008) + lin * vec3(0.96, 0.97, 1.0);
    col = mix(col, col * 0.30, gap * SP_GRID);
    FragColor = vec4(pow(clamp(col * SP_BRIGHT, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
}
#endif
