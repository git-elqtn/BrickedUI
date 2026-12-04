#ifndef __BRICKEDUI_THEME_H__
#define __BRICKEDUI_THEME_H__

#include <stdint.h>
#include <SDL2/SDL.h>

// BrickedUI Hammer Metal Frontend Module (TrimUI Brick / Brick Hammer 1024x768)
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

void BrickedUI_init(void);
void BrickedUI_quit(void);

// Persistent per-game status tags (Playing / Beaten / Backlog)
BrickedStatusTag BrickedUI_getStatusTag(const char* rom_path);
BrickedStatusTag BrickedUI_cycleStatusTag(const char* rom_path);
const char* BrickedUI_statusTagLabel(BrickedStatusTag tag);

// TrimUI Brick Hammer hardware RGB LED sync (safe no-op on desktop)
void BrickedUI_syncLED(uint32_t accent_rgb, int has_paused_game, int battery_pct);

// Hammer Metal CNC anodized background, chamfered chrome bars & status badge
void BrickedUI_drawHammerChrome(SDL_Surface* target, uint32_t accent_rgb,
                                int has_thumb, const char* status_label);

// Sculpted physical GBA cartridge frame with grip ribs, recess & bottom arrow
void BrickedUI_drawCartridgeFrame(SDL_Surface* target, SDL_Surface* art,
                                  SDL_Rect dst, uint32_t shell_rgb);

// Dedicated 3:2 Save-State Screenshot Sheet (slots 0..7)
void BrickedUI_drawSaveStateSheet(SDL_Surface* target, const char* emu_name,
                                  const char* rom_file, const char* title,
                                  int slot_idx, uint32_t accent_rgb);

#endif
