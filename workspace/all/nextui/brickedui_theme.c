#include "brickedui_theme.h"
#include "defines.h"
#include "api.h"
#include "utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <sys/stat.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define BRICKED_STATUS_FILE   SHARED_USERDATA_PATH "/.minui/bricked_status.txt"
#define BRICKED_PREFS_FILE    SHARED_USERDATA_PATH "/.minui/bricked_prefs.txt"
#define BRICKED_FAVS_FILE     SHARED_USERDATA_PATH "/.minui/bricked_favorites.txt"
#define BRICKED_PLAYTIME_FILE SHARED_USERDATA_PATH "/.minui/bricked_playtime.txt"
#define BRICKED_CORES_FILE    SHARED_USERDATA_PATH "/.minui/bricked_cores.txt"
#define BRICKED_MAX_STATUS    256
#define BRICKED_MAX_FAVS      256
#define BRICKED_MAX_PLAYTIME  256
#define BRICKED_MAX_CORES     256
#define BRICKED_ART_CACHE     32
#define BRICKED_MAX_SPARKS    24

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
	char path[256];
	uint32_t secs;
} PlaytimeEntry;

typedef struct {
	char path[256];
	int core_id; // 0=Default, 1=mGBA, 2=gpSP
} CoreOverrideEntry;

typedef struct {
	char path[512];
	SDL_Surface* surf;
	int missing; // 1 = negative cache hit (do not re-stat SD card!)
	uint32_t used_tick;
} ArtCacheSlot;

typedef struct {
	float x, y, vx, vy;
	int life;
	uint32_t col;
} Spark;

typedef struct {
	int16_t* pcm;
	Uint32 bytes;
} SfxBuf;

static StatusEntry status_db[BRICKED_MAX_STATUS];
static int status_count = 0;
static char favs_db[BRICKED_MAX_FAVS][256];
static int favs_count = 0;
static PlaytimeEntry playtime_db[BRICKED_MAX_PLAYTIME];
static int playtime_count = 0;
static CoreOverrideEntry cores_db[BRICKED_MAX_CORES];
static int cores_count = 0;
static char alpha_badge_ch = 0;
static uint32_t alpha_badge_until_ms = 0;
static ArtCacheSlot art_cache[BRICKED_ART_CACHE];
static uint32_t art_cache_clock = 0;

static BrickedThemeId cur_theme = BRICKED_THEME_HAMMER;
static int sfx_enabled = 1;
static int led_mode = 1;        // 0=Off, 1=Theme, 2=Breath, 3=Rainbow, 4=Warm
static int led_brightness = 60; // 20..100
static int zone_led_mode[BRICKED_LED_ZONE_COUNT] = { 1, 1, 1 };
static int zone_led_brt[BRICKED_LED_ZONE_COUNT]  = { 60, 60, 60 };
static int led_cues_enabled = 1;
static uint32_t led_cue_rgb = 0;
static uint32_t led_cue_until_ms = 0;
static int global_disp_preset = 0; // 0=Original GBA, 1=Backlit SP, 2=Vivid, 3=Sharp Raw, 4=Soft LCD
static int global_disp_scale = 0;  // 0=Full Width (Aspect), 1=Native 4x, 2=Fullscreen
static int global_bezel_style = 0; // 0=Hammer, 1=Gunmetal, 2=Indigo, 3=Spice, 4=Famicom, 5=None

static SDL_Surface* gba_fb = NULL;
static SDL_Surface* live_hud_surf = NULL;
static SDL_Surface* live_hud_240 = NULL;
static int live_hud_active = 0;
static SDL_Surface* bezel_surf = NULL;
static int bezel_tried = 0;
static int bezel_drawn = 0;
static SDL_Surface* bezel_last_target = NULL;
static uint32_t last_led_state = 0xFFFFFFFFu;

// Hammer Metal 240x160 Volume / Brightness HUD & Micro-Toast state
static int hud_mode = 0;       // 0=hidden, 1=brightness, 2=volume
static int hud_brightness = 5; // 0..10
static int hud_volume = 10;    // 0..20
static char toast_msg[64] = {0};
static uint32_t toast_accent = 0x22A062;
static uint32_t toast_until_ms = 0;

// 60fps spring animation state (both Shelf & List views + Options + Settings)
static uint32_t anim_tick = 0;
static float shelf_pos = 0.0f;
static float shelf_vel = 0.0f;
static float list_pos = 0.0f;
static float list_vel = 0.0f;
static float opts_sel_anim = 0.0f;
static float opts_sel_vel = 0.0f;
static float cfg_tab_vel = 0.0f;
static float cfg_row_vel = 0.0f;
static float hero_pop = 0.0f, hero_pop_vel = 0.0f; // selected cover's springy "pop" on every move

// One spring for all UI motion: reaches 90% in 3 frames, overshoots ~20% and
// settles in ~17 frames, so every move lands with the same small bounce.
#define BRK_SPRING_K 0.34f
#define BRK_SPRING_D 0.62f
// returns 1 while still moving
static int springTo(float* pos, float* vel, float target) {
	*vel = (*vel + (target - *pos) * BRK_SPRING_K) * BRK_SPRING_D;
	*pos += *vel;
	if (fabsf(target - *pos) < 0.004f && fabsf(*vel) < 0.004f) { *pos = target; *vel = 0.0f; return 0; }
	return 1;
}
static float opts_slide = 1.0f;
static int opts_animating = 0;
static float gloss_sweep = 1.0f;
static int sparkle_tick = 0;
static float slots_slide = 1.0f;
static int cfg_animating = 0;
static int sw_animating = 0;
static int last_selected_seen = -1;
static Spark sparks[BRICKED_MAX_SPARKS];
static int spark_count = 0;

// Pre-baked SDL2 Audio SFX buffers (zero per-press math/allocations)
static SDL_AudioDeviceID sfx_dev = 0;
static SfxBuf sfx_cache[BRICKED_SFX_COUNT];
static int sfx_baked = 0;

// ---------------------------------------------------------------------------
// Pre-baked Synthesized UI SFX (16-bit mono 44100 Hz PCM)
// ---------------------------------------------------------------------------
// The menu-sound device holds its own reference on SDL's audio subsystem.
// Games call SND_quit(), which releases *their* reference; without ours the
// subsystem could shut down underneath the open SFX device and every menu
// sound afterwards would be queued to a dead device (the "sounds vanish" bug).
static int sfx_holds_audio_ref = 0;

static void sfxCloseDev(void) {
	if (sfx_dev) {
		SDL_ClearQueuedAudio(sfx_dev);
		SDL_CloseAudioDevice(sfx_dev);
		sfx_dev = 0;
	}
	if (sfx_holds_audio_ref) {
		SDL_QuitSubSystem(SDL_INIT_AUDIO);
		sfx_holds_audio_ref = 0;
	}
}

static void ensureAudioDev(void) {
	if (!sfx_enabled) return;
	// A device can die without telling us: Bluetooth sink switches, subsystem
	// restarts, unplugged headphones. SDL reports those as STOPPED.
	if (sfx_dev && SDL_GetAudioDeviceStatus(sfx_dev) == SDL_AUDIO_STOPPED) {
		LOG_info("BrickedUI: SFX device was lost, reopening\n");
		sfxCloseDev();
	}
	if (sfx_dev) return;
	if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return;
	sfx_holds_audio_ref = 1;
	SDL_AudioSpec want, have;
	memset(&want, 0, sizeof(want));
	want.freq = 44100;
	want.format = AUDIO_S16SYS;
	want.channels = 1;
	want.samples = 512;
	sfx_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
	if (sfx_dev) SDL_PauseAudioDevice(sfx_dev, 0);
	else sfxCloseDev();
}

void BrickedUI_audioQuit(void) {
	sfxCloseDev();
}

// Let a sound that is still playing (eg. the launch chime) finish before the
// device is handed over to the game, waiting at most max_ms.
void BrickedUI_audioQuitAfterDrain(int max_ms) {
	if (sfx_dev) {
		uint32_t until = SDL_GetTicks() + (uint32_t)max_ms;
		while (SDL_GetQueuedAudioSize(sfx_dev) > 0 && SDL_GetTicks() < until) SDL_Delay(5);
	}
	sfxCloseDev();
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
		float env = (i < 160) ? ((float)i / 160.0f) : expf(-4.5f * t);
		phase += (2.0f * (float)M_PI * freq) / sr;
		float s = tri ? (2.0f / (float)M_PI) * asinf(sinf(phase)) : sinf(phase);
		int32_t v = (int32_t)buf[i0 + i] + (int32_t)(s * env * vol * 32767.0f);
		if (v > 32767) v = 32767;
		if (v < -32768) v = -32768;
		buf[i0 + i] = (int16_t)v;
	}
}

static void bakeAllSFX(void) {
	if (sfx_baked) return;
	sfx_baked = 1;
	for (int id = 0; id < BRICKED_SFX_COUNT; id++) {
		int total = 44100 / 3;
		int16_t* pcm = calloc((size_t)total, sizeof(int16_t));
		if (!pcm) continue;
		switch ((BrickedSfxId)id) {
			case BRICKED_SFX_FLICK_NEXT:
				mixTone(pcm, total, 0.000f, 0.024f, 1060.0f, 424.0f, 0.14f, 1);
				mixTone(pcm, total, 0.004f, 0.028f, 1396.9f, 1396.9f, 0.07f, 0);
				total = 44100 / 22;
				break;
			case BRICKED_SFX_FLICK_PREV:
				mixTone(pcm, total, 0.000f, 0.024f, 940.0f, 376.0f, 0.14f, 1);
				mixTone(pcm, total, 0.004f, 0.028f, 1174.7f, 1174.7f, 0.07f, 0);
				total = 44100 / 22;
				break;
			case BRICKED_SFX_FLIP:
				mixTone(pcm, total, 0.000f, 0.026f, 680.0f, 272.0f, 0.15f, 1);
				mixTone(pcm, total, 0.014f, 0.050f, 987.77f, 987.77f, 0.10f, 0);
				total = 44100 / 12;
				break;
			case BRICKED_SFX_TAB:
				mixTone(pcm, total, 0.000f, 0.024f, 740.0f, 300.0f, 0.14f, 1);
				mixTone(pcm, total, 0.010f, 0.045f, 784.0f, 784.0f, 0.10f, 1);
				mixTone(pcm, total, 0.032f, 0.055f, 1046.5f, 1046.5f, 0.10f, 0);
				total = 44100 / 10;
				break;
			case BRICKED_SFX_LAUNCH:
				// Crisp tactile cartridge clunk + GBA power-on ding
				mixTone(pcm, total, 0.000f, 0.028f, 360.0f, 140.0f, 0.22f, 1);
				mixTone(pcm, total, 0.035f, 0.024f, 860.0f, 344.0f, 0.14f, 1);
				mixTone(pcm, total, 0.090f, 0.160f, 1318.5f, 1318.5f, 0.14f, 0);
				mixTone(pcm, total, 0.115f, 0.180f, 2093.0f, 2093.0f, 0.12f, 0);
				total = 44100 / 3;
				break;
			case BRICKED_SFX_SHRINK:
				mixTone(pcm, total, 0.000f, 0.024f, 720.0f, 290.0f, 0.15f, 1);
				mixTone(pcm, total, 0.010f, 0.055f, 880.0f, 880.0f, 0.12f, 0);
				mixTone(pcm, total, 0.050f, 0.100f, 587.33f, 587.33f, 0.12f, 1);
				total = 44100 / 5;
				break;
			case BRICKED_SFX_RESUME:
				mixTone(pcm, total, 0.000f, 0.024f, 520.0f, 210.0f, 0.15f, 1);
				mixTone(pcm, total, 0.010f, 0.055f, 587.33f, 587.33f, 0.12f, 1);
				mixTone(pcm, total, 0.050f, 0.120f, 1174.66f, 1174.66f, 0.13f, 0);
				total = 44100 / 4;
				break;
			case BRICKED_SFX_PAUSE_OPEN:
				mixTone(pcm, total, 0.000f, 0.024f, 980.0f, 392.0f, 0.14f, 1);
				mixTone(pcm, total, 0.018f, 0.065f, 1046.5f, 1046.5f, 0.10f, 0);
				total = 44100 / 9;
				break;
			case BRICKED_SFX_QUIT:
				mixTone(pcm, total, 0.000f, 0.024f, 460.0f, 190.0f, 0.14f, 1);
				mixTone(pcm, total, 0.010f, 0.065f, 523.25f, 523.25f, 0.11f, 1);
				mixTone(pcm, total, 0.055f, 0.120f, 329.63f, 329.63f, 0.11f, 0);
				total = 44100 / 4;
				break;
			case BRICKED_SFX_BACK:
				mixTone(pcm, total, 0.000f, 0.024f, 600.0f, 240.0f, 0.14f, 1);
				mixTone(pcm, total, 0.008f, 0.045f, 523.25f, 523.25f, 0.11f, 1);
				mixTone(pcm, total, 0.036f, 0.070f, 392.0f, 392.0f, 0.10f, 0);
				total = 44100 / 7;
				break;
			case BRICKED_SFX_TOGGLE:
				mixTone(pcm, total, 0.000f, 0.024f, 880.0f, 352.0f, 0.14f, 1);
				mixTone(pcm, total, 0.010f, 0.045f, 1174.7f, 1174.7f, 0.10f, 0);
				total = 44100 / 12;
				break;
			case BRICKED_SFX_BOOT:
				mixTone(pcm, total, 0.020f, 0.080f, 1046.5f, 1046.5f, 0.14f, 1);
				mixTone(pcm, total, 0.110f, 0.220f, 2093.0f, 2093.0f, 0.16f, 0);
				mixTone(pcm, total, 0.130f, 0.200f, 1567.98f, 1567.98f, 0.10f, 1);
				break;
			default: break;
		}
		sfx_cache[id].pcm = pcm;
		sfx_cache[id].bytes = (Uint32)(total * sizeof(int16_t));
	}
}

void BrickedUI_playSFX(BrickedSfxId sfx) {
	if (!sfx_enabled || sfx < 0 || sfx >= BRICKED_SFX_COUNT) return;
	ensureAudioDev();
	if (!sfx_dev) return;
	if (!sfx_baked) bakeAllSFX();
	if (!sfx_cache[sfx].pcm) return;
	SDL_ClearQueuedAudio(sfx_dev);
	SDL_QueueAudio(sfx_dev, sfx_cache[sfx].pcm, sfx_cache[sfx].bytes);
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
	static const VwfGlyph g_pc = { 5, { "11001","11010","00100","01000","10011","00011","     ", NULL } };
	static const VwfGlyph g_at = { 5, { " 111 ","10001","10111","10101","10110","10000"," 1111", NULL } };
	static const VwfGlyph g_us = { 4, { "    ","    ","    ","    ","    ","    ","1111", NULL } };
	static const VwfGlyph g_pl = { 3, { "   "," 1 ","111"," 1 ","   ","   ","   ", NULL } };
	static const VwfGlyph g_eq = { 3, { "   ","   ","111","   ","111","   ","   ", NULL } };
	static const VwfGlyph g_lt = { 3, { "  1"," 1 ","1  "," 1 ","  1","   ","   ", NULL } };
	static const VwfGlyph g_gt = { 3, { "1  "," 1 ","  1"," 1 ","1  ","   ","   ", NULL } };
	static const VwfGlyph g_qm = { 4, { " 11 ","1001","0010","0100","0100","    ","0100", NULL } };
	static const VwfGlyph g_hs = { 5, { " 1 1 ","11111"," 1 1 "," 1 1 ","11111"," 1 1 ","     ", NULL } };
	static const VwfGlyph g_dl = { 5, { " 111 ","10100"," 111 ","00101"," 111 ","  1  ","     ", NULL } };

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
		case '&': return &g_am; case ',': return &g_dt; case '%': return &g_pc;
		case '@': return &g_at; case '_': return &g_us; case '+': return &g_pl;
		case '=': return &g_eq; case '<': return &g_lt; case '>': return &g_gt;
		case '?': return &g_qm; case '#': return &g_hs; case '$': return &g_dl;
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


// ---------------------------------------------------------------------------
// Readable game titles
// ---------------------------------------------------------------------------
// A shorter form of a long title that still says which game it is:
// "The Legend of Zelda - The Minish Cap" -> "Zelda: Minish Cap".
static void smartTitle(const char* in, char* out, size_t n, int maxW, int bold) {
	snprintf(out, n, "%s", in ? in : "");
	if (measureVWF(out, bold) <= maxW) return;
	char work[256];
	snprintf(work, sizeof(work), "%s", out);
	char* series = work;
	if (!strncasecmp(series, "The ", 4)) series += 4;
	char* sub = strstr(series, " - ");
	if (sub) {
		*sub = '\0';
		sub += 3;
		if (!strncasecmp(sub, "The ", 4)) sub += 4;
		// No-Intro names put the article last: "Legend of Zelda, The"
		size_t sl = strlen(series);
		if (sl > 5 && !strcasecmp(series + sl - 5, ", The")) series[sl - 5] = '\0';
		else if (sl > 3 && !strcasecmp(series + sl - 3, ", A")) series[sl - 3] = '\0';
		// "Legend of Zelda" -> "Zelda": keep what follows the last " of "
		char* of = NULL;
		for (char* q = strstr(series, " of "); q; q = strstr(q + 1, " of ")) of = q;
		if (of && strlen(of + 4) >= 3) series = of + 4;
		snprintf(out, n, "%s: %s", series, sub);
	} else {
		snprintf(out, n, "%s", series);
	}
}

// Draws a title that fits, or scrolls a long one back and forth inside maxW:
// hold 1 s, glide to the end, hold 1 s, glide back. Returns 1 while scrolling.
static uint32_t marquee_start = 0;
static const char* marquee_key = NULL;
static int marquee_live = 0;
static int drawTitleMarquee(SDL_Surface* s, const char* title, int x, int y, int maxW, uint32_t hex, int bold) {
	if (!title) return 0;
	int w = measureVWF(title, bold);
	if (w <= maxW) { drawVWF(s, title, x, y, hex, bold); return 0; }
	uint32_t now = SDL_GetTicks();
	if (title != marquee_key) { marquee_key = title; marquee_start = now; }
	int overflow = w - maxW + 4;
	const uint32_t hold = 1000, glide = (uint32_t)overflow * 28; // ~36 px/s
	uint32_t cycle = 2 * (hold + glide);
	uint32_t t = (now - marquee_start) % cycle;
	float off;
	if (t < hold) off = 0.0f;
	else if (t < hold + glide) { float u = (float)(t - hold) / glide; off = overflow * (u * u * (3.0f - 2.0f * u)); }
	else if (t < 2 * hold + glide) off = (float)overflow;
	else { float u = (float)(t - 2 * hold - glide) / glide; off = overflow * (1.0f - u * u * (3.0f - 2.0f * u)); }
	SDL_Rect clip = { x, y - 1, maxW, 12 };
	SDL_SetClipRect(s, &clip);
	drawVWF(s, title, x - (int)roundf(off), y, hex, bold);
	SDL_SetClipRect(s, NULL);
	marquee_live = 1;
	return 1;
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

// ---------------------------------------------------------------------------
// One panel style for every BrickedUI window (Settings, pause menu, save
// states, options, messages, power, scraper): the same sculpted frame, a dark
// header with a 1px accent stripe, the same selection row and the same dim
// behind it. In-game panels pass the game's colour as accent, system panels
// pass the theme accent.
// ---------------------------------------------------------------------------
#define BRK_DIM_COLOR 0x0E1116
#define BRK_DIM_ALPHA 156
#define BRK_HEADER_H  14

static void drawPanel240(SDL_Surface* s, int x, int y, int w, int h, const char* title, uint32_t accent) {
	const BrickedTheme* th = &THEMES[cur_theme];
	pxNotchedRect(s, x + 2, y + 2, w, h, 0x06080A);          // drop shadow
	drawSculptedFrame(s, x, y, w, h, th->ink, th->bar, 0xFFFFFF, th->floorLine);
	fillRect(s, x + 2, y + 2, w - 4, BRK_HEADER_H, th->ink);
	fillRect(s, x + 2, y + 2 + BRK_HEADER_H, w - 4, 1, accent);
	if (title && title[0]) drawVWFClipped(s, title, x + 7, y + 5, w - 70, 0xFFFFFF, 1);
}

static void drawSelRow240(SDL_Surface* s, int x, int y, int w, int h, uint32_t accent) {
	const BrickedTheme* th = &THEMES[cur_theme];
	pxNotchedRect(s, x, y, w, h, th->floor);
	fillRect(s, x + 1, y + 2, 2, h - 4, accent);
}

static void drawMiniCartIcon(SDL_Surface* s, int x, int y, uint32_t shellCol, uint32_t lipCol, int active) {
	fillRect(s, x, y, 9, 9, 0x1C2026);
	fillRect(s, x + 1, y + 1, 7, 7, shellCol);
	fillRect(s, x + 1, y + 1, 7, 2, lipCol);
	fillRect(s, x + 2, y + 4, 5, 3, active ? 0xFFFFFF : 0xDCE2EA);
}

static void drawStarIcon(SDL_Surface* s, int x, int y, uint32_t col) {
	// Crisp 7x7 golden pixel star
	fillRect(s, x + 3, y,     1, 7, col);
	fillRect(s, x,     y + 2, 7, 1, col);
	fillRect(s, x + 1, y + 3, 5, 2, col);
	fillRect(s, x + 1, y + 5, 2, 1, col);
	fillRect(s, x + 4, y + 5, 2, 1, col);
	fillRect(s, x + 3, y + 2, 1, 2, 0xFFF4A8);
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
		art_cache[i].path[0] = '\0'; art_cache[i].missing = 0; art_cache[i].used_tick = 0;
	}
}

// Negative-miss caching eliminates SD card access() thrashing on missing box art
static SDL_Surface* getCachedArt(const char* art_path) {
	if (!art_path || !art_path[0]) return NULL;
	art_cache_clock++;
	for (int i = 0; i < BRICKED_ART_CACHE; i++) {
		if (art_cache[i].path[0] && strcmp(art_cache[i].path, art_path) == 0) {
			art_cache[i].used_tick = art_cache_clock;
			return art_cache[i].missing ? NULL : art_cache[i].surf;
		}
	}
	int victim = 0; uint32_t oldest = UINT32_MAX;
	for (int i = 0; i < BRICKED_ART_CACHE; i++) {
		if (!art_cache[i].path[0]) { victim = i; break; }
		if (art_cache[i].used_tick < oldest) { oldest = art_cache[i].used_tick; victim = i; }
	}
	if (art_cache[victim].surf) { SDL_FreeSurface(art_cache[victim].surf); art_cache[victim].surf = NULL; }
	strncpy(art_cache[victim].path, art_path, sizeof(art_cache[victim].path) - 1);
	art_cache[victim].path[sizeof(art_cache[victim].path) - 1] = '\0';
	art_cache[victim].used_tick = art_cache_clock;

	if (!exists((char*)art_path)) {
		art_cache[victim].missing = 1;
		return NULL;
	}
	SDL_Surface* raw = IMG_Load(art_path);
	if (!raw) {
		art_cache[victim].missing = 1;
		return NULL;
	}
	SDL_Surface* conv = gba_fb ? SDL_ConvertSurfaceFormat(raw, gba_fb->format->format, 0) : NULL;
	if (conv) { SDL_FreeSurface(raw); raw = conv; }
	art_cache[victim].surf = raw;
	art_cache[victim].missing = 0;
	return raw;
}

// ---------------------------------------------------------------------------
// Cover art pipeline
// Box art is usually ~500 px; the menu shows it at 40-68 GBA pixels. Picking
// every Nth pixel (nearest) threw detail away and aliased. Instead each cover
// is averaged down once into a 128 px master, then averaged again to every
// size the menu asks for, reduced to the GBA's 15-bit colours with a light
// 4x4 ordered dither, and cached, so it reads as pixel art drawn for a GBA.
// ---------------------------------------------------------------------------
#define BRK_SIZED_CACHE 64

typedef struct {
	char path[512];
	int w, h;            // 0,0 = the 128 px master
	SDL_Surface* surf;
	uint32_t used;
} SizedArtSlot;

static SizedArtSlot sized_art[BRK_SIZED_CACHE];
static uint32_t sized_art_clock = 0;

// area-average resample to w x h, cropping the source centre to the target aspect
static SDL_Surface* boxResample(SDL_Surface* src, int w, int h) {
	if (!src || w <= 0 || h <= 0) return NULL;
	SDL_Surface* in = (src->format->format == SDL_PIXELFORMAT_ARGB8888) ? src : SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_ARGB8888, 0);
	if (!in) return NULL;
	SDL_Surface* out = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
	if (out) {
		int sw = in->w, sh = in->h, cx = 0, cy = 0;
		if ((long)sw * h > (long)sh * w) { int nw = (int)((long)sh * w / h); cx = (sw - nw) / 2; sw = nw; }
		else { int nh = (int)((long)sw * h / w); cy = (sh - nh) / 2; sh = nh; }
		const uint32_t* sp = (const uint32_t*)in->pixels;
		int spitch = in->pitch / 4;
		uint32_t* dp = (uint32_t*)out->pixels;
		int dpitch = out->pitch / 4;
		for (int y = 0; y < h; y++) {
			int y0 = cy + (int)((long)y * sh / h), y1 = cy + (int)((long)(y + 1) * sh / h);
			if (y1 <= y0) y1 = y0 + 1;
			for (int x = 0; x < w; x++) {
				int x0 = cx + (int)((long)x * sw / w), x1 = cx + (int)((long)(x + 1) * sw / w);
				if (x1 <= x0) x1 = x0 + 1;
				uint32_t r = 0, g = 0, b = 0, n = 0;
				for (int yy = y0; yy < y1; yy++) {
					const uint32_t* row = sp + yy * spitch;
					for (int xx = x0; xx < x1; xx++) {
						uint32_t c = row[xx];
						r += (c >> 16) & 0xFF; g += (c >> 8) & 0xFF; b += c & 0xFF; n++;
					}
				}
				dp[y * dpitch + x] = 0xFF000000u | ((r / n) << 16) | ((g / n) << 8) | (b / n);
			}
		}
	}
	if (in != src) SDL_FreeSurface(in);
	return out;
}

// reduce to 5 bits per channel (the GBA palette) with a 4x4 ordered dither
static void quantize15(SDL_Surface* s) {
	static const int bayer[4][4] = { {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5} };
	uint32_t* p = (uint32_t*)s->pixels;
	int pitch = s->pitch / 4;
	for (int y = 0; y < s->h; y++) {
		for (int x = 0; x < s->w; x++) {
			uint32_t c = p[y * pitch + x];
			int d = (bayer[y & 3][x & 3] - 8) / 2; // -4..+3, about half a 5-bit step
			uint32_t out = 0xFF000000u;
			for (int sh = 16; sh >= 0; sh -= 8) {
				int v = (int)((c >> sh) & 0xFF) + d;
				if (v < 0) v = 0; if (v > 255) v = 255;
				v >>= 3;
				out |= (uint32_t)((v << 3) | (v >> 2)) << sh;
			}
			p[y * pitch + x] = out;
		}
	}
}

static SDL_Surface* findSized(const char* path, int w, int h) {
	for (int i = 0; i < BRK_SIZED_CACHE; i++) {
		if (sized_art[i].surf && sized_art[i].w == w && sized_art[i].h == h && strcmp(sized_art[i].path, path) == 0) {
			sized_art[i].used = ++sized_art_clock;
			return sized_art[i].surf;
		}
	}
	return NULL;
}

static SDL_Surface* storeSized(const char* path, int w, int h, SDL_Surface* surf) {
	int victim = 0; uint32_t oldest = UINT32_MAX;
	for (int i = 0; i < BRK_SIZED_CACHE; i++) {
		if (!sized_art[i].surf) { victim = i; break; }
		// keep masters longer than sized copies
		uint32_t age = sized_art[i].used + (sized_art[i].w == 0 ? 64u : 0u);
		if (age < oldest) { oldest = age; victim = i; }
	}
	if (sized_art[victim].surf) SDL_FreeSurface(sized_art[victim].surf);
	snprintf(sized_art[victim].path, sizeof(sized_art[victim].path), "%s", path);
	sized_art[victim].w = w; sized_art[victim].h = h;
	sized_art[victim].surf = surf;
	sized_art[victim].used = ++sized_art_clock;
	return surf;
}

// the cover at exactly w x h GBA pixels, as pixel art (NULL if there is no art)
static SDL_Surface* getArtSized(const char* path, int w, int h) {
	if (!path || !path[0] || w <= 0 || h <= 0) return NULL;
	SDL_Surface* hit = findSized(path, w, h);
	if (hit) return hit;
	SDL_Surface* master = findSized(path, 0, 0);
	if (!master) {
		SDL_Surface* full = getCachedArt(path);
		if (!full) return NULL;
		master = boxResample(full, 128, 128);
		if (!master) return NULL;
		storeSized(path, 0, 0, master);
	}
	SDL_Surface* sized = boxResample(master, w, h);
	if (!sized) return NULL;
	quantize15(sized);
	return storeSized(path, w, h, sized);
}

static void loadPrefs(void) {
	FILE* f = fopen(BRICKED_PREFS_FILE, "r");
	if (!f) return;
	int t = 0, s = 1, lm = 1, lb = 60;
	int zm0 = -1, zm1 = -1, zm2 = -1, zb0 = -1, zb1 = -1, zb2 = -1, cues = 1;
	int dp = 0, ds = 0, bz = 0;
	int n = fscanf(f, "%d %d %d %d %d %d %d %d %d %d %d %d %d %d",
	               &t, &s, &lm, &lb, &zm0, &zm1, &zm2, &zb0, &zb1, &zb2, &cues, &dp, &ds, &bz);
	if (n >= 1) {
		if (t >= 0 && t < BRICKED_THEME_COUNT) cur_theme = (BrickedThemeId)t;
		if (n >= 2) sfx_enabled = s ? 1 : 0;
		if (n >= 3 && lm >= 0 && lm <= 5) led_mode = lm;
		if (n >= 4 && lb >= 20 && lb <= 100) led_brightness = lb;
		if (n >= 10) {
			if (zm0 >= 0 && zm0 <= 5) zone_led_mode[0] = zm0;
			if (zm1 >= 0 && zm1 <= 5) zone_led_mode[1] = zm1;
			if (zm2 >= 0 && zm2 <= 5) zone_led_mode[2] = zm2;
			if (zb0 >= 20 && zb0 <= 100) zone_led_brt[0] = zb0;
			if (zb1 >= 20 && zb1 <= 100) zone_led_brt[1] = zb1;
			if (zb2 >= 20 && zb2 <= 100) zone_led_brt[2] = zb2;
		} else {
			for (int i = 0; i < BRICKED_LED_ZONE_COUNT; i++) {
				zone_led_mode[i] = led_mode;
				zone_led_brt[i] = led_brightness;
			}
		}
		if (n >= 11) led_cues_enabled = cues ? 1 : 0;
		if (n >= 12 && dp >= 0 && dp <= 5) global_disp_preset = dp;
		if (n >= 13 && ds >= 0 && ds <= 2) global_disp_scale = ds;
		if (n >= 14 && bz >= 0 && bz <= 5) global_bezel_style = bz;
	}
	fclose(f);
}

static void savePrefs(void) {
	FILE* f = fopen(BRICKED_PREFS_FILE, "w");
	if (!f) return;
	fprintf(f, "%d %d %d %d %d %d %d %d %d %d %d %d %d %d\n",
	        (int)cur_theme, sfx_enabled ? 1 : 0, led_mode, led_brightness,
	        zone_led_mode[0], zone_led_mode[1], zone_led_mode[2],
	        zone_led_brt[0], zone_led_brt[1], zone_led_brt[2],
	        led_cues_enabled ? 1 : 0,
	        global_disp_preset, global_disp_scale, global_bezel_style);
	fclose(f);
}

static void loadPlaytimeDB(void) {
	playtime_count = 0;
	FILE* f = fopen(BRICKED_PLAYTIME_FILE, "r");
	if (!f) return;
	char line[300];
	while (fgets(line, sizeof(line), f) && playtime_count < BRICKED_MAX_PLAYTIME) {
		trimTrailingNewlines(line);
		char* tab = strchr(line, '\t');
		if (!tab) continue;
		*tab = '\0';
		strncpy(playtime_db[playtime_count].path, line, sizeof(playtime_db[0].path) - 1);
		playtime_db[playtime_count].path[sizeof(playtime_db[0].path) - 1] = '\0';
		playtime_db[playtime_count].secs = (uint32_t)strtoul(tab + 1, NULL, 10);
		playtime_count++;
	}
	fclose(f);
}

static void savePlaytimeDB(void) {
	FILE* f = fopen(BRICKED_PLAYTIME_FILE, "w");
	if (!f) return;
	for (int i = 0; i < playtime_count; i++) {
		if (playtime_db[i].path[0] && playtime_db[i].secs > 0)
			fprintf(f, "%s\t%u\n", playtime_db[i].path, (unsigned)playtime_db[i].secs);
	}
	fclose(f);
}

uint32_t BrickedUI_getPlaytime(const char* rom_path) {
	if (!rom_path || !rom_path[0]) return 0;
	for (int i = 0; i < playtime_count; i++)
		if (strcmp(playtime_db[i].path, rom_path) == 0) return playtime_db[i].secs;
	return 0;
}

void BrickedUI_addPlaytime(const char* rom_path, uint32_t secs) {
	if (!rom_path || !rom_path[0] || secs == 0) return;
	for (int i = 0; i < playtime_count; i++) {
		if (strcmp(playtime_db[i].path, rom_path) == 0) {
			playtime_db[i].secs += secs;
			savePlaytimeDB();
			return;
		}
	}
	if (playtime_count < BRICKED_MAX_PLAYTIME) {
		strncpy(playtime_db[playtime_count].path, rom_path, sizeof(playtime_db[0].path) - 1);
		playtime_db[playtime_count].path[sizeof(playtime_db[0].path) - 1] = '\0';
		playtime_db[playtime_count].secs = secs;
		playtime_count++;
		savePlaytimeDB();
	}
}

void BrickedUI_formatPlaytime(uint32_t secs, char* buf, size_t sz) {
	if (!buf || sz == 0) return;
	if (secs < 60) {
		snprintf(buf, sz, "%us", (unsigned)secs);
	} else if (secs < 3600) {
		snprintf(buf, sz, "%um", (unsigned)(secs / 60));
	} else {
		unsigned h = (unsigned)(secs / 3600);
		unsigned m = (unsigned)((secs % 3600) / 60);
		if (m > 0) snprintf(buf, sz, "%uh %um", h, m);
		else snprintf(buf, sz, "%uh", h);
	}
}

void BrickedUI_getLibraryStats(uint32_t* total_secs, char* top_title, size_t top_sz, uint32_t* top_secs) {
	uint32_t tot = 0, best = 0;
	const char* best_path = NULL;
	for (int i = 0; i < playtime_count; i++) {
		tot += playtime_db[i].secs;
		if (playtime_db[i].secs > best) { best = playtime_db[i].secs; best_path = playtime_db[i].path; }
	}
	if (total_secs) *total_secs = tot;
	if (top_secs) *top_secs = best;
	if (top_title && top_sz > 0) {
		top_title[0] = '\0';
		if (best_path && best_path[0]) {
			const char* sl = strrchr(best_path, '/');
			const char* nm = sl ? (sl + 1) : best_path;
			snprintf(top_title, top_sz, "%s", nm);
			char* dot = strrchr(top_title, '.');
			if (dot) *dot = '\0';
		}
	}
}

static void loadCoresDB(void) {
	cores_count = 0;
	FILE* f = fopen(BRICKED_CORES_FILE, "r");
	if (!f) return;
	char line[300];
	while (fgets(line, sizeof(line), f) && cores_count < BRICKED_MAX_CORES) {
		trimTrailingNewlines(line);
		char* tab = strchr(line, '\t');
		if (!tab) continue;
		*tab = '\0';
		int cid = atoi(tab + 1);
		if (cid < 0 || cid > 2) cid = 0;
		snprintf(cores_db[cores_count].path, sizeof(cores_db[0].path), "%s", line);
		cores_db[cores_count].core_id = cid;
		cores_count++;
	}
	fclose(f);
}

static void saveCoresDB(void) {
	FILE* f = fopen(BRICKED_CORES_FILE, "w");
	if (!f) return;
	for (int i = 0; i < cores_count; i++) {
		if (cores_db[i].path[0] && cores_db[i].core_id != 0)
			fprintf(f, "%s\t%d\n", cores_db[i].path, cores_db[i].core_id);
	}
	fclose(f);
}

int BrickedUI_getCoreOverride(const char* rom_path) {
	if (!rom_path || !rom_path[0]) return 0;
	for (int i = 0; i < cores_count; i++)
		if (strcmp(cores_db[i].path, rom_path) == 0) return cores_db[i].core_id;
	return 0;
}

int BrickedUI_cycleCoreOverride(const char* rom_path) {
	if (!rom_path || !rom_path[0]) return 0;
	for (int i = 0; i < cores_count; i++) {
		if (strcmp(cores_db[i].path, rom_path) == 0) {
			cores_db[i].core_id = (cores_db[i].core_id + 1) % 3;
			saveCoresDB();
			return cores_db[i].core_id;
		}
	}
	if (cores_count < BRICKED_MAX_CORES) {
		snprintf(cores_db[cores_count].path, sizeof(cores_db[0].path), "%s", rom_path);
		cores_db[cores_count].core_id = 1;
		cores_count++;
		saveCoresDB();
		return 1;
	}
	return 0;
}

const char* BrickedUI_coreOverrideLabel(int ov) {
	if (ov == 1) return "mGBA";
	if (ov == 2) return "gpSP";
	return "Default";
}

static void loadFavs(void) {
	favs_count = 0;
	FILE* f = fopen(BRICKED_FAVS_FILE, "r");
	if (!f) return;
	char line[256];
	while (fgets(line, sizeof(line), f) && favs_count < BRICKED_MAX_FAVS) {
		trimTrailingNewlines(line);
		if (!line[0]) continue;
		strncpy(favs_db[favs_count], line, sizeof(favs_db[0]) - 1);
		favs_db[favs_count][sizeof(favs_db[0]) - 1] = '\0';
		favs_count++;
	}
	fclose(f);
}

static void saveFavs(void) {
	FILE* f = fopen(BRICKED_FAVS_FILE, "w");
	if (!f) return;
	for (int i = 0; i < favs_count; i++) {
		if (favs_db[i][0]) fprintf(f, "%s\n", favs_db[i]);
	}
	fclose(f);
}

int BrickedUI_isFavorite(const char* rom_path) {
	if (!rom_path || !rom_path[0]) return 0;
	for (int i = 0; i < favs_count; i++)
		if (strcmp(favs_db[i], rom_path) == 0) return 1;
	return 0;
}

int BrickedUI_toggleFavorite(const char* rom_path) {
	if (!rom_path || !rom_path[0]) return 0;
	for (int i = 0; i < favs_count; i++) {
		if (strcmp(favs_db[i], rom_path) == 0) {
			for (int j = i; j < favs_count - 1; j++) strcpy(favs_db[j], favs_db[j + 1]);
			favs_count--;
			saveFavs();
			BrickedUI_playSFX(BRICKED_SFX_BACK);
			return 0;
		}
	}
	if (favs_count < BRICKED_MAX_FAVS) {
		strncpy(favs_db[favs_count], rom_path, sizeof(favs_db[0]) - 1);
		favs_db[favs_count][sizeof(favs_db[0]) - 1] = '\0';
		favs_count++;
		saveFavs();
		spawnSparks(194.0f, 55.0f, 0xF5C428, 10);
		BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
		return 1;
	}
	return 0;
}

int BrickedUI_getFavoriteCount(void) { return favs_count; }
const char* BrickedUI_getFavoritePath(int idx) {
	return (idx >= 0 && idx < favs_count) ? favs_db[idx] : NULL;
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
	bezel_drawn = 0;
	bezel_last_target = NULL;
	last_led_state = 0xFFFFFFFFu;
	loadPrefs();
	loadFavs();
	loadStatusDB();
	loadPlaytimeDB();
	loadCoresDB();
	bakeAllSFX();
}

void BrickedUI_quit(void) {
	BrickedUI_audioQuit();
	for (int i = 0; i < BRICKED_SFX_COUNT; i++) {
		if (sfx_cache[i].pcm) { free(sfx_cache[i].pcm); sfx_cache[i].pcm = NULL; }
		sfx_cache[i].bytes = 0;
	}
	sfx_baked = 0;
	savePrefs();
	saveFavs();
	saveStatusDB();
	savePlaytimeDB();
	saveCoresDB();
	clearArtCache();
	if (gba_fb) { SDL_FreeSurface(gba_fb); gba_fb = NULL; }
	if (live_hud_240) { SDL_FreeSurface(live_hud_240); live_hud_240 = NULL; }
	if (live_hud_surf) { SDL_FreeSurface(live_hud_surf); live_hud_surf = NULL; }
	if (bezel_surf) { SDL_FreeSurface(bezel_surf); bezel_surf = NULL; }
	bezel_tried = 0;
	bezel_drawn = 0;
}

void BrickedUI_invalidateBezel(void) {
	bezel_drawn = 0;
}

void BrickedUI_clearSlotCache(void) {
	for (int i = 0; i < BRICKED_ART_CACHE; i++) {
		if (art_cache[i].path[0] && strstr(art_cache[i].path, ".bmp")) {
			if (art_cache[i].surf) { SDL_FreeSurface(art_cache[i].surf); art_cache[i].surf = NULL; }
			art_cache[i].path[0] = '\0';
			art_cache[i].missing = 0;
			art_cache[i].used_tick = 0;
		}
	}
}

void BrickedUI_clearArtCache(void) {
	clearArtCache();
}

void BrickedUI_showToast(const char* msg, uint32_t accent_hex) {
	if (!msg || !msg[0]) return;
	snprintf(toast_msg, sizeof(toast_msg), "%s", msg);
	toast_accent = accent_hex ? accent_hex : THEMES[cur_theme].accent;
	toast_until_ms = SDL_GetTicks() + 1350;
}

void BrickedUI_showAlphaBadge(char letter) {
	if (letter >= 'a' && letter <= 'z') letter = (char)(letter - 'a' + 'A');
	if (letter < 'A' || letter > 'Z') letter = '#';
	alpha_badge_ch = letter;
	alpha_badge_until_ms = SDL_GetTicks() + 720;
}

void BrickedUI_haptic(int strength, int duration_ms) {
	if (!CFG_getHaptics()) return;
	if (strength < 1) strength = 1;
	if (strength > 10) strength = 10;
	if (duration_ms < 8) duration_ms = 8;
	VIB_singlePulse(strength, duration_ms);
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
	last_led_state = 0xFFFFFFFFu;
	savePrefs();
}
const char* BrickedUI_getThemeName(BrickedThemeId id) {
	return (id >= 0 && id < BRICKED_THEME_COUNT) ? THEMES[id].name : THEMES[0].name;
}

static void reloadBezelSoon(void) {
	if (bezel_surf) { SDL_FreeSurface(bezel_surf); bezel_surf = NULL; }
	bezel_tried = 0;
	bezel_drawn = 0;
}

int BrickedUI_getDisplayPreset(void) { return global_disp_preset; }
void BrickedUI_setDisplayPreset(int preset) {
	if (preset < 0) preset = 5;
	if (preset > 5) preset = 0;
	global_disp_preset = preset;
	savePrefs();
}
const char* BrickedUI_getDisplayPresetName(int preset) {
	switch (preset) {
		case 0: return "Original GBA";
		case 1: return "Backlit SP";
		case 2: return "Vivid";
		case 3: return "Sharp Raw";
		case 4: return "Soft LCD";
		case 5: return "Frontlit SP";
		default: return "Original GBA";
	}
}

int BrickedUI_getDisplayScale(void) { return global_disp_scale; }
void BrickedUI_setDisplayScale(int scale) {
	if (scale < 0) scale = 2;
	if (scale > 2) scale = 0;
	global_disp_scale = scale;
	reloadBezelSoon();
	savePrefs();
}
const char* BrickedUI_getDisplayScaleName(int scale) {
	switch (scale) {
		case 0: return "Full Width";
		case 1: return "Native 4x";
		case 2: return "Fullscreen";
		default: return "Full Width";
	}
}

int BrickedUI_getBezelStyle(void) { return global_bezel_style; }
void BrickedUI_setBezelStyle(int style) {
	if (style < 0) style = 5;
	if (style > 5) style = 0;
	global_bezel_style = style;
	reloadBezelSoon();
	savePrefs();
}
const char* BrickedUI_getBezelStyleName(int style) {
	switch (style) {
		case 0: return "Hammer";
		case 1: return "Gunmetal";
		case 2: return "Indigo";
		case 3: return "Spice";
		case 4: return "Famicom";
		case 5: return "None";
		default: return "Hammer";
	}
}
const char* BrickedUI_getBezelFilename(int style, int is_native) {
	static const char* full_files[6] = {
		"brickedui_gba_hammer.png", "brickedui_gba_gunmetal.png",
		"brickedui_gba_indigo.png", "brickedui_gba_spice.png",
		"brickedui_gba_famicom.png", "None"
	};
	static const char* nat_files[6] = {
		"brickedui_gba_hammer_native.png", "brickedui_gba_gunmetal_native.png",
		"brickedui_gba_indigo_native.png", "brickedui_gba_spice_native.png",
		"brickedui_gba_famicom_native.png", "None"
	};
	if (style < 0 || style > 5) style = 0;
	return is_native ? nat_files[style] : full_files[style];
}

BrickedStatusTag BrickedUI_getStatusTag(const char* rom_path) {
	if (!rom_path) return BRICKED_STATUS_NONE;
	for (int i = 0; i < status_count; i++)
		if (strcmp(status_db[i].path, rom_path) == 0) return status_db[i].tag;
	return BRICKED_STATUS_NONE;
}

void BrickedUI_setStatusTag(const char* rom_path, BrickedStatusTag tag) {
	if (!rom_path || !rom_path[0]) return;
	for (int i = 0; i < status_count; i++) {
		if (strcmp(status_db[i].path, rom_path) == 0) {
			status_db[i].tag = tag;
			saveStatusDB();
			return;
		}
	}
	if (tag != BRICKED_STATUS_NONE && status_count < BRICKED_MAX_STATUS) {
		strncpy(status_db[status_count].path, rom_path, sizeof(status_db[status_count].path) - 1);
		status_db[status_count].path[sizeof(status_db[status_count].path) - 1] = '\0';
		status_db[status_count].tag = tag;
		status_count++;
		saveStatusDB();
	}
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

int BrickedUI_getStatusCount(BrickedStatusTag tag) {
	int c = 0;
	for (int i = 0; i < status_count; i++)
		if (status_db[i].tag == tag && status_db[i].path[0]) c++;
	return c;
}

const char* BrickedUI_getStatusPathByTag(BrickedStatusTag tag, int idx) {
	int c = 0;
	for (int i = 0; i < status_count; i++) {
		if (status_db[i].tag == tag && status_db[i].path[0]) {
			if (c == idx) return status_db[i].path;
			c++;
		}
	}
	return NULL;
}

int BrickedUI_getLedMode(void) { return led_mode; }
void BrickedUI_setLedMode(int mode) {
	if (mode < 0) mode = 5;
	if (mode > 5) mode = 0;
	led_mode = mode;
	for (int i = 0; i < BRICKED_LED_ZONE_COUNT; i++) zone_led_mode[i] = mode;
	last_led_state = 0xFFFFFFFFu;
	savePrefs();
}
const char* BrickedUI_getLedModeName(int mode) {
	switch (mode) {
		case 0: return "Off";
		case 1: return "Theme";
		case 2: return "Breath";
		case 3: return "Rainbow";
		case 4: return "Warm";
		case 5: return "Game";
		default: return "Off";
	}
}
int BrickedUI_getLedBrightness(void) { return led_brightness; }
void BrickedUI_setLedBrightness(int pct) {
	if (pct < 20) pct = 20;
	if (pct > 100) pct = 100;
	led_brightness = pct;
	for (int i = 0; i < BRICKED_LED_ZONE_COUNT; i++) zone_led_brt[i] = pct;
	last_led_state = 0xFFFFFFFFu;
	savePrefs();
}

int BrickedUI_getZoneLedMode(int zone) {
	if (zone < 0 || zone >= BRICKED_LED_ZONE_COUNT) return led_mode;
	return zone_led_mode[zone];
}
void BrickedUI_setZoneLedMode(int zone, int mode) {
	if (zone < 0 || zone >= BRICKED_LED_ZONE_COUNT) return;
	if (mode < 0) mode = 5;
	if (mode > 5) mode = 0;
	zone_led_mode[zone] = mode;
	last_led_state = 0xFFFFFFFFu;
	savePrefs();
}
int BrickedUI_getZoneLedBrightness(int zone) {
	if (zone < 0 || zone >= BRICKED_LED_ZONE_COUNT) return led_brightness;
	return zone_led_brt[zone];
}
void BrickedUI_setZoneLedBrightness(int zone, int pct) {
	if (zone < 0 || zone >= BRICKED_LED_ZONE_COUNT) return;
	if (pct < 20) pct = 20;
	if (pct > 100) pct = 100;
	zone_led_brt[zone] = pct;
	last_led_state = 0xFFFFFFFFu;
	savePrefs();
}
int BrickedUI_getLedCuesEnabled(void) { return led_cues_enabled; }
void BrickedUI_setLedCuesEnabled(int enabled) {
	led_cues_enabled = enabled ? 1 : 0;
	last_led_state = 0xFFFFFFFFu;
	savePrefs();
}
void BrickedUI_flashLedCue(uint32_t rgb, int duration_ms) {
	if (!led_cues_enabled || CFG_getMuteLEDs()) return;
	led_cue_rgb = rgb & 0xFFFFFFu;
	led_cue_until_ms = SDL_GetTicks() + (uint32_t)(duration_ms > 0 ? duration_ms : 350);
	last_led_state = 0xFFFFFFFFu;
}

uint32_t BrickedUI_getGameAccentColor(const char* title) {
	return pickGameMood(title, NULL, NULL, NULL);
}

static void writeSysfsStr(const char* path, const char* val) {
	FILE* f = fopen(path, "w");
	if (!f) return;
	fputs(val, f);
	fclose(f);
}

static void applyZoneSysfs(const char* scale_path, const char* zone_id, int mode, int brt, uint32_t col, int force_eff) {
	char bbuf[16], cbuf[16], ebuf[8], p[64];
	// Real TrimUI Brick sysfs effect IDs: 2=Breathe, 4=Static, 8=Rainbow (5=Blink1, 6=Blink2)
	int eff = (force_eff > 0) ? force_eff : ((mode == 2) ? 2 : ((mode == 3) ? 8 : 4));
	int out_brt = (mode == 0) ? 0 : brt;
	snprintf(bbuf, sizeof(bbuf), "%d\n", out_brt);
	if (scale_path) writeSysfsStr(scale_path, bbuf);
	if (out_brt > 0) {
		snprintf(cbuf, sizeof(cbuf), "%06X\n", col & 0xFFFFFFu);
		snprintf(ebuf, sizeof(ebuf), "%d\n", eff);
		snprintf(p, sizeof(p), "/sys/class/led_anim/effect_cycles_%s", zone_id);
		writeSysfsStr(p, "-1\n");
		snprintf(p, sizeof(p), "/sys/class/led_anim/effect_duration_%s", zone_id);
		writeSysfsStr(p, (eff == 2) ? "2000\n" : ((eff == 8) ? "3000\n" : "1000\n"));
		snprintf(p, sizeof(p), "/sys/class/led_anim/effect_rgb_hex_%s", zone_id);
		writeSysfsStr(p, cbuf);
		snprintf(p, sizeof(p), "/sys/class/led_anim/effect_%s", zone_id);
		writeSysfsStr(p, ebuf);
	}
}

void BrickedUI_syncLED(uint32_t accent_rgb, int has_paused_game, int battery_pct) {
	uint32_t now = SDL_GetTicks();
	int cue_active = (led_cues_enabled && led_cue_until_ms != 0 && now < led_cue_until_ms);
	if (!cue_active && led_cue_until_ms != 0) {
		led_cue_until_ms = 0;
		last_led_state = 0xFFFFFFFFu;
	}
	int global_mute = CFG_getMuteLEDs();
	int low_bat = (!global_mute && led_cues_enabled && battery_pct > 0 && battery_pct <= 15);
	int any_game_mode = (zone_led_mode[0] == 5 || zone_led_mode[1] == 5 || zone_led_mode[2] == 5);

	uint32_t h = (uint32_t)(cur_theme << 28) ^ (uint32_t)(global_mute << 27) ^ (uint32_t)(low_bat << 26)
	           ^ (uint32_t)(has_paused_game << 25) ^ (uint32_t)(cue_active ? (led_cue_rgb ^ 0xA55A00u) : 0)
	           ^ (uint32_t)(any_game_mode ? (accent_rgb & 0xFFFFFFu) : 0);
	for (int i = 0; i < BRICKED_LED_ZONE_COUNT; i++) {
		h = (h * 31u) ^ ((uint32_t)zone_led_mode[i] << 8) ^ (uint32_t)zone_led_brt[i];
	}
	if (h == last_led_state) return;
	last_led_state = h;

	uint32_t base_col = has_paused_game ? THEMES[cur_theme].accentHi : THEMES[cur_theme].accent;
	uint32_t game_col = (accent_rgb & 0xFFFFFFu) ? (accent_rgb & 0xFFFFFFu) : base_col;

	// Zone 0: Top/Back Bar (m)
	int m0 = global_mute ? 0 : zone_led_mode[0];
	uint32_t c0 = (m0 == 4) ? 0xFFE4B8u : ((m0 == 5) ? game_col : base_col);
	int f0 = 0;
	if (low_bat && m0 != 0) { c0 = 0xE83820u; f0 = 2; } // smooth red breathe on low battery
	applyZoneSysfs("/sys/class/led_anim/max_scale", "m", m0, zone_led_brt[0], c0, f0);

	// Zone 1: Triggers (lr)
	int m1 = global_mute ? 0 : zone_led_mode[1];
	uint32_t c1 = (m1 == 4) ? 0xFFE4B8u : ((m1 == 5) ? game_col : base_col);
	int f1 = 0;
	if (cue_active && m1 != 0) { c1 = led_cue_rgb; f1 = (led_cue_rgb == 0xF5C428u) ? 8 : 4; }
	applyZoneSysfs("/sys/class/led_anim/max_scale_lr", "lr", m1, zone_led_brt[1], c1, f1);

	// Zone 2: Function keys (f1 + f2 share max_scale_f1f2)
	int m2 = global_mute ? 0 : zone_led_mode[2];
	uint32_t c2 = (m2 == 4) ? 0xFFE4B8u : ((m2 == 5) ? game_col : base_col);
	applyZoneSysfs("/sys/class/led_anim/max_scale_f1f2", "f1", m2, zone_led_brt[2], c2, 0);
	applyZoneSysfs(NULL, "f2", m2, zone_led_brt[2], c2, 0);
}

void BrickedUI_forceSyncLED(void) {
	last_led_state = 0xFFFFFFFFu;
	BrickedUI_syncLED(THEMES[cur_theme].accent, 0, 100);
}

void BrickedUI_onNavigate(int dir, int view_mode) {
	hero_pop_vel += 0.55f; // kick: the cover swells, then settles with a small bounce
	BrickedUI_haptic(1, 8); // light tick on every move (respects the Haptics setting)
	gloss_sweep = 0.0f;
	sparkle_tick = 15;
	spawnSparks(view_mode == BRICKED_VIEW_SHELF ? (dir > 0 ? 158.0f : 82.0f) : 194.0f, 58.0f, THEMES[cur_theme].accent, 5);
	BrickedUI_playSFX(dir > 0 ? BRICKED_SFX_FLICK_NEXT : BRICKED_SFX_FLICK_PREV);
}

void BrickedUI_onViewSwitch(int selected) {
	shelf_pos = (float)selected;
	shelf_vel = 0.0f;
	list_pos = (float)selected;
	list_vel = 0.0f;
	gloss_sweep = 0.0f;
	sparkle_tick = 14;
	BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
}

void BrickedUI_onSlotsOpen(void) {
	slots_slide = 0.0f;
	BrickedUI_playSFX(BRICKED_SFX_FLIP);
}

void BrickedUI_onOptionsOpen(void) {
	opts_slide = 0.0f;
	opts_sel_anim = 0.0f;
	opts_animating = 1;
}

int BrickedUI_isOptionsAnimating(void) {
	return opts_animating;
}

int BrickedUI_isAnimating(void) {
	if (cfg_animating || sw_animating) return 1;
	if (fabsf(shelf_vel) > 0.004f) return 1;
	if (fabsf(list_vel) > 0.004f) return 1;
	if (fabsf(hero_pop) > 0.004f || fabsf(hero_pop_vel) > 0.004f) return 1;
	if (marquee_live) return 1; // a long selected title is scrolling
	if (gloss_sweep < 1.0f) return 1;
	if (sparkle_tick > 0 || spark_count > 0) return 1;
	if (slots_slide < 0.99f) return 1;
	uint32_t now = SDL_GetTicks();
	if (toast_until_ms != 0 && now < toast_until_ms) return 1;
	if (alpha_badge_until_ms != 0 && now < alpha_badge_until_ms) return 1;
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

static void drawTopBar(SDL_Surface* s, const char** tab_names, int tab_count, int active_tab,
                       int selected, int total, uint32_t mood, int battery_pct, int yOff) {
	const BrickedTheme* th = &THEMES[cur_theme];
	int y = yOff;
	fillRect(s, 0, y, 240, 17, th->bar);
	fillRect(s, 0, y, 240, 1, 0xFFFFFF);
	fillRect(s, 0, y + 16, 240, 1, th->barLine);

	// L2 / R2 Header Tabs (GBA | Recent | Fav | Tools ...)
	pxNotchedRect(s, 2, y + 4, 14, 9, 0x282C34); drawVWF(s, "L2", 4, y + 5, 0xFFFFFF, 0);
	int tx = 19;
	int max_tx = 125;
	if (tab_names && tab_count > 0) {
		// Show active tab + next tabs fitting in header strip
		for (int k = 0; k < tab_count && tx < max_tx - 16; k++) {
			int ti = (active_tab + k) % tab_count;
			const char* nm = (tab_names[ti] && tab_names[ti][0]) ? tab_names[ti] : "Tab";
			int is_act = (k == 0);
			int tw = measureVWF(nm, is_act);
			if (k > 0 && tx + tw > max_tx) break;
			if (is_act) {
				drawVWFClipped(s, nm, tx, y + 5, max_tx - tx, mood, 1);
				int uw = tw < (max_tx - tx) ? tw : (max_tx - tx);
				fillRect(s, tx, y + 15, uw > 10 ? uw : 14, 2, mood);
			} else {
				drawVWFClipped(s, nm, tx, y + 5, max_tx - tx, th->muted, 0);
			}
			tx += tw + 7;
		}
	} else {
		drawVWF(s, "BrickedUI", tx, y + 5, mood, 1);
		fillRect(s, tx, y + 15, 42, 2, mood);
	}
	pxNotchedRect(s, 127, y + 4, 15, 9, 0x282C34); drawVWF(s, "R2", 129, y + 5, 0xFFFFFF, 0);

	// Compact item counter
	char cnt[16];
	snprintf(cnt, sizeof(cnt), "%d/%d", total > 0 ? (selected + 1) : 0, total);
	drawVWFClipped(s, cnt, 144, y + 5, 34, th->muted, 0);

	// Clock (24h or 12h per CFG_getClock24H)
	time_t now = time(NULL);
	struct tm* lt = localtime(&now);
	char clk[10] = "12:00";
	if (lt) {
		if (CFG_getClock24H()) snprintf(clk, sizeof(clk), "%02d:%02d", lt->tm_hour, lt->tm_min);
		else {
			int h12 = lt->tm_hour % 12; if (h12 == 0) h12 = 12;
			snprintf(clk, sizeof(clk), "%2d:%02d", h12, lt->tm_min);
		}
	}
	drawVWF(s, clk, 179, y + 5, th->ink, 0);

	// Actual Battery Percentage + mini icon
	int bp = battery_pct;
	if (bp < 0) bp = 0;
	if (bp > 100) bp = 100;
	char bstr[8];
	snprintf(bstr, sizeof(bstr), "%d%%", bp);
	uint32_t bcol = (bp <= 15) ? 0xE86820 : th->accent;
	int bw = measureVWF(bstr, 0);
	drawVWF(s, bstr, 224 - bw, y + 5, bp <= 15 ? 0xE86820 : th->ink, 0);

	fillRect(s, 226, y + 5, 10, 7, 0x282C34);
	fillRect(s, 236, y + 7, 2, 3, 0x282C34);
	fillRect(s, 227, y + 6, 8, 5, th->bar);
	int fillW = (bp * 6 + 50) / 100;
	if (fillW < 1 && bp > 0) fillW = 1;
	if (fillW > 6) fillW = 6;
	fillRect(s, 228, y + 7, fillW, 3, bcol);
}

static void drawBottomBar(SDL_Surface* s, const char* keys[], const char* labels[], int count, uint32_t menuCol, int yOff) {
	const BrickedTheme* th = &THEMES[cur_theme];
	int y = 146 + yOff;
	fillRect(s, 0, y, 240, 14, th->bar);
	fillRect(s, 0, y, 240, 1, th->barLine);
	int x = 4;
	for (int i = 0; i < count; i++) {
		const char* key = keys[i], *lbl = labels[i];
		int isMenu = (strcmp(key, "MENU") == 0);
		int isPill = ((int)strlen(key) > 1);
		int kw = measureVWF(key, 1) + (isPill ? 5 : 4);
		uint32_t bg = isMenu ? menuCol : (isPill ? 0x323844 : 0x1C2026);
		uint32_t hi = isMenu ? 0x8EF5C0 : (isPill ? 0x586070 : 0x3A404C);
		pxNotchedRect(s, x, y + 3, kw, 9, bg);
		fillRect(s, x + 2, y + 3, kw - 4, 1, hi);
		drawVWF(s, key, x + 2, y + 4, 0xFFFFFF, 1);
		x += kw + 2;
		drawVWF(s, lbl, x, y + 4, th->ink, 0);
		x += measureVWF(lbl, 0) + 6;
	}
}

// where the selected (hero) cover was last drawn, so launch/resume animations
// can start from the cover the player is looking at instead of the centre
static int hero_cx = 120, hero_cy = 80, hero_size = 72;

static void drawGameMedia240(SDL_Surface* s, int cx, int cy, int size,
                             const BrickedShelfItem* item, int isHero,
                             int cartMode, uint32_t mood, uint32_t shellCol, uint32_t lipCol) {
	const BrickedTheme* th = &THEMES[cur_theme];
	SDL_Surface* art = getCachedArt(item ? item->art_path : NULL);
	int w = size, h = size, x = cx - w / 2, y = cy - h / 2;
	if (isHero && s == gba_fb) { hero_cx = cx; hero_cy = cy; hero_size = size; }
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
		SDL_Surface* px_art = art ? getArtSized(item->art_path, sw, sh) : NULL;
		if (px_art) { SDL_Rect dst = { sx, sy, sw, sh }; SDL_BlitSurface(px_art, NULL, s, &dst); }
		else fillRect(s, sx, sy, sw, sh, mood);
		int ax = cx0 + cw / 2, ay = cy0 + ch - 5;
		fillRect(s, ax - 3, ay, 7, 1, 0x22262E); fillRect(s, ax - 2, ay + 1, 5, 1, 0x22262E);
		fillRect(s, ax - 1, ay + 2, 3, 1, 0x22262E); fillRect(s, ax, ay + 3, 1, 1, 0x22262E);
	} else {
		drawSculptedFrame(s, x, y, w, h, isHero ? mood : th->muted, 0xFFFFFF, 0xFFFFFF, 0xC0C8D2);
		int ix = x + 3, iy = y + 3, iw = w - 6, ih = h - 6;
		SDL_Surface* px_art = (art && iw > 4) ? getArtSized(item->art_path, iw, ih) : NULL;
		if (px_art) { SDL_Rect dst = { ix, iy, iw, ih }; SDL_BlitSurface(px_art, NULL, s, &dst); }
		else {
			fillRect(s, ix, iy, iw, ih, mood);
			if (item && item->title && item->title[0]) {
				char ini[4] = { item->title[0], item->title[1] ? item->title[1] : '\0', '\0' };
				drawVWF(s, ini, ix + (iw - measureVWF(ini, 1)) / 2, iy + (ih - 7) / 2, 0xFFFFFF, 1);
			}
		}
		// Diagonal glossy sheen sweep across active hero art
		if (isHero && gloss_sweep < 1.0f && iw > 20) {
			gloss_sweep += 0.06f;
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
	if (isHero && item && !item->is_dir && BrickedUI_isFavorite(item->path)) {
		drawStarIcon(s, x + w - 10, y + 3, 0xF5B818);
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
                                  const char* rom_path, const char* title, int slot_idx,
                                  int is_save_mode, uint32_t mood) {
	const BrickedTheme* th = &THEMES[cur_theme];
	slots_slide += (1.0f - slots_slide) * 0.30f;
	if (slots_slide > 0.99f) slots_slide = 1.0f;
	blendRect(s, 0, 17, 240, 129, BRK_DIM_COLOR, (uint8_t)(BRK_DIM_ALPHA * slots_slide));
	int x = 6, y = 18 + (int)((1.0f - slots_slide) * 128.0f), w = 228, h = 125;
	drawPanel240(s, x, y, w, h, NULL, mood);

	char hdr[96];
	snprintf(hdr, sizeof(hdr), "%s * %s", title ? title : (rom_file ? rom_file : "Game"),
	         is_save_mode ? "Save State" : "Save States");
	drawVWFClipped(s, hdr, x + 7, y + 5, 168, 0xFFFFFF, 1);

	// Optional playtime badge on top-right of header
	uint32_t pt = rom_path ? BrickedUI_getPlaytime(rom_path) : 0;
	if (pt > 0) {
		char pt_s[20];
		BrickedUI_formatPlaytime(pt, pt_s, sizeof(pt_s));
		int pw = measureVWF(pt_s, 0);
		drawVWF(s, pt_s, x + w - pw - 7, y + 5, 0xE8FFF2, 0);
	}

	// Scan all 8 slots for timestamps to mark the newest save
	char bmp_paths[8][512];
	time_t mtimes[8];
	int latest_slot = -1;
	time_t latest_mt = 0;
	for (int i = 0; i < 8; i++) {
		snprintf(bmp_paths[i], sizeof(bmp_paths[i]), "%s/.minui/%s/%s.%d.bmp",
		         SHARED_USERDATA_PATH, emu_name ? emu_name : "", rom_file ? rom_file : "", i);
		struct stat st;
		if (stat(bmp_paths[i], &st) == 0) {
			mtimes[i] = st.st_mtime;
			if (st.st_mtime > latest_mt) { latest_mt = st.st_mtime; latest_slot = i; }
		} else {
			mtimes[i] = 0;
		}
	}

	// 4 columns x 2 rows visual thumbnail grid (all 8 slots visible together)
	const int cols = 4;
	const int cw = 51, ch = 39, gap_x = 4, gap_y = 5;
	int gx0 = x + 6, gy0 = y + 19;
	for (int i = 0; i < 8; i++) {
		int col = i % cols, row = i / cols;
		int cx = gx0 + col * (cw + gap_x);
		int cy = gy0 + row * (ch + gap_y);
		int sel = (i == slot_idx);
		int is_latest = (i == latest_slot);

		if (sel) {
			pxNotchedRect(s, cx - 2, cy - 2, cw + 4, ch + 4, mood);
			fillRect(s, cx - 1, cy - 1, cw + 2, ch + 2, 0xFFFFFF);
		} else {
			fillRect(s, cx - 1, cy - 1, cw + 2, ch + 2, th->barLine);
		}
		fillRect(s, cx, cy, cw, ch, 0x161A20);

		SDL_Surface* shot = (mtimes[i] > 0) ? getCachedArt(bmp_paths[i]) : NULL;
		if (shot) {
			SDL_Rect dst = { cx + 1, cy + 1, cw - 2, ch - 2 };
			SDL_BlitScaled(shot, NULL, s, &dst);
		} else {
			drawVWF(s, "EMPTY", cx + (cw - measureVWF("EMPTY", 0)) / 2, cy + 17, 0x5A6474, 0);
		}

		// Slot number badge (top-left)
		fillRect(s, cx + 1, cy + 1, 13, 8, sel ? mood : 0x14181E);
		char sb[6]; snprintf(sb, sizeof(sb), "S%d", i + 1);
		drawVWF(s, sb, cx + 3, cy + 2, 0xFFFFFF, 0);

		// Most recent save indicator (top-right)
		if (is_latest) {
			fillRect(s, cx + cw - 19, cy + 1, 18, 8, 0xD89818);
			drawVWF(s, "NEW", cx + cw - 17, cy + 2, 0xFFFFFF, 0);
		}
	}

	// Footer metadata bar for the selected slot
	int fy = y + h - 18;
	fillRect(s, x + 6, fy, w - 12, 1, th->barLine);
	char foot[80];
	if (mtimes[slot_idx] > 0) {
		struct tm* lt = localtime(&mtimes[slot_idx]);
		char tbuf[32] = "";
		if (lt) strftime(tbuf, sizeof(tbuf), "%b %d %H:%M", lt);
		snprintf(foot, sizeof(foot), "Slot %d * %s%s", slot_idx + 1, tbuf,
		         (slot_idx == latest_slot) ? " (Latest)" : "");
	} else {
		snprintf(foot, sizeof(foot), "Slot %d * Empty Slot", slot_idx + 1);
	}
	drawVWFClipped(s, foot, x + 7, fy + 4, 152, th->ink, 1);
	const char* act = is_save_mode ? "A: Save" : "A: Load";
	int aw = measureVWF(act, 1);
	drawVWF(s, act, x + w - aw - 8, fy + 4, mood, 1);
}

void BrickedUI_setHud(int show_setting, int brightness, int volume) {
	hud_mode = (show_setting == 1 || show_setting == 2) ? show_setting : 0;
	hud_brightness = brightness;
	hud_volume = volume;
}

static void drawHudOverlay240(SDL_Surface* s) {
	if (!s || (hud_mode != 1 && hud_mode != 2)) return;
	const BrickedTheme* th = &THEMES[cur_theme];
	int x = 44, y = 19, w = 152, h = 19;
	pxNotchedRect(s, x + 2, y + 2, w, h, 0x101318);
	drawSculptedFrame(s, x, y, w, h, th->ink, th->bar, 0xFFFFFF, th->floorLine);
	const char* tag = (hud_mode == 1) ? "BRT" : "VOL";
	int val = (hud_mode == 1) ? hud_brightness : hud_volume;
	int maxv = (hud_mode == 1) ? 10 : 20;
	if (val < 0) val = 0;
	if (val > maxv) val = maxv;
	pxNotchedRect(s, x + 5, y + 4, 24, 11, th->ink);
	drawVWF(s, tag, x + 8, y + 6, th->accentHi, 1);
	// 10 crisp Hammer Metal segmented bars
	int filled = (val * 10 + (maxv / 2)) / maxv;
	if (val > 0 && filled == 0) filled = 1;
	for (int i = 0; i < 10; i++) {
		int bx = x + 33 + i * 9;
		fillRect(s, bx, y + 6, 7, 7, (i < filled) ? th->accent : th->barLine);
		if (i < filled) fillRect(s, bx, y + 6, 7, 2, th->accentHi);
	}
	char num[8];
	if (hud_mode == 2 && val == 0) snprintf(num, sizeof(num), "MUTE");
	else snprintf(num, sizeof(num), "%d%%", (val * 100) / maxv);
	int nw = measureVWF(num, 1);
	drawVWF(s, num, x + w - nw - 6, y + 6, th->ink, 1);
}

static void drawToastOverlay240(SDL_Surface* s) {
	if (!s || !toast_msg[0] || toast_until_ms == 0) return;
	uint32_t now = SDL_GetTicks();
	if (now >= toast_until_ms) { toast_until_ms = 0; toast_msg[0] = '\0'; return; }
	const BrickedTheme* th = &THEMES[cur_theme];
	int tw = measureVWF(toast_msg, 1);
	int w = tw + 20;
	if (w > 224) w = 224;
	int x = (240 - w) / 2;
	int y = (hud_mode == 1 || hud_mode == 2) ? 41 : 20;
	pxNotchedRect(s, x + 1, y + 1, w, 15, 0x101318);
	pxNotchedRect(s, x, y, w, 15, th->ink);
	fillRect(s, x + 2, y + 2, 3, 11, toast_accent);
	drawVWFClipped(s, toast_msg, x + 8, y + 4, w - 12, 0xFFFFFF, 1);
}

static void drawAlphaBadge240(SDL_Surface* s) {
	if (!s || !alpha_badge_ch || alpha_badge_until_ms == 0) return;
	uint32_t now = SDL_GetTicks();
	if (now >= alpha_badge_until_ms) { alpha_badge_until_ms = 0; alpha_badge_ch = 0; return; }
	const BrickedTheme* th = &THEMES[cur_theme];
	int bx = 102, by = 60, bw = 36, bh = 36;
	pxNotchedRect(s, bx + 2, by + 2, bw, bh, 0x0A0C10);
	drawSculptedFrame(s, bx, by, bw, bh, th->accent, th->ink, th->accentHi, 0x101318);
	const VwfGlyph* gl = getGlyph((unsigned char)alpha_badge_ch);
	int gw = gl->w * 3;
	int gx = bx + (bw - gw) / 2;
	int gy = by + (bh - 21) / 2;
	Uint32 col = rgb24(s, 0xFFFFFF);
	for (int r = 0; r < 7 && gl->rows[r]; r++) {
		const char* row = gl->rows[r];
		for (int c = 0; row[c]; c++) {
			if (row[c] == '1') {
				SDL_Rect px = { gx + c * 3, gy + r * 3, 3, 3 };
				SDL_FillRect(s, &px, col);
			}
		}
	}
}

char BrickedUI_kbChar(int shift, int row, int col) {
	static const char* KB_LOWER[4] = {
		"1234567890",
		"qwertyuiop",
		"asdfghjkl_",
		"zxcvbnm.-@"
	};
	static const char* KB_UPPER[4] = {
		"1234567890",
		"QWERTYUIOP",
		"ASDFGHJKL_",
		"ZXCVBNM.-@"
	};
	static const char* KB_SYM[4] = {
		"!@#$%&*()+",
		"-_=:./?<>'",
		"1234567890",
		" ,!@#$_+-="
	};
	if (row < 0) row = 0;
	if (row > 3) row = 3;
	if (col < 0) col = 0;
	if (col > 9) col = 9;
	if (shift == 1) return KB_UPPER[row][col];
	if (shift == 2) return KB_SYM[row][col];
	return KB_LOWER[row][col];
}

static const char* fmtTimeout(int secs, char* buf, size_t sz) {
	if (secs <= 0) return "Off";
	if (secs < 60) { snprintf(buf, sz, "%ds", secs); return buf; }
	snprintf(buf, sz, "%dm", secs / 60);
	return buf;
}

// Visual graphic value renderer: pill toggles for ON/OFF, segmented bars for sliders, color swatches for LEDs/Themes
static void drawVisualValue240(SDL_Surface* s, int right_x, int ry, const char* val, int sel, const BrickedTheme* th) {
	if (!val || !val[0]) return;

	// 1) Graphical Pill Toggle Switch for ON / OFF
	if (strcmp(val, "ON") == 0 || strcmp(val, "OFF") == 0 || strcmp(val, "On") == 0 || strcmp(val, "Off") == 0) {
		int is_on = (val[1] == 'N' || val[1] == 'n');
		int tw = 26, tx = right_x - tw;
		pxNotchedRect(s, tx, ry, tw, 11, is_on ? th->accent : 0x626A76);
		if (is_on) {
			fillRect(s, tx + 2, ry + 1, tw - 4, 1, th->accentHi);
			pxNotchedRect(s, tx + tw - 10, ry + 2, 8, 7, 0xFFFFFF);
		} else {
			pxNotchedRect(s, tx + 2, ry + 2, 8, 7, 0xDFE4EA);
		}
		return;
	}

	// 2) Pure Visual Step Bars for "< X/Y >" and "< X% >" / "X%" (no % text clutter!)
	int v = 0, mv = 0;
	if (sscanf(val, "< %d/%d >", &v, &mv) == 2 && mv > 0) {
		int segs = 10, bw = segs * 5;
		int bx = right_x - bw;
		int filled = (v * segs + mv / 2) / mv;
		if (v > 0 && filled == 0) filled = 1;
		for (int k = 0; k < segs; k++) {
			fillRect(s, bx + k * 5, ry + 2, 4, 7, (k < filled) ? (sel ? th->accent : th->ink) : th->barLine);
			if (k < filled && sel) fillRect(s, bx + k * 5, ry + 2, 4, 2, th->accentHi);
		}
		return;
	}
	if (sscanf(val, "< %d%% >", &v) == 1 || sscanf(val, "%d%%", &v) == 1) {
		int segs = 5, bw = segs * 9;
		int bx = right_x - bw;
		int filled = (v * segs + 50) / 100;
		if (v > 0 && filled == 0) filled = 1;
		for (int k = 0; k < segs; k++) {
			fillRect(s, bx + k * 9, ry + 2, 7, 7, (k < filled) ? (sel ? th->accent : th->ink) : th->barLine);
			if (k < filled && sel) fillRect(s, bx + k * 9, ry + 2, 7, 2, th->accentHi);
		}
		return;
	}

	// 3) Color Swatch Dot for LED modes / Themes
	uint32_t swatch = 0;
	if (strcmp(val, "Theme") == 0 || strcmp(val, "Breath") == 0) swatch = th->accent;
	else if (strcmp(val, "Warm") == 0) swatch = 0xFFE4B8;
	else if (strcmp(val, "Rainbow") == 0) swatch = 0xE25A18;
	else if (strcmp(val, "Hammer Metal") == 0) swatch = 0x22A062;
	else if (strcmp(val, "GBA Indigo") == 0) swatch = 0x4A44A8;
	else if (strcmp(val, "Spice Orange") == 0) swatch = 0xE25A18;
	else if (strcmp(val, "Famicom") == 0) swatch = 0x9C1C34;

	int vw = measureVWF(val, 1);
	int extra = swatch ? 8 : 0;
	pxNotchedRect(s, right_x - vw - 10 - extra, ry, vw + 10 + extra, 11, sel ? th->accent : 0x282C34);
	if (swatch) {
		fillRect(s, right_x - vw - 6 - extra, ry + 3, 5, 5, 0xFFFFFF);
		fillRect(s, right_x - vw - 5 - extra, ry + 4, 3, 3, swatch);
	}
	drawVWF(s, val, right_x - vw - 5, ry + 2, 0xFFFFFF, 1);
}

static void drawSettingsRows240(SDL_Surface* s, int x, int y, int w, const char** labels, const char** vals, int count, int sel_idx, float* sel_anim_ptr, const BrickedTheme* th) {
	const int max_vis = 6;
	int win = (sel_idx >= max_vis) ? (sel_idx - max_vis + 1) : 0;
	if (count > max_vis && win > count - max_vis) win = count - max_vis;
	if (win < 0) win = 0;

	float target_vis = (float)(sel_idx - win);
	if (sel_anim_ptr) {
		if (fabsf(target_vis - *sel_anim_ptr) > 4.5f) { *sel_anim_ptr = target_vis; cfg_row_vel = 0.0f; }
		if (springTo(sel_anim_ptr, &cfg_row_vel, target_vis)) cfg_animating = 1;
		int hl_y = y + 20 + (int)roundf(*sel_anim_ptr * 16.0f);
		pxNotchedRect(s, x + 6, hl_y, w - 12, 14, th->floor);
		fillRect(s, x + 7, hl_y + 2, 2, 10, th->accent);
	}

	for (int k = 0; k < max_vis && (win + k) < count; k++) {
		int i = win + k;
		int ry = y + 21 + k * 16, sel = (i == sel_idx);
		if (!sel_anim_ptr && sel) {
			pxNotchedRect(s, x + 6, ry - 1, w - 12, 14, th->floor);
			fillRect(s, x + 7, ry + 1, 2, 10, th->accent);
		}
		drawVWFClipped(s, labels[i], x + 12, ry + 2, 114, sel ? th->accent : th->ink, sel);
		drawVisualValue240(s, x + w - 10, ry, vals[i], sel, th);
	}

	// Scrollbar indicator if more than 6 rows
	if (count > max_vis) {
		int sbh = 94, sh = (sbh * max_vis) / count; if (sh < 14) sh = 14;
		int sy = y + 21 + (win * (sbh - sh)) / (count - max_vis);
		fillRect(s, x + w - 5, y + 21, 2, sbh, th->barLine);
		fillRect(s, x + w - 5, sy, 2, sh, th->accent);
	}
}

static void drawSettingsHub240(SDL_Surface* s, BrickedSettingsState* cfg, BrickedViewMode view_mode, int cart_mode) {
	const BrickedTheme* th = &THEMES[cur_theme];
	cfg_animating = 0;
	cfg->slide += (1.0f - cfg->slide) * 0.32f;
	if (cfg->slide > 0.99f) cfg->slide = 1.0f;
	else cfg_animating = 1;
	if (springTo(&cfg->tab_anim, &cfg_tab_vel, (float)cfg->tab)) cfg_animating = 1;

	blendRect(s, 0, 0, 240, 146, BRK_DIM_COLOR, (uint8_t)(BRK_DIM_ALPHA * cfg->slide));
	int x = 8, y = 16 + (int)((1.0f - cfg->slide) * 140.0f), w = 224, h = 126;
	drawPanel240(s, x, y, w, h, NULL, th->accent);
	fillRect(s, x + 2, y + 2, w - 4, 15, th->ink);

	// Sub-mode 2: Inline 240x160 On-Screen Pixel Keyboard (Wi-Fi Password & RA Account)
	if (cfg->sub_mode == 2) {
		char khdr[80];
		if (cfg->kb_mode == 1) snprintf(khdr, sizeof(khdr), "RA Username");
		else if (cfg->kb_mode == 2) snprintf(khdr, sizeof(khdr), "RA Password");
		else if (cfg->kb_mode == 3) snprintf(khdr, sizeof(khdr), "Search Library");
		else snprintf(khdr, sizeof(khdr), "Pass: %s", cfg->kb_target_ssid[0] ? cfg->kb_target_ssid : "Wi-Fi");
		drawVWFClipped(s, khdr, x + 7, y + 6, 152, 0xFFFFFF, 1);
		const char* mlbl = (cfg->kb_shift == 1) ? "ABC" : ((cfg->kb_shift == 2) ? "SYM" : "abc");
		pxNotchedRect(s, x + w - 34, y + 4, 28, 11, th->accent);
		drawVWF(s, mlbl, x + w - 28, y + 6, 0xFFFFFF, 1);

		fillRect(s, x + 7, y + 21, w - 14, 15, 0xFFFFFF);
		fillRect(s, x + 7, y + 21, w - 14, 1, th->barLine);
		fillRect(s, x + 7, y + 35, w - 14, 1, th->ink);
		char disp[40];
		int start_c = (cfg->kb_len > 28) ? (cfg->kb_len - 28) : 0;
		snprintf(disp, sizeof(disp), "%s%s", cfg->kb_buf + start_c, ((anim_tick / 18) % 2 == 0) ? "_" : "");
		drawVWFClipped(s, disp, x + 11, y + 25, w - 22, th->ink, 1);

		for (int r = 0; r < 4; r++) {
			for (int c = 0; c < 10; c++) {
				int kx = x + 7 + c * 21;
				int ky = y + 40 + r * 18;
				int sel = (r == cfg->kb_row && c == cfg->kb_col);
				pxNotchedRect(s, kx, ky, 19, 15, sel ? th->accent : th->floor);
				if (!sel) fillRect(s, kx + 2, ky, 15, 1, 0xFFFFFF);
				char chs[2] = { BrickedUI_kbChar(cfg->kb_shift, r, c), '\0' };
				int cw = measureVWF(chs, sel);
				drawVWF(s, chs, kx + (19 - cw) / 2, ky + 4, sel ? 0xFFFFFF : th->ink, sel);
			}
		}
		drawVWFClipped(s, "A:Type * X:Del * Y:Case * START:Save", x + 8, y + 114, w - 16, th->muted, 0);
		return;
	}

	// Sub-mode 1 (Wi-Fi Scanner) or Sub-mode 3 (Bluetooth Scanner)
	if (cfg->sub_mode == 1 || cfg->sub_mode == 3) {
		const char* shdr = (cfg->sub_mode == 1) ? "Wi-Fi Networks" : "Bluetooth Devices";
		drawVWF(s, shdr, x + 8, y + 6, 0xFFFFFF, 1);
		char cnt[16];
		snprintf(cnt, sizeof(cnt), "%d found", cfg->scan_count);
		int cw = measureVWF(cnt, 0);
		drawVWF(s, cnt, x + w - cw - 8, y + 6, th->accentHi, 0);

		if (cfg->scan_count <= 0) {
			drawVWF(s, "No devices found", x + 64, y + 54, th->muted, 1);
			drawVWF(s, "Press Y to scan again", x + 56, y + 70, th->muted, 0);
		} else {
			int max_vis = 5;
			int win = (cfg->scan_sel >= max_vis) ? (cfg->scan_sel - max_vis + 1) : 0;
			for (int k = 0; k < max_vis && (win + k) < cfg->scan_count; k++) {
				int idx = win + k;
				int ry = y + 21 + k * 18;
				int sel = (idx == cfg->scan_sel);
				pxNotchedRect(s, x + 6, ry, w - 12, 15, sel ? th->accent : th->floor);
				drawVWFClipped(s, cfg->scan_names[idx], x + 11, ry + 4, 134, sel ? 0xFFFFFF : th->ink, sel);
				const char* badge = (cfg->sub_mode == 1)
					? cfg->scan_meta[idx]
					: (cfg->scan_flags[idx] ? "Paired" : "New");
				int bw = measureVWF(badge, 1);
				drawVWF(s, badge, x + w - bw - 12, ry + 4, sel ? 0xE8FFF2 : th->muted, 1);
			}
		}
		if (cfg->status_msg[0]) {
			drawVWFClipped(s, cfg->status_msg, x + 8, y + 113, w - 16, th->accent, 1);
		} else {
			drawVWFClipped(s, (cfg->sub_mode == 1) ? "A: Connect * Y: Rescan * B: Back" : "A: Pair/Conn * Y: Rescan * B: Back", x + 8, y + 113, w - 16, th->muted, 0);
		}
		return;
	}

	// Main 5-Tab Header (Display | System | Wi-Fi | BT | Tools) with animated sliding pill
	const char* tabs[5] = { "Display", "System", "Wi-Fi", "BT", "Tools" };
	int pill_x = x + 6 + (int)(cfg->tab_anim * 43.0f);
	pxNotchedRect(s, pill_x, y + 4, 41, 11, th->accent);
	for (int i = 0; i < 5; i++) {
		int tx = x + 6 + i * 43, active = (i == cfg->tab);
		drawVWF(s, tabs[i], tx + (41 - measureVWF(tabs[i], active)) / 2, y + 6, active ? 0xFFFFFF : 0x9AA4B2, active);
	}

	if (cfg->tab == 0) {
		char brt_s[16], tmp_s[16], vol_s[16], zb0[16], zb1[16], zb2[16];
		snprintf(brt_s, sizeof(brt_s), "< %d/10 >", cfg->brightness);
		snprintf(tmp_s, sizeof(tmp_s), "< %d/40 >", cfg->colortemp);
		snprintf(vol_s, sizeof(vol_s), "< %d/20 >", cfg->volume);
		snprintf(zb0, sizeof(zb0), "< %d%% >", zone_led_brt[0]);
		snprintf(zb1, sizeof(zb1), "< %d%% >", zone_led_brt[1]);
		snprintf(zb2, sizeof(zb2), "< %d%% >", zone_led_brt[2]);
		const char* labels[17] = {
			"Screen Size", "Bezel Style", "LCD Filter",
			"Shell Theme", "UI Sound SFX", "Home Layout", "Art Style",
			"Brightness", "Color Temp", "Volume",
			"Top Bar LED", "Top Bar Brt",
			"Triggers LED", "Triggers Brt",
			"FN Keys LED", "FN Keys Brt",
			"LED Status Cues"
		};
		const char* vals[17] = {
			BrickedUI_getDisplayScaleName(global_disp_scale),
			BrickedUI_getBezelStyleName(global_bezel_style),
			BrickedUI_getDisplayPresetName(global_disp_preset),
			THEMES[cur_theme].name,
			sfx_enabled ? "ON" : "OFF",
			view_mode == BRICKED_VIEW_SHELF ? "Shelf" : "List",
			cart_mode ? "Cartridge" : "Box Art",
			brt_s,
			tmp_s,
			vol_s,
			BrickedUI_getLedModeName(zone_led_mode[0]),
			zb0,
			BrickedUI_getLedModeName(zone_led_mode[1]),
			zb1,
			BrickedUI_getLedModeName(zone_led_mode[2]),
			zb2,
			led_cues_enabled ? "ON" : "OFF"
		};
		drawSettingsRows240(s, x, y, w, labels, vals, 17, cfg->idx, &cfg->sel_anim, th);
	} else if (cfg->tab == 1) {
		char st_b[12], sl_b[12];
		const char* fmt_names[3] = { "NextUI", "RetroArch", "Legacy" };
		const char* labels[10] = {
			"Screen Timeout", "Sleep Timeout", "24-Hour Clock", "Network Time",
			"Haptics", "Mute LEDs", "Save Format", "State Format",
			"Reboot Device", "Power Off"
		};
		const char* vals[10] = {
			fmtTimeout(cfg->screen_timeout, st_b, sizeof(st_b)),
			fmtTimeout(cfg->suspend_timeout, sl_b, sizeof(sl_b)),
			cfg->clock_24h ? "24H" : "12H",
			cfg->ntp_on ? "ON" : "OFF",
			cfg->haptics ? "ON" : "OFF",
			cfg->mute_leds ? "ON" : "OFF",
			fmt_names[cfg->save_format % 3],
			fmt_names[cfg->state_format % 3],
			"Run >",
			"Run >"
		};
		drawSettingsRows240(s, x, y, w, labels, vals, 10, cfg->idx, &cfg->sel_anim, th);
	} else if (cfg->tab == 2) {
		char ra_u[24];
		snprintf(ra_u, sizeof(ra_u), "%s", cfg->ra_user[0] ? cfg->ra_user : "Set User >");
		const char* rlbl[6] = { "Wi-Fi Radio", "Scan & Connect", "Wi-Fi ROM Drop", "RetroAchieve", "RA Hardcore", "RA Account" };
		const char* rval[6] = {
			cfg->wifi_on ? "ON" : "OFF",
			(cfg->wifi_connected && cfg->wifi_ssid[0]) ? cfg->wifi_ssid : "Scan >",
			"Launch >",
			cfg->ra_enabled ? "ON" : "OFF",
			cfg->ra_hardcore ? "ON" : "OFF",
			ra_u
		};
		drawSettingsRows240(s, x, y, w, rlbl, rval, 6, cfg->idx, &cfg->sel_anim, th);
	} else if (cfg->tab == 3) {
		const char* sink_names[3] = { "Speaker", "Bluetooth", "USB DAC" };
		const char* rlbl[3] = { "Bluetooth Radio", "Scan & Pair Device", "Audio Output" };
		const char* rval[3] = {
			cfg->bt_on ? "ON" : "OFF",
			cfg->bt_connected ? "Connected" : "Scan >",
			sink_names[cfg->audio_sink % 3]
		};
		drawSettingsRows240(s, x, y, w, rlbl, rval, 3, cfg->idx, &cfg->sel_anim, th);
		drawVWF(s, cfg->bt_connected ? "Status: Device Connected" : "Status: Ready for Audio / Pads", x + 12, y + 84, cfg->bt_connected ? th->accent : th->ink, cfg->bt_connected);
		if (cfg->status_msg[0]) drawVWFClipped(s, cfg->status_msg, x + 12, y + 99, w - 24, th->accent, 1);
		else drawVWF(s, "Supports BT Audio & Gamepads", x + 12, y + 99, th->muted, 0);
	} else {
		// Tab 4: Tools (Search, Surprise Me, Scan & Scrape, + Tools/*.pak) + Playtime Stats strip
		if (cfg->tool_count > 0) {
			const char* tlbl[BRICKED_SCAN_MAX];
			const char* tval[BRICKED_SCAN_MAX];
			for (int i = 0; i < cfg->tool_count; i++) {
				tlbl[i] = cfg->tool_names[i];
				tval[i] = (strcmp(cfg->tool_paths[i], "__BRICKED_SEARCH__") == 0) ? "Find >" :
				          (strcmp(cfg->tool_paths[i], "__BRICKED_RANDOM__") == 0) ? "Play >" : "Run >";
			}
			drawSettingsRows240(s, x, y, w, tlbl, tval, cfg->tool_count, cfg->idx, &cfg->sel_anim, th);
		} else {
			drawVWF(s, "No Tools installed", x + 64, y + 58, th->muted, 1);
		}
		uint32_t tot_s = 0, top_s = 0;
		char top_t[32] = {0}, tot_b[16] = {0}, stats_line[80];
		BrickedUI_getLibraryStats(&tot_s, top_t, sizeof(top_t), &top_s);
		BrickedUI_formatPlaytime(tot_s, tot_b, sizeof(tot_b));
		int nb = BrickedUI_getStatusCount(BRICKED_STATUS_BEATEN);
		if (tot_s > 0 && top_t[0])
			snprintf(stats_line, sizeof(stats_line), "Play: %s * Top: %.16s * %d Beaten", tot_b, top_t, nb);
		else
			snprintf(stats_line, sizeof(stats_line), "Playing: %d * Beaten: %d * Fav: %d", BrickedUI_getStatusCount(BRICKED_STATUS_PLAYING), nb, favs_count);
		fillRect(s, x + 6, y + h - 13, w - 12, 1, th->barLine);
		drawVWFClipped(s, stats_line, x + 8, y + h - 10, w - 16, th->muted, 0);
	}
}

// ---------------------------------------------------------------------------
// Fast 4x Integer AGB-001 Reflective TFT Pixel-Grid Blit + One-Time Bezel Draw
// ---------------------------------------------------------------------------
static void present240x160(SDL_Surface* target) {
	if (!target || !gba_fb) return;

	// Draw pure #000000 black bezel + matching Full-Width or Native GBA logo ONCE per target surface
	int is_native = (global_disp_scale == 1);
	// The bezel is only painted when needed, but the screen surface gets cleared
	// or reallocated by other code (pause menu, game exit, GFX_resize). A pointer
	// comparison misses a new surface that lands at the old address, so also
	// check a few visible bezel pixels (picked from the bezel image) every frame.
	static int probe_xy[8][2];
	static int probe_n = 0;
	static uint32_t probe_val[8];
	if (bezel_drawn && bezel_last_target == target && probe_n > 0 && target->format->BytesPerPixel == 4) {
		const uint32_t* px = (const uint32_t*)target->pixels;
		int pitch = target->pitch / 4;
		for (int i = 0; i < probe_n; i++) {
			if (px[probe_xy[i][1] * pitch + probe_xy[i][0]] != probe_val[i]) { bezel_drawn = 0; break; }
		}
	}
	if (!bezel_drawn || bezel_last_target != target) {
		SDL_FillRect(target, NULL, rgb24(target, 0x000000));
		if (!bezel_tried) {
			bezel_tried = 1;
			const char* fn = BrickedUI_getBezelFilename(global_bezel_style, is_native);
			if (fn && strcmp(fn, "None") != 0) {
				char bz_path[512];
				snprintf(bz_path, sizeof(bz_path), "%s/Overlays/GBA/%s", SDCARD_PATH, fn);
				if (exists(bz_path)) {
					SDL_Surface* raw = IMG_Load(bz_path);
					if (raw) {
						bezel_surf = SDL_ConvertSurfaceFormat(raw, target->format->format, 0);
						SDL_FreeSurface(raw);
						if (bezel_surf) SDL_SetSurfaceBlendMode(bezel_surf, SDL_BLENDMODE_BLEND);
					}
				}
			}
		}
		probe_n = 0;
		if (bezel_surf && target->w == 1024 && target->h == 768) {
			SDL_BlitSurface(bezel_surf, NULL, target, NULL);
			// pick up to 8 bright bezel pixels outside the game picture as probes
			if (bezel_surf->format->BytesPerPixel == 4 && target->format->BytesPerPixel == 4) {
				SDL_LockSurface(bezel_surf);
				const uint8_t* bp = (const uint8_t*)bezel_surf->pixels;
				for (int y = 0; y < 768 && probe_n < 8; y += 7) {
					int in_game_rows = is_native ? (y >= 16 && y < 656) : (y < 682);
					for (int x = 3; x < 1024 && probe_n < 8; x += 61) {
						if (in_game_rows && (!is_native || (x >= 32 && x < 992))) continue;
						uint32_t v = *(const uint32_t*)(bp + y * bezel_surf->pitch + x * 4);
						Uint8 r, g, b2, al;
						SDL_GetRGBA(v, bezel_surf->format, &r, &g, &b2, &al);
						if (al == 255 && r + g + b2 > 180) { probe_xy[probe_n][0] = x; probe_xy[probe_n][1] = y; probe_n++; y += 40; break; }
					}
				}
				SDL_UnlockSurface(bezel_surf);
			}
		}
		bezel_drawn = 1;
		bezel_last_target = target;
		if (target->w == 1024 && target->h == 768 && target->format->BytesPerPixel == 4) {
			const uint32_t* px = (const uint32_t*)target->pixels;
			int pitch = target->pitch / 4;
			for (int i = 0; i < probe_n; i++) probe_val[i] = px[probe_xy[i][1] * pitch + probe_xy[i][0]];
		}
	}

	if (target->w == 1024 && target->h == 768 && target->format->BytesPerPixel == 4 && gba_fb->format->BytesPerPixel == 4) {
		const uint32_t* src_px = (const uint32_t*)gba_fb->pixels;
		int src_pitch = gba_fb->pitch / 4;
		uint32_t* dst_px = (uint32_t*)target->pixels;
		int dst_pitch = target->pitch / 4;

		// Each source pixel becomes a lit cell plus darker grid lines. Work out the
		// three shades once per source pixel (240 per row) instead of per screen
		// pixel (1024 per row), then just copy them out.
		static uint32_t sh_main[240], sh_gap[240], sh_gap2[240];
		#define BRK_SHADE_ROW(srow) do { \
			for (int sx = 0; sx < 240; sx++) { \
				uint32_t p = (srow)[sx]; \
				uint32_t r0 = (p >> 16) & 0xFF; \
				uint32_t g0 = (((p >> 8) & 0xFF) * 252) >> 8; \
				uint32_t b0 = ((p & 0xFF) * 244) >> 8; \
				sh_main[sx] = 0xFF000000u | (r0 << 16) | (g0 << 8) | b0; \
				sh_gap[sx]  = 0xFF000000u | (((r0 * 220) >> 8) << 16) | (((g0 * 220) >> 8) << 8) | ((b0 * 218) >> 8); \
				sh_gap2[sx] = 0xFF000000u | (((r0 * 196) >> 8) << 16) | (((g0 * 196) >> 8) << 8) | ((b0 * 194) >> 8); \
			} } while (0)

		if (is_native) {
			// Native 4x integer (960x640 at x=32, y=16..655) matching _native bezel
			for (int sy = 0; sy < 160; sy++) {
				BRK_SHADE_ROW(src_px + sy * src_pitch);
				int dy0 = 16 + sy * 4;
				uint32_t* d0 = dst_px + (dy0 + 0) * dst_pitch + 32;
				for (int sx = 0, dx = 0; sx < 240; sx++, dx += 4) {
					uint32_t m = sh_main[sx], g = sh_gap[sx];
					d0[dx] = m; d0[dx + 1] = m; d0[dx + 2] = m; d0[dx + 3] = g;
				}
				memcpy(dst_px + (dy0 + 1) * dst_pitch + 32, d0, 960 * 4);
				memcpy(dst_px + (dy0 + 2) * dst_pitch + 32, d0, 960 * 4);
				uint32_t* d3 = dst_px + (dy0 + 3) * dst_pitch + 32;
				for (int sx = 0, dx = 0; sx < 240; sx++, dx += 4) {
					uint32_t g = sh_gap[sx];
					d3[dx] = g; d3[dx + 1] = g; d3[dx + 2] = g; d3[dx + 3] = sh_gap2[sx];
				}
			}
			return;
		}

		// Full-width top-aligned (1024x682, y=0..681) matching full-width GBA logo chin
		static int lut_ready = 0;
		static uint16_t x_src[1024];
		static uint8_t  x_gap[1024];
		static uint16_t y_src[682];
		static uint8_t  y_gap[682];
		if (!lut_ready) {
			for (int dx = 0; dx < 1024; dx++) {
				int sx = (dx * 240) / 1024;
				int nx = ((dx + 1) * 240) / 1024;
				x_src[dx] = (uint16_t)sx;
				x_gap[dx] = (nx != sx) ? 1 : 0;
			}
			for (int dy = 0; dy < 682; dy++) {
				int sy = (dy * 160) / 682;
				int ny = ((dy + 1) * 160) / 682;
				y_src[dy] = (uint16_t)sy;
				y_gap[dy] = (ny != sy) ? 1 : 0;
			}
			lut_ready = 1;
		}
		int shaded_row = -1;
		uint32_t* last_plain = NULL; // previous non-gap screen row for the same source row
		for (int dy = 0; dy < 682; dy++) {
			int sy = y_src[dy];
			uint32_t* drow = dst_px + dy * dst_pitch;
			if (sy != shaded_row) { BRK_SHADE_ROW(src_px + sy * src_pitch); shaded_row = sy; last_plain = NULL; }
			if (!y_gap[dy]) {
				if (last_plain) { memcpy(drow, last_plain, 1024 * 4); continue; }
				for (int dx = 0; dx < 1024; dx++) drow[dx] = x_gap[dx] ? sh_gap[x_src[dx]] : sh_main[x_src[dx]];
				last_plain = drow;
			} else {
				for (int dx = 0; dx < 1024; dx++) drow[dx] = x_gap[dx] ? sh_gap2[x_src[dx]] : sh_gap[x_src[dx]];
			}
		}
		#undef BRK_SHADE_ROW
		return;
	}

	// Fallback for non-1024x768 displays
	int scale = target->w / 240;
	if (target->h / 160 < scale) scale = target->h / 160;
	if (scale < 1) scale = 1;
	int dw = 240 * scale, dh = 160 * scale;
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
	SDL_Rect dst = { (target->w - dw) / 2, (target->h - dh) / 2, dw, dh };
	SDL_BlitScaled(gba_fb, NULL, target, &dst);
}

static float easeOutCubic(float t) {
	float u = 1.0f - t;
	return 1.0f - u * u * u;
}

// ---------------------------------------------------------------------------
// Silky 60Hz Vsync-Locked Transitions (Launch / Quit / Shrink-to-Dock / Resume / Fade-In)
// Zero SDL_Delay() stutter — paced directly by hardware VSYNC_STRICT GFX_flip().
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Launch hand-off card
// The launch animation ends on a "card" (cover art + title) instead of black.
// The card stays on screen while the core and ROM load, and minarch then
// crossfades from it into the first game frames, so there is never a black gap.
// ---------------------------------------------------------------------------
static SDL_Surface* handoff_card = NULL;   // full 1024x768 copy of the last launch frame

static void setHandoffCard(SDL_Surface* target) {
	if (handoff_card) { SDL_FreeSurface(handoff_card); handoff_card = NULL; }
	if (target) handoff_card = SDL_ConvertSurfaceFormat(target, SDL_PIXELFORMAT_RGBA32, 0);
}

void BrickedUI_drawHandoffCard(SDL_Surface* target) {
	if (!target) return;
	if (handoff_card) SDL_BlitSurface(handoff_card, NULL, target, NULL);
	else SDL_FillRect(target, NULL, 0);
}

int BrickedUI_hasHandoffCard(void) { return handoff_card != NULL; }

// Called once per game frame after a launch: fades the card out over `frames`
// frames on the top overlay layer, so the game shows through it. Returns 1
// while the fade is still running.
int BrickedUI_stepHandoffFade(int frame, int frames) {
	if (!handoff_card) return 0;
	if (frame >= frames) {
		PLAT_clearNotificationSurface();
		SDL_FreeSurface(handoff_card);
		handoff_card = NULL;
		return 0;
	}
	float t = (float)frame / (float)frames;
	float e = 1.0f - (1.0f - t) * (1.0f - t); // ease-out
	uint8_t alpha = (uint8_t)((1.0f - e) * 255.0f);
	// RGBA32 is byte order R,G,B,A: rewrite only the alpha byte
	SDL_LockSurface(handoff_card);
	uint8_t* row = (uint8_t*)handoff_card->pixels;
	for (int y = 0; y < handoff_card->h; y++, row += handoff_card->pitch) {
		uint8_t* px = row + 3;
		for (int x = 0; x < handoff_card->w; x++, px += 4) *px = alpha;
	}
	SDL_UnlockSurface(handoff_card);
	PLAT_setNotificationSurface(handoff_card, 0, 0);
	return 1;
}

void BrickedUI_dropHandoffCard(void) {
	if (handoff_card) { SDL_FreeSurface(handoff_card); handoff_card = NULL; }
	PLAT_clearNotificationSurface();
}

// draws the cover (or a mood-coloured placeholder) at x,y,size into the 240x160 buffer
// maps a rectangle in the 240x160 buffer to screen pixels for the current
// display mode (native 4x at 32,16 or full-width 1024x682)
static SDL_Rect map240ToScreen(int x, int y, int w, int h) {
	SDL_Rect r;
	if (global_disp_scale == 1) { r.x = 32 + x * 4; r.y = 16 + y * 4; r.w = w * 4; r.h = h * 4; }
	else {
		r.x = (x * 1024) / 240; r.y = (y * 682) / 160;
		r.w = ((x + w) * 1024) / 240 - r.x; r.h = ((y + h) * 682) / 160 - r.y;
	}
	return r;
}

// Sharp cover for the launch card: the cover at the screen's full resolution,
// drawn over the pixel UI after it has been scaled up.
static void drawSharpArt(SDL_Surface* target, SDL_Surface* art, int x, int y, int sz) {
	if (!target || !art || target->w != 1024 || target->h != 768) return;
	SDL_Rect r = map240ToScreen(x, y, sz, sz);
	SDL_Surface* hi = boxResample(art, r.w, r.h);
	if (!hi) return;
	SDL_BlitSurface(hi, NULL, target, &r);
	SDL_FreeSurface(hi);
}

static void drawLaunchArt(const char* art_path, SDL_Surface* art, const char* title, uint32_t mood, int x, int y, int sz) {
	const BrickedTheme* th = &THEMES[cur_theme];
	fillRect(gba_fb, x - 2, y - 2, sz + 4, sz + 4, th->shadow);
	fillRect(gba_fb, x - 1, y - 1, sz + 2, sz + 2, th->accent);
	SDL_Surface* px_art = art ? getArtSized(art_path, sz, sz) : NULL;
	if (px_art) {
		SDL_Rect dst = { x, y, sz, sz };
		SDL_BlitSurface(px_art, NULL, gba_fb, &dst);
	} else {
		fillRect(gba_fb, x, y, sz, sz, mood);
		char ini[3] = { title && title[0] ? title[0] : '?', title && title[0] && title[1] ? title[1] : 0, 0 };
		int w = measureVWF(ini, 1);
		drawVWF(gba_fb, ini, x + (sz - w) / 2, y + sz / 2 - 4, 0xFFFFFF, 1);
	}
}

void BrickedUI_playLaunchAnim(SDL_Surface* target, const BrickedShelfItem* item,
                              int cart_mode, int slot_num) {
	(void)cart_mode; (void)slot_num;
	if (!target || !gba_fb) return;
	BRK_timingStart("launch");
	BrickedUI_playSFX(BRICKED_SFX_LAUNCH);
	BrickedUI_haptic(4, 24);
	const BrickedTheme* th = &THEMES[cur_theme];
	SDL_Surface* snap = SDL_ConvertSurfaceFormat(gba_fb, gba_fb->format->format, 0);
	SDL_Surface* art = getCachedArt(item ? item->art_path : NULL);
	const char* title = item ? item->title : NULL;
	uint32_t mood = pickGameMood(title, NULL, NULL, NULL);

	// cover flies from where it sits on the home screen to the card position,
	// growing to card size while the home screen dims behind it
	const int frames = 12;
	const int sz0 = hero_size, sz1 = 104;
	const int cx0 = hero_cx, cy0 = hero_cy;
	for (int f = 1; f <= frames; f++) {
		float t = (float)f / (float)frames;
		float grow = easeOutBack(t);
		float dim = easeOutCubic(t);
		if (snap) SDL_BlitSurface(snap, NULL, gba_fb, NULL);
		blendRect(gba_fb, 0, 0, 240, 160, th->bg, (uint8_t)(dim * 255.0f));
		int sz = sz0 + (int)((sz1 - sz0) * grow);
		int cx = cx0 + (int)((120 - cx0) * dim);
		int cy = cy0 + (int)((62 - cy0) * dim); // card ends a little high to make room for the title
		drawLaunchArt(item ? item->art_path : NULL, art, title, mood, cx - sz / 2, cy - sz / 2, sz);
		if (title && f >= frames / 2) {
			char clipped[64]; snprintf(clipped, sizeof(clipped), "%s", title);
			int w = measureVWF(clipped, 1);
			if (w > 224) w = 224;
			uint8_t a = (uint8_t)(255 * (f - frames / 2) / (frames - frames / 2));
			drawVWFClipped(gba_fb, clipped, 120 - w / 2, 124, 224, th->ink, 1);
			blendRect(gba_fb, 120 - w / 2, 124, w, 10, th->bg, (uint8_t)(255 - a));
		}
		present240x160(target);
		// the card's cover sharpens to full resolution as it settles
		if (art && t >= 0.5f) drawSharpArt(target, art, cx - sz / 2, cy - sz / 2, sz);
		GFX_flip(target);
	}
	// keep the finished card: it stays on screen during loading and fades into the game
	setHandoffCard(target);
	if (snap) SDL_FreeSurface(snap);
	BRK_timing("launch animation");
}

void BrickedUI_playPowerOffCollapse(SDL_Surface* target, SDL_Surface* game_frame) {
	if (!target || !gba_fb) return;
	BrickedUI_playSFX(BRICKED_SFX_QUIT);
	const int frames = 7;
	for (int f = 1; f <= frames; f++) {
		float e = easeOutCubic((float)f / (float)frames);
		fillRect(gba_fb, 0, 0, 240, 160, 0x080A0E);
		if (game_frame && f < frames) {
			float sc = 1.0f - e * 0.14f;
			int rw = (int)(240.0f * sc);
			int rh = (int)(160.0f * sc);
			int rx = (240 - rw) / 2;
			int ry = (160 - rh) / 2;
			SDL_Rect dst = { rx, ry, rw, rh };
			SDL_BlitScaled(game_frame, NULL, gba_fb, &dst);
			blendRect(gba_fb, rx, ry, rw, rh, 0x080A0E, (uint8_t)(e * 242.0f));
		}
		present240x160(target);
		GFX_flip(target);
	}
}

void BrickedUI_playShrinkAnim(SDL_Surface* target, SDL_Surface* paused_shot,
                              BrickedViewMode view_mode, int expanding) {
	if (!target || !gba_fb) return;
	if (expanding) BRK_timingStart("resume");
	BrickedUI_playSFX(expanding ? BRICKED_SFX_RESUME : BRICKED_SFX_SHRINK);
	SDL_Surface* bg_snap = SDL_ConvertSurfaceFormat(gba_fb, gba_fb->format->format, 0);
	const BrickedTheme* th = &THEMES[cur_theme];

	// Exact PAUSED dock thumbnail coordinates matching drawPinnedDock240()
	int dx = (view_mode == BRICKED_VIEW_LIST) ? 162 : 186;
	int dy = (view_mode == BRICKED_VIEW_LIST) ? 98  : 112;
	int dw = (view_mode == BRICKED_VIEW_LIST) ? 63  : 48;
	int dh = (view_mode == BRICKED_VIEW_LIST) ? 42  : 32;

	const int frames = 12;
	for (int f = expanding ? 1 : 0; f <= frames; f++) {
		float e = easeOutCubic((float)f / (float)frames);
		float p = expanding ? e : (1.0f - e); // 0 = docked thumbnail, 1 = full 240x160 game

		if (bg_snap) SDL_BlitSurface(bg_snap, NULL, gba_fb, NULL);

		if (paused_shot) {
			if (!expanding && f == frames) {
				// Final frame of Pause-to-Home: cleanly reveal the sculpted PAUSED dock card
			} else {
				uint8_t dim = (uint8_t)(p * 176.0f);
				if (dim > 4) blendRect(gba_fb, 0, 0, 240, 160, 0x080B10, dim);

				int rx = dx + (int)((0 - dx) * p);
				int ry = dy + (int)((0 - dy) * p);
				int rw = dw + (int)((240 - dw) * p);
				int rh = dh + (int)((160 - dh) * p);
				if (rw < 238) {
					fillRect(gba_fb, rx - 2, ry - 2, rw + 4, rh + 4, 0x14181E);
					fillRect(gba_fb, rx - 1, ry - 1, rw + 2, rh + 2, th->accent);
				}
				SDL_Rect dst = { rx, ry, rw, rh };
				SDL_BlitScaled(paused_shot, NULL, gba_fb, &dst);
			}
		} else {
			uint8_t a = expanding ? (uint8_t)(e * 255.0f) : (uint8_t)((1.0f - e) * 235.0f);
			if (a > 0) blendRect(gba_fb, 0, 0, 240, 160, 0x080A0E, a);
		}
		present240x160(target);
		GFX_flip(target);
	}
	if (expanding) setHandoffCard(target);
	if (bg_snap) SDL_FreeSurface(bg_snap);
}

// Quit-to-home: the game's last frame (native size) shrinks from full screen
// onto the selected cover while the home screen (already drawn into gba_fb)
// brightens behind it. Replaces the old fade-through-black collapse.
void BrickedUI_playExitAnim(SDL_Surface* target, SDL_Surface* game_frame) {
	if (!target || !gba_fb) return;
	BrickedUI_playSFX(BRICKED_SFX_QUIT);
	SDL_Surface* home = SDL_ConvertSurfaceFormat(gba_fb, gba_fb->format->format, 0);
	if (!home) return;
	const BrickedTheme* th = &THEMES[cur_theme];
	const int frames = 14;
	for (int f = 0; f <= frames; f++) {
		float t = (float)f / (float)frames;
		float e = easeOutCubic(t);
		SDL_BlitSurface(home, NULL, gba_fb, NULL);
		// home starts dimmed (as if behind the game) and comes up to full
		uint8_t dim = (uint8_t)((1.0f - e) * 200.0f);
		if (dim > 2) blendRect(gba_fb, 0, 0, 240, 160, th->bg, dim);
		if (game_frame && f < frames) {
			int rx = (int)((hero_cx - hero_size / 2) * e);
			int ry = (int)((hero_cy - hero_size / 2) * e);
			int rw = 240 + (int)((hero_size - 240) * e);
			int rh = 160 + (int)((hero_size - 160) * e);
			SDL_Rect dst = { rx, ry, rw, rh };
			SDL_BlitScaled(game_frame, NULL, gba_fb, &dst);
			// the frame melts into the cover over the second half
			if (t > 0.5f) blendRect(gba_fb, rx, ry, rw, rh, th->bg, (uint8_t)((t - 0.5f) * 2.0f * 255.0f));
		}
		present240x160(target);
		GFX_flip(target);
	}
	SDL_BlitSurface(home, NULL, gba_fb, NULL);
	SDL_FreeSurface(home);
}

void BrickedUI_playFadeInHome(SDL_Surface* target) {
	if (!target || !gba_fb) return;
	SDL_Surface* snap = SDL_ConvertSurfaceFormat(gba_fb, gba_fb->format->format, 0);
	if (!snap) return;
	const int frames = 5;
	for (int f = 1; f <= frames; f++) {
		float e = easeOutCubic((float)f / (float)frames);
		SDL_BlitSurface(snap, NULL, gba_fb, NULL);
		if (f < frames) {
			blendRect(gba_fb, 0, 0, 240, 160, 0x080A0E, (uint8_t)((1.0f - e) * 235.0f));
		}
		present240x160(target);
		GFX_flip(target);
	}
	SDL_FreeSurface(snap);
}

static uint32_t statusTagColor(BrickedStatusTag tag) {
	switch (tag) {
		case BRICKED_STATUS_PLAYING: return 0x22A062;
		case BRICKED_STATUS_BEATEN:  return 0xD89818;
		case BRICKED_STATUS_BACKLOG: return 0x4A6FA5;
		default: return 0x565E6A;
	}
}

// ---------------------------------------------------------------------------
// Main 240x160 Hammer Metal Home Renderer (List + Shelf + L/R Header Tabs)
// ---------------------------------------------------------------------------
void BrickedUI_renderHome(SDL_Surface* target,
                          BrickedViewMode view_mode,
                          const char** tab_names,
                          int tab_count,
                          int active_tab,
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
	marquee_live = 0;
	springTo(&hero_pop, &hero_pop_vel, 0.0f);

	if (!target) return;
	if (!gba_fb) gba_fb = SDL_CreateRGBSurfaceWithFormat(0, 240, 160, 32, SDL_PIXELFORMAT_ARGB8888);
	if (!gba_fb) return;
	anim_tick++;

	if (last_selected_seen < 0 || total <= 0) {
		shelf_pos = (float)selected; shelf_vel = 0.0f;
		list_pos = (float)selected; list_vel = 0.0f;
	}
	last_selected_seen = selected;

	const BrickedTheme* th = &THEMES[cur_theme];
	const BrickedShelfItem* cur = (total > 0 && items && selected >= 0 && selected < total) ? &items[selected] : NULL;
	uint32_t moodLight = 0xBCECD2, shellCol = 0x464A52, lipCol = 0x626874;
	uint32_t mood = pickGameMood(cur ? cur->title : NULL, &moodLight, &shellCol, &lipCol);

	if (view_mode == BRICKED_VIEW_SHELF) {
		if (total > 0) {
			float diff = (float)selected - shelf_pos;
			if (total > 2) {
				while (diff >  (float)total * 0.5f) diff -= (float)total;
				while (diff < -(float)total * 0.5f) diff += (float)total;
			}
			shelf_vel = (shelf_vel + diff * BRK_SPRING_K) * BRK_SPRING_D;
			shelf_pos = fmodf(shelf_pos + shelf_vel + (float)total, (float)total);
			if (fabsf(diff) < 0.004f && fabsf(shelf_vel) < 0.004f) { shelf_pos = (float)selected; shelf_vel = 0.0f; }
		}

		drawHardwareBg(gba_fb, mood, moodLight, 1);
		drawTopBar(gba_fb, tab_names, tab_count, active_tab, selected, total, mood, battery_pct, 0);

		if (total > 0 && items) {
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
				int sz = 46 + (int)(t * 28.0f) + (int)roundf(hero_pop * 8.0f * t);
				int cx = 120 + (int)(rel * 80.0f), cy = 67 - (int)(t * 5.0f);
				uint32_t cSh = 0x464A52, cLp = 0x626874, cMd = pickGameMood(items[idx].title, NULL, &cSh, &cLp);
				drawGameMedia240(gba_fb, cx, cy, sz, &items[idx], isHero, cart_mode, cMd, cSh, cLp);
				if (isHero && !slots_open && !(cfg && cfg->open)) {
					drawCornerBrackets(gba_fb, cx, cy, (cart_mode && !items[idx].is_dir) ? (int)(sz * 1.12f) : sz, cMd);
				}
			}

			char sub_buf[72];
			if (cur->is_dir) {
				snprintf(sub_buf, sizeof(sub_buf), "Folder * Press A to Open");
			} else {
				BrickedStatusTag st = BrickedUI_getStatusTag(cur->path);
				const char* slbl = BrickedUI_statusTagLabel(st);
				uint32_t pt = BrickedUI_getPlaytime(cur->path);
				char pt_s[20] = "";
				if (pt > 0) BrickedUI_formatPlaytime(pt, pt_s, sizeof(pt_s));
				if (slbl && pt_s[0]) snprintf(sub_buf, sizeof(sub_buf), "%s * %s * FN2:Tag", slbl, pt_s);
				else if (slbl) snprintf(sub_buf, sizeof(sub_buf), "%s * FN1:Fav * FN2:Tag", slbl);
				else if (pt_s[0]) snprintf(sub_buf, sizeof(sub_buf), "%s * FN1:Fav * FN2:Tag", pt_s);
				else snprintf(sub_buf, sizeof(sub_buf), "FN1:Fav * FN2:Tag * X:%s", cart_mode ? "Box" : "Cart");
			}

			if (paused_shot) {
				drawVWFClipped(gba_fb, cur->title, 8, 114, 170, th->ink, 1);
				drawVWFClipped(gba_fb, sub_buf, 8, 126, 170, th->muted, 0);
				int dc = total > 12 ? 12 : total, da = total > 12 ? (selected * 12) / total : selected;
				for (int i = 0; i < dc; i++) fillRect(gba_fb, 8 + i * 8, 138, i == da ? 6 : 3, 2, i == da ? mood : th->barLine);
			} else {
				drawDisplayTitle(gba_fb, cur->title, 120, 114, 0xFFFFFF, th->ink, mood);
				drawVWF(gba_fb, sub_buf, (240 - measureVWF(sub_buf, 0)) / 2, 127, th->muted, 0);
				int dc = total > 12 ? 12 : total, da = total > 12 ? (selected * 12) / total : selected;
				int span = dc * 8 - 3, dx0 = (240 - span) / 2;
				for (int i = 0; i < dc; i++) fillRect(gba_fb, dx0 + i * 8, 138, i == da ? 6 : 3, 2, i == da ? mood : th->barLine);
			}
		} else {
			drawVWF(gba_fb, "No items yet", 88, 76, th->muted, 1);
		}
	} else {
		// Spring-interpolated Hammer Metal Split List View
		if (total > 0) {
			float diff = (float)selected - list_pos;
			list_vel = (list_vel + diff * BRK_SPRING_K) * BRK_SPRING_D;
			list_pos += list_vel;
			if (fabsf(diff) < 0.005f && fabsf(list_vel) < 0.005f) { list_pos = (float)selected; list_vel = 0.0f; }
		}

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
		drawTopBar(gba_fb, tab_names, tab_count, active_tab, selected, total, mood, battery_pct, 0);

		if (total > 0 && items) {
			float cam = list_pos - 2.0f;
			if (cam < 0.0f) cam = 0.0f;
			if (total > 5 && cam > (float)(total - 5)) cam = (float)(total - 5);
			int i0 = (int)floorf(cam) - 1;
			if (i0 < 0) i0 = 0;
			int i1 = i0 + 7;
			if (i1 > total) i1 = total;
			int bounce = (anim_tick / 14) % 2;

			for (int i = i0; i < i1; i++) {
				int active = (i == selected);
				float rel = (float)i - cam;
				int extra = (i > selected) ? 7 : 0;
				int ry = 20 + (int)(rel * 21.0f) + extra;
				if (ry < 12 || ry > 142) continue;

				uint32_t iSh = 0x464A52, iLp = 0x626874, iMd = pickGameMood(items[i].title, NULL, &iSh, &iLp);
				int isFav = (!items[i].is_dir && BrickedUI_isFavorite(items[i].path));
				BrickedStatusTag st = items[i].is_dir ? BRICKED_STATUS_NONE : BrickedUI_getStatusTag(items[i].path);
				const char* slbl = BrickedUI_statusTagLabel(st);
				uint32_t pt = items[i].is_dir ? 0 : BrickedUI_getPlaytime(items[i].path);

				if (active) {
					pxNotchedRect(gba_fb, 6, ry + 2, 134, 26, th->shadow);
					drawSculptedFrame(gba_fb, 5, ry, 134, 26, iMd, 0xFFFFFF, 0xFFFFFF, 0xC4CCD6);
					fillRect(gba_fb, 7, ry + 3, 3, 20, iMd);
					int ax = 12 + bounce;
					fillRect(gba_fb, ax, ry + 6, 1, 7, iMd); fillRect(gba_fb, ax + 1, ry + 7, 1, 5, iMd);
					fillRect(gba_fb, ax + 2, ry + 8, 1, 3, iMd); fillRect(gba_fb, ax + 3, ry + 9, 1, 1, iMd);
					drawMiniCartIcon(gba_fb, 18, ry + 5, iSh, iLp, 1);
					drawTitleMarquee(gba_fb, items[i].title, 30, ry + 4, isFav ? 92 : 98, th->ink, 1);

					// Second line: Status Pill + Playtime (or Folder / GBA)
					int sx = 30;
					if (slbl) {
						int sw = measureVWF(slbl, 0) + 6;
						pxNotchedRect(gba_fb, sx, ry + 14, sw, 9, statusTagColor(st));
						drawVWF(gba_fb, slbl, sx + 3, ry + 15, 0xFFFFFF, 0);
						sx += sw + 4;
					}
					if (pt > 0) {
						char pt_s[20]; BrickedUI_formatPlaytime(pt, pt_s, sizeof(pt_s));
						drawVWFClipped(gba_fb, pt_s, sx, ry + 15, 132 - sx, th->muted, 0);
					} else if (!slbl) {
						drawVWFClipped(gba_fb, items[i].is_dir ? "Folder" : "Game Boy Advance", sx, ry + 15, 96, th->muted, 0);
					}
					if (isFav) drawStarIcon(gba_fb, 128, ry + 4, 0xF5B818);
					else fillRect(gba_fb, 131, ry + 5, 4, 4, th->accent);
				} else {
					pxNotchedRect(gba_fb, 6, ry, 132, 18, th->floor);
					fillRect(gba_fb, 8, ry, 128, 1, 0xFFFFFF);
					drawMiniCartIcon(gba_fb, 10, ry + 5, iSh, iLp, 0);
					int right_pad = (isFav ? 10 : 0) + (slbl ? 6 : 0);
					char short_t[256];
					smartTitle(items[i].title, short_t, sizeof(short_t), 110 - right_pad, 0);
					drawVWFClipped(gba_fb, short_t, 23, ry + 6, 110 - right_pad, th->ink, 0);
					if (slbl) fillRect(gba_fb, isFav ? 121 : 129, ry + 7, 4, 4, statusTagColor(st));
					if (isFav) drawStarIcon(gba_fb, 127, ry + 5, 0xF5B818);
				}
			}

			drawTopBar(gba_fb, tab_names, tab_count, active_tab, selected, total, mood, battery_pct, 0);

			// Smooth scrollbar
			fillRect(gba_fb, 142, 21, 3, 121, th->barLine);
			int thumbH = (total > 1) ? (121 / total) : 121; if (thumbH < 18) thumbH = 18;
			float frac = (total > 1) ? (list_pos / (float)(total - 1)) : 0.0f;
			if (frac < 0.0f) frac = 0.0f;
			if (frac > 1.0f) frac = 1.0f;
			int thumbY = 21 + (int)(frac * (float)(121 - thumbH));
			fillRect(gba_fb, 141, thumbY, 5, thumbH, th->ink);
			fillRect(gba_fb, 142, thumbY + 1, 3, thumbH - 2, mood);

			int pop = (int)roundf(hero_pop * 8.0f);
			if (paused_shot) {
				drawGameMedia240(gba_fb, 194, 50, 60 + pop, cur, 1, cart_mode, mood, shellCol, lipCol);
			} else {
				drawGameMedia240(gba_fb, 194, 55, 66 + pop, cur, 1, cart_mode, mood, shellCol, lipCol);
				drawSculptedFrame(gba_fb, 153, 94, 82, 48, th->ink, 0xF2F5F8, 0xFFFFFF, 0xB8C0CA);
				BrickedStatusTag cst = (cur && !cur->is_dir) ? BrickedUI_getStatusTag(cur->path) : BRICKED_STATUS_NONE;
				const char* clbl = BrickedUI_statusTagLabel(cst);
				drawVWF(gba_fb, "TAG", 158, 98, th->muted, 1);
				drawVWF(gba_fb, clbl ? clbl : "FN2", 184, 98, clbl ? statusTagColor(cst) : th->ink, 1);
				drawVWF(gba_fb, "FAV", 158, 110, th->muted, 0);
				drawVWF(gba_fb, (cur && !cur->is_dir && BrickedUI_isFavorite(cur->path)) ? "YES" : "FN1", 200, 110, mood, 1);
				// Subtle library tally on bottom of info card
				char tally[28];
				int np = BrickedUI_getStatusCount(BRICKED_STATUS_PLAYING);
				int nb = BrickedUI_getStatusCount(BRICKED_STATUS_BEATEN);
				if (np > 0 || nb > 0) snprintf(tally, sizeof(tally), "%dP * %d Beaten", np, nb);
				else snprintf(tally, sizeof(tally), "MENU: Settings");
				drawVWFClipped(gba_fb, tally, 158, 126, 72, th->muted, 0);
			}
		} else {
			drawVWF(gba_fb, "No items yet", 34, 76, th->muted, 1);
		}
	}

	if (!slots_open && !(cfg && cfg->open) && paused_shot) {
		drawPinnedDock240(gba_fb, paused_shot, view_mode, mood);
	}
	updateSparks(gba_fb);

	if (cfg && cfg->open) {
		drawSettingsHub240(gba_fb, cfg, view_mode, cart_mode);
		if (cfg->sub_mode == 2) {
			const char* kk[] = { "A", "X", "Y", "START" };
			const char* kl[] = { "Type", "Del", "Case", "Join" };
			drawBottomBar(gba_fb, kk, kl, 4, mood, 0);
		} else if (cfg->sub_mode == 1 || cfg->sub_mode == 3) {
			const char* sk[] = { "A", "Y", "B" };
			const char* sl[] = { (cfg->sub_mode == 1) ? "Connect" : "Pair", "Rescan", "Back" };
			drawBottomBar(gba_fb, sk, sl, 3, mood, 0);
		} else {
			const char* ck[] = { "L", "R", "A", "B" };
			const char* cl[] = { "Tab", "Tab", "Select", "Close" };
			drawBottomBar(gba_fb, ck, cl, 4, mood, 0);
		}
	} else {
		cfg_animating = 0;
		if (slots_open && cur) {
			drawSaveStateSheet240(gba_fb, slot_emu, slot_rom_file, cur->path, cur->title, slot_idx, 0, mood);
			char core_lbl[20];
			snprintf(core_lbl, sizeof(core_lbl), "Core:%s", BrickedUI_coreOverrideLabel(BrickedUI_getCoreOverride(cur->path)));
			const char* sk[] = { "A", "X", "B" };
			const char* sl[] = { "Load", core_lbl, "Close" };
			drawBottomBar(gba_fb, sk, sl, 3, mood, 0);
		} else if (paused_shot) {
			const char* pk[] = { "A", "MENU", "Y", "SEL" };
			const char* pl[] = { "Play", "Resume", "Slots", view_mode == BRICKED_VIEW_SHELF ? "List" : "Shelf" };
			drawBottomBar(gba_fb, pk, pl, 4, mood, 0);
		} else {
			const char* hk[] = { "A", "X", "Y", "SEL" };
			const char* hl[] = { "Play", cart_mode ? "Box" : "Cart", "Slots", view_mode == BRICKED_VIEW_SHELF ? "List" : "Shelf" };
			drawBottomBar(gba_fb, hk, hl, 4, mood, 0);
		}
	}

	drawAlphaBadge240(gba_fb);
	drawHudOverlay240(gba_fb);
	drawToastOverlay240(gba_fb);
	present240x160(target);
}

// ---------------------------------------------------------------------------
// Standalone 2x4 Visual Save States Grid (usable in-game for Save & Load!)
// ---------------------------------------------------------------------------
void BrickedUI_renderSaveGrid(SDL_Surface* target,
                              SDL_Surface* bg_frame,
                              const char* emu_name,
                              const char* rom_file,
                              const char* rom_path,
                              const char* title,
                              int slot_idx,
                              int is_save_mode) {
	if (!target) return;
	if (!gba_fb) gba_fb = SDL_CreateRGBSurfaceWithFormat(0, 240, 160, 32, SDL_PIXELFORMAT_ARGB8888);
	if (!gba_fb) return;
	anim_tick++;

	uint32_t moodLight = 0xBCECD2;
	uint32_t mood = pickGameMood(title, &moodLight, NULL, NULL);
	if (bg_frame) {
		SDL_Rect full = { 0, 0, 240, 160 };
		SDL_BlitScaled(bg_frame, NULL, gba_fb, &full);
		blendRect(gba_fb, 0, 0, 240, 160, 0x0E1116, 160);
	} else {
		drawHardwareBg(gba_fb, mood, moodLight, 0);
	}
	drawSaveStateSheet240(gba_fb, emu_name, rom_file, rom_path, title, slot_idx, is_save_mode, mood);
	const char* sk[] = { "A", "B" };
	const char* sl[] = { is_save_mode ? "Save Slot" : "Load Slot", "Back" };
	drawBottomBar(gba_fb, sk, sl, 2, mood, 0);
	drawHudOverlay240(gba_fb);
	drawToastOverlay240(gba_fb);
	present240x160(target);
}

// ---------------------------------------------------------------------------
// 240x160 Hammer Metal In-Game Pause Menu (4x AGB-001 LCD scaled inside bezel)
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

	int pad = (int)(slide_t * 7.0f);
	fillRect(gba_fb, 0, 0, 240, 160, 0x101216);
	if (game_frame) {
		int py = (int)(pad * 0.67f);
		SDL_Rect dst = { pad, py, 240 - pad * 2, 160 - py * 2 };
		SDL_BlitScaled(game_frame, NULL, gba_fb, &dst);
	}
	blendRect(gba_fb, 0, 0, 240, 160, BRK_DIM_COLOR, (uint8_t)(slide_t * (BRK_DIM_ALPHA + 20)));

	int x = 10, y = 8 + (int)((1.0f - ep) * 110.0f), w = 220, h = 134;
	drawPanel240(gba_fb, x, y, w, h, NULL, mood);
	char hdr[96];
	snprintf(hdr, sizeof(hdr), "%s * Paused", (rom_title && rom_title[0]) ? rom_title : "Game");
	drawVWFClipped(gba_fb, hdr, x + 7, y + 5, 204, 0xFFFFFF, 1);

	int stride = (item_count > 6) ? 14 : 18;
	for (int i = 0; i < item_count; i++) {
		int ry = y + 20 + i * stride;
		int sel = (i == selected);
		if (sel) drawSelRow240(gba_fb, x + 5, ry - 2, 138, stride - 3, mood);
		drawVWFClipped(gba_fb, labels[i] ? labels[i] : "", x + 11, ry + 1, 100, sel ? mood : th->ink, sel);
		if (badges && badges[i] && badges[i][0]) {
			int bw = measureVWF(badges[i], 1);
			drawVWF(gba_fb, badges[i], x + 139 - bw, ry + 1, sel ? mood : th->muted, 1);
		}
	}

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
	drawHudOverlay240(gba_fb);
	drawToastOverlay240(gba_fb);
	present240x160(target);
}

// ---------------------------------------------------------------------------
// 240x160 Hammer Metal In-Game Options Submenu Renderer (Visual + Animated!)
// ---------------------------------------------------------------------------
void BrickedUI_renderOptionsList(SDL_Surface* target,
                                 const char* title,
                                 const char** names,
                                 const char** values,
                                 int count,
                                 int selected,
                                 const char* desc,
                                 int await_input) {
	if (!target) return;
	if (!gba_fb) gba_fb = SDL_CreateRGBSurfaceWithFormat(0, 240, 160, 32, SDL_PIXELFORMAT_ARGB8888);
	if (!gba_fb) return;
	anim_tick++;
	opts_animating = 0;

	opts_slide += (1.0f - opts_slide) * 0.34f;
	if (opts_slide > 0.99f) opts_slide = 1.0f;
	else opts_animating = 1;

	const BrickedTheme* th = &THEMES[cur_theme];
	uint32_t moodLight = 0xBCECD2;
	uint32_t mood = pickGameMood(NULL, &moodLight, NULL, NULL);

	drawHardwareBg(gba_fb, mood, moodLight, 0);

	int x = 8, y = 7 + (int)((1.0f - opts_slide) * 90.0f), w = 224, h = 135;
	drawPanel240(gba_fb, x, y, w, h, (title && title[0]) ? title : "Options", th->accent);
	char cnt[16];
	snprintf(cnt, sizeof(cnt), "%d/%d", count > 0 ? (selected + 1) : 0, count);
	int cw = measureVWF(cnt, 0);
	drawVWF(gba_fb, cnt, x + w - cw - 8, y + 5, th->accentHi, 0);

	int max_vis = (desc && desc[0]) ? 5 : 6;
	int win = 0;
	if (selected >= max_vis) win = selected - max_vis + 1;
	if (count > max_vis && win > count - max_vis) win = count - max_vis;
	if (win < 0) win = 0;

	float target_vis = (float)(selected - win);
	if (fabsf(target_vis - opts_sel_anim) > 4.5f) { opts_sel_anim = target_vis; opts_sel_vel = 0.0f; }
	if (springTo(&opts_sel_anim, &opts_sel_vel, target_vis)) opts_animating = 1;
	else opts_animating = 1;

	for (int k = 0; k < max_vis && (win + k) < count; k++) {
		int ry = y + 20 + k * 18;
		pxNotchedRect(gba_fb, x + 6, ry, w - 12, 15, th->floor);
		fillRect(gba_fb, x + 8, ry, w - 16, 1, 0xFFFFFF);
	}
	if (count > 0) {
		int hl_y = y + 20 + (int)roundf(opts_sel_anim * 18.0f);
		pxNotchedRect(gba_fb, x + 6, hl_y, w - 12, 15, mood);
		fillRect(gba_fb, x + 7, hl_y + 2, 2, 11, 0xFFFFFF);
	}

	for (int k = 0; k < max_vis && (win + k) < count; k++) {
		int i = win + k;
		int ry = y + 20 + k * 18;
		int sel = (i == selected);

		const char* val = (await_input && sel) ? "PRESS KEY..." : (values ? values[i] : NULL);
		int vw = val ? measureVWF(val, 1) : 0;
		int max_nw = w - 28 - (vw > 0 ? (vw + 16) : 0);
		if (max_nw < 64) max_nw = 64;
		drawVWFClipped(gba_fb, (names && names[i]) ? names[i] : "", x + 12, ry + 4, max_nw, sel ? 0xFFFFFF : th->ink, sel);

		if (val && val[0]) {
			if (await_input && sel) {
				pxNotchedRect(gba_fb, x + w - vw - 18, ry + 2, vw + 10, 11, 0xE86820);
				drawVWF(gba_fb, val, x + w - vw - 13, ry + 4, 0xFFFFFF, 1);
			} else {
				drawVisualValue240(gba_fb, x + w - 10, ry + 2, val, sel, th);
			}
		}
	}

	if (desc && desc[0]) {
		fillRect(gba_fb, x + 6, y + h - 18, w - 12, 1, th->barLine);
		drawVWFClipped(gba_fb, desc, x + 8, y + h - 13, w - 16, th->muted, 0);
	}

	const char* ok[] = { "A", "LR", "B" };
	const char* ol[] = { "Select", "Change", "Back" };
	drawBottomBar(gba_fb, ok, ol, 3, mood, 0);
	drawHudOverlay240(gba_fb);
	drawToastOverlay240(gba_fb);
	present240x160(target);
}

void BrickedUI_renderMessageBox(SDL_Surface* target,
                                const char* title,
                                const char* message,
                                const char* btn_key,
                                const char* btn_label) {
	if (!target) return;
	if (!gba_fb) gba_fb = SDL_CreateRGBSurfaceWithFormat(0, 240, 160, 32, SDL_PIXELFORMAT_ARGB8888);
	if (!gba_fb) return;
	const BrickedTheme* th = &THEMES[cur_theme];
	uint32_t moodLight = 0xBCECD2;
	uint32_t mood = pickGameMood(NULL, &moodLight, NULL, NULL);
	drawHardwareBg(gba_fb, mood, moodLight, 0);

	int x = 18, y = 26, w = 204, h = 98;
	drawPanel240(gba_fb, x, y, w, h, (title && title[0]) ? title : "BrickedUI", th->accent);

	const char* p = message ? message : "";
	int ly = y + 23;
	int maxW = w - 18;
	for (int line_i = 0; line_i < 6 && *p; line_i++) {
		char line[96] = {0};
		int len = 0;
		while (*p && *p != '\n' && len < 90) {
			line[len++] = *p++;
			line[len] = '\0';
			if (measureVWF(line, 0) > maxW) {
				int sp = len - 1;
				while (sp > 0 && line[sp] != ' ') sp--;
				if (sp > 0) {
					p -= (len - sp - 1);
					line[sp] = '\0';
				} else {
					p--;
					line[--len] = '\0';
				}
				break;
			}
		}
		if (*p == '\n') p++;
		while (*p == ' ') p++;
		if (line[0]) {
			int lw = measureVWF(line, 0);
			drawVWF(gba_fb, line, x + (w - lw) / 2, ly, th->ink, 0);
		}
		ly += 11;
	}

	if (btn_key) { // NULL btn_key: status card with no button (eg. "Powering off")
		const char* mk[] = { btn_key[0] ? btn_key : "A" };
		const char* ml[] = { (btn_label && btn_label[0]) ? btn_label : "OK" };
		drawBottomBar(gba_fb, mk, ml, 1, mood, 0);
	}
	drawHudOverlay240(gba_fb);
	present240x160(target);
}

static void BrickedUI_renderStatusMessage(SDL_Surface* target, const char* message) {
	BrickedUI_invalidateBezel();
	BrickedUI_renderMessageBox(target, "BrickedUI", message, NULL, NULL);
}

// ---------------------------------------------------------------------------
// 2.5-Second Power Hold Modal (Sleep / Restart / Shutdown)
// ---------------------------------------------------------------------------
void BrickedUI_renderPowerModal(SDL_Surface* target, int selected) {
	if (!target) return;
	if (!gba_fb) gba_fb = SDL_CreateRGBSurfaceWithFormat(0, 240, 160, 32, SDL_PIXELFORMAT_ARGB8888);
	if (!gba_fb) return;

	const BrickedTheme* th = &THEMES[cur_theme];
	fillRect(gba_fb, 0, 0, 240, 160, 0x0E1116);
	int x = 22, y = 26, w = 196, h = 98;
	drawPanel240(gba_fb, x, y, w, h, "Power Options", th->accent);

	const char* opts[3] = { "Sleep", "Restart", "Shutdown" };
	const char* subs[3] = { "Deep Sleep", "Reboot System", "Power Off" };
	const uint32_t cols[3] = { 0x22A062, 0xD88A18, 0xCC2830 };

	for (int i = 0; i < 3; i++) {
		int ry = y + 23 + i * 23;
		int sel = (i == selected);
		pxNotchedRect(gba_fb, x + 8, ry, w - 16, 19, sel ? cols[i] : th->floor);
		if (!sel) fillRect(gba_fb, x + 10, ry, w - 20, 1, 0xFFFFFF);
		fillRect(gba_fb, x + 12, ry + 5, 5, 9, sel ? 0xFFFFFF : cols[i]);
		drawVWF(gba_fb, opts[i], x + 22, ry + 6, sel ? 0xFFFFFF : th->ink, 1);
		int sw = measureVWF(subs[i], 0);
		drawVWF(gba_fb, subs[i], x + w - sw - 14, ry + 6, sel ? 0xF0FFF8 : th->muted, 0);
	}

	const char* pk[] = { "A", "B" };
	const char* pl[] = { "Confirm", "Cancel" };
	drawBottomBar(gba_fb, pk, pl, 2, th->accent, 0);
	present240x160(target);
}

// ---------------------------------------------------------------------------
// Live Gameplay OpenGL Notification Overlay (HUD + Toast + FF/Rewind Badge)
// Uses PLAT_setNotificationSurface() so PLAT_GL_Swap() composites cleanly
// with ZERO SDL2/OpenGL context clashes or black screen flashes!
// ---------------------------------------------------------------------------
static void drawLiveSpeedBadge240(SDL_Surface* s, int ff_active, int ff_mult, int rew_active) {
	const BrickedTheme* th = &THEMES[cur_theme];
	char btxt[20];
	uint32_t bg = th->ink;
	uint32_t acc = th->accent;
	if (rew_active) {
		snprintf(btxt, sizeof(btxt), "<< REW");
		acc = 0xE88818;
	} else if (ff_active) {
		if (ff_mult < 2) ff_mult = 2;
		snprintf(btxt, sizeof(btxt), "%dx >>", ff_mult);
		acc = th->accent;
	} else {
		return;
	}
	int tw = measureVWF(btxt, 1);
	int w = tw + 14;
	int x = 240 - w - 5;
	int y = 4;
	pxNotchedRect(s, x + 1, y + 1, w, 13, 0x080A0E);
	pxNotchedRect(s, x, y, w, 13, bg);
	fillRect(s, x + 2, y + 2, 3, 9, acc);
	drawVWF(s, btxt, x + 8, y + 3, 0xFFFFFF, 1);
}

int BrickedUI_renderLiveOverlayLayer(int layer, int show_setting, int brightness, int volume,
                                     int ff_active, int ff_mult, int rew_active) {
	(void)layer;
	uint32_t now = SDL_GetTicks();
	int has_hud = (show_setting == 1 || show_setting == 2);
	int has_toast = (toast_msg[0] && toast_until_ms != 0 && now < toast_until_ms);
	if (!has_toast && toast_until_ms != 0) {
		toast_until_ms = 0;
		toast_msg[0] = '\0';
	}
	int has_speed = (ff_active || rew_active);
	if (!has_hud && !has_toast && !has_speed) {
		if (live_hud_active) {
			PLAT_clearNotificationSurface();
			live_hud_active = 0;
		}
		return 0;
	}

	if (!live_hud_240) {
		live_hud_240 = SDL_CreateRGBSurfaceWithFormat(0, 240, 64, 32, SDL_PIXELFORMAT_RGBA32);
	}
	if (!live_hud_surf) {
		live_hud_surf = SDL_CreateRGBSurfaceWithFormat(0, FIXED_WIDTH, FIXED_HEIGHT, 32, SDL_PIXELFORMAT_RGBA32);
	}
	if (!live_hud_240 || !live_hud_surf) return 0;

	// Clear 240x64 scratch + top overlay strip of 1024x768 surface to alpha=0
	memset(live_hud_240->pixels, 0, (size_t)live_hud_240->pitch * (size_t)live_hud_240->h);
	memset(live_hud_surf->pixels, 0, (size_t)live_hud_surf->pitch * 288);

	BrickedUI_setHud(show_setting, brightness, volume);
	if (has_speed) drawLiveSpeedBadge240(live_hud_240, ff_active, ff_mult, rew_active);
	if (has_hud) drawHudOverlay240(live_hud_240);
	if (has_toast) drawToastOverlay240(live_hud_240);

	// Fast 4x integer blit from 240x64 into 1024x768 at (x=32, y=16) matching GBA viewport
	const uint32_t* spx = (const uint32_t*)live_hud_240->pixels;
	int sp = live_hud_240->pitch / 4;
	uint32_t* dpx = (uint32_t*)live_hud_surf->pixels;
	int dp = live_hud_surf->pitch / 4;
	for (int sy = 0; sy < 64; sy++) {
		const uint32_t* srow = spx + sy * sp;
		int dy0 = 16 + sy * 4;
		if (dy0 + 3 >= live_hud_surf->h) break;
		uint32_t* d0 = dpx + (dy0 + 0) * dp + 32;
		uint32_t* d1 = dpx + (dy0 + 1) * dp + 32;
		uint32_t* d2 = dpx + (dy0 + 2) * dp + 32;
		uint32_t* d3 = dpx + (dy0 + 3) * dp + 32;
		for (int sx = 0; sx < 240; sx++) {
			uint32_t px = srow[sx];
			if (!px) continue;
			int dx = sx * 4;
			d0[dx] = px; d0[dx + 1] = px; d0[dx + 2] = px; d0[dx + 3] = px;
			d1[dx] = px; d1[dx + 1] = px; d1[dx + 2] = px; d1[dx + 3] = px;
			d2[dx] = px; d2[dx + 1] = px; d2[dx + 2] = px; d2[dx + 3] = px;
			d3[dx] = px; d3[dx + 1] = px; d3[dx + 2] = px; d3[dx + 3] = px;
		}
	}

	PLAT_setNotificationSurface(live_hud_surf, 0, 0);
	live_hud_active = 1;
	return 1;
}

// ---------------------------------------------------------------------------
// Native 240x160 Hammer Metal Scan & Scrape UI (with B: Cancel & Keep)
// ---------------------------------------------------------------------------
void BrickedUI_renderScraper(SDL_Surface* target,
                             const char* status_msg,
                             const char* current_game,
                             int done,
                             int total,
                             int scraped,
                             int failed,
                             SDL_Surface* preview_art,
                             int finished) {
	if (!target) return;
	if (!gba_fb) gba_fb = SDL_CreateRGBSurfaceWithFormat(0, 240, 160, 32, SDL_PIXELFORMAT_ARGB8888);
	if (!gba_fb) return;
	anim_tick++;

	const BrickedTheme* th = &THEMES[cur_theme];
	uint32_t moodLight = 0xBCECD2;
	uint32_t mood = pickGameMood(current_game, &moodLight, NULL, NULL);
	drawHardwareBg(gba_fb, mood, moodLight, 0);

	int x = 8, y = 8, w = 224, h = 132;
	drawPanel240(gba_fb, x, y, w, h, "Scan & Scrape", th->accent);

	char prog_s[24];
	snprintf(prog_s, sizeof(prog_s), "%d/%d", done, total);
	int pw = measureVWF(prog_s, 1);
	drawVWF(gba_fb, prog_s, x + w - pw - 8, y + 6, th->accentHi, 1);

	// Left column: status + current game + stats
	drawVWFClipped(gba_fb, (status_msg && status_msg[0]) ? status_msg : "Scanning...", x + 10, y + 24, 134, mood, 1);
	drawVWFClipped(gba_fb, (current_game && current_game[0]) ? current_game : "Preparing library...", x + 10, y + 38, 134, th->ink, 0);

	char s1[32], s2[32];
	snprintf(s1, sizeof(s1), "Saved Art: %d", scraped);
	snprintf(s2, sizeof(s2), "Not Found: %d", failed);
	drawVWF(gba_fb, s1, x + 10, y + 58, th->accent, 1);
	drawVWF(gba_fb, s2, x + 10, y + 71, th->muted, 0);

	if (!finished) {
		drawVWF(gba_fb, "Press B anytime to stop", x + 10, y + 88, th->muted, 0);
		drawVWF(gba_fb, "and keep saved art.", x + 10, y + 98, th->muted, 0);
	} else {
		drawVWF(gba_fb, "All saved art is ready!", x + 10, y + 90, th->ink, 1);
	}

	// Right column: live cover art preview card
	int ax = x + w - 72, ay = y + 23, asz = 62;
	drawSculptedFrame(gba_fb, ax, ay, asz, asz, finished ? th->accent : th->muted, 0x161A20, 0xFFFFFF, 0xC0C8D2);
	if (preview_art) {
		SDL_Rect dst = { ax + 3, ay + 3, asz - 6, asz - 6 };
		SDL_BlitScaled(preview_art, NULL, gba_fb, &dst);
	} else {
		const char* pl = finished ? "DONE" : "ART";
		drawVWF(gba_fb, pl, ax + (asz - measureVWF(pl, 1)) / 2, ay + 27, 0x7A8494, 1);
	}

	// Bottom segmented progress bar
	int bx = x + 10, by = y + h - 18, bw = w - 20, bh = 10;
	pxNotchedRect(gba_fb, bx, by, bw, bh, th->barLine);
	if (total > 0 && done > 0) {
		int fw = (done * (bw - 4)) / total;
		if (fw > bw - 4) fw = bw - 4;
		if (fw < 4) fw = 4;
		pxNotchedRect(gba_fb, bx + 2, by + 2, fw, bh - 4, mood);
		fillRect(gba_fb, bx + 4, by + 2, fw > 4 ? fw - 4 : fw, 2, th->accentHi);
	}

	if (finished) {
		const char* fk[] = { "A" };
		const char* fl[] = { "Done" };
		drawBottomBar(gba_fb, fk, fl, 1, mood, 0);
	} else {
		const char* rk[] = { "B" };
		const char* rl[] = { "Cancel & Keep" };
		drawBottomBar(gba_fb, rk, rl, 1, 0xCC2830, 0);
	}
	present240x160(target);
}

// ---------------------------------------------------------------------------
// Card-Style Game Switcher (Recent Games + Live-in-RAM Quick Resume Card)
// ---------------------------------------------------------------------------
static float sw_pos = 0.0f;

void BrickedUI_renderSwitcher(SDL_Surface* target,
                              const BrickedSwitcherItem* items,
                              int count,
                              int selected,
                              int battery_pct) {
	if (!target) return;
	if (!gba_fb) gba_fb = SDL_CreateRGBSurfaceWithFormat(0, 240, 160, 32, SDL_PIXELFORMAT_ARGB8888);
	if (!gba_fb) return;
	anim_tick++;

	const BrickedTheme* th = &THEMES[cur_theme];
	const BrickedSwitcherItem* cur = (count > 0 && items && selected >= 0 && selected < count) ? &items[selected] : NULL;
	uint32_t moodLight = 0xBCECD2;
	uint32_t mood = pickGameMood(cur ? cur->title : NULL, &moodLight, NULL, NULL);

	sw_pos += ((float)selected - sw_pos) * 0.34f;
	if (fabsf((float)selected - sw_pos) < 0.01f) { sw_pos = (float)selected; sw_animating = 0; }
	else sw_animating = 1;

	drawHardwareBg(gba_fb, mood, moodLight, 1);
	const char* hdr_tab[1] = { "Switcher" };
	drawTopBar(gba_fb, hdr_tab, 1, 0, selected, count, mood, battery_pct, 0);

	if (count <= 0 || !items) {
		drawVWF(gba_fb, "No recent games", 76, 74, th->muted, 1);
	} else {
		for (int pass = 0; pass < 2; pass++) {
			for (int i = 0; i < count; i++) {
				int is_sel = (i == selected);
				if ((pass == 0 && is_sel) || (pass == 1 && !is_sel)) continue;
				float rel = (float)i - sw_pos;
				if (fabsf(rel) > 1.8f) continue;
				float t = 1.0f - fabsf(rel); if (t < 0.0f) t = 0.0f;
				int cw = 84 + (int)(t * 48.0f);
				int ch = 56 + (int)(t * 32.0f);
				int cx = 120 + (int)(rel * 116.0f) - cw / 2;
				int cy = 66 - ch / 2;
				uint32_t cm = pickGameMood(items[i].title, NULL, NULL, NULL);

				pxNotchedRect(gba_fb, cx + 3, cy + 4, cw, ch, th->shadow);
				drawSculptedFrame(gba_fb, cx, cy, cw, ch, is_sel ? cm : th->muted, 0x161A20, 0xFFFFFF, 0xA8B0BC);
				SDL_Surface* img = items[i].live_surf ? items[i].live_surf : getCachedArt(items[i].shot_path);
				if (!img) img = getCachedArt(items[i].art_path);
				SDL_Rect dst = { cx + 3, cy + 3, cw - 6, ch - 6 };
				if (img) {
					SDL_BlitScaled(img, NULL, gba_fb, &dst);
				} else {
					fillRect(gba_fb, dst.x, dst.y, dst.w, dst.h, cm);
					drawVWFClipped(gba_fb, items[i].title, dst.x + 6, dst.y + dst.h / 2 - 4, dst.w - 12, 0xFFFFFF, 1);
				}
				if (items[i].is_in_ram) {
					int pulse = ((anim_tick / 16) % 2) == 0;
					pxNotchedRect(gba_fb, cx + 5, cy + 5, 56, 10, 0x14181E);
					fillRect(gba_fb, cx + 8, cy + 8, 3, 4, pulse ? th->accentHi : th->accent);
					drawVWF(gba_fb, "IN RAM", cx + 14, cy + 6, 0xFFFFFF, 1);
				}
			}
		}

		drawDisplayTitle(gba_fb, cur->title, 120, 114, 0xFFFFFF, th->ink, mood);
		uint32_t pt = BrickedUI_getPlaytime(cur->path);
		char sub[48];
		if (pt > 0) {
			char ptb[16]; BrickedUI_formatPlaytime(pt, ptb, sizeof(ptb));
			snprintf(sub, sizeof(sub), "%s * Playtime %s", cur->is_in_ram ? "Instant RAM Resume" : "Auto-State Resume", ptb);
		} else {
			snprintf(sub, sizeof(sub), "%s", cur->is_in_ram ? "Instant RAM Resume" : "Auto-State Resume");
		}
		drawVWF(gba_fb, sub, (240 - measureVWF(sub, 0)) / 2, 127, th->muted, 0);
		int dc = count > 10 ? 10 : count;
		int span = dc * 8 - 3, dx0 = (240 - span) / 2;
		for (int i = 0; i < dc; i++) fillRect(gba_fb, dx0 + i * 8, 138, i == selected ? 6 : 3, 2, i == selected ? mood : th->barLine);
	}

	const char* sk[] = { "A", "X", "B" };
	const char* sl[] = { "Resume", "Close RAM", "Back" };
	drawBottomBar(gba_fb, sk, sl, 3, mood, 0);
	drawHudOverlay240(gba_fb);
	drawToastOverlay240(gba_fb);
	present240x160(target);
}

// Register BrickedUI with the shared platform code (power modal, LEDs, bezel) at load time.
__attribute__((constructor)) static void BrickedUI_registerPlatformHooks(void) {
	bricked_hooks.renderPowerModal = BrickedUI_renderPowerModal;
	bricked_hooks.syncLED = BrickedUI_syncLED;
	bricked_hooks.forceSyncLED = BrickedUI_forceSyncLED;
	bricked_hooks.invalidateBezel = BrickedUI_invalidateBezel;
	bricked_hooks.renderStatusMessage = BrickedUI_renderStatusMessage;
}
