#include "brickedui_theme.h"
#include "defines.h"
#include "api.h"
#include "utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <SDL2/SDL_image.h>

#define BRICKED_STATUS_FILE SHARED_USERDATA_PATH "/.minui/bricked_status.txt"
#define BRICKED_MAX_STATUS  256
#define BRICKED_ART_CACHE   8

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

static void clearArtCache(void) {
	for (int i = 0; i < BRICKED_ART_CACHE; i++) {
		if (art_cache[i].surf) {
			SDL_FreeSurface(art_cache[i].surf);
			art_cache[i].surf = NULL;
		}
		art_cache[i].path[0] = '\0';
		art_cache[i].used_tick = 0;
	}
}

static SDL_Surface* getCachedArt(const char* art_path, SDL_PixelFormat* fmt) {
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
	if (art_cache[victim].surf) {
		SDL_FreeSurface(art_cache[victim].surf);
		art_cache[victim].surf = NULL;
	}
	SDL_Surface* raw = IMG_Load(art_path);
	if (!raw) return NULL;
	SDL_Surface* conv = fmt ? SDL_ConvertSurfaceFormat(raw, fmt->format, 0) : NULL;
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
	loadStatusDB();
}

void BrickedUI_quit(void) {
	saveStatusDB();
	clearArtCache();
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

static SDL_Surface* renderTextLocked(TTF_Font* fnt, const char* txt, SDL_Color col, SDL_mutex* font_mutex) {
	if (!fnt || !txt || !txt[0]) return NULL;
	if (font_mutex) SDL_LockMutex(font_mutex);
	SDL_Surface* s = TTF_RenderUTF8_Blended(fnt, txt, col);
	if (font_mutex) SDL_UnlockMutex(font_mutex);
	return s;
}

static uint32_t pickCartShellColor(const char* title) {
	if (!title) return 0x4A4F58;
	if (strstr(title, "Emerald") || strstr(title, "emerald") || strstr(title, "LeafGreen")) return 0x1E8C50;
	if (strstr(title, "Ruby") || strstr(title, "FireRed") || strstr(title, "Mother 3")) return 0x9E242C;
	if (strstr(title, "Sapphire") || strstr(title, "sapphire")) return 0x2654A8;
	return 0x4A4F58;
}

void BrickedUI_drawHammerChrome(SDL_Surface* target, uint32_t accent_rgb,
                                int has_thumb, const char* status_label,
                                SDL_mutex* font_mutex) {
	if (!target) return;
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
		SDL_Surface* lbl = renderTextLocked(font.tiny, status_label, COLOR_WHITE, font_mutex);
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
	SDL_FillRect(target, &dst, SDL_MapRGBA(target->format, 20, 24, 30, 255));
	SDL_Rect inner = { dst.x + 3, dst.y + 3, dst.w - 6, dst.h - 6 };
	SDL_FillRect(target, &inner, mapRGB24(target, shell_rgb));
	// Top grip lip + highlight + recessed GBA oval
	SDL_Rect lip = { dst.x + 6, dst.y + 6, dst.w - 12, dst.h / 10 };
	SDL_FillRect(target, &lip, SDL_MapRGBA(target->format, 126, 134, 148, 255));
	SDL_Rect recess = { dst.x + dst.w / 5, dst.y + dst.h / 6, (dst.w * 3) / 5, dst.h / 13 };
	SDL_FillRect(target, &recess, SDL_MapRGBA(target->format, 24, 28, 34, 255));
	// Sticker label area
	SDL_Rect sticker = { dst.x + dst.w / 10, dst.y + (dst.h * 27) / 100, (dst.w * 8) / 10, (dst.h * 58) / 100 };
	SDL_FillRect(target, &sticker, SDL_MapRGBA(target->format, 16, 18, 22, 255));
	if (art) {
		SDL_Rect art_dst = { sticker.x + 3, sticker.y + 3, sticker.w - 6, sticker.h - 6 };
		SDL_BlitScaled(art, NULL, target, &art_dst);
	} else {
		SDL_Rect art_dst = { sticker.x + 3, sticker.y + 3, sticker.w - 6, sticker.h - 6 };
		SDL_FillRect(target, &art_dst, SDL_MapRGBA(target->format, 44, 50, 60, 255));
	}
	// Bottom directional triangle notch
	int cx = dst.x + dst.w / 2;
	int ay = dst.y + dst.h - dst.h / 11;
	SDL_Rect t1 = { cx - 12, ay, 24, 3 };
	SDL_Rect t2 = { cx - 7, ay + 3, 14, 3 };
	SDL_Rect t3 = { cx - 3, ay + 6, 6, 3 };
	Uint32 notch = SDL_MapRGBA(target->format, 24, 28, 34, 255);
	SDL_FillRect(target, &t1, notch);
	SDL_FillRect(target, &t2, notch);
	SDL_FillRect(target, &t3, notch);
}

static void drawBoxCard(SDL_Surface* target, const BrickedShelfItem* item,
                        int cx, int cy, int size, int is_hero,
                        int cart_mode, uint32_t accent_rgb, SDL_mutex* font_mutex) {
	if (!target || !item) return;
	SDL_Surface* art = getCachedArt(item->art_path, target->format);
	int w = cart_mode && !item->is_dir ? (int)(size * 1.12f) : size;
	int h = cart_mode && !item->is_dir ? (int)(size * 0.94f) : size;
	int x = cx - w / 2;
	int y = cy - h / 2;

	// Drop shadow
	int sh = is_hero ? 10 : 6;
	SDL_Rect shadow = { x + sh, y + sh + 2, w, h };
	SDL_FillRect(target, &shadow, SDL_MapRGBA(target->format, 10, 12, 16, 255));

	if (cart_mode && !item->is_dir) {
		BrickedUI_drawCartridgeFrame(target, art, (SDL_Rect){ x, y, w, h }, pickCartShellColor(item->title));
	} else {
		// Sculpted frame
		SDL_Rect outer = { x, y, w, h };
		SDL_FillRect(target, &outer, is_hero ? mapRGB24(target, accent_rgb) : SDL_MapRGBA(target->format, 76, 84, 96, 255));
		SDL_Rect bevel = { x + 3, y + 3, w - 6, h - 6 };
		SDL_FillRect(target, &bevel, SDL_MapRGBA(target->format, 224, 230, 238, 255));
		SDL_Rect inner = { x + 6, y + 6, w - 12, h - 12 };
		if (art) {
			SDL_BlitScaled(art, NULL, target, &inner);
		} else {
			SDL_FillRect(target, &inner, item->is_dir
				? SDL_MapRGBA(target->format, 42, 54, 68, 255)
				: SDL_MapRGBA(target->format, 34, 42, 52, 255));
			char badge[4] = {0};
			if (item->title && item->title[0]) {
				badge[0] = item->title[0];
				if (item->title[1]) badge[1] = item->title[1];
			}
			SDL_Surface* ini = renderTextLocked(font.large, badge, COLOR_WHITE, font_mutex);
			if (ini) {
				SDL_BlitSurface(ini, NULL, target, &(SDL_Rect){
					inner.x + (inner.w - ini->w) / 2,
					inner.y + (inner.h - ini->h) / 2
				});
				SDL_FreeSurface(ini);
			}
		}
	}

	// Emerald corner brackets around active hero card
	if (is_hero) {
		int pad = 12, len = 24, thk = 4;
		Uint32 bc = mapRGB24(target, accent_rgb);
		int x1 = x - pad, y1 = y - pad, x2 = x + w + pad, y2 = y + h + pad;
		SDL_FillRect(target, &(SDL_Rect){ x1, y1, len, thk }, bc);
		SDL_FillRect(target, &(SDL_Rect){ x1, y1, thk, len }, bc);
		SDL_FillRect(target, &(SDL_Rect){ x2 - len, y1, len, thk }, bc);
		SDL_FillRect(target, &(SDL_Rect){ x2 - thk, y1, thk, len }, bc);
		SDL_FillRect(target, &(SDL_Rect){ x1, y2 - thk, len, thk }, bc);
		SDL_FillRect(target, &(SDL_Rect){ x1, y2 - len, thk, len }, bc);
		SDL_FillRect(target, &(SDL_Rect){ x2 - len, y2 - thk, len, thk }, bc);
		SDL_FillRect(target, &(SDL_Rect){ x2 - thk, y2 - len, thk, len }, bc);
	}
}

void BrickedUI_drawShelfView(SDL_Surface* target,
                             const char* folder_title,
                             const BrickedShelfItem* items,
                             int total,
                             int selected,
                             int cart_mode,
                             int has_paused_dock,
                             uint32_t accent_rgb,
                             SDL_mutex* font_mutex) {
	if (!target) return;
	int W = target->w, H = target->h;

	// Matte Hammer Metal gunmetal backdrop + anodized header + mid-stage ribbon + floor deck
	SDL_FillRect(target, NULL, SDL_MapRGBA(target->format, 28, 32, 38, 255));
	int top_bar_h = SCALE1(PADDING + PILL_SIZE + 4);
	SDL_FillRect(target, &(SDL_Rect){ 0, 0, W, top_bar_h }, SDL_MapRGBA(target->format, 20, 24, 30, 255));
	SDL_FillRect(target, &(SDL_Rect){ 0, 0, W, 3 }, mapRGB24(target, accent_rgb));
	SDL_FillRect(target, &(SDL_Rect){ 0, top_bar_h - 2, W, 2 }, SDL_MapRGBA(target->format, 52, 60, 70, 255));

	// Stage ribbon behind box art
	int rib_y = (int)(H * 0.24f), rib_h = (int)(H * 0.36f);
	SDL_FillRect(target, &(SDL_Rect){ 0, rib_y, W, rib_h }, SDL_MapRGBA(target->format, 36, 42, 50, 255));

	// Bottom info floor + emerald accent rule
	int floor_y = (int)(H * 0.70f);
	SDL_FillRect(target, &(SDL_Rect){ 0, floor_y, W, H - floor_y }, SDL_MapRGBA(target->format, 22, 26, 32, 255));
	SDL_FillRect(target, &(SDL_Rect){ 0, floor_y, W, 3 }, mapRGB24(target, accent_rgb));

	// Top-left folder title + item counter
	char hdr[160];
	snprintf(hdr, sizeof(hdr), "%s  (%d/%d)", (folder_title && folder_title[0]) ? folder_title : "BrickedUI",
	         total > 0 ? (selected + 1) : 0, total);
	SDL_Surface* hlbl = renderTextLocked(font.medium, hdr, COLOR_WHITE, font_mutex);
	if (hlbl) {
		SDL_BlitSurface(hlbl, NULL, target, &(SDL_Rect){ SCALE1(PADDING + 4), (top_bar_h - hlbl->h) / 2 });
		SDL_FreeSurface(hlbl);
	}

	if (total <= 0 || !items) {
		SDL_Surface* empty = renderTextLocked(font.large, "Empty folder", COLOR_WHITE, font_mutex);
		if (empty) {
			SDL_BlitSurface(empty, NULL, target, &(SDL_Rect){ (W - empty->w) / 2, (H - empty->h) / 2 });
			SDL_FreeSurface(empty);
		}
		return;
	}

	// 3-card horizontal carousel (side cards + center hero)
	int hero_sz = (int)(H * 0.42f);
	int side_sz = (int)(H * 0.26f);
	int cy = (int)(H * 0.42f);
	int side_dx = (int)(W * 0.34f);

	if (total > 1) {
		int prev_i = (selected - 1 + total) % total;
		drawBoxCard(target, &items[prev_i], W / 2 - side_dx, cy + 12, side_sz, 0, cart_mode, accent_rgb, font_mutex);
	}
	if (total > 2) {
		int next_i = (selected + 1) % total;
		drawBoxCard(target, &items[next_i], W / 2 + side_dx, cy + 12, side_sz, 0, cart_mode, accent_rgb, font_mutex);
	}
	const BrickedShelfItem* cur = &items[selected];
	drawBoxCard(target, cur, W / 2, cy, hero_sz, 1, cart_mode, accent_rgb, font_mutex);

	// Bottom info deck: game title, view mode / status tag, pagination dots
	int deck_left = has_paused_dock ? SCALE1(PADDING + 8) : 0;
	int deck_w = has_paused_dock ? (W - SCALE1(110)) : W;

	char title_buf[128];
	strncpy(title_buf, cur->title ? cur->title : "", sizeof(title_buf) - 1);
	title_buf[sizeof(title_buf) - 1] = '\0';
	SDL_Surface* tlbl = renderTextLocked(font.large, title_buf, COLOR_WHITE, font_mutex);
	if (tlbl) {
		int tx = has_paused_dock ? deck_left : (W - tlbl->w) / 2;
		if (tx < SCALE1(PADDING)) tx = SCALE1(PADDING);
		SDL_Rect src = { 0, 0, MIN(tlbl->w, deck_w - SCALE1(PADDING * 2)), tlbl->h };
		SDL_BlitSurface(tlbl, &src, target, &(SDL_Rect){ tx, floor_y + SCALE1(8) });
		SDL_FreeSurface(tlbl);
	}

	const char* tag_lbl = BrickedUI_statusTagLabel(BrickedUI_getStatusTag(cur->path));
	char meta[128];
	if (cur->is_dir) {
		snprintf(meta, sizeof(meta), "Folder  ·  A: Open  ·  SEL: List View");
	} else if (tag_lbl) {
		snprintf(meta, sizeof(meta), "%s  ·  %s  ·  X: %s  ·  Y: Save Slots",
		         tag_lbl, cart_mode ? "Cartridge" : "Box Art", cart_mode ? "Box" : "Cart");
	} else {
		snprintf(meta, sizeof(meta), "%s  ·  X: %s  ·  Y: Save Slots  ·  SEL: List",
		         cart_mode ? "Cartridge" : "Box Art", cart_mode ? "Box" : "Cart");
	}
	SDL_Color muted = { 172, 182, 196, 255 };
	SDL_Surface* mlbl = renderTextLocked(font.tiny, meta, muted, font_mutex);
	if (mlbl) {
		int mx = has_paused_dock ? deck_left : (W - mlbl->w) / 2;
		if (mx < SCALE1(PADDING)) mx = SCALE1(PADDING);
		SDL_BlitSurface(mlbl, NULL, target, &(SDL_Rect){ mx, floor_y + SCALE1(30) });
		SDL_FreeSurface(mlbl);
	}

	// Pagination dots (capped to 15 visible dots)
	int dot_count = total > 15 ? 15 : total;
	int dot_active = total > 15 ? (selected * 15) / total : selected;
	int dot_span = dot_count * 16 - 6;
	int dx0 = has_paused_dock ? deck_left : (W - dot_span) / 2;
	int dy = floor_y + SCALE1(46);
	for (int i = 0; i < dot_count; i++) {
		int active = (i == dot_active);
		SDL_Rect d = { dx0 + i * 16, dy, active ? 12 : 6, 4 };
		SDL_FillRect(target, &d, active ? mapRGB24(target, accent_rgb) : SDL_MapRGBA(target->format, 76, 84, 96, 255));
	}
}

void BrickedUI_drawSaveStateSheet(SDL_Surface* target, const char* emu_name,
                                  const char* rom_file, const char* title,
                                  int slot_idx, uint32_t accent_rgb,
                                  SDL_mutex* font_mutex) {
	if (!target || !emu_name || !rom_file) return;
	// Matte dark backdrop
	SDL_FillRect(target, NULL, SDL_MapRGBA(target->format, 14, 17, 22, 255));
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
	SDL_Surface* hlbl = renderTextLocked(font.medium, heading, COLOR_WHITE, font_mutex);
	if (hlbl) {
		SDL_Rect src = { 0, 0, MIN(hlbl->w, hdr.w - SCALE1(16)), hlbl->h };
		SDL_BlitSurface(hlbl, &src, target, &(SDL_Rect){ hdr.x + SCALE1(8), hdr.y + (hdr.h - hlbl->h) / 2 });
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
		SDL_Surface* emp = renderTextLocked(font.medium, "Empty Slot", COLOR_WHITE, font_mutex);
		if (emp) {
			SDL_BlitSurface(emp, NULL, target, &(SDL_Rect){
				shot_rect.x + (shot_rect.w - emp->w) / 2,
				shot_rect.y + (shot_rect.h - emp->h) / 2
			});
			SDL_FreeSurface(emp);
		}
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
		SDL_Surface* st = renderTextLocked(font.tiny, slbl, COLOR_WHITE, font_mutex);
		if (st) {
			SDL_BlitSurface(st, NULL, target, &(SDL_Rect){ row.x + SCALE1(6), row.y + (row.h - st->h) / 2 });
			SDL_FreeSurface(st);
		}
	}
}
