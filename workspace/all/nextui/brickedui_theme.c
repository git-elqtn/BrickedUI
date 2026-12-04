#include "brickedui_theme.h"
#include "defines.h"
#include "api.h"
#include "utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL_image.h>

#define BRICKED_STATUS_FILE SHARED_USERDATA_PATH "/.minui/bricked_status.txt"
#define BRICKED_MAX_STATUS  256

typedef struct {
	char path[256];
	BrickedStatusTag tag;
} StatusEntry;

static StatusEntry status_db[BRICKED_MAX_STATUS];
static int status_count = 0;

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
	loadStatusDB();
}

void BrickedUI_quit(void) {
	saveStatusDB();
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
	// TrimUI Brick (tg5040) sysfs LED control; silently skipped on desktop builds
	FILE* f = fopen("/sys/class/led_anim/effect_rgb_hex_lr", "w");
	if (!f) return;
	uint32_t col = accent_rgb;
	if (battery_pct > 0 && battery_pct <= 15) col = 0xE86820; // low-battery warm amber
	else if (has_paused_game) col = 0x22A062;               // emerald paused dock pulse
	fprintf(f, "%06X\n", col & 0xFFFFFF);
	fclose(f);
}

static Uint32 mapRGB24(SDL_Surface* s, uint32_t rgb) {
	return SDL_MapRGBA(s->format, (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 255);
}

void BrickedUI_drawHammerChrome(SDL_Surface* target, uint32_t accent_rgb,
                                int has_thumb, const char* status_label) {
	if (!target) return;
	// Subtle brushed CNC Hammer Metal micro-grain lines across background
	Uint32 grain = SDL_MapRGBA(target->format, 255, 255, 255, 10);
	for (int y = SCALE1(PADDING + PILL_SIZE); y < target->h - SCALE1(PADDING + PILL_SIZE); y += SCALE1(3)) {
		SDL_Rect line = { 0, y, target->w, 1 };
		SDL_FillRect(target, &line, grain);
	}
	// Right-side chamfered showcase accent strip when game art is visible
	if (has_thumb) {
		int split_x = (int)(target->w * 0.60);
		SDL_Rect divider = { split_x, SCALE1(PADDING + PILL_SIZE + 2), 2, target->h - SCALE1((PADDING + PILL_SIZE) * 2 + 4) };
		SDL_FillRect(target, &divider, mapRGB24(target, accent_rgb));
	}
	// Top anodized emerald accent hairline
	SDL_Rect top_accent = { 0, 0, target->w, 3 };
	SDL_FillRect(target, &top_accent, mapRGB24(target, accent_rgb));

	// Optional curated status badge (PLAYING / BEATEN / BACKLOG)
	if (status_label && status_label[0]) {
		SDL_Surface* lbl = TTF_RenderUTF8_Blended(font.tiny, status_label, COLOR_WHITE);
		if (lbl) {
			int bw = lbl->w + SCALE1(10);
			int bh = lbl->h + SCALE1(4);
			SDL_Rect pill = { target->w - bw - SCALE1(PADDING), SCALE1(PADDING + PILL_SIZE + 6), bw, bh };
			SDL_FillRect(target, &pill, mapRGB24(target, accent_rgb));
			SDL_BlitSurface(lbl, NULL, target, &(SDL_Rect){ pill.x + SCALE1(5), pill.y + SCALE1(2) });
			SDL_FreeSurface(lbl);
		}
	}
}

void BrickedUI_drawCartridgeFrame(SDL_Surface* target, SDL_Surface* art,
                                  SDL_Rect dst, uint32_t shell_rgb) {
	if (!target) return;
	// Outer gunmetal shell + bevel lip
	SDL_FillRect(target, &dst, SDL_MapRGBA(target->format, 24, 28, 34, 255));
	SDL_Rect inner = { dst.x + 3, dst.y + 3, dst.w - 6, dst.h - 6 };
	SDL_FillRect(target, &inner, mapRGB24(target, shell_rgb));
	// Top grip lip + recessed GBA oval
	SDL_Rect lip = { dst.x + 6, dst.y + 6, dst.w - 12, dst.h / 10 };
	SDL_FillRect(target, &lip, SDL_MapRGBA(target->format, 110, 120, 134, 255));
	SDL_Rect recess = { dst.x + dst.w / 5, dst.y + dst.h / 6, (dst.w * 3) / 5, dst.h / 12 };
	SDL_FillRect(target, &recess, SDL_MapRGBA(target->format, 18, 20, 24, 180));
	// Sticker label area
	SDL_Rect sticker = { dst.x + dst.w / 10, dst.y + (dst.h * 28) / 100, (dst.w * 8) / 10, (dst.h * 58) / 100 };
	SDL_FillRect(target, &sticker, SDL_MapRGBA(target->format, 18, 20, 24, 255));
	if (art) {
		SDL_Rect art_dst = { sticker.x + 2, sticker.y + 2, sticker.w - 4, sticker.h - 4 };
		SDL_BlitScaled(art, NULL, target, &art_dst);
	}
}

void BrickedUI_drawSaveStateSheet(SDL_Surface* target, const char* emu_name,
                                  const char* rom_file, const char* title,
                                  int slot_idx, uint32_t accent_rgb) {
	if (!target || !emu_name || !rom_file) return;
	// Dimmed backdrop
	SDL_FillRect(target, NULL, SDL_MapRGBA(target->format, 12, 14, 18, 210));
	int w = (target->w * 86) / 100;
	int h = (target->h * 74) / 100;
	int x = (target->w - w) / 2;
	int y = (target->h - h) / 2;
	SDL_Rect card = { x, y, w, h };
	SDL_FillRect(target, &card, SDL_MapRGBA(target->format, 24, 28, 34, 255));
	SDL_Rect hdr = { x + 3, y + 3, w - 6, SCALE1(22) };
	SDL_FillRect(target, &hdr, mapRGB24(target, accent_rgb));

	char heading[300];
	snprintf(heading, sizeof(heading), "%s  ·  Save Slot %d", title ? title : rom_file, slot_idx + 1);
	SDL_Surface* hlbl = TTF_RenderUTF8_Blended(font.medium, heading, COLOR_WHITE);
	if (hlbl) {
		SDL_BlitSurface(hlbl, NULL, target, &(SDL_Rect){ hdr.x + SCALE1(8), hdr.y + (hdr.h - hlbl->h) / 2 });
		SDL_FreeSurface(hlbl);
	}

	// True 3:2 gameplay screenshot preview on the left
	int shot_w = (w * 56) / 100;
	int shot_h = (shot_w * 2) / 3;
	SDL_Rect shot_rect = { x + SCALE1(10), hdr.y + hdr.h + SCALE1(10), shot_w, shot_h };
	SDL_FillRect(target, &shot_rect, SDL_MapRGBA(target->format, 12, 14, 18, 255));

	char bmp_path[512];
	snprintf(bmp_path, sizeof(bmp_path), "%s/.minui/%s/%s.%d.bmp", SHARED_USERDATA_PATH, emu_name, rom_file, slot_idx);
	if (exists(bmp_path)) {
		SDL_Surface* bmp = IMG_Load(bmp_path);
		if (bmp) {
			SDL_BlitScaled(bmp, NULL, target, &shot_rect);
			SDL_FreeSurface(bmp);
		}
	} else {
		GFX_blitMessage(font.medium, "Empty Slot", target, &shot_rect);
	}

	// Right column: 8-slot indicator strip
	int rx = shot_rect.x + shot_rect.w + SCALE1(10);
	int rw = (x + w - SCALE1(10)) - rx;
	for (int i = 0; i < 8; i++) {
		int ry = shot_rect.y + i * SCALE1(18);
		SDL_Rect row = { rx, ry, rw, SCALE1(15) };
		SDL_FillRect(target, &row, (i == slot_idx) ? mapRGB24(target, accent_rgb) : SDL_MapRGBA(target->format, 38, 44, 54, 255));
		char slbl[32];
		snprintf(slbl, sizeof(slbl), "Slot %d", i + 1);
		SDL_Surface* st = TTF_RenderUTF8_Blended(font.tiny, slbl, COLOR_WHITE);
		if (st) {
			SDL_BlitSurface(st, NULL, target, &(SDL_Rect){ row.x + SCALE1(6), row.y + (row.h - st->h) / 2 });
			SDL_FreeSurface(st);
		}
	}
}
