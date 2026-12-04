#include "brickedui_theme.h"
#include "defines.h"
#include "api.h"
#include "utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define BRICKED_STATUS_FILE SHARED_USERDATA_PATH "/.minui/bricked_status.txt"
#define BRICKED_PREFS_FILE  SHARED_USERDATA_PATH "/.minui/bricked_prefs.txt"
#define BRICKED_MAX_STATUS  256
#define BRICKED_ART_CACHE   10
#define BRICKED_MAX_SPARKS  24

typedef struct {
	const char* name;
	uint32_t bg, dots, floor, floorLine, bar, barLine;
	uint32_t ink, muted, accent, accentHi, shadow;
	int cncLines;
} BrickedTheme;

static const BrickedTheme THEMES[BRICKED_THEME_COUNT] = {
	{ "Hammer Metal", 0xDFE3E7, 0xCDD3DA, 0xD1D6DC, 0xB2BAC4, 0xECEFF2, 0xAEB6C0, 0x1E2228, 0x565E6A, 0x22A062, 0x42D88A, 0x9FA8B4, 1 },
	{ "GBA Indigo",   0xE7ECF3, 0xD1DBE8, 0xDBE3EE, 0xC1CDDC, 0xF5F7FB, 0xBEC8D8, 0x1D2334, 0x5E6B82, 0x4A44A8, 0x7872D8, 0xB3C0D2, 0 },
	{ "Spice Orange", 0xF5EFE6, 0xE5D9C8, 0xECE2D4, 0xD6C6B0, 0xFAF6F0, 0xD4C4AE, 0x2C221C, 0x7A6858, 0xE25A18, 0xFF8A48, 0xCBBBA6, 0 },
	{ "Famicom",      0xF4EEE0, 0xE4DAC4, 0xEBE2CE, 0xD2C4A6, 0xFAF6EC, 0xD0C09E, 0x2C181E, 0x785A60, 0x9C1C34, 0xD44860, 0xC8B896, 0 }
};

typedef struct {
	char path[256];
	BrickedStatusTag tag;
} StatusEntry;

typedef struct {
	char path[512];
	SDL_Surface* surf;
	uint32_t used_tick;
} ArtCacheSlot;

typedef struct {
	float x, y, vx, vy;
	int life;
	uint32_t col;
} Spark;

static StatusEntry status_db[BRICKED_MAX_STATUS];
static int status_count = 0;
static ArtCacheSlot art_cache[BRICKED_ART_CACHE];
static uint32_t art_cache_clock = 0;

static BrickedThemeId cur_theme = BRICKED_THEME_HAMMER;
static int sfx_enabled = 1;

static SDL_Surface* gba_fb = NULL;
static SDL_Surface* bezel_surf = NULL;
static int bezel_tried = 0;

// 60fps animation state (matches brickedui_demo_v5_hammer.html)
static uint32_t anim_tick = 0;
static float shelf_pos = 0.0f;
static float shelf_vel = 0.0f;
static float gloss_sweep = 1.0f;
static int sparkle_tick = 0;
static float slots_slide = 1.0f;
static int last_selected_seen = -1;
static Spark sparks[BRICKED_MAX_SPARKS];
static int spark_count = 0;

// SDL2 Audio device for synthesized UI SFX
static SDL_AudioDeviceID sfx_dev = 0;

// ---------------------------------------------------------------------------
// Synthesized UI SFX (16-bit mono 44100 Hz PCM via SDL_QueueAudio)
// ---------------------------------------------------------------------------
static void ensureAudioDev(void) {
	if (!sfx_enabled || sfx_dev) return;
	if (!(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO)) {
		if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return;
	}
	SDL_AudioSpec want, have;
	memset(&want, 0, sizeof(want));
	want.freq = 44100;
	want.format = AUDIO_S16SYS;
	want.channels = 1;
	want.samples = 512;
	sfx_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
	if (sfx_dev) SDL_PauseAudioDevice(sfx_dev, 0);
}

void BrickedUI_audioQuit(void) {
	if (sfx_dev) {
		SDL_ClearQueuedAudio(sfx_dev);
		SDL_CloseAudioDevice(sfx_dev);
		sfx_dev = 0;
	}
}

static void mixTone(int16_t* buf, int total_samples, float start_s, float dur_s,
                    float f0, float f1, float vol, int tri) {
	const float sr = 44100.0f;
	int i0 = (int)(start_s * sr);
	int n  = (int)(dur_s * sr);
	if (i0 < 0) i0 = 0;
	if (i0 + n > total_samples) n = total_samples - i0;
	if (n <= 0) return;
	float phase = 0.0f;
	for (int i = 0; i < n; i++) {
		float t = (float)i / (float)n;
		float freq = f0 + (f1 - f0) * t;
		float env = (i < 200) ? ((float)i / 200.0f) : expf(-4.5f * t);
		phase += (2.0f * (float)M_PI * freq) / sr;
		float s = tri ? (2.0f / (float)M_PI) * asinf(sinf(phase)) : sinf(phase);
		int32_t v = (int32_t)buf[i0 + i] + (int32_t)(s * env * vol * 32767.0f);
		if (v > 32767) v = 32767;
		if (v < -32768) v = -32768;
		buf[i0 + i] = (int16_t)v;
	}
}

void BrickedUI_playSFX(BrickedSfxId sfx) {
	if (!sfx_enabled) return;
	ensureAudioDev();
	if (!sfx_dev) return;

	int total = 44100 / 3; // up to ~333 ms buffer
	int16_t* pcm = calloc((size_t)total, sizeof(int16_t));
	if (!pcm) return;

	switch (sfx) {
		case BRICKED_SFX_FLICK_NEXT:
			mixTone(pcm, total, 0.000f, 0.028f, 1060.0f, 424.0f, 0.14f, 1);
			mixTone(pcm, total, 0.004f, 0.032f, 1396.9f, 1396.9f, 0.07f, 0);
			total = 44100 / 20;
			break;
		case BRICKED_SFX_FLICK_PREV:
			mixTone(pcm, total, 0.000f, 0.028f, 940.0f, 376.0f, 0.14f, 1);
			mixTone(pcm, total, 0.004f, 0.032f, 1174.7f, 1174.7f, 0.07f, 0);
			total = 44100 / 20;
			break;
		case BRICKED_SFX_FLIP:
			mixTone(pcm, total, 0.000f, 0.028f, 680.0f, 272.0f, 0.15f, 1);
			mixTone(pcm, total, 0.015f, 0.055f, 987.77f, 987.77f, 0.10f, 0);
			total = 44100 / 12;
			break;
		case BRICKED_SFX_TAB:
			mixTone(pcm, total, 0.000f, 0.026f, 740.0f, 300.0f, 0.14f, 1);
			mixTone(pcm, total, 0.010f, 0.050f, 784.0f, 784.0f, 0.10f, 1);
			mixTone(pcm, total, 0.035f, 0.060f, 1046.5f, 1046.5f, 0.10f, 0);
			total = 44100 / 9;
			break;
		case BRICKED_SFX_LAUNCH:
			mixTone(pcm, total, 0.000f, 0.030f, 400.0f, 180.0f, 0.18f, 1);
			mixTone(pcm, total, 0.040f, 0.028f, 860.0f, 344.0f, 0.12f, 1);
			mixTone(pcm, total, 0.050f, 0.070f, 659.25f, 659.25f, 0.13f, 1);
			mixTone(pcm, total, 0.095f, 0.080f, 987.77f, 987.77f, 0.13f, 1);
			mixTone(pcm, total, 0.140f, 0.140f, 1318.5f, 1318.5f, 0.13f, 0);
			mixTone(pcm, total, 0.180f, 0.150f, 1975.5f, 1975.5f, 0.09f, 0);
			break;
		case BRICKED_SFX_SHRINK:
			mixTone(pcm, total, 0.000f, 0.026f, 720.0f, 290.0f, 0.15f, 1);
			mixTone(pcm, total, 0.010f, 0.060f, 880.0f, 880.0f, 0.12f, 0);
			mixTone(pcm, total, 0.055f, 0.110f, 587.33f, 587.33f, 0.12f, 1);
			total = 44100 / 5;
			break;
		case BRICKED_SFX_RESUME:
			mixTone(pcm, total, 0.000f, 0.026f, 520.0f, 210.0f, 0.15f, 1);
			mixTone(pcm, total, 0.010f, 0.060f, 587.33f, 587.33f, 0.12f, 1);
			mixTone(pcm, total, 0.055f, 0.140f, 1174.66f, 1174.66f, 0.13f, 0);
			total = 44100 / 4;
			break;
		case BRICKED_SFX_PAUSE_OPEN:
			mixTone(pcm, total, 0.000f, 0.025f, 980.0f, 392.0f, 0.14f, 1);
			mixTone(pcm, total, 0.020f, 0.070f, 1046.5f, 1046.5f, 0.10f, 0);
			total = 44100 / 9;
			break;
		case BRICKED_SFX_QUIT:
			mixTone(pcm, total, 0.000f, 0.026f, 460.0f, 190.0f, 0.14f, 1);
			mixTone(pcm, total, 0.010f, 0.070f, 523.25f, 523.25f, 0.11f, 1);
			mixTone(pcm, total, 0.060f, 0.140f, 329.63f, 329.63f, 0.11f, 0);
			total = 44100 / 4;
			break;
		case BRICKED_SFX_BACK:
			mixTone(pcm, total, 0.000f, 0.025f, 600.0f, 240.0f, 0.14f, 1);
			mixTone(pcm, total, 0.008f, 0.050f, 523.25f, 523.25f, 0.11f, 1);
			mixTone(pcm, total, 0.040f, 0.080f, 392.0f, 392.0f, 0.10f, 0);
			total = 44100 / 7;
			break;
		case BRICKED_SFX_TOGGLE:
			mixTone(pcm, total, 0.000f, 0.025f, 880.0f, 352.0f, 0.14f, 1);
			mixTone(pcm, total, 0.010f, 0.045f, 1174.7f, 1174.7f, 0.10f, 0);
			total = 44100 / 12;
			break;
		case BRICKED_SFX_BOOT:
			mixTone(pcm, total, 0.020f, 0.080f, 1046.5f, 1046.5f, 0.14f, 1);
			mixTone(pcm, total, 0.110f, 0.220f, 2093.0f, 2093.0f, 0.16f, 0);
			mixTone(pcm, total, 0.130f, 0.200f, 1567.98f, 1567.98f, 0.10f, 1);
			break;
	}
	SDL_ClearQueuedAudio(sfx_dev);
	SDL_QueueAudio(sfx_dev, pcm, (Uint32)(total * sizeof(int16_t)));
	free(pcm);
}

// ---------------------------------------------------------------------------
// Exact 5x7 variable-width pixel font from brickedui_demo_v5_hammer.html
// ---------------------------------------------------------------------------
typedef struct { uint8_t w; const char* rows[8]; } VwfGlyph;

static const VwfGlyph* getGlyph(unsigned char ch) {
	static const VwfGlyph g_sp = { 3, { NULL } };
	static const VwfGlyph g_A  = { 5, { " 111 ","10001","10001","11111","10001","10001","10001", NULL } };
	static const VwfGlyph g_B  = { 5, { "1111 ","10001","10001","1111 ","10001","10001","1111 ", NULL } };
	static const VwfGlyph g_C  = { 5, { " 111 ","10001","10000","10000","10000","10001"," 111 ", NULL } };
	static const VwfGlyph g_D  = { 5, { "1111 ","10001","10001","10001","10001","10001","1111 ", NULL } };
	static const VwfGlyph g_E  = { 4, { "1111","1000","1000","111 ","1000","1000","1111", NULL } };
	static const VwfGlyph g_F  = { 4, { "1111","1000","1000","111 ","1000","1000","1000", NULL } };
	static const VwfGlyph g_G  = { 5, { " 111 ","10001","10000","10111","10001","10001"," 1111", NULL } };
	static const VwfGlyph g_H  = { 5, { "10001","10001","10001","11111","10001","10001","10001", NULL } };
	static const VwfGlyph g_I  = { 3, { "111"," 1 "," 1 "," 1 "," 1 "," 1 ","111", NULL } };
	static const VwfGlyph g_J  = { 4, { " 111","  10","  10","  10","1010","1010"," 100", NULL } };
	static const VwfGlyph g_K  = { 5, { "10001","10010","10100","11000","10100","10010","10001", NULL } };
	static const VwfGlyph g_L  = { 4, { "1000","1000","1000","1000","1000","1000","1111", NULL } };
	static const VwfGlyph g_M  = { 5, { "10001","11011","10101","10101","10001","10001","10001", NULL } };
	static const VwfGlyph g_N  = { 5, { "10001","11001","10101","10011","10001","10001","10001", NULL } };
	static const VwfGlyph g_O  = { 5, { " 111 ","10001","10001","10001","10001","10001"," 111 ", NULL } };
	static const VwfGlyph g_P  = { 5, { "1111 ","10001","10001","1111 ","10000","10000","10000", NULL } };
	static const VwfGlyph g_Q  = { 5, { " 111 ","10001","10001","10001","10101","10010"," 1101", NULL } };
	static const VwfGlyph g_R  = { 5, { "1111 ","10001","10001","1111 ","10100","10010","10001", NULL } };
	static const VwfGlyph g_S  = { 5, { " 1111","10000","10000"," 111 ","00001","00001","1111 ", NULL } };
	static const VwfGlyph g_T  = { 5, { "11111","00100","00100","00100","00100","00100","00100", NULL } };
	static const VwfGlyph g_U  = { 5, { "10001","10001","10001","10001","10001","10001"," 111 ", NULL } };
	static const VwfGlyph g_V  = { 5, { "10001","10001","10001","10001","10001","01010","00100", NULL } };
	static const VwfGlyph g_W  = { 5, { "10001","10001","10001","10101","10101","11011","10001", NULL } };
	static const VwfGlyph g_X  = { 5, { "10001","10001","01010","00100","01010","10001","10001", NULL } };
	static const VwfGlyph g_Y  = { 5, { "10001","10001","01010","00100","00100","00100","00100", NULL } };
	static const VwfGlyph g_Z  = { 5, { "11111","00001","00010","00100","01000","10000","11111", NULL } };
	static const VwfGlyph g_a  = { 4, { "    ","    "," 11 ","0001"," 111","1001"," 111", NULL } };
	static const VwfGlyph g_b  = { 4, { "1000","1000","111 ","1001","1001","1001","111 ", NULL } };
	static const VwfGlyph g_c  = { 4, { "    ","    "," 111","1000","1000","1000"," 111", NULL } };
	static const VwfGlyph g_d  = { 4, { "0001","0001"," 111","1001","1001","1001"," 111", NULL } };
	static const VwfGlyph g_e  = { 4, { "    ","    "," 11 ","1001","1111","1000"," 111", NULL } };
	static const VwfGlyph g_f  = { 3, { " 11","100","111","100","100","100","100", NULL } };
	static const VwfGlyph g_g  = { 4, { "    ","    "," 111","1001","1001"," 111","0001"," 11 " } };
	static const VwfGlyph g_h  = { 4, { "1000","1000","111 ","1001","1001","1001","1001", NULL } };
	static const VwfGlyph g_i  = { 2, { "1 ","  ","1 ","1 ","1 ","1 ","1 ", NULL } };
	static const VwfGlyph g_j  = { 3, { " 1 ","   "," 1 "," 1 "," 1 "," 1 ","11 ","10 " } };
	static const VwfGlyph g_k  = { 4, { "1000","1000","1001","1010","1100","1010","1001", NULL } };
	static const VwfGlyph g_l  = { 2, { "1 ","1 ","1 ","1 ","1 ","1 ","11", NULL } };
	static const VwfGlyph g_m  = { 5, { "     ","     ","1101 ","10101","10101","10101","10101", NULL } };
	static const VwfGlyph g_n  = { 4, { "    ","    ","111 ","1001","1001","1001","1001", NULL } };
	static const VwfGlyph g_o  = { 4, { "    ","    "," 11 ","1001","1001","1001"," 11 ", NULL } };
	static const VwfGlyph g_p  = { 4, { "    ","    ","111 ","1001","1001","111 ","1000","1000" } };
	static const VwfGlyph g_q  = { 4, { "    ","    "," 111","1001","1001"," 111","0001","0001" } };
	static const VwfGlyph g_r  = { 3, { "   ","   ","111","100","100","100","100", NULL } };
	static const VwfGlyph g_s  = { 4, { "    ","    "," 111","1000"," 11 ","0001","111 ", NULL } };
	static const VwfGlyph g_t  = { 3, { " 1 "," 1 ","111"," 1 "," 1 "," 1 "," 11", NULL } };
	static const VwfGlyph g_u  = { 4, { "    ","    ","1001","1001","1001","1001"," 111", NULL } };
	static const VwfGlyph g_v  = { 5, { "     ","     ","10001","10001","10001","01010","00100", NULL } };
	static const VwfGlyph g_w  = { 5, { "     ","     ","10001","10101","10101","10101"," 101 ", NULL } };
	static const VwfGlyph g_x  = { 4, { "    ","    ","1001","0110","0110","1001","1001", NULL } };
	static const VwfGlyph g_y  = { 4, { "    ","    ","1001","1001","1001"," 111","0001"," 11 " } };
	static const VwfGlyph g_z  = { 4, { "    ","    ","1111","0010","0100","1000","1111", NULL } };
	static const VwfGlyph g_0  = { 4, { "1111","1001","1011","1101","1001","1001","1111", NULL } };
	static const VwfGlyph g_1  = { 3, { " 1 ","11 "," 1 "," 1 "," 1 "," 1 ","111", NULL } };
	static const VwfGlyph g_2  = { 4, { "1111","0001","0001","1111","1000","1000","1111", NULL } };
	static const VwfGlyph g_3  = { 4, { "1111","0001","0001","0111","0001","0001","1111", NULL } };
	static const VwfGlyph g_4  = { 4, { "1001","1001","1001","1111","0001","0001","0001", NULL } };
	static const VwfGlyph g_5  = { 4, { "1111","1000","1000","1111","0001","0001","1111", NULL } };
	static const VwfGlyph g_6  = { 4, { "1111","1000","1000","1111","1001","1001","1111", NULL } };
	static const VwfGlyph g_7  = { 4, { "1111","0001","0001","0010","0010","0010","0010", NULL } };
	static const VwfGlyph g_8  = { 4, { "1111","1001","1001","1111","1001","1001","1111", NULL } };
	static const VwfGlyph g_9  = { 4, { "1111","1001","1001","1111","0001","0001","1111", NULL } };
	static const VwfGlyph g_co = { 2, { "  ","  ","1 ","  ","  ","1 ","  ", NULL } };
	static const VwfGlyph g_dt = { 2, { "  ","  ","  ","  ","  ","  ","1 ", NULL } };
	static const VwfGlyph g_md = { 2, { "  ","  ","  ","1 ","  ","  ","  ", NULL } };
	static const VwfGlyph g_hy = { 3, { "   ","   ","   ","111","   ","   ","   ", NULL } };
	static const VwfGlyph g_sl = { 4, { "0001","0001","0010","0100","0100","1000","1000", NULL } };
	static const VwfGlyph g_ex = { 2, { "1 ","1 ","1 ","1 ","1 ","  ","1 ", NULL } };
	static const VwfGlyph g_ap = { 2, { "1 ","1 ","  ","  ","  ","  ","  ", NULL } };
	static const VwfGlyph g_lp = { 2, { " 1","1 ","1 ","1 ","1 ","1 "," 1", NULL } };
	static const VwfGlyph g_rp = { 2, { "1 "," 1"," 1"," 1"," 1"," 1","1 ", NULL } };
	static const VwfGlyph g_am = { 5, { " 110 ","10010"," 110 ","10101","10010","10010"," 1101", NULL } };

	switch (ch) {
		case 'A': return &g_A; case 'B': return &g_B; case 'C': return &g_C; case 'D': return &g_D;
		case 'E': return &g_E; case 'F': return &g_F; case 'G': return &g_G; case 'H': return &g_H;
		case 'I': return &g_I; case 'J': return &g_J; case 'K': return &g_K; case 'L': return &g_L;
		case 'M': return &g_M; case 'N': return &g_N; case 'O': return &g_O; case 'P': return &g_P;
		case 'Q': return &g_Q; case 'R': return &g_R; case 'S': return &g_S; case 'T': return &g_T;
		case 'U': return &g_U; case 'V': return &g_V; case 'W': return &g_W; case 'X': return &g_X;
		case 'Y': return &g_Y; case 'Z': return &g_Z;
		case 'a': return &g_a; case 'b': return &g_b; case 'c': return &g_c; case 'd': return &g_d;
		case 'e': return &g_e; case 'f': return &g_f; case 'g': return &g_g; case 'h': return &g_h;
		case 'i': return &g_i; case 'j': return &g_j; case 'k': return &g_k; case 'l': return &g_l;
		case 'm': return &g_m; case 'n': return &g_n; case 'o': return &g_o; case 'p': return &g_p;
		case 'q': return &g_q; case 'r': return &g_r; case 's': return &g_s; case 't': return &g_t;
		case 'u': return &g_u; case 'v': return &g_v; case 'w': return &g_w; case 'x': return &g_x;
		case 'y': return &g_y; case 'z': return &g_z;
		case '0': return &g_0; case '1': return &g_1; case '2': return &g_2; case '3': return &g_3;
		case '4': return &g_4; case '5': return &g_5; case '6': return &g_6; case '7': return &g_7;
		case '8': return &g_8; case '9': return &g_9;
		case ':': return &g_co; case '.': return &g_dt; case '*': return &g_md;
		case '-': return &g_hy; case '/': return &g_sl; case '!': return &g_ex;
		case '\'': return &g_ap; case '(': return &g_lp; case ')': return &g_rp;
		case '&': return &g_am; case ',': return &g_dt;
		default: return &g_sp;
	}
}

static inline Uint32 rgb24(SDL_Surface* s, uint32_t hex) {
	return SDL_MapRGBA(s->format, (hex >> 16) & 0xFF, (hex >> 8) & 0xFF, hex & 0xFF, 255);
}

static inline void fillRect(SDL_Surface* s, int x, int y, int w, int h, uint32_t hex) {
	if (w <= 0 || h <= 0) return;
	SDL_Rect r = { x, y, w, h };
	SDL_FillRect(s, &r, rgb24(s, hex));
}

// Fast software alpha blend onto 32-bit ARGB8888 240x160 buffer
static void blendRect(SDL_Surface* s, int x, int y, int w, int h, uint32_t hex, uint8_t alpha) {
	if (!s || w <= 0 || h <= 0 || alpha == 0) return;
	if (x < 0) { w += x; x = 0; }
	if (y < 0) { h += y; y = 0; }
	if (x + w > s->w) w = s->w - x;
	if (y + h > s->h) h = s->h - y;
	if (w <= 0 || h <= 0) return;
	uint32_t sr = (hex >> 16) & 0xFF, sg = (hex >> 8) & 0xFF, sb = hex & 0xFF;
	uint32_t inv = 255 - alpha;
	uint32_t* px = (uint32_t*)s->pixels;
	int pitch = s->pitch / 4;
	for (int yy = y; yy < y + h; yy++) {
		uint32_t* row = px + yy * pitch + x;
		for (int xx = 0; xx < w; xx++) {
			uint32_t d = row[xx];
			uint32_t dr = (d >> 16) & 0xFF, dg = (d >> 8) & 0xFF, db = d & 0xFF;
			uint32_t rr = (sr * alpha + dr * inv) >> 8;
			uint32_t rg = (sg * alpha + dg * inv) >> 8;
			uint32_t rb = (sb * alpha + db * inv) >> 8;
			row[xx] = 0xFF000000u | (rr << 16) | (rg << 8) | rb;
		}
	}
}

static float easeOutBack(float t) {
	const float c1 = 1.55f, c3 = c1 + 1.0f;
	float u = t - 1.0f;
	return 1.0f + c3 * u * u * u + c1 * u * u;
}

static int measureVWF(const char* str, int bold) {
	if (!str || !str[0]) return 0;
	int w = 0;
	for (const unsigned char* p = (const unsigned char*)str; *p; p++) {
		if (*p == 0xC3 && *(p + 1) == 0xA9) { w += 4 + (bold ? 2 : 1); p++; continue; }
		if (*p == 0xC2 && *(p + 1) == 0xB7) { w += 2 + (bold ? 2 : 1); p++; continue; }
		w += getGlyph(*p)->w + (bold ? 2 : 1);
	}
	return w > 0 ? (w - 1) : 0;
}

static void drawVWF(SDL_Surface* s, const char* str, int x, int y, uint32_t hex, int bold) {
	if (!s || !str) return;
	int cx = x;
	Uint32 col = rgb24(s, hex);
	for (const unsigned char* p = (const unsigned char*)str; *p; p++) {
		unsigned char ch = *p;
		if (ch == 0xC3 && *(p + 1) == 0xA9) { ch = 'e'; p++; }
		else if (ch == 0xC2 && *(p + 1) == 0xB7) { ch = '*'; p++; }
		else if (ch >= 0x80) continue;
		const VwfGlyph* gl = getGlyph(ch);
		for (int r = 0; r < 8 && gl->rows[r]; r++) {
			const char* row = gl->rows[r];
			for (int c = 0; row[c]; c++) {
				if (row[c] == '1') {
					SDL_Rect px = { cx + c, y + r, bold ? 2 : 1, 1 };
					SDL_FillRect(s, &px, col);
				}
			}
		}
		cx += gl->w + (bold ? 2 : 1);
	}
}

static void drawVWFClipped(SDL_Surface* s, const char* str, int x, int y, int maxW, uint32_t hex, int bold) {
	if (!str) return;
	if (measureVWF(str, bold) <= maxW) { drawVWF(s, str, x, y, hex, bold); return; }
	char buf[128];
	strncpy(buf, str, sizeof(buf) - 1); buf[sizeof(buf) - 1] = '\0';
	int len = (int)strlen(buf);
	while (len > 1) {
		buf[len] = '\0';
		char tmp[132];
		snprintf(tmp, sizeof(tmp), "%s..", buf);
		if (measureVWF(tmp, bold) <= maxW) { drawVWF(s, tmp, x, y, hex, bold); return; }
		len--;
	}
	drawVWF(s, "..", x, y, hex, bold);
}

static void drawDisplayTitle(SDL_Surface* s, const char* text, int cx, int y, uint32_t fill, uint32_t outline, uint32_t accentShadow) {
	char buf[64];
	strncpy(buf, text ? text : "", sizeof(buf) - 1); buf[sizeof(buf) - 1] = '\0';
	int len = (int)strlen(buf);
	while (len > 1 && measureVWF(buf, 1) > 224) buf[--len] = '\0';
	int tw = measureVWF(buf, 1), x = cx - tw / 2;
	drawVWF(s, buf, x + 1, y + 2, accentShadow, 1);
	drawVWF(s, buf, x - 1, y,     outline, 1);
	drawVWF(s, buf, x + 1, y,     outline, 1);
	drawVWF(s, buf, x,     y - 1, outline, 1);
	drawVWF(s, buf, x,     y + 1, outline, 1);
	drawVWF(s, buf, x + 1, y + 1, outline, 1);
	drawVWF(s, buf, x,     y,     fill, 1);
}

static void pxNotchedRect(SDL_Surface* s, int x, int y, int w, int h, uint32_t hex) {
	if (w < 4 || h < 4) { fillRect(s, x, y, w, h, hex); return; }
	fillRect(s, x + 2, y,     w - 4, h,     hex);
	fillRect(s, x + 1, y + 1, w - 2, h - 2, hex);
	fillRect(s, x,     y + 2, w,     h - 4, hex);
}

static void drawSculptedFrame(SDL_Surface* s, int x, int y, int w, int h, uint32_t border, uint32_t fill, uint32_t hi, uint32_t shade) {
	pxNotchedRect(s, x, y, w, h, border);
	pxNotchedRect(s, x + 1, y + 1, w - 2, h - 2, shade);
	fillRect(s, x + 2, y + 1, w - 4, 1, hi);
	fillRect(s, x + 1, y + 2, 1, h - 4, hi);
	pxNotchedRect(s, x + 2, y + 2, w - 4, h - 4, fill);
	fillRect(s, x + 3, y + 3, 1, 1, shade);
	fillRect(s, x + w - 4, y + 3, 1, 1, shade);
	fillRect(s, x + 3, y + h - 4, 1, 1, shade);
	fillRect(s, x + w - 4, y + h - 4, 1, 1, shade);
}

static void drawMiniCartIcon(SDL_Surface* s, int x, int y, uint32_t shellCol, uint32_t lipCol, int active) {
	fillRect(s, x, y, 9, 9, 0x1C2026);
	fillRect(s, x + 1, y + 1, 7, 7, shellCol);
	fillRect(s, x + 1, y + 1, 7, 2, lipCol);
	fillRect(s, x + 2, y + 4, 5, 3, active ? 0xFFFFFF : 0xDCE2EA);
}

static void drawSparkle(SDL_Surface* s, int cx, int cy, int sz) {
	fillRect(s, cx - sz, cy, sz * 2 + 1, 1, 0xFFFFFF);
	fillRect(s, cx, cy - sz, 1, sz * 2 + 1, 0xFFFFFF);
	if (sz >= 3) {
		fillRect(s, cx - 1, cy - 1, 3, 3, 0xFFF088);
		fillRect(s, cx, cy, 1, 1, 0xFFFFFF);
	}
}

static void spawnSparks(float x, float y, uint32_t col, int count) {
	for (int i = 0; i < count && spark_count < BRICKED_MAX_SPARKS; i++) {
		float a = (2.0f * (float)M_PI * i) / (float)count + ((float)(rand() % 100) / 200.0f - 0.25f);
		float sp = 0.8f + ((float)(rand() % 100) / 70.0f);
		sparks[spark_count++] = (Spark){ x, y, cosf(a) * sp, sinf(a) * sp - 0.4f, 13 + (rand() % 8), col };
	}
}

static void updateSparks(SDL_Surface* s) {
	for (int i = spark_count - 1; i >= 0; i--) {
		Spark* p = &sparks[i];
		p->x += p->vx; p->y += p->vy; p->vy += 0.08f; p->life--;
		int sz = p->life > 8 ? 2 : 1;
		fillRect(s, (int)p->x, (int)p->y, sz, sz, p->col);
		if (p->life <= 0) sparks[i] = sparks[--spark_count];
	}
}

static uint32_t pickGameMood(const char* title, uint32_t* lightOut, uint32_t* shellOut, uint32_t* lipOut) {
	const BrickedTheme* th = &THEMES[cur_theme];
	uint32_t mood = th->accent, light = 0xBCECD2, shell = 0x464A52, lip = 0x626874;
	if (cur_theme == BRICKED_THEME_INDIGO) light = 0xCBD6F2;
	else if (cur_theme == BRICKED_THEME_SPICE) light = 0xF4D8BE;
	else if (cur_theme == BRICKED_THEME_FAMICOM) light = 0xF0C8CE;

	if (title) {
		if (strstr(title, "Emerald") || strstr(title, "LeafGreen") || strstr(title, "Minish") || strstr(title, "Zelda")) {
			mood = 0x209858; light = 0xBCECD2; shell = 0x1C884C; lip = 0x34B86C;
		} else if (strstr(title, "Fire Emblem") || strstr(title, "Sapphire") || strstr(title, "Metroid") || strstr(title, "Mega Man")) {
			mood = 0x2E58B8; light = 0xC4D8F8; shell = 0x304C8A; lip = 0x4C70BA;
		} else if (strstr(title, "Golden Sun") || strstr(title, "Advance Wars") || strstr(title, "Mario")) {
			mood = 0xD4681C; light = 0xF6D8B4; shell = 0x464A52; lip = 0x626874;
		} else if (strstr(title, "Mother") || strstr(title, "Ruby") || strstr(title, "FireRed") || strstr(title, "Castlevania")) {
			mood = 0xCC2830; light = 0xF6C4C8; shell = 0x9A2028; lip = 0xC83C44;
		}
	}
	if (lightOut) *lightOut = light;
	if (shellOut) *shellOut = shell;
	if (lipOut)   *lipOut = lip;
	return mood;
}

static void clearArtCache(void) {
	for (int i = 0; i < BRICKED_ART_CACHE; i++) {
		if (art_cache[i].surf) { SDL_FreeSurface(art_cache[i].surf); art_cache[i].surf = NULL; }
		art_cache[i].path[0] = '\0'; art_cache[i].used_tick = 0;
	}
}

static SDL_Surface* getCachedArt(const char* art_path) {
	if (!art_path || !art_path[0] || !exists((char*)art_path)) return NULL;
	art_cache_clock++;
	for (int i = 0; i < BRICKED_ART_CACHE; i++) {
		if (art_cache[i].surf && strcmp(art_cache[i].path, art_path) == 0) {
			art_cache[i].used_tick = art_cache_clock;
			return art_cache[i].surf;
		}
	}
	int victim = 0; uint32_t oldest = UINT32_MAX;
	for (int i = 0; i < BRICKED_ART_CACHE; i++) {
		if (!art_cache[i].surf) { victim = i; break; }
		if (art_cache[i].used_tick < oldest) { oldest = art_cache[i].used_tick; victim = i; }
	}
	if (art_cache[victim].surf) { SDL_FreeSurface(art_cache[victim].surf); art_cache[victim].surf = NULL; }
	SDL_Surface* raw = IMG_Load(art_path);
	if (!raw) return NULL;
	SDL_Surface* conv = gba_fb ? SDL_ConvertSurfaceFormat(raw, gba_fb->format->format, 0) : NULL;
	if (conv) { SDL_FreeSurface(raw); raw = conv; }
	strncpy(art_cache[victim].path, art_path, sizeof(art_cache[victim].path) - 1);
	art_cache[victim].path[sizeof(art_cache[victim].path) - 1] = '\0';
	art_cache[victim].surf = raw;
	art_cache[victim].used_tick = art_cache_clock;
	return raw;
}

static void loadPrefs(void) {
	FILE* f = fopen(BRICKED_PREFS_FILE, "r");
	if (!f) return;
	int t = 0, s = 1;
	if (fscanf(f, "%d %d", &t, &s) >= 1) {
		if (t >= 0 && t < BRICKED_THEME_COUNT) cur_theme = (BrickedThemeId)t;
		sfx_enabled = s ? 1 : 0;
	}
	fclose(f);
}

static void savePrefs(void) {
	FILE* f = fopen(BRICKED_PREFS_FILE, "w");
	if (!f) return;
	fprintf(f, "%d %d\n", (int)cur_theme, sfx_enabled ? 1 : 0);
	fclose(f);
}

static void loadStatusDB(void) {
	status_count = 0;
	FILE* f = fopen(BRICKED_STATUS_FILE, "r");
	if (!f) return;
	char line[300];
	while (fgets(line, sizeof(line), f) && status_count < BRICKED_MAX_STATUS) {
		trimTrailingNewlines(line);
		char* tab = strchr(line, '\t');
		if (!tab) continue;
		*tab = '\0';
		strncpy(status_db[status_count].path, line, sizeof(status_db[status_count].path) - 1);
		status_db[status_count].tag = (BrickedStatusTag)atoi(tab + 1);
		status_count++;
	}
	fclose(f);
}

static void saveStatusDB(void) {
	FILE* f = fopen(BRICKED_STATUS_FILE, "w");
	if (!f) return;
	for (int i = 0; i < status_count; i++) {
		if (status_db[i].tag != BRICKED_STATUS_NONE)
			fprintf(f, "%s\t%d\n", status_db[i].path, (int)status_db[i].tag);
	}
	fclose(f);
}

void BrickedUI_init(void) {
	memset(art_cache, 0, sizeof(art_cache));
	if (!gba_fb) gba_fb = SDL_CreateRGBSurfaceWithFormat(0, 240, 160, 32, SDL_PIXELFORMAT_ARGB8888);
	loadPrefs();
	loadStatusDB();
}

void BrickedUI_quit(void) {
	BrickedUI_audioQuit();
	savePrefs();
	saveStatusDB();
	clearArtCache();
	if (gba_fb) { SDL_FreeSurface(gba_fb); gba_fb = NULL; }
	if (bezel_surf) { SDL_FreeSurface(bezel_surf); bezel_surf = NULL; }
}

int  BrickedUI_getSfxEnabled(void) { return sfx_enabled; }
void BrickedUI_setSfxEnabled(int enabled) {
	sfx_enabled = enabled ? 1 : 0;
	if (!sfx_enabled) BrickedUI_audioQuit();
	savePrefs();
}
BrickedThemeId BrickedUI_getTheme(void) { return cur_theme; }
void BrickedUI_cycleTheme(void) {
	cur_theme = (BrickedThemeId)((cur_theme + 1) % BRICKED_THEME_COUNT);
	savePrefs();
}
const char* BrickedUI_getThemeName(BrickedThemeId id) {
	return (id >= 0 && id < BRICKED_THEME_COUNT) ? THEMES[id].name : THEMES[0].name;
}

BrickedStatusTag BrickedUI_getStatusTag(const char* rom_path) {
	if (!rom_path) return BRICKED_STATUS_NONE;
	for (int i = 0; i < status_count; i++)
		if (strcmp(status_db[i].path, rom_path) == 0) return status_db[i].tag;
	return BRICKED_STATUS_NONE;
}

BrickedStatusTag BrickedUI_cycleStatusTag(const char* rom_path) {
	if (!rom_path) return BRICKED_STATUS_NONE;
	for (int i = 0; i < status_count; i++) {
		if (strcmp(status_db[i].path, rom_path) == 0) {
			status_db[i].tag = (BrickedStatusTag)((status_db[i].tag + 1) % BRICKED_STATUS_COUNT);
			saveStatusDB();
			return status_db[i].tag;
		}
	}
	if (status_count < BRICKED_MAX_STATUS) {
		strncpy(status_db[status_count].path, rom_path, sizeof(status_db[status_count].path) - 1);
		status_db[status_count].tag = BRICKED_STATUS_PLAYING;
		status_count++;
		saveStatusDB();
		return BRICKED_STATUS_PLAYING;
	}
	return BRICKED_STATUS_NONE;
}

const char* BrickedUI_statusTagLabel(BrickedStatusTag tag) {
	switch (tag) {
		case BRICKED_STATUS_PLAYING: return "PLAYING";
		case BRICKED_STATUS_BEATEN:  return "BEATEN";
		case BRICKED_STATUS_BACKLOG: return "BACKLOG";
		default: return NULL;
	}
}

void BrickedUI_syncLED(uint32_t accent_rgb, int has_paused_game, int battery_pct) {
	FILE* f = fopen("/sys/class/led_anim/effect_rgb_hex_lr", "w");
	if (!f) return;
	uint32_t col = accent_rgb;
	if (battery_pct > 0 && battery_pct <= 15) col = 0xE86820;
	else if (has_paused_game) col = THEMES[cur_theme].accent;
	fprintf(f, "%06X\n", col & 0xFFFFFF);
	fclose(f);
}

void BrickedUI_onNavigate(int dir, int view_mode) {
	gloss_sweep = 0.0f;
	sparkle_tick = 15;
	spawnSparks(view_mode == BRICKED_VIEW_SHELF ? (dir > 0 ? 158.0f : 82.0f) : 194.0f, 62.0f, THEMES[cur_theme].accent, 5);
	BrickedUI_playSFX(dir > 0 ? BRICKED_SFX_FLICK_NEXT : BRICKED_SFX_FLICK_PREV);
}

void BrickedUI_onViewSwitch(int selected) {
	shelf_pos = (float)selected;
	shelf_vel = 0.0f;
	gloss_sweep = 0.0f;
	sparkle_tick = 14;
	BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
}

void BrickedUI_onSlotsOpen(void) {
	slots_slide = 0.0f;
	BrickedUI_playSFX(BRICKED_SFX_FLIP);
}

int BrickedUI_isAnimating(void) {
	if (fabsf(shelf_vel) > 0.004f) return 1;
	if (gloss_sweep < 1.0f) return 1;
	if (sparkle_tick > 0 || spark_count > 0) return 1;
	if (slots_slide < 0.99f) return 1;
	return 0;
}

static void drawHardwareBg(SDL_Surface* s, uint32_t mood, uint32_t moodLight, int withShelfFloor) {
	const BrickedTheme* th = &THEMES[cur_theme];
	fillRect(s, 0, 0, 240, 160, th->bg);
	if (th->cncLines) {
		for (int y = 18; y < 146; y += 3) fillRect(s, 0, y, 240, 1, th->dots);
	} else {
		int drift = ((int)(anim_tick * 0.15f)) % 32;
		for (int y = 22; y < 110; y += 16)
			for (int x = -16; x < 256; x += 32) {
				fillRect(s, x + drift, y, 3, 1, th->dots);
				fillRect(s, x + drift + 1, y - 1, 1, 3, th->dots);
			}
	}
	if (withShelfFloor) {
		fillRect(s, 0, 42, 240, 44, moodLight);
		for (int x = 0; x < 240; x += 2) {
			fillRect(s, x, 42, 1, 1, th->bg); fillRect(s, x + 1, 43, 1, 1, th->bg);
			fillRect(s, x, 85, 1, 1, th->bg); fillRect(s, x + 1, 84, 1, 1, th->bg);
		}
		int off = (anim_tick / 3) % 16;
		for (int x = -16; x < 256; x += 16)
			for (int r = 0; r < 44; r += 4)
				blendRect(s, x + off - (r >> 1), 42 + r, 4, 2, 0xFFFFFF, 64);
		fillRect(s, 0, 110, 240, 36, th->floor);
		fillRect(s, 0, 110, 240, 2, mood);
		fillRect(s, 0, 112, 240, 1, 0xFFFFFF);
	}
}

static void drawTopBar(SDL_Surface* s, const char* folder_title, int selected, int total, uint32_t mood, int battery_pct, int yOff) {
	const BrickedTheme* th = &THEMES[cur_theme];
	int y = yOff;
	fillRect(s, 0, y, 240, 17, th->bar);
	fillRect(s, 0, y, 240, 1, 0xFFFFFF);
	fillRect(s, 0, y + 16, 240, 1, th->barLine);

	pxNotchedRect(s, 4, y + 4, 12, 9, 0x282C34); drawVWF(s, "L", 8, y + 5, 0xFFFFFF, 1);
	pxNotchedRect(s, 126, y + 4, 12, 9, 0x282C34); drawVWF(s, "R", 130, y + 5, 0xFFFFFF, 1);

	char tab[32];
	snprintf(tab, sizeof(tab), "%s", (folder_title && folder_title[0]) ? folder_title : "BrickedUI");
	drawVWFClipped(s, tab, 20, y + 5, 102, mood, 1);
	int uw = measureVWF(tab, 1); if (uw > 102) uw = 102;
	fillRect(s, 20, y + 15, uw > 16 ? uw : 24, 2, mood);

	char cnt[20];
	snprintf(cnt, sizeof(cnt), "%d/%d", total > 0 ? (selected + 1) : 0, total);
	drawVWFClipped(s, cnt, 141, y + 5, 36, th->muted, 0);

	fillRect(s, 174, y + 7, 3, 3, mood);
	fillRect(s, 175, y + 5, 1, 1, mood); fillRect(s, 175, y + 11, 1, 1, mood);
	fillRect(s, 172, y + 8, 1, 1, mood); fillRect(s, 178, y + 8, 1, 1, mood);

	time_t now = time(NULL);
	struct tm* lt = localtime(&now);
	char clk[8] = "12:00";
	if (lt) snprintf(clk, sizeof(clk), "%02d:%02d", lt->tm_hour, lt->tm_min);
	drawVWF(s, clk, 184, y + 5, th->ink, 0);

	fillRect(s, 218, y + 5, 15, 7, 0x282C34);
	fillRect(s, 233, y + 7, 2, 3, 0x282C34);
	fillRect(s, 219, y + 6, 13, 5, th->bar);
	int bars = (battery_pct > 66) ? 3 : ((battery_pct > 33) ? 2 : 1);
	uint32_t bcol = (battery_pct > 0 && battery_pct <= 15) ? 0xE86820 : th->accent;
	if (bars >= 1) fillRect(s, 220, y + 7, 3, 3, bcol);
	if (bars >= 2) fillRect(s, 224, y + 7, 3, 3, bcol);
	if (bars >= 3) fillRect(s, 228, y + 7, 3, 3, bcol);
}

static void drawBottomBar(SDL_Surface* s, const char* keys[], const char* labels[], int count, uint32_t menuCol, int yOff) {
	const BrickedTheme* th = &THEMES[cur_theme];
	int y = 146 + yOff;
	fillRect(s, 0, y, 240, 14, th->bar);
	fillRect(s, 0, y, 240, 1, th->barLine);
	int x = 5;
	for (int i = 0; i < count; i++) {
		const char* key = keys[i], *lbl = labels[i];
		int isMenu = (strcmp(key, "MENU") == 0);
		int isPill = ((int)strlen(key) > 1);
		int kw = measureVWF(key, 1) + (isPill ? 6 : 5);
		uint32_t bg = isMenu ? menuCol : (isPill ? 0x323844 : 0x1C2026);
		uint32_t hi = isMenu ? 0x8EF5C0 : (isPill ? 0x586070 : 0x3A404C);
		pxNotchedRect(s, x, y + 3, kw, 9, bg);
		fillRect(s, x + 2, y + 3, kw - 4, 1, hi);
		drawVWF(s, key, x + 3, y + 4, 0xFFFFFF, 1);
		x += kw + 3;
		drawVWF(s, lbl, x, y + 4, th->ink, 0);
		x += measureVWF(lbl, 0) + 7;
	}
}

static void drawGameMedia240(SDL_Surface* s, int cx, int cy, int size,
                             const BrickedShelfItem* item, int isHero,
                             int cartMode, uint32_t mood, uint32_t shellCol, uint32_t lipCol) {
	const BrickedTheme* th = &THEMES[cur_theme];
	SDL_Surface* art = getCachedArt(item ? item->art_path : NULL);
	int w = size, h = size, x = cx - w / 2, y = cy - h / 2;
	int shOff = isHero ? 4 : 2;
	pxNotchedRect(s, x + shOff, y + shOff + 1, w, h, th->shadow);

	if (cartMode && item && !item->is_dir) {
		int cw = (int)(w * 1.12f), ch = (int)(h * 0.94f);
		int cx0 = cx - cw / 2, cy0 = cy - ch / 2;
		pxNotchedRect(s, cx0, cy0, cw, ch, 0x1C2026);
		pxNotchedRect(s, cx0 + 1, cy0 + 1, cw - 2, ch - 2, shellCol);
		fillRect(s, cx0 + 2, cy0 + 2, cw - 4, 7, lipCol);
		fillRect(s, cx0 + 4, cy0 + 2, cw - 8, 2, 0xB8C2CE);
		fillRect(s, cx0, cy0 + 9, 3, 4, 0x1C2026);
		fillRect(s, cx0 + cw - 3, cy0 + 9, 3, 4, 0x1C2026);
		pxNotchedRect(s, cx0 + (cw * 18) / 100, cy0 + 11, (cw * 64) / 100, 6, 0x262A32);
		int sx = cx0 + 7, sy = cy0 + 19, sw = cw - 14, sh = ch - 26;
		fillRect(s, sx - 1, sy - 1, sw + 2, sh + 2, 0x1C2026);
		if (art) { SDL_Rect dst = { sx, sy, sw, sh }; SDL_BlitScaled(art, NULL, s, &dst); }
		else fillRect(s, sx, sy, sw, sh, mood);
		int ax = cx0 + cw / 2, ay = cy0 + ch - 5;
		fillRect(s, ax - 3, ay, 7, 1, 0x22262E); fillRect(s, ax - 2, ay + 1, 5, 1, 0x22262E);
		fillRect(s, ax - 1, ay + 2, 3, 1, 0x22262E); fillRect(s, ax, ay + 3, 1, 1, 0x22262E);
	} else {
		drawSculptedFrame(s, x, y, w, h, isHero ? mood : th->muted, 0xFFFFFF, 0xFFFFFF, 0xC0C8D2);
		int ix = x + 3, iy = y + 3, iw = w - 6, ih = h - 6;
		if (art && iw > 4) { SDL_Rect dst = { ix, iy, iw, ih }; SDL_BlitScaled(art, NULL, s, &dst); }
		else {
			fillRect(s, ix, iy, iw, ih, mood);
			if (item && item->title && item->title[0]) {
				char ini[4] = { item->title[0], item->title[1] ? item->title[1] : '\0', '\0' };
				drawVWF(s, ini, ix + (iw - measureVWF(ini, 1)) / 2, iy + (ih - 7) / 2, 0xFFFFFF, 1);
			}
		}
		// Diagonal glossy sheen sweep across active hero art
		if (isHero && gloss_sweep < 1.0f && iw > 20) {
			gloss_sweep += 0.055f;
			if (gloss_sweep > 1.0f) gloss_sweep = 1.0f;
			int sweepX = ix - iw + (int)(gloss_sweep * iw * 2.4f);
			for (int r = 0; r < ih; r += 2) {
				int sx = sweepX + (r >> 1);
				int s0 = sx > ix ? sx : ix;
				int s1 = (sx + 9) < (ix + iw) ? (sx + 9) : (ix + iw);
				if (s1 > s0) blendRect(s, s0, iy + r, s1 - s0, 2, 0xFFFFFF, 108);
			}
		}
	}
	if (isHero && sparkle_tick > 0) {
		sparkle_tick--;
		drawSparkle(s, x + w - 4, y + 4, sparkle_tick > 10 ? 3 : (sparkle_tick > 5 ? 2 : 1));
	}
}

static void drawCornerBrackets(SDL_Surface* s, int cx, int cy, int size, uint32_t col) {
	int pulse = ((anim_tick / 16) % 2), pad = 5 + pulse, len = 8;
	int x1 = cx - size / 2 - pad, y1 = cy - size / 2 - pad;
	int x2 = cx + size / 2 + pad, y2 = cy + size / 2 + pad;
	fillRect(s, x1, y1, len, 2, col);           fillRect(s, x1, y1, 2, len, col);
	fillRect(s, x2 - len, y1, len, 2, col);     fillRect(s, x2 - 2, y1, 2, len, col);
	fillRect(s, x1, y2 - 2, len, 2, col);       fillRect(s, x1, y2 - len, 2, len, col);
	fillRect(s, x2 - len, y2 - 2, len, 2, col); fillRect(s, x2 - 2, y2 - len, 2, len, col);
}

static void drawPinnedDock240(SDL_Surface* s, SDL_Surface* paused_shot, BrickedViewMode mode, uint32_t mood) {
	if (!paused_shot) return;
	const BrickedTheme* th = &THEMES[cur_theme];
	int pulse = ((anim_tick / 18) % 2) == 0;
	if (mode == BRICKED_VIEW_LIST) {
		drawSculptedFrame(s, 153, 84, 82, 59, th->ink, 0xF2F5F8, 0xFFFFFF, 0xB8C0CA);
		fillRect(s, 155, 86, 78, 10, mood);
		fillRect(s, 158, 89, 3, 4, pulse ? 0xC8FFE2 : 0xFFFFFF);
		drawVWF(s, "PAUSED", 164, 88, 0xFFFFFF, 1);
		fillRect(s, 161, 97, 65, 44, 0x1C2026);
		SDL_Rect dst = { 162, 98, 63, 42 };
		SDL_BlitScaled(paused_shot, NULL, s, &dst);
	} else {
		fillRect(s, 184, 110, 52, 36, 0x1C2026);
		fillRect(s, 185, 111, 50, 34, mood);
		SDL_Rect dst = { 186, 112, 48, 32 };
		SDL_BlitScaled(paused_shot, NULL, s, &dst);
		fillRect(s, 187, 113, 7, 7, 0x14181E);
		fillRect(s, 189, 115, 3, 3, pulse ? th->accentHi : th->accent);
	}
}

static void drawSaveStateSheet240(SDL_Surface* s, const char* emu_name, const char* rom_file,
                                  const char* title, int slot_idx, uint32_t mood) {
	const BrickedTheme* th = &THEMES[cur_theme];
	slots_slide += (1.0f - slots_slide) * 0.30f;
	if (slots_slide > 0.99f) slots_slide = 1.0f;
	blendRect(s, 0, 17, 240, 129, 0x12161C, 132);
	int x = 10, y = 21 + (int)((1.0f - slots_slide) * 125.0f), w = 220, h = 120;
	drawSculptedFrame(s, x, y, w, h, mood, th->bar, 0xFFFFFF, th->floorLine);
	fillRect(s, x + 2, y + 2, w - 4, 13, mood);
	char hdr[96];
	snprintf(hdr, sizeof(hdr), "%s * Save States", title ? title : (rom_file ? rom_file : "Game"));
	drawVWFClipped(s, hdr, x + 7, y + 5, 180, 0xFFFFFF, 1);

	int sx = x + 7, sy = y + 20, sw = 114, sh = 76;
	fillRect(s, sx - 1, sy - 1, sw + 2, sh + 2, 0x1C2026);
	char bmp_path[512];
	snprintf(bmp_path, sizeof(bmp_path), "%s/.minui/%s/%s.%d.bmp",
	         SHARED_USERDATA_PATH, emu_name ? emu_name : "", rom_file ? rom_file : "", slot_idx);
	if (exists(bmp_path)) {
		SDL_Surface* bmp = IMG_Load(bmp_path);
		if (bmp) { SDL_Rect dst = { sx, sy, sw, sh }; SDL_BlitScaled(bmp, NULL, s, &dst); SDL_FreeSurface(bmp); }
	} else {
		fillRect(s, sx, sy, sw, sh, 0x161A20);
		drawVWF(s, "Empty Slot", sx + 32, sy + 34, 0x8A94A4, 0);
	}
	fillRect(s, sx + 2, sy + 2, 22, 9, 0x14181E);
	char sb[8]; snprintf(sb, sizeof(sb), "S%d", slot_idx + 1);
	drawVWF(s, sb, sx + 5, sy + 3, 0x6BE8A8, 1);

	int rx = sx + sw + 6, rw = w - (rx - x) - 7;
	int win_start = (slot_idx >= 4) ? (slot_idx - 3) : 0;
	for (int k = 0; k < 4; k++) {
		int si = win_start + k, ry = y + 20 + k * 20, active = (si == slot_idx);
		pxNotchedRect(s, rx, ry, rw, 17, active ? mood : th->floor);
		char slbl[24]; snprintf(slbl, sizeof(slbl), "Slot %d", si + 1);
		drawVWF(s, slbl, rx + 5, ry + 5, active ? 0xFFFFFF : th->ink, active);
	}
	char foot[64];
	snprintf(foot, sizeof(foot), "Slot %d / 8  *  A: Load  *  B: Close", slot_idx + 1);
	drawVWFClipped(s, foot, x + 7, y + 102, w - 14, th->ink, 1);
}

static void drawSettingsHub240(SDL_Surface* s, BrickedSettingsState* cfg, BrickedViewMode view_mode, int cart_mode) {
	const BrickedTheme* th = &THEMES[cur_theme];
	cfg->slide += (1.0f - cfg->slide) * 0.30f;
	if (cfg->slide > 0.99f) cfg->slide = 1.0f;
	blendRect(s, 0, 0, 240, 146, 0x12161C, 110);
	int x = 10, y = 18 + (int)((1.0f - cfg->slide) * 140.0f), w = 220, h = 124;
	drawSculptedFrame(s, x, y, w, h, th->ink, th->bar, 0xFFFFFF, th->floorLine);
	fillRect(s, x + 2, y + 2, w - 4, 15, th->ink);

	const char* tabs[4] = { "Display", "Scrape", "Wi-Fi", "BT" };
	for (int i = 0; i < 4; i++) {
		int tx = x + 6 + i * 52, active = (i == cfg->tab);
		if (active) pxNotchedRect(s, tx, y + 4, 48, 11, th->accent);
		drawVWF(s, tabs[i], tx + (48 - measureVWF(tabs[i], active)) / 2, y + 6, active ? 0xFFFFFF : 0x9AA4B2, active);
	}

	if (cfg->tab == 0) {
		const char* labels[5] = { "Shell Theme", "UI Sound SFX", "Home Layout", "Art Style", "System Display" };
		const char* vals[5] = {
			THEMES[cur_theme].name,
			sfx_enabled ? "ON" : "OFF",
			view_mode == BRICKED_VIEW_SHELF ? "Shelf" : "List",
			cart_mode ? "Cartridge" : "Box Art",
			"Open >"
		};
		for (int i = 0; i < 5; i++) {
			int ry = y + 23 + i * 18, sel = (i == cfg->idx);
			if (sel) pxNotchedRect(s, x + 6, ry - 2, w - 12, 15, th->floor);
			drawVWF(s, labels[i], x + 11, ry + 2, sel ? th->accent : th->ink, sel);
			int vw = measureVWF(vals[i], 1);
			pxNotchedRect(s, x + w - vw - 18, ry, vw + 10, 11, sel ? th->accent : 0x282C34);
			drawVWF(s, vals[i], x + w - vw - 13, ry + 2, 0xFFFFFF, 1);
		}
	} else if (cfg->tab == 1) {
		drawVWF(s, "Source: Libretro (No Auth)", x + 10, y + 24, th->accent, 1);
		drawVWF(s, "thumbnails.libretro.com", x + 10, y + 36, th->muted, 0);
		pxNotchedRect(s, x + 10, y + 52, w - 20, 18, th->accent);
		drawVWF(s, "A: Scan New Games & Scrape", x + 22, y + 58, 0xFFFFFF, 1);
		drawVWF(s, "Saves art to /Roms/*/.media/", x + 10, y + 80, th->ink, 0);
		drawVWF(s, "Connect Wi-Fi first to scrape", x + 10, y + 94, th->muted, 0);
	} else if (cfg->tab == 2) {
		const char* rlbl[2] = { "Wi-Fi Radio", "Wi-Fi ROM Drop" };
		const char* rval[2] = { cfg->wifi_on ? "ON" : "OFF", "Launch >" };
		for (int i = 0; i < 2; i++) {
			int ry = y + 26 + i * 24, sel = (i == cfg->idx);
			if (sel) pxNotchedRect(s, x + 6, ry - 2, w - 12, 18, th->floor);
			drawVWF(s, rlbl[i], x + 12, ry + 3, sel ? th->accent : th->ink, sel);
			int vw = measureVWF(rval[i], 1);
			pxNotchedRect(s, x + w - vw - 18, ry + 1, vw + 10, 11, (i == 0 && cfg->wifi_on) || sel ? th->accent : 0x282C34);
			drawVWF(s, rval[i], x + w - vw - 13, ry + 3, 0xFFFFFF, 1);
		}
		drawVWF(s, "RetroAchievements & Scraper Ready", x + 12, y + 86, th->muted, 0);
		drawVWF(s, "Full Wi-Fi config in Settings.pak", x + 12, y + 100, th->muted, 0);
	} else {
		const char* rlbl[2] = { "Bluetooth Radio", "Bluetooth Status" };
		const char* rval[2] = { cfg->bt_on ? "ON" : "OFF", cfg->bt_connected ? "Connected" : "Ready" };
		for (int i = 0; i < 2; i++) {
			int ry = y + 26 + i * 24, sel = (i == cfg->idx);
			if (sel) pxNotchedRect(s, x + 6, ry - 2, w - 12, 18, th->floor);
			drawVWF(s, rlbl[i], x + 12, ry + 3, sel ? th->accent : th->ink, sel);
			int vw = measureVWF(rval[i], 1);
			pxNotchedRect(s, x + w - vw - 18, ry + 1, vw + 10, 11, (i == 0 && cfg->bt_on) ? th->accent : 0x282C34);
			drawVWF(s, rval[i], x + w - vw - 13, ry + 3, 0xFFFFFF, 1);
		}
		drawVWF(s, "Supports BT Audio & Gamepads", x + 12, y + 86, th->muted, 0);
		drawVWF(s, "Pair devices in Settings.pak", x + 12, y + 100, th->muted, 0);
	}
}

static void present240x160(SDL_Surface* target) {
	if (!target || !gba_fb) return;
	SDL_FillRect(target, NULL, rgb24(target, 0x121315));
	int scale = target->w / 240;
	if (target->h / 160 < scale) scale = target->h / 160;
	if (scale < 1) scale = 1;
	int dw = 240 * scale, dh = 160 * scale;
	int dx = (target->w == 1024 && target->h == 768) ? 32 : (target->w - dw) / 2;
	int dy = (target->w == 1024 && target->h == 768) ? 32 : (target->h - dh) / 2;

	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
	SDL_Rect dst = { dx, dy, dw, dh };
	SDL_BlitScaled(gba_fb, NULL, target, &dst);

	if (!bezel_tried) {
		bezel_tried = 1;
		char bz_path[512];
		snprintf(bz_path, sizeof(bz_path), "%s/Overlays/GBA/brickedui_gba_hammer.png", SDCARD_PATH);
		if (exists(bz_path)) {
			SDL_Surface* raw = IMG_Load(bz_path);
			if (raw) {
				bezel_surf = SDL_ConvertSurfaceFormat(raw, target->format->format, 0);
				SDL_FreeSurface(raw);
				if (bezel_surf) SDL_SetSurfaceBlendMode(bezel_surf, SDL_BLENDMODE_BLEND);
			}
		}
	}
	if (bezel_surf && target->w == 1024 && target->h == 768) {
		SDL_BlitSurface(bezel_surf, NULL, target, NULL);
	}
}

// ---------------------------------------------------------------------------
// Blocking 60Hz tactile Launch & Shrink/Resume Animations (matches demo v6.5)
// ---------------------------------------------------------------------------
void BrickedUI_playLaunchAnim(SDL_Surface* target, const BrickedShelfItem* item,
                              int cart_mode, int slot_num) {
	if (!target || !gba_fb || !item) return;
	uint32_t shellCol = 0x464A52, lipCol = 0x626874;
	uint32_t mood = pickGameMood(item->title, NULL, &shellCol, &lipCol);
	BrickedUI_playSFX(BRICKED_SFX_LAUNCH);

	for (int t = 1; t <= 42; t++) {
		if (t <= 14) {
			float p = (float)t / 14.0f, ep = easeOutBack(p);
			fillRect(gba_fb, 0, 0, 240, 160, THEMES[cur_theme].bg);
			int sz = 74 + (int)(ep * 34.0f);
			drawGameMedia240(gba_fb, 120, 74, sz, item, 1, cart_mode, mood, shellCol, lipCol);
			if (t > 6) blendRect(gba_fb, 0, 0, 240, 160, 0xFFFFFF, (uint8_t)((t - 6) * 18));
		} else if (t <= 34) {
			float p = (float)(t - 14) / 20.0f;
			fillRect(gba_fb, 0, 0, 240, 160, 0x14171C);
			fillRect(gba_fb, 0, 0, 240, 2, mood);
			fillRect(gba_fb, 0, 158, 240, 2, mood);
			int bounceY = 52 - (int)(fabsf(sinf(p * (float)M_PI * 2.2f)) * 10.0f);
			drawMiniCartIcon(gba_fb, 115, bounceY, shellCol, lipCol, 1);
			char txt[64];
			if (slot_num >= 0) snprintf(txt, sizeof(txt), "Resuming Slot %d", slot_num + 1);
			else snprintf(txt, sizeof(txt), "%s", item->title ? item->title : "Launching");
			drawVWFClipped(gba_fb, txt, (240 - MIN(measureVWF(txt, 1), 210)) / 2, 70, 210, 0xFFFFFF, 1);
			fillRect(gba_fb, 60, 86, 120, 5, 0x282E38);
			int bw = (int)(120.0f * (p * 1.15f > 1.0f ? 1.0f : p * 1.15f));
			fillRect(gba_fb, 60, 86, bw, 5, mood);
			if (t <= 18) blendRect(gba_fb, 0, 0, 240, 160, 0xFFFFFF, (uint8_t)((18 - t) * 32));
		} else {
			fillRect(gba_fb, 0, 0, 240, 160, 0x0A0C10);
			float p = (float)(t - 34) / 8.0f;
			int bar = (int)((1.0f - p) * 80.0f);
			fillRect(gba_fb, 0, 0, 240, bar, 0x14171C);
			fillRect(gba_fb, 0, 160 - bar, 240, bar, 0x14171C);
		}
		present240x160(target);
		GFX_flip(target);
		SDL_Delay(16);
	}
}

void BrickedUI_playShrinkAnim(SDL_Surface* target, SDL_Surface* paused_shot,
                              BrickedViewMode view_mode, int expanding) {
	if (!target || !gba_fb || !paused_shot) return;
	const BrickedTheme* th = &THEMES[cur_theme];
	BrickedUI_playSFX(expanding ? BRICKED_SFX_RESUME : BRICKED_SFX_SHRINK);
	int dx = (view_mode == BRICKED_VIEW_LIST) ? 162 : 186;
	int dy = (view_mode == BRICKED_VIEW_LIST) ? 98  : 112;
	int dw = (view_mode == BRICKED_VIEW_LIST) ? 63  : 48;
	int dh = (view_mode == BRICKED_VIEW_LIST) ? 42  : 32;

	SDL_Surface* bg_snap = SDL_ConvertSurfaceFormat(gba_fb, gba_fb->format->format, 0);
	for (int f = 1; f <= 20; f++) {
		float animT = (float)f / 20.0f;
		int rx, ry, rw, rh;
		if (expanding) {
			if (animT < 0.18f) {
				int sq = (int)(sinf((animT / 0.18f) * (float)M_PI) * 3.0f);
				rx = dx + sq; ry = dy + sq; rw = dw - sq * 2; rh = dh - sq * 2;
			} else {
				float p = (animT - 0.18f) / 0.82f;
				float t = powf(1.0f - p, 3.0f);
				rx = (int)(dx * t); ry = (int)(dy * t);
				rw = 240 + (int)((dw - 240) * t); rh = 160 + (int)((dh - 160) * t);
			}
		} else {
			float e = easeOutBack(animT);
			rx = (int)(dx * e); ry = (int)(dy * e);
			rw = 240 + (int)((dw - 240) * e); rh = 160 + (int)((dh - 160) * e);
			if (rw < 12) rw = 12;
			if (rh < 8)  rh = 8;
		}
		if (bg_snap) SDL_BlitSurface(bg_snap, NULL, gba_fb, NULL);
		fillRect(gba_fb, rx - 2, ry - 2, rw + 4, rh + 4, 0x1C2026);
		fillRect(gba_fb, rx - 1, ry - 1, rw + 2, rh + 2, th->accent);
		SDL_Rect dst = { rx, ry, rw, rh };
		SDL_BlitScaled(paused_shot, NULL, gba_fb, &dst);
		present240x160(target);
		GFX_flip(target);
		SDL_Delay(16);
	}
	if (bg_snap) SDL_FreeSurface(bg_snap);
	if (!expanding) spawnSparks((float)(dx + dw / 2), (float)(dy + dh / 2), th->accent, 8);
}

// ---------------------------------------------------------------------------
// Main 240x160 Hammer Metal Home Renderer (Shelf + List + Slots + Settings Hub)
// ---------------------------------------------------------------------------
void BrickedUI_renderHome(SDL_Surface* target,
                          BrickedViewMode view_mode,
                          const char* folder_title,
                          const BrickedShelfItem* items,
                          int total,
                          int selected,
                          int cart_mode,
                          SDL_Surface* paused_shot,
                          int slots_open,
                          const char* slot_emu,
                          const char* slot_rom_file,
                          int slot_idx,
                          BrickedSettingsState* cfg,
                          int battery_pct) {
	if (!target) return;
	if (!gba_fb) gba_fb = SDL_CreateRGBSurfaceWithFormat(0, 240, 160, 32, SDL_PIXELFORMAT_ARGB8888);
	if (!gba_fb) return;
	anim_tick++;

	if (last_selected_seen < 0 || total <= 0) { shelf_pos = (float)selected; shelf_vel = 0.0f; }
	last_selected_seen = selected;

	const BrickedTheme* th = &THEMES[cur_theme];
	const BrickedShelfItem* cur = (total > 0 && items && selected >= 0 && selected < total) ? &items[selected] : NULL;
	uint32_t moodLight = 0xBCECD2, shellCol = 0x464A52, lipCol = 0x626874;
	uint32_t mood = pickGameMood(cur ? cur->title : NULL, &moodLight, &shellCol, &lipCol);

	if (view_mode == BRICKED_VIEW_SHELF) {
		// Exact shortest-path spring carousel physics from brickedui_demo_v5_hammer.html
		if (total > 0) {
			float diff = (float)selected - shelf_pos;
			if (total > 2) {
				while (diff >  (float)total * 0.5f) diff -= (float)total;
				while (diff < -(float)total * 0.5f) diff += (float)total;
			}
			shelf_vel = (shelf_vel + diff * 0.26f) * 0.62f;
			shelf_pos = fmodf(shelf_pos + shelf_vel + (float)total, (float)total);
			if (fabsf(diff) < 0.004f && fabsf(shelf_vel) < 0.004f) { shelf_pos = (float)selected; shelf_vel = 0.0f; }
		}

		drawHardwareBg(gba_fb, mood, moodLight, 1);
		drawTopBar(gba_fb, folder_title, selected, total, mood, battery_pct, 0);

		if (total > 0 && items) {
			// Draw visible cards back-to-front (rel -2..+2)
			int vis_idx[5]; float vis_rel[5]; int vis_n = 0;
			for (int d = -2; d <= 2; d++) {
				int idx = (selected + d + total * 4) % total;
				int dup = 0;
				for (int k = 0; k < vis_n; k++) if (vis_idx[k] == idx) dup = 1;
				if (dup) continue;
				float rel = (float)idx - shelf_pos;
				if (total > 2) {
					while (rel >  (float)total * 0.5f) rel -= (float)total;
					while (rel < -(float)total * 0.5f) rel += (float)total;
				}
				if (fabsf(rel) <= 2.1f) { vis_idx[vis_n] = idx; vis_rel[vis_n] = rel; vis_n++; }
			}
			// Sort by |rel| descending so center hero draws on top
			for (int a = 0; a < vis_n; a++)
				for (int b = a + 1; b < vis_n; b++)
					if (fabsf(vis_rel[b]) > fabsf(vis_rel[a])) {
						int ti = vis_idx[a]; vis_idx[a] = vis_idx[b]; vis_idx[b] = ti;
						float tr = vis_rel[a]; vis_rel[a] = vis_rel[b]; vis_rel[b] = tr;
					}
			for (int k = 0; k < vis_n; k++) {
				int idx = vis_idx[k]; float rel = vis_rel[k], ab = fabsf(rel);
				int isHero = (idx == selected && ab < 0.42f);
				float t = 1.0f - ab; if (t < 0.0f) t = 0.0f;
				int sz = 46 + (int)(t * 28.0f);
				int cx = 120 + (int)(rel * 80.0f), cy = 67 - (int)(t * 5.0f);
				uint32_t cSh = 0x464A52, cLp = 0x626874, cMd = pickGameMood(items[idx].title, NULL, &cSh, &cLp);
				drawGameMedia240(gba_fb, cx, cy, sz, &items[idx], isHero, cart_mode, cMd, cSh, cLp);
				if (isHero && !slots_open && !(cfg && cfg->open)) {
					drawCornerBrackets(gba_fb, cx, cy, (cart_mode && !items[idx].is_dir) ? (int)(sz * 1.12f) : sz, cMd);
				}
			}

			if (paused_shot) {
				drawVWFClipped(gba_fb, cur->title, 8, 114, 170, th->ink, 1);
				const char* sub = cur->is_dir ? "Folder * A: Open" : (cart_mode ? "Cartridge * X: Box * Y: Slots" : "Box Art * X: Cart * Y: Slots");
				drawVWFClipped(gba_fb, sub, 8, 126, 170, th->muted, 0);
				int dc = total > 12 ? 12 : total, da = total > 12 ? (selected * 12) / total : selected;
				for (int i = 0; i < dc; i++) fillRect(gba_fb, 8 + i * 8, 138, i == da ? 6 : 3, 2, i == da ? mood : th->barLine);
			} else {
				drawDisplayTitle(gba_fb, cur->title, 120, 114, 0xFFFFFF, th->ink, mood);
				const char* sub = cur->is_dir ? "Folder * Press A to Open" : (cart_mode ? "GBA Cartridge * X: Box * Y: Slots" : "Box Art * X: Cart * Y: Slots");
				drawVWF(gba_fb, sub, (240 - measureVWF(sub, 0)) / 2, 127, th->muted, 0);
				int dc = total > 12 ? 12 : total, da = total > 12 ? (selected * 12) / total : selected;
				int span = dc * 8 - 3, dx0 = (240 - span) / 2;
				for (int i = 0; i < dc; i++) fillRect(gba_fb, dx0 + i * 8, 138, i == da ? 6 : 3, 2, i == da ? mood : th->barLine);
			}
		} else {
			drawVWF(gba_fb, "Empty folder", 92, 76, th->muted, 1);
		}
	} else {
		// Exact Hammer Metal Split List View
		drawHardwareBg(gba_fb, mood, moodLight, 0);
		if (cur) {
			fillRect(gba_fb, 148, 17, 92, 129, moodLight);
			for (int y = 17; y < 146; y += 2) {
				fillRect(gba_fb, 148, y, 1, 1, th->bg);
				fillRect(gba_fb, 149, y + 1, 1, 1, th->bg);
				fillRect(gba_fb, 150, y, 1, 1, th->bg);
			}
			fillRect(gba_fb, 147, 17, 1, 129, th->ink);
			fillRect(gba_fb, 148, 17, 1, 129, 0xFFFFFF);
		}
		drawTopBar(gba_fb, folder_title, selected, total, mood, battery_pct, 0);

		if (total > 0 && items) {
			int visible = 5, start = selected - 2;
			if (start < 0) start = 0;
			if (start + visible > total) start = total - visible;
			if (start < 0) start = 0;
			int end = start + visible; if (end > total) end = total;
			int bounce = (anim_tick / 14) % 2;

			int ry = 20;
			for (int i = start; i < end; i++) {
				int active = (i == selected);
				uint32_t iSh = 0x464A52, iLp = 0x626874, iMd = pickGameMood(items[i].title, NULL, &iSh, &iLp);
				if (active) {
					pxNotchedRect(gba_fb, 6, ry + 2, 134, 26, th->shadow);
					drawSculptedFrame(gba_fb, 5, ry, 134, 26, iMd, 0xFFFFFF, 0xFFFFFF, 0xC4CCD6);
					fillRect(gba_fb, 7, ry + 3, 3, 20, iMd);
					int ax = 12 + bounce;
					fillRect(gba_fb, ax, ry + 6, 1, 7, iMd); fillRect(gba_fb, ax + 1, ry + 7, 1, 5, iMd);
					fillRect(gba_fb, ax + 2, ry + 8, 1, 3, iMd); fillRect(gba_fb, ax + 3, ry + 9, 1, 1, iMd);
					drawMiniCartIcon(gba_fb, 18, ry + 5, iSh, iLp, 1);
					drawVWFClipped(gba_fb, items[i].title, 30, ry + 4, 96, th->ink, 1);
					drawVWFClipped(gba_fb, items[i].is_dir ? "Folder" : "Game Boy Advance", 30, ry + 15, 96, th->muted, 0);
					fillRect(gba_fb, 131, ry + 5, 4, 4, th->accent);
					ry += 28;
				} else {
					pxNotchedRect(gba_fb, 6, ry, 132, 18, th->floor);
					fillRect(gba_fb, 8, ry, 128, 1, 0xFFFFFF);
					drawMiniCartIcon(gba_fb, 10, ry + 5, iSh, iLp, 0);
					drawVWFClipped(gba_fb, items[i].title, 23, ry + 6, 106, th->ink, 0);
					ry += 21;
				}
			}
			fillRect(gba_fb, 142, 21, 3, 121, th->barLine);
			int thumbH = (total > 1) ? (121 / total) : 121; if (thumbH < 18) thumbH = 18;
			int thumbY = 21 + ((total > 1) ? ((selected * (121 - thumbH)) / (total - 1)) : 0);
			fillRect(gba_fb, 141, thumbY, 5, thumbH, th->ink);
			fillRect(gba_fb, 142, thumbY + 1, 3, thumbH - 2, mood);

			if (paused_shot) {
				drawGameMedia240(gba_fb, 194, 50, 60, cur, 1, cart_mode, mood, shellCol, lipCol);
			} else {
				drawGameMedia240(gba_fb, 194, 55, 66, cur, 1, cart_mode, mood, shellCol, lipCol);
				drawSculptedFrame(gba_fb, 153, 94, 82, 48, th->ink, 0xF2F5F8, 0xFFFFFF, 0xB8C0CA);
				drawVWF(gba_fb, "VIEW", 158, 98, th->muted, 1);
				drawVWF(gba_fb, cart_mode ? "CART" : "BOX", 204, 98, th->ink, 1);
				drawVWF(gba_fb, "SLOTS", 158, 110, th->muted, 0);
				drawVWF(gba_fb, "Y: 1-8", 196, 110, mood, 1);
				drawVWFClipped(gba_fb, cur->is_dir ? "A: Open Folder" : "START: Hub", 158, 126, 72, th->muted, 0);
			}
		} else {
			drawVWF(gba_fb, "Empty folder", 34, 76, th->muted, 1);
		}
	}

	if (!slots_open && !(cfg && cfg->open) && paused_shot) {
		drawPinnedDock240(gba_fb, paused_shot, view_mode, mood);
	}
	updateSparks(gba_fb);

	if (cfg && cfg->open) {
		drawSettingsHub240(gba_fb, cfg, view_mode, cart_mode);
		const char* ck[] = { "L", "R", "A", "B" };
		const char* cl[] = { "Tab", "Tab", "Select", "Close" };
		drawBottomBar(gba_fb, ck, cl, 4, mood, 0);
	} else if (slots_open && cur) {
		drawSaveStateSheet240(gba_fb, slot_emu, slot_rom_file, cur->title, slot_idx, mood);
		const char* sk[] = { "A", "B" };
		const char* sl[] = { "Load Slot", "Close" };
		drawBottomBar(gba_fb, sk, sl, 2, mood, 0);
	} else if (paused_shot) {
		const char* pk[] = { "A", "MENU", "Y", "SEL" };
		const char* pl[] = { "Play", "Resume", "Slots", view_mode == BRICKED_VIEW_SHELF ? "List" : "Shelf" };
		drawBottomBar(gba_fb, pk, pl, 4, mood, 0);
	} else {
		const char* hk[] = { "A", "X", "Y", "SEL" };
		const char* hl[] = { "Play", cart_mode ? "Box" : "Cart", "Slots", view_mode == BRICKED_VIEW_SHELF ? "List" : "Shelf" };
		drawBottomBar(gba_fb, hk, hl, 4, mood, 0);
	}

	present240x160(target);
}

// ---------------------------------------------------------------------------
// 240x160 Hammer Metal In-Game Pause Menu (matches brickedui_demo_v5_hammer.html)
// ---------------------------------------------------------------------------
void BrickedUI_renderPauseMenu(SDL_Surface* target,
                               SDL_Surface* game_frame,
                               const char* rom_title,
                               const char** labels,
                               const char** badges,
                               int item_count,
                               int selected,
                               int slot_idx,
                               int slot_count,
                               SDL_Surface* slot_shot,
                               int save_exists,
                               float slide_t) {
	if (!target) return;
	if (!gba_fb) gba_fb = SDL_CreateRGBSurfaceWithFormat(0, 240, 160, 32, SDL_PIXELFORMAT_ARGB8888);
	if (!gba_fb) return;

	if (slide_t < 0.0f) slide_t = 0.0f;
	if (slide_t > 1.0f) slide_t = 1.0f;
	const BrickedTheme* th = &THEMES[cur_theme];
	uint32_t mood = pickGameMood(rom_title, NULL, NULL, NULL);
	float ep = easeOutBack(slide_t);

	// Live game frame pulled back slightly behind frosted dark vignette
	int pad = (int)(slide_t * 7.0f);
	fillRect(gba_fb, 0, 0, 240, 160, 0x101216);
	if (game_frame) {
		int py = (int)(pad * 0.67f);
		SDL_Rect dst = { pad, py, 240 - pad * 2, 160 - py * 2 };
		SDL_BlitScaled(game_frame, NULL, gba_fb, &dst);
	}
	blendRect(gba_fb, 0, 0, 240, 160, 0x0E1116, (uint8_t)(slide_t * 184.0f));

	// Sculpted notched Hammer Metal Pause Card
	int x = 10, y = 8 + (int)((1.0f - ep) * 110.0f), w = 220, h = 134;
	drawSculptedFrame(gba_fb, x, y, w, h, mood, th->bar, 0xFFFFFF, th->floorLine);
	fillRect(gba_fb, x + 2, y + 2, w - 4, 13, mood);
	char hdr[96];
	snprintf(hdr, sizeof(hdr), "%s * Pause Menu", (rom_title && rom_title[0]) ? rom_title : "Game");
	drawVWFClipped(gba_fb, hdr, x + 7, y + 5, 204, 0xFFFFFF, 1);

	// Left column: Menu options
	int stride = (item_count > 6) ? 14 : 18;
	for (int i = 0; i < item_count; i++) {
		int ry = y + 20 + i * stride;
		int sel = (i == selected);
		if (sel) pxNotchedRect(gba_fb, x + 5, ry - 2, 138, stride - 3, mood);
		drawVWFClipped(gba_fb, labels[i] ? labels[i] : "", x + 9, ry + 1, 102, sel ? 0xFFFFFF : th->ink, sel);
		if (badges && badges[i] && badges[i][0]) {
			int bw = measureVWF(badges[i], 1);
			drawVWF(gba_fb, badges[i], x + 139 - bw, ry + 1, sel ? 0xE8FFF2 : th->muted, 1);
		}
	}

	// Right column: Live 3:2 Save Slot Thumbnail + pagination dots
	int px = x + 148, py = y + 20, pw = 66, ph = 44;
	char slhdr[24];
	snprintf(slhdr, sizeof(slhdr), "SLOT %d/%d", slot_idx + 1, slot_count > 0 ? slot_count : 8);
	drawVWF(gba_fb, slhdr, px, py, th->muted, 1);
	fillRect(gba_fb, px - 1, py + 10, pw + 2, ph + 2, 0x1C2026);
	if (slot_shot) {
		SDL_Rect sdst = { px, py + 11, pw, ph };
		SDL_BlitScaled(slot_shot, NULL, gba_fb, &sdst);
	} else {
		fillRect(gba_fb, px, py + 11, pw, ph, 0x161A20);
		const char* emp = save_exists ? "No Shot" : "Empty";
		drawVWF(gba_fb, emp, px + (pw - measureVWF(emp, 0)) / 2, py + 29, 0x8A94A4, 0);
	}

	int sc = (slot_count > 0 && slot_count <= 8) ? slot_count : 8;
	for (int di = 0; di < sc; di++) {
		int active = (di == slot_idx);
		fillRect(gba_fb, px + di * 8, py + 58, active ? 6 : 3, 2, active ? mood : th->barLine);
	}
	drawVWFClipped(gba_fb, save_exists ? "Saved State" : "Empty Slot", px, py + 65, pw, save_exists ? th->ink : th->muted, save_exists);
	drawVWF(gba_fb, "L/R: Slot", px, py + 80, mood, 1);
	drawVWFClipped(gba_fb, THEMES[cur_theme].name, px, py + 94, pw, th->muted, 0);

	const char* pk[] = { "A", "LR", "B" };
	const char* pl[] = { "Confirm", "Slot", "Resume" };
	drawBottomBar(gba_fb, pk, pl, 3, mood, 0);
	present240x160(target);
}
