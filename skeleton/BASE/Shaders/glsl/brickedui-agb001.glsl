/*
 * BrickedUI GBA LCD: Original GBA (AGB-001, no light)
 *
 * The first GBA had no light: room light passes through the liquid-crystal
 * layer, bounces off a reflector behind it and comes back. Colours use
 * Pokefan531's measured GBA profile (libretro gba-color: gamma 2.2 + darken,
 * luminance 0.94). Black is a grey-olive because the reflector always shows;
 * the gaps show the reflector too, so they are lighter than dark pixels and
 * darker than bright ones; and each pixel casts a faint shadow down and to
 * the right onto the reflector.
 *
 * Pixel grid: at integer scales (4x) every GBA pixel is a crisp square with a
 * one-pixel gap. At full width (about 4.27x) or stretched, hard one-pixel gaps
 * would land 4 or 5 screen pixels apart in a repeating rhythm that reads as a
 * checkerboard, so there each edge is softened with a tent about SOFTEN screen
 * pixels each side and drawn at its true position: every gap then has the same
 * total darkness (within about 1%) and nearly the same sharpness.
 */
#pragma parameter AGB_BRIGHT "Brightness" 1.0 0.6 1.4 0.02
#pragma parameter AGB_DARKEN "Darken (profile)" 1.0 -0.25 1.0 0.05
#pragma parameter GAP "Pixel gap (fraction of a pixel)" 0.25 0.0 0.4 0.01
#pragma parameter SOFTEN "Grid softening at non-integer scales" 1.25 0.0 2.0 0.05
#pragma parameter SHADOW "Pixel shadow" 0.55 0.0 1.0 0.05
#pragma parameter SHADOW_W "Pixel shadow width" 0.22 0.05 0.5 0.01
#pragma parameter AGB_AMBIENT "Room light falloff" 0.1 0.0 0.4 0.02
#define HAS_SHADOW 1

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
uniform COMPAT_PRECISION float GAP;
uniform COMPAT_PRECISION float SOFTEN;
uniform COMPAT_PRECISION float SHADOW;
uniform COMPAT_PRECISION float SHADOW_W;
uniform COMPAT_PRECISION float AGB_AMBIENT;
#else
#define AGB_BRIGHT 1.0
#define AGB_DARKEN 1.0
#define GAP 0.25
#define SOFTEN 1.25
#define SHADOW 0.55
#define SHADOW_W 0.22
#define AGB_AMBIENT 0.1
#endif

COMPAT_VARYING vec2 vTex;

float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

// the lit colour of one GBA pixel on this panel, in linear light
vec3 panel(vec2 c) {
    vec3 src = COMPAT_TEXTURE(Texture, (c + 0.5) / TextureSize).rgb;
    vec3 lin = pow(src, vec3(2.2 + AGB_DARKEN));
    lin = clamp(mat3( 0.82,  0.125, 0.195,
                     0.24,  0.665, 0.075,
                    -0.06,  0.21,  0.73) * clamp(lin * 0.94, 0.0, 1.0), 0.0, 1.0);
    // reflective panel: grey-olive black, slightly warm white
    vec3 blk = vec3(0.022, 0.025, 0.018);
    vec3 wht = vec3(0.92, 0.93, 0.86);
    return blk + lin * (wht - blk);
}

// what shows in the gap around a lit pixel
vec3 gapColor(vec3 L) {
    // the reflector between pixels, tinted a little by the pixel's own colour
    vec3 refl = vec3(0.060, 0.066, 0.048);
    return mix(refl, L, 0.30);
}

// Cumulative tent filter of half-width h: how much of a filter centred at t
// lies past an edge at 0. h = 0 gives a hard step.
float tcdf(float t, float h) {
    if (h <= 0.0) return step(0.0, t);
    t = clamp(t, -h, h);
    float q = (t + h) / h;
    return t <= 0.0 ? 0.5 * q * q : 1.0 - 0.5 * (2.0 - q) * (2.0 - q);
}
// filtered coverage of the band [k+a, k+b] repeating every GBA pixel, seen at c
float band(float c, float a, float b, float h) {
    float k = floor(c);
    float s = 0.0;
    for (int i = -1; i <= 1; i++) {
        float kk = k + float(i);
        s += tcdf(c - (kk + a), h) - tcdf(c - (kk + b), h);
    }
    return clamp(s, 0.0, 1.0);
}

void main() {
    vec2 pos = vTex * TextureSize;                          // in GBA pixels
    vec2 stp = TextureSize / max(OutputSize, vec2(1.0));    // GBA pixels per screen pixel

    // At an integer scale (eg. 4x) every edge lands on a screen pixel, so keep
    // edges hard. Otherwise soften every edge with a tent about SOFTEN screen
    // pixels each side: gaps then sit at their true positions with the same
    // darkness, instead of snapping into a 4/5-pixel rhythm that reads as a
    // checkerboard.
    vec2 per = 1.0 / stp;
    vec2 non_int = step(vec2(0.02), abs(per - floor(per + 0.5)));
    vec2 h = SOFTEN * stp * non_int;                         // tent half-width in GBA pixels

    vec2 base = floor(pos - h);
    float nx = tcdf(pos.x - (base.x + 1.0), h.x);            // weight of the next GBA pixel
    float ny = tcdf(pos.y - (base.y + 1.0), h.y);
    float gx = band(pos.x, 1.0 - GAP, 1.0, h.x);             // gap on each pixel's right edge
    float gy = band(pos.y, 0.0, GAP, h.y);                   // and bottom edge (screen up = +y)
    float g  = gx + gy - gx * gy;

    vec3 L00 = panel(base);
    vec3 L10 = panel(base + vec2(1.0, 0.0));
    vec3 L01 = panel(base + vec2(0.0, 1.0));
    vec3 L11 = panel(base + vec2(1.0, 1.0));
    vec3 L = mix(mix(L00, L10, nx), mix(L01, L11, nx), ny);
    vec3 col = mix(L, gapColor(L), g);
#if HAS_SHADOW
    // the pixel layer sits above the reflector: a darker neighbour up-left
    // shades a thin strip along each pixel's left and top edges
    vec2 cell = floor(pos);
    vec3 Lc = panel(cell);
    float dl = max(0.0, luma(Lc) - luma(panel(cell - vec2(1.0, 0.0))));
    float du = max(0.0, luma(Lc) - luma(panel(cell + vec2(0.0, 1.0))));
    float sx = band(pos.x, 0.0, SHADOW_W, h.x);              // left strip
    float sy = band(pos.y, 1.0 - SHADOW_W, 1.0, h.y);        // top strip
    col *= 1.0 - SHADOW * (1.0 - g) * max(sx * dl, sy * du);
#endif
    col *= 1.0 + AGB_AMBIENT * (vTex.y - 0.5);   // room light, brighter at the top
    FragColor = vec4(pow(clamp(col * AGB_BRIGHT, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
}
#endif
