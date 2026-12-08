/*
 * BrickedUI LCD response (ghosting), run at the game's own resolution before
 * the LCD shader. Liquid crystals take a few frames to change: each frame the
 * shown image moves only part of the way toward the new one, and pixels going
 * dark move more slowly than pixels going light. Many GBA games flicker sprites
 * every other frame to fake transparency; on a slow LCD that reads as the
 * see-through effect the developers intended, instead of harsh flicker.
 */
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
precision mediump float;
#endif

uniform sampler2D Texture;      // this frame from the game
uniform sampler2D PrevTexture;  // what the panel showed last frame
uniform float RiseRate;         // share of the change shown per frame when getting lighter
uniform float FallRate;         // ... when getting darker (slower)
uniform float HasPrev;
COMPAT_VARYING vec2 vTex;

void main() {
    vec3 c = COMPAT_TEXTURE(Texture, vTex).rgb;
    vec3 p = COMPAT_TEXTURE(PrevTexture, vTex).rgb;
    vec3 rate = mix(vec3(FallRate), vec3(RiseRate), step(p, c));
    vec3 o = p + (c - p) * rate;
    FragColor = vec4(mix(c, o, HasPrev), 1.0);
}
#endif
