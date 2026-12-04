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

// Hammer Metal CNC anodized chrome & status badge (List View)
void BrickedUI_drawHammerChrome(SDL_Surface* target, uint32_t accent_rgb,
                                int has_thumb, const char* status_label,
                                SDL_mutex* font_mutex);

// Sculpted physical GBA cartridge frame with grip ribs, recess & bottom arrow
void BrickedUI_drawCartridgeFrame(SDL_Surface* target, SDL_Surface* art,
                                  SDL_Rect dst, uint32_t shell_rgb);

// Full Hammer Metal horizontal Box Art / Cartridge Shelf Carousel
void BrickedUI_drawShelfView(SDL_Surface* target,
                             const char* folder_title,
                             const BrickedShelfItem* items,
                             int total,
                             int selected,
                             int cart_mode,
                             int has_paused_dock,
                             uint32_t accent_rgb,
                             SDL_mutex* font_mutex);

// Dedicated 3:2 Save-State Screenshot Sheet (slots 0..7)
void BrickedUI_drawSaveStateSheet(SDL_Surface* target, const char* emu_name,
                                  const char* rom_file, const char* title,
                                  int slot_idx, uint32_t accent_rgb,
                                  SDL_mutex* font_mutex);

#endif
