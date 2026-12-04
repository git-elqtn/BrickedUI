#ifndef __BRICKEDUI_THEME_H__
#define __BRICKEDUI_THEME_H__

#include <stdint.h>
#include "sdl.h"

// BrickedUI v6.5 Hammer Metal 240x160 Pixel-Art Frontend (4x Integer -> 960x640 + 1024x768 GBA Bezel)
typedef enum {
	BRICKED_VIEW_LIST = 0,
	BRICKED_VIEW_SHELF = 1,
} BrickedViewMode;

typedef enum {
	BRICKED_STATUS_NONE = 0,
	BRICKED_STATUS_PLAYING,
	BRICKED_STATUS_BEATEN,
	BRICKED_STATUS_BACKLOG,
	BRICKED_STATUS_COUNT
} BrickedStatusTag;

typedef struct {
	const char* title;
	const char* path;
	const char* art_path;
	int is_dir;
} BrickedShelfItem;

void BrickedUI_init(void);
void BrickedUI_quit(void);

// Persistent per-game status tags (Playing / Beaten / Backlog)
BrickedStatusTag BrickedUI_getStatusTag(const char* rom_path);
BrickedStatusTag BrickedUI_cycleStatusTag(const char* rom_path);
const char* BrickedUI_statusTagLabel(BrickedStatusTag tag);

// TrimUI Brick Hammer hardware RGB LED sync (safe no-op on desktop)
void BrickedUI_syncLED(uint32_t accent_rgb, int has_paused_game, int battery_pct);

// Renders the exact 240x160 Hammer Metal Shelf or List UI + optional 3:2 Save States sheet,
// then presents at exact 4x (960x640) inside the 1024x768 brushed-silver GAME BOY ADVANCE bezel.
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
                          int battery_pct);

#endif
