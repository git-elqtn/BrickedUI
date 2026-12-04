#include "brickedui_theme.h"
#include "defines.h"
#include "api.h"
#include "utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BRICKED_STATUS_FILE SHARED_USERDATA_PATH "/.minui/bricked_status.txt"
#define BRICKED_MAX_STATUS  256
#define BRICKED_ART_CACHE   10

// Exact Hammer Metal palette from brickedui_demo_v5_hammer.html
#define COL_BG         0xDFE3E7
#define COL_DOTS       0xCDD3DA
#define COL_FLOOR      0xD1D6DC
#define COL_FLOOR_LINE 0xB2BAC4
#define COL_BAR        0xECEFF2
#define COL_BAR_LINE   0xAEB6C0
#define COL_INK        0x1E2228
#define COL_MUTED      0x565E6A
#define COL_ACCENT     0x22A062
#define COL_ACCENT_HI  0x42D88A
#define COL_SHADOW     0x9FA8B4
#define COL_MOOD_LIGHT 0xBCECD2
#define COL_WHITE_HEX  0xFFFFFF
#define COL_SHADE      0xB8C0CA

typedef struct {
	char path[256];
	BrickedStatusTag tag;
} StatusEntry;

typedef struct {
	char path[512];
	SDL_Surface* surf;
	uint32_t used_tick;
} ArtCacheSlot;

static StatusEntry status_db[BRICKED_MAX_STATUS];
static int status_count = 0;
static ArtCacheSlot art_cache[BRICKED_ART_CACHE];
static uint32_t art_cache_clock = 0;

static SDL_Surface* gba_fb = NULL;     // Native 240x160 pixel-art framebuffer
static SDL_Surface* bezel_surf = NULL; // 1024x768 brushed-silver GAME BOY ADVANCE bezel
static int bezel_tried = 0;

// Exact 5x7 variable-width pixel font from brickedui_demo_v5_hammer.html
typedef struct {
	uint8_t w;
	const char* rows[8];
} VwfGlyph;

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

static int measureVWF(const char* str, int bold) {
	if (!str || !str[0]) return 0;
	int w = 0;
	for (const unsigned char* p = (const unsigned char*)str; *p; p++) {
		if (*p == 0xC3 && *(p + 1) == 0xA9) { w += 4 + (bold ? 2 : 1); p++; continue; } // UTF-8 é
		if (*p == 0xC2 && *(p + 1) == 0xB7) { w += 2 + (bold ? 2 : 1); p++; continue; } // UTF-8 ·
		const VwfGlyph* gl = getGlyph(*p);
		w += gl->w + (bold ? 2 : 1);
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
		else if (ch >= 0x80) { continue; }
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
	strncpy(buf, str, sizeof(buf) - 1);
	buf[sizeof(buf) - 1] = '\0';
	int len = (int)strlen(buf);
	while (len > 1) {
		buf[len] = '\0';
		char tmp[132];
		snprintf(tmp, sizeof(tmp), "%s..", buf);
		if (measureVWF(tmp, bold) <= maxW) {
			drawVWF(s, tmp, x, y, hex, bold);
			return;
		}
		len--;
	}
	drawVWF(s, "..", x, y, hex, bold);
}

static void drawDisplayTitle(SDL_Surface* s, const char* text, int cx, int y, uint32_t fill, uint32_t outline, uint32_t accentShadow) {
	char buf[64];
	strncpy(buf, text ? text : "", sizeof(buf) - 1);
	buf[sizeof(buf) - 1] = '\0';
	int len = (int)strlen(buf);
	while (len > 1 && measureVWF(buf, 1) > 224) { buf[--len] = '\0'; }
	int tw = measureVWF(buf, 1);
	int x = cx - tw / 2;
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

static uint32_t pickGameMood(const char* title, uint32_t* lightOut, uint32_t* shellOut, uint32_t* lipOut) {
	uint32_t mood = COL_ACCENT, light = COL_MOOD_LIGHT, shell = 0x464A52, lip = 0x626874;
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
		art_cache[i].path[0] = '\0';
		art_cache[i].used_tick = 0;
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
	int victim = 0;
	uint32_t oldest = UINT32_MAX;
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
		if (status_db[i].tag != BRICKED_STATUS_NONE) {
			fprintf(f, "%s\t%d\n", status_db[i].path, (int)status_db[i].tag);
		}
	}
	fclose(f);
}

void BrickedUI_init(void) {
	memset(art_cache, 0, sizeof(art_cache));
	if (!gba_fb) {
		gba_fb = SDL_CreateRGBSurfaceWithFormat(0, 240, 160, 32, SDL_PIXELFORMAT_ARGB8888);
	}
	loadStatusDB();
}

void BrickedUI_quit(void) {
	saveStatusDB();
	clearArtCache();
	if (gba_fb) { SDL_FreeSurface(gba_fb); gba_fb = NULL; }
	if (bezel_surf) { SDL_FreeSurface(bezel_surf); bezel_surf = NULL; }
}

BrickedStatusTag BrickedUI_getStatusTag(const char* rom_path) {
	if (!rom_path) return BRICKED_STATUS_NONE;
	for (int i = 0; i < status_count; i++) {
		if (strcmp(status_db[i].path, rom_path) == 0) return status_db[i].tag;
	}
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
	else if (has_paused_game) col = 0x22A062;
	fprintf(f, "%06X\n", col & 0xFFFFFF);
	fclose(f);
}

static void drawHardwareBg(SDL_Surface* s, uint32_t mood, uint32_t moodLight, int withShelfFloor) {
	fillRect(s, 0, 0, 240, 160, COL_BG);
	// CNC brushed Hammer Metal micro-grain lines (every 3px)
	for (int y = 18; y < 146; y += 3) fillRect(s, 0, y, 240, 1, COL_DOTS);
	if (withShelfFloor) {
		// Mood ribbon behind box art with dithered edges
		fillRect(s, 0, 42, 240, 44, moodLight);
		for (int x = 0; x < 240; x += 2) {
			fillRect(s, x,     42, 1, 1, COL_BG);
			fillRect(s, x + 1, 43, 1, 1, COL_BG);
			fillRect(s, x,     85, 1, 1, COL_BG);
			fillRect(s, x + 1, 84, 1, 1, COL_BG);
		}
		// Bottom floor + solid 2px mood rule + 1px white highlight
		fillRect(s, 0, 110, 240, 36, COL_FLOOR);
		fillRect(s, 0, 110, 240, 2, mood);
		fillRect(s, 0, 112, 240, 1, COL_WHITE_HEX);
	}
}

static void drawTopBar(SDL_Surface* s, const char* folder_title, int selected, int total, uint32_t mood, int battery_pct) {
	fillRect(s, 0, 0, 240, 17, COL_BAR);
	fillRect(s, 0, 0, 240, 1, COL_WHITE_HEX);
	fillRect(s, 0, 16, 240, 1, COL_BAR_LINE);

	// L / R shoulder pills
	pxNotchedRect(s, 4, 4, 12, 9, 0x282C34);
	drawVWF(s, "L", 8, 5, COL_WHITE_HEX, 1);
	pxNotchedRect(s, 126, 4, 12, 9, 0x282C34);
	drawVWF(s, "R", 130, 5, COL_WHITE_HEX, 1);

	// Active folder / system tab with emerald underline
	char tab[32];
	snprintf(tab, sizeof(tab), "%s", (folder_title && folder_title[0]) ? folder_title : "BrickedUI");
	drawVWFClipped(s, tab, 20, 5, 102, mood, 1);
	int uw = measureVWF(tab, 1);
	if (uw > 102) uw = 102;
	fillRect(s, 20, 15, uw > 16 ? uw : 24, 2, mood);

	// 1/N item counter
	char cnt[20];
	snprintf(cnt, sizeof(cnt), "%d/%d", total > 0 ? (selected + 1) : 0, total);
	drawVWFClipped(s, cnt, 141, 5, 36, COL_MUTED, 0);

	// Sun lighting icon
	fillRect(s, 174, 7, 3, 3, mood);
	fillRect(s, 175, 5, 1, 1, mood); fillRect(s, 175, 11, 1, 1, mood);
	fillRect(s, 172, 8, 1, 1, mood); fillRect(s, 178, 8, 1, 1, mood);

	// Live HH:MM clock
	time_t now = time(NULL);
	struct tm* lt = localtime(&now);
	char clk[8] = "12:00";
	if (lt) snprintf(clk, sizeof(clk), "%02d:%02d", lt->tm_hour, lt->tm_min);
	drawVWF(s, clk, 184, 5, COL_INK, 0);

	// Crisp 3-bar gunmetal-framed emerald battery icon
	fillRect(s, 218, 5, 15, 7, 0x282C34);
	fillRect(s, 233, 7, 2, 3, 0x282C34);
	fillRect(s, 219, 6, 13, 5, COL_BAR);
	int bars = (battery_pct > 66) ? 3 : ((battery_pct > 33) ? 2 : 1);
	uint32_t bcol = (battery_pct > 0 && battery_pct <= 15) ? 0xE86820 : COL_ACCENT;
	if (bars >= 1) fillRect(s, 220, 7, 3, 3, bcol);
	if (bars >= 2) fillRect(s, 224, 7, 3, 3, bcol);
	if (bars >= 3) fillRect(s, 228, 7, 3, 3, bcol);
}

static void drawBottomBar(SDL_Surface* s, const char* keys[], const char* labels[], int count, uint32_t menuCol) {
	fillRect(s, 0, 146, 240, 14, COL_BAR);
	fillRect(s, 0, 146, 240, 1, COL_BAR_LINE);
	int x = 5;
	for (int i = 0; i < count; i++) {
		const char* key = keys[i];
		const char* lbl = labels[i];
		int isMenu = (strcmp(key, "MENU") == 0);
		int isPill = ((int)strlen(key) > 1);
		int kw = measureVWF(key, 1) + (isPill ? 6 : 5);
		uint32_t bg = isMenu ? menuCol : (isPill ? 0x323844 : 0x1C2026);
		uint32_t hi = isMenu ? 0x8EF5C0 : (isPill ? 0x586070 : 0x3A404C);
		pxNotchedRect(s, x, 149, kw, 9, bg);
		fillRect(s, x + 2, 149, kw - 4, 1, hi);
		drawVWF(s, key, x + 3, 150, COL_WHITE_HEX, 1);
		x += kw + 3;
		drawVWF(s, lbl, x, 150, COL_INK, 0);
		x += measureVWF(lbl, 0) + 7;
	}
}

static void drawGameMedia240(SDL_Surface* s, int cx, int cy, int size,
                             const BrickedShelfItem* item, int isHero,
                             int cartMode, uint32_t mood, uint32_t shellCol, uint32_t lipCol) {
	SDL_Surface* art = getCachedArt(item ? item->art_path : NULL);
	int w = size, h = size;
	int x = cx - w / 2, y = cy - h / 2;
	int shOff = isHero ? 4 : 2;
	pxNotchedRect(s, x + shOff, y + shOff + 1, w, h, COL_SHADOW);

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
		if (art) {
			SDL_Rect dst = { sx, sy, sw, sh };
			SDL_BlitScaled(art, NULL, s, &dst);
		} else {
			fillRect(s, sx, sy, sw, sh, mood);
		}
		int ax = cx0 + cw / 2, ay = cy0 + ch - 5;
		fillRect(s, ax - 3, ay, 7, 1, 0x22262E);
		fillRect(s, ax - 2, ay + 1, 5, 1, 0x22262E);
		fillRect(s, ax - 1, ay + 2, 3, 1, 0x22262E);
		fillRect(s, ax,     ay + 3, 1, 1, 0x22262E);
	} else {
		drawSculptedFrame(s, x, y, w, h, isHero ? mood : COL_MUTED, COL_WHITE_HEX, COL_WHITE_HEX, 0xC0C8D2);
		int ix = x + 3, iy = y + 3, iw = w - 6, ih = h - 6;
		if (art && iw > 4) {
			SDL_Rect dst = { ix, iy, iw, ih };
			SDL_BlitScaled(art, NULL, s, &dst);
		} else {
			fillRect(s, ix, iy, iw, ih, mood);
			if (item && item->title && item->title[0]) {
				char ini[4] = { item->title[0], item->title[1] ? item->title[1] : '\0', '\0' };
				int tw = measureVWF(ini, 1);
				drawVWF(s, ini, ix + (iw - tw) / 2, iy + (ih - 7) / 2, COL_WHITE_HEX, 1);
			}
		}
	}
}

static void drawCornerBrackets(SDL_Surface* s, int cx, int cy, int size, uint32_t col) {
	int pad = 5, len = 8;
	int x1 = cx - size / 2 - pad, y1 = cy - size / 2 - pad;
	int x2 = cx + size / 2 + pad, y2 = cy + size / 2 + pad;
	fillRect(s, x1, y1, len, 2, col);         fillRect(s, x1, y1, 2, len, col);
	fillRect(s, x2 - len, y1, len, 2, col);   fillRect(s, x2 - 2, y1, 2, len, col);
	fillRect(s, x1, y2 - 2, len, 2, col);     fillRect(s, x1, y2 - len, 2, len, col);
	fillRect(s, x2 - len, y2 - 2, len, 2, col); fillRect(s, x2 - 2, y2 - len, 2, len, col);
}

static void drawPinnedDock240(SDL_Surface* s, SDL_Surface* paused_shot, BrickedViewMode mode, uint32_t mood) {
	if (!paused_shot) return;
	if (mode == BRICKED_VIEW_LIST) {
		drawSculptedFrame(s, 153, 84, 82, 59, COL_INK, 0xF2F5F8, COL_WHITE_HEX, COL_SHADE);
		fillRect(s, 155, 86, 78, 10, mood);
		fillRect(s, 158, 89, 3, 4, 0xC8FFE2);
		drawVWF(s, "PAUSED", 164, 88, COL_WHITE_HEX, 1);
		fillRect(s, 161, 97, 65, 44, 0x1C2026);
		SDL_Rect dst = { 162, 98, 63, 42 };
		SDL_BlitScaled(paused_shot, NULL, s, &dst);
	} else {
		fillRect(s, 184, 110, 52, 36, 0x1C2026);
		fillRect(s, 185, 111, 50, 34, mood);
		SDL_Rect dst = { 186, 112, 48, 32 };
		SDL_BlitScaled(paused_shot, NULL, s, &dst);
		fillRect(s, 187, 113, 7, 7, 0x14181E);
		fillRect(s, 189, 115, 3, 3, COL_ACCENT_HI);
	}
}

static void drawSaveStateSheet240(SDL_Surface* s, const char* emu_name, const char* rom_file,
                                  const char* title, int slot_idx, uint32_t mood) {
	int x = 10, y = 21, w = 220, h = 120;
	drawSculptedFrame(s, x, y, w, h, mood, COL_BAR, COL_WHITE_HEX, COL_FLOOR_LINE);
	fillRect(s, x + 2, y + 2, w - 4, 13, mood);
	char hdr[96];
	snprintf(hdr, sizeof(hdr), "%s * Save States", title ? title : (rom_file ? rom_file : "Game"));
	drawVWFClipped(s, hdr, x + 7, y + 5, 165, COL_WHITE_HEX, 1);

	int sx = x + 7, sy = y + 20, sw = 114, sh = 76;
	fillRect(s, sx - 1, sy - 1, sw + 2, sh + 2, 0x1C2026);
	char bmp_path[512];
	snprintf(bmp_path, sizeof(bmp_path), "%s/.minui/%s/%s.%d.bmp",
	         SHARED_USERDATA_PATH, emu_name ? emu_name : "", rom_file ? rom_file : "", slot_idx);
	if (exists(bmp_path)) {
		SDL_Surface* bmp = IMG_Load(bmp_path);
		if (bmp) {
			SDL_Rect dst = { sx, sy, sw, sh };
			SDL_BlitScaled(bmp, NULL, s, &dst);
			SDL_FreeSurface(bmp);
		}
	} else {
		fillRect(s, sx, sy, sw, sh, 0x161A20);
		drawVWF(s, "Empty Slot", sx + 32, sy + 34, 0x8A94A4, 0);
	}
	fillRect(s, sx + 2, sy + 2, 22, 9, 0x14181E);
	char sb[8]; snprintf(sb, sizeof(sb), "S%d", slot_idx + 1);
	drawVWF(s, sb, sx + 5, sy + 3, 0x6BE8A8, 1);

	// Right column: visible 4-slot window out of 8 slots
	int rx = sx + sw + 6, rw = w - (rx - x) - 7;
	int win_start = (slot_idx >= 4) ? (slot_idx - 3) : 0;
	for (int k = 0; k < 4; k++) {
		int si = win_start + k;
		int ry = y + 20 + k * 20;
		int active = (si == slot_idx);
		pxNotchedRect(s, rx, ry, rw, 17, active ? mood : COL_FLOOR);
		char slbl[24];
		snprintf(slbl, sizeof(slbl), "Slot %d", si + 1);
		drawVWF(s, slbl, rx + 5, ry + 5, active ? COL_WHITE_HEX : COL_INK, active);
	}
	char foot[64];
	snprintf(foot, sizeof(foot), "Slot %d / 8  *  A: Load  *  B: Close", slot_idx + 1);
	drawVWFClipped(s, foot, x + 7, y + 102, w - 14, COL_INK, 1);
}

static void present240x160(SDL_Surface* target) {
	if (!target || !gba_fb) return;
	// Matte dark bezel background
	SDL_FillRect(target, NULL, rgb24(target, 0x121315));

	// Exact 4x integer scale on 1024x768 (960x640 at 32, 32), or largest integer scale on other screens
	int scale = target->w / 240;
	if (target->h / 160 < scale) scale = target->h / 160;
	if (scale < 1) scale = 1;
	int dw = 240 * scale, dh = 160 * scale;
	int dx = (target->w == 1024 && target->h == 768) ? 32 : (target->w - dw) / 2;
	int dy = (target->w == 1024 && target->h == 768) ? 32 : (target->h - dh) / 2;

	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
	SDL_Rect dst = { dx, dy, dw, dh };
	SDL_BlitScaled(gba_fb, NULL, target, &dst);

	// Load brushed-silver GAME BOY ADVANCE bezel once and composite over 1024x768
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

void BrickedUI_renderHome(SDL_Surface* target,
                          BrickedViewMode view_mode,
                          const char* folder_title,
                          const BrickedShelfItem* items,
                          int total,
                          int selected,
                          int cart_mode,
                          SDL_Surface* paused_shot,
                          const char* paused_title,
                          int slots_open,
                          const char* slot_emu,
                          const char* slot_rom_file,
                          int slot_idx,
                          int battery_pct) {
	if (!target) return;
	if (!gba_fb) gba_fb = SDL_CreateRGBSurfaceWithFormat(0, 240, 160, 32, SDL_PIXELFORMAT_ARGB8888);
	if (!gba_fb) return;

	const BrickedShelfItem* cur = (total > 0 && items && selected >= 0 && selected < total) ? &items[selected] : NULL;
	uint32_t moodLight = COL_MOOD_LIGHT, shellCol = 0x464A52, lipCol = 0x626874;
	uint32_t mood = pickGameMood(cur ? cur->title : NULL, &moodLight, &shellCol, &lipCol);
	(void)paused_title;

	if (view_mode == BRICKED_VIEW_SHELF) {
		drawHardwareBg(gba_fb, mood, moodLight, 1);
		drawTopBar(gba_fb, folder_title, selected, total, mood, battery_pct);

		if (total > 0 && items) {
			if (total > 1) {
				int pi = (selected - 1 + total) % total;
				uint32_t pSh = 0x464A52, pLp = 0x626874, pMd = pickGameMood(items[pi].title, NULL, &pSh, &pLp);
				drawGameMedia240(gba_fb, 40, 67, 46, &items[pi], 0, cart_mode, pMd, pSh, pLp);
			}
			if (total > 2) {
				int ni = (selected + 1) % total;
				uint32_t nSh = 0x464A52, nLp = 0x626874, nMd = pickGameMood(items[ni].title, NULL, &nSh, &nLp);
				drawGameMedia240(gba_fb, 200, 67, 46, &items[ni], 0, cart_mode, nMd, nSh, nLp);
			}
			drawGameMedia240(gba_fb, 120, 62, 74, cur, 1, cart_mode, mood, shellCol, lipCol);
			if (!slots_open) {
				drawCornerBrackets(gba_fb, 120, 62, (cart_mode && !cur->is_dir) ? 83 : 74, mood);
			}

			// Bottom info deck
			if (paused_shot) {
				drawVWFClipped(gba_fb, cur->title, 8, 114, 170, COL_INK, 1);
				const char* sub = cur->is_dir ? "Folder * A: Open" : (cart_mode ? "Cartridge * X: Box * Y: Slots" : "Box Art * X: Cart * Y: Slots");
				drawVWFClipped(gba_fb, sub, 8, 126, 170, COL_MUTED, 0);
				int dc = total > 12 ? 12 : total;
				int da = total > 12 ? (selected * 12) / total : selected;
				for (int i = 0; i < dc; i++) fillRect(gba_fb, 8 + i * 8, 138, i == da ? 6 : 3, 2, i == da ? mood : COL_BAR_LINE);
			} else {
				drawDisplayTitle(gba_fb, cur->title, 120, 114, COL_WHITE_HEX, COL_INK, mood);
				const char* sub = cur->is_dir ? "Folder * Press A to Open" : (cart_mode ? "GBA Cartridge * X: Box * Y: Slots" : "Box Art * X: Cart * Y: Slots");
				int sw = measureVWF(sub, 0);
				drawVWF(gba_fb, sub, (240 - sw) / 2, 127, COL_MUTED, 0);
				int dc = total > 12 ? 12 : total;
				int da = total > 12 ? (selected * 12) / total : selected;
				int span = dc * 8 - 3, dx0 = (240 - span) / 2;
				for (int i = 0; i < dc; i++) fillRect(gba_fb, dx0 + i * 8, 138, i == da ? 6 : 3, 2, i == da ? mood : COL_BAR_LINE);
			}
		} else {
			drawVWF(gba_fb, "Empty folder", 92, 76, COL_MUTED, 1);
		}
	} else {
		// Exact Hammer Metal Split List View from brickedui_demo_v5_hammer.html
		drawHardwareBg(gba_fb, mood, moodLight, 0);
		if (cur) {
			fillRect(gba_fb, 148, 17, 92, 129, moodLight);
			for (int y = 17; y < 146; y += 2) {
				fillRect(gba_fb, 148, y, 1, 1, COL_BG);
				fillRect(gba_fb, 149, y + 1, 1, 1, COL_BG);
				fillRect(gba_fb, 150, y, 1, 1, COL_BG);
			}
			fillRect(gba_fb, 147, 17, 1, 129, COL_INK);
			fillRect(gba_fb, 148, 17, 1, 129, COL_WHITE_HEX);
		}
		drawTopBar(gba_fb, folder_title, selected, total, mood, battery_pct);

		if (total > 0 && items) {
			int visible = 5;
			int start = selected - 2;
			if (start < 0) start = 0;
			if (start + visible > total) start = total - visible;
			if (start < 0) start = 0;
			int end = start + visible;
			if (end > total) end = total;

			int ry = 20;
			for (int i = start; i < end; i++) {
				int active = (i == selected);
				uint32_t iSh = 0x464A52, iLp = 0x626874, iMd = pickGameMood(items[i].title, NULL, &iSh, &iLp);
				if (active) {
					pxNotchedRect(gba_fb, 6, ry + 2, 134, 26, COL_SHADOW);
					drawSculptedFrame(gba_fb, 5, ry, 134, 26, iMd, COL_WHITE_HEX, COL_WHITE_HEX, 0xC4CCD6);
					fillRect(gba_fb, 7, ry + 3, 3, 20, iMd);
					fillRect(gba_fb, 12, ry + 6, 1, 7, iMd);
					fillRect(gba_fb, 13, ry + 7, 1, 5, iMd);
					fillRect(gba_fb, 14, ry + 8, 1, 3, iMd);
					fillRect(gba_fb, 15, ry + 9, 1, 1, iMd);
					drawMiniCartIcon(gba_fb, 18, ry + 5, iSh, iLp, 1);
					drawVWFClipped(gba_fb, items[i].title, 30, ry + 4, 96, COL_INK, 1);
					drawVWFClipped(gba_fb, items[i].is_dir ? "Folder" : "Game Boy Advance", 30, ry + 15, 96, COL_MUTED, 0);
					fillRect(gba_fb, 131, ry + 5, 4, 4, COL_ACCENT);
					ry += 28;
				} else {
					pxNotchedRect(gba_fb, 6, ry, 132, 18, COL_FLOOR);
					fillRect(gba_fb, 8, ry, 128, 1, COL_WHITE_HEX);
					drawMiniCartIcon(gba_fb, 10, ry + 5, iSh, iLp, 0);
					drawVWFClipped(gba_fb, items[i].title, 23, ry + 6, 106, COL_INK, 0);
					ry += 21;
				}
			}
			// Scrollbar
			fillRect(gba_fb, 142, 21, 3, 121, COL_BAR_LINE);
			int thumbH = (total > 1) ? (121 / total) : 121;
			if (thumbH < 18) thumbH = 18;
			int thumbY = 21 + ((total > 1) ? ((selected * (121 - thumbH)) / (total - 1)) : 0);
			fillRect(gba_fb, 141, thumbY, 5, thumbH, COL_INK);
			fillRect(gba_fb, 142, thumbY + 1, 3, thumbH - 2, mood);

			// Right showcase pane
			if (paused_shot) {
				drawGameMedia240(gba_fb, 194, 50, 60, cur, 1, cart_mode, mood, shellCol, lipCol);
			} else {
				drawGameMedia240(gba_fb, 194, 55, 66, cur, 1, cart_mode, mood, shellCol, lipCol);
				drawSculptedFrame(gba_fb, 153, 94, 82, 48, COL_INK, 0xF2F5F8, COL_WHITE_HEX, COL_SHADE);
				drawVWF(gba_fb, "VIEW", 158, 98, COL_MUTED, 1);
				drawVWF(gba_fb, cart_mode ? "CART" : "BOX", 204, 98, COL_INK, 1);
				drawVWF(gba_fb, "SLOTS", 158, 110, COL_MUTED, 0);
				drawVWF(gba_fb, "Y: 1-8", 196, 110, mood, 1);
				drawVWFClipped(gba_fb, cur->is_dir ? "A: Open Folder" : "A: Play * X: Cart", 158, 126, 72, COL_MUTED, 0);
			}
		} else {
			drawVWF(gba_fb, "Empty folder", 34, 76, COL_MUTED, 1);
		}
	}

	if (!slots_open && paused_shot) {
		drawPinnedDock240(gba_fb, paused_shot, view_mode, mood);
	}

	if (slots_open && cur) {
		drawSaveStateSheet240(gba_fb, slot_emu, slot_rom_file, cur->title, slot_idx, mood);
		const char* sk[] = { "A", "B" };
		const char* sl[] = { "Load Slot", "Close" };
		drawBottomBar(gba_fb, sk, sl, 2, mood);
	} else if (paused_shot) {
		const char* pk[] = { "A", "MENU", "Y", "SEL" };
		const char* pl[] = { "Play", "Resume", "Slots", view_mode == BRICKED_VIEW_SHELF ? "List" : "Shelf" };
		drawBottomBar(gba_fb, pk, pl, 4, mood);
	} else {
		const char* hk[] = { "A", "X", "Y", "SEL" };
		const char* hl[] = { "Play", cart_mode ? "Box" : "Cart", "Slots", view_mode == BRICKED_VIEW_SHELF ? "List" : "Shelf" };
		drawBottomBar(gba_fb, hk, hl, 4, mood);
	}

	present240x160(target);
}
