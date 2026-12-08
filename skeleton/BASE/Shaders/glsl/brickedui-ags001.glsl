/*
 * BrickedUI GBA LCD: Frontlit SP (AGS-001)
 *
 * The first GBA SP lit its reflective screen from the front: a light pipe
 * along one edge shines across the glass. Blacks wash out to a cool grey
 * from light scattering in the front layer, colours are brighter than the
 * original GBA but still muted, light falls off away from the lit edge, and
 * the pixel shadow is fainter because the panel is lit from above.
 *
 * Pixel grid: at integer scales (4x) every GBA pixel is a crisp square with a
 * one-pixel gap. At full width (about 4.27x) or stretched, hard one-pixel gaps
 * would land 4 or 5 screen pixels apart in a repeating rhythm that reads as a
 * checkerboard, so there each edge is softened with a tent about SOFTEN screen
 * pixels each side and drawn at its true position: every gap then has the same
 * total darkness (within about 1%) and nearly the same sharpness.
 */
#pragma parameter FL_BRIGHT "Brightness" 1.0 0.6 1.4 0.02
#pragma parameter FL_DARKEN "Darken (profile)" 0.5 -0.25 1.0 0.05
#pragma parameter GAP "Pixel gap (fraction of a pixel)" 0.25 0.0 0.4 0.01
#pragma parameter SOFTEN "Grid softening at non-integer scales" 1.25 0.0 2.0 0.05
#pragma parameter SHADOW "Pixel shadow" 0.3 0.0 1.0 0.05
#pragma parameter SHADOW_W "Pixel shadow width" 0.2 0.05 0.5 0.01
#pragma parameter FL_FALLOFF "Front-light falloff" 0.16 0.0 0.4 0.02
#pragma parameter FL_HAZE "Front-light haze" 0.06 0.0 0.2 0.01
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
// colour maths at medium precision (fast on the Brick's PowerVR GPU);
// positions are declared HP so the grid stays exact
precision mediump float;
#define COMPAT_PRECISION highp
#define HP highp
#else
#define COMPAT_PRECISION
#define HP
#endif

uniform sampler2D Texture;
uniform COMPAT_PRECISION vec2 TextureSize;
uniform COMPAT_PRECISION vec2 OutputSize;

#ifdef PARAMETER_UNIFORM
uniform COMPAT_PRECISION float FL_BRIGHT;
uniform COMPAT_PRECISION float FL_DARKEN;
uniform COMPAT_PRECISION float GAP;
uniform COMPAT_PRECISION float SOFTEN;
uniform COMPAT_PRECISION float SHADOW;
uniform COMPAT_PRECISION float SHADOW_W;
uniform COMPAT_PRECISION float FL_FALLOFF;
uniform COMPAT_PRECISION float FL_HAZE;
#else
#define FL_BRIGHT 1.0
#define FL_DARKEN 0.5
#define GAP 0.25
#define SOFTEN 1.25
#define SHADOW 0.3
#define SHADOW_W 0.2
#define FL_FALLOFF 0.16
#define FL_HAZE 0.06
#endif

COMPAT_VARYING HP vec2 vTex;

float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

// the lit colour of a (possibly blended) GBA colour on this panel, linear light
vec3 panel(vec3 src) {
    vec3 lin = pow(src, vec3(2.2 + FL_DARKEN));
    lin = clamp(mat3( 0.82,  0.125, 0.195,
                     0.24,  0.665, 0.075,
                    -0.06,  0.21,  0.73) * clamp(lin * 0.94, 0.0, 1.0), 0.0, 1.0);
    // front light scattering lifts black to a cool grey
    vec3 blk = vec3(0.050, 0.056, 0.068);
    vec3 wht = vec3(0.95, 0.955, 0.97);
    return blk + lin * (wht - blk);
}

// what shows in the gap around a lit pixel
vec3 gapColor(vec3 L) {
    vec3 refl = vec3(0.075, 0.082, 0.095);
    return mix(refl, L, 0.30);
}

void main() {
    HP vec2 pos = vTex * TextureSize;                       // in GBA pixels
    HP vec2 stp = TextureSize / max(OutputSize, vec2(1.0)); // GBA pixels per screen pixel

    // At an integer scale (eg. 4x) every edge lands on a screen pixel, so keep
    // edges hard. Otherwise ramp every edge over about SOFTEN screen pixels each
    // side: gaps sit at their true positions with the same darkness, instead of
    // snapping into a 4/5-pixel rhythm that reads as a checkerboard.
    HP vec2 per = 1.0 / stp;
    vec2 non_int = step(vec2(0.02), abs(per - floor(per + 0.5)));
    HP vec2 h = max(SOFTEN * stp * non_int, vec2(1e-4));    // half-width, in GBA pixels
    HP vec2 k = 0.5 / h;                                     // ramp slope

    // One texture read: the GPU's bilinear filter blends the two GBA pixels
    // either side of an edge, steered so the blend only happens within +-h.
    HP vec2 p = pos - 0.5;
    HP vec2 i = floor(p);
    HP vec2 t = p - i;
    vec2 wgt = clamp((t - 0.5) * k + 0.5, 0.0, 1.0);
    vec3 src = COMPAT_TEXTURE(Texture, (i + 0.5 + wgt) / TextureSize).rgb;
    vec3 L = panel(src);

    // gap coverage with linear edge ramps: right edge for x, bottom edge for y
    // (screen up = +y), including the neighbouring pixel's gap near the edges
    HP vec2 f = fract(pos);
    vec2 r0 = clamp(f * k + 0.5, 0.0, 1.0);                  // past this pixel's start
    vec2 r1 = clamp((f - 1.0) * k + 0.5, 0.0, 1.0);          // past this pixel's end
    float gx = clamp((f.x - 1.0 + GAP) * k.x + 0.5, 0.0, 1.0) - r1.x + 1.0 - r0.x;
    float gy = r0.y - clamp((f.y - GAP) * k.y + 0.5, 0.0, 1.0) + r1.y;
    gx = clamp(gx, 0.0, 1.0);
    gy = clamp(gy, 0.0, 1.0);
    float g = gx + gy - gx * gy;
    vec3 col = mix(L, gapColor(L), g);
#if HAS_SHADOW
    // the pixel layer sits above the reflector: a darker neighbour up-left
    // shades a thin strip along each pixel's left and top edges
    HP vec2 cell = floor(pos);
    vec3 cs = COMPAT_TEXTURE(Texture, (cell + 0.5) / TextureSize).rgb;
    vec3 cl = COMPAT_TEXTURE(Texture, (cell + vec2(-0.5, 0.5)) / TextureSize).rgb;
    vec3 cu = COMPAT_TEXTURE(Texture, (cell + vec2(0.5, 1.5)) / TextureSize).rgb;
    float lc = luma(cs);
    float dl = max(0.0, lc - luma(cl));                      // darkness differences, judged on the
    float du = max(0.0, lc - luma(cu));                      // game's colours (cheap, no conversion)
    float sx = r0.x - clamp((f.x - SHADOW_W) * k.x + 0.5, 0.0, 1.0);        // left strip
    float sy = clamp((f.y - 1.0 + SHADOW_W) * k.y + 0.5, 0.0, 1.0) - r1.y;  // top strip
    col *= 1.0 - SHADOW * (1.0 - g) * max(sx * dl, sy * du);
#endif
    // light enters from the top edge and fades down the screen; a faint haze
    // of scattered light sits over everything
    col *= 1.0 - FL_FALLOFF * (1.0 - vTex.y);
    col += FL_HAZE * vec3(0.85, 0.9, 1.0) * (0.6 + 0.4 * vTex.y);
    FragColor = vec4(pow(clamp(col * FL_BRIGHT, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
}
#endif
