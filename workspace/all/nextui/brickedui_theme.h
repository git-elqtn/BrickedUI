#ifndef __BRICKEDUI_THEME_H__
#define __BRICKEDUI_THEME_H__

#include <stdint.h>
#include "sdl.h"

// BrickedUI v6.5 Hammer Metal 240x160 Pixel-Art Frontend
// Full 60fps spring animations, 4 shell themes, 11 synthesized SDL2 UI SFX,
// Shelf + Split List views, GBA Cartridge mode, 3:2 Save States drawer,
// 4-tab Settings Hub (Display | Scrape | Wi-Fi | BT), and 4x GBA Bezel.

typedef enum {
	BRICKED_VIEW_LIST = 0,
	BRICKED_VIEW_SHELF = 1,
} BrickedViewMode;

typedef enum {
	BRICKED_THEME_HAMMER = 0,
	BRICKED_THEME_INDIGO,
	BRICKED_THEME_SPICE,
	BRICKED_THEME_FAMICOM,
	BRICKED_THEME_COUNT
} BrickedThemeId;

typedef enum {
	BRICKED_SFX_FLICK_NEXT = 0,
	BRICKED_SFX_FLICK_PREV,
	BRICKED_SFX_FLIP,
	BRICKED_SFX_TAB,
	BRICKED_SFX_LAUNCH,
	BRICKED_SFX_SHRINK,
	BRICKED_SFX_RESUME,
	BRICKED_SFX_PAUSE_OPEN,
	BRICKED_SFX_QUIT,
	BRICKED_SFX_BACK,
	BRICKED_SFX_TOGGLE,
	BRICKED_SFX_BOOT
} BrickedSfxId;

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

typedef struct {
	int open;
	int tab;       // 0=Display, 1=Scrape, 2=Wi-Fi, 3=BT
	int idx;       // cursor row in active tab
	float slide;   // 0..1 smooth slide-in
	int wifi_on;
	int bt_on;
	int bt_connected;
} BrickedSettingsState;

void BrickedUI_init(void);
void BrickedUI_quit(void);
void BrickedUI_audioQuit(void);

// Synthesized UI SFX (SDL2 audio queue, cleanly closed before game launch)
void BrickedUI_playSFX(BrickedSfxId sfx);
int  BrickedUI_getSfxEnabled(void);
void BrickedUI_setSfxEnabled(int enabled);

// Persistent 4-theme switcher (Hammer Metal / GBA Indigo / Spice Orange / Famicom)
BrickedThemeId BrickedUI_getTheme(void);
void BrickedUI_cycleTheme(void);
const char* BrickedUI_getThemeName(BrickedThemeId id);

// Persistent per-game status tags (Playing / Beaten / Backlog)
BrickedStatusTag BrickedUI_getStatusTag(const char* rom_path);
BrickedStatusTag BrickedUI_cycleStatusTag(const char* rom_path);
const char* BrickedUI_statusTagLabel(BrickedStatusTag tag);

// TrimUI Brick Hammer hardware RGB LED sync (safe no-op on desktop)
void BrickedUI_syncLED(uint32_t accent_rgb, int has_paused_game, int battery_pct);

// 60fps animation triggers & state
void BrickedUI_onNavigate(int dir, int view_mode);
void BrickedUI_onViewSwitch(int selected);
void BrickedUI_onSlotsOpen(void);
int  BrickedUI_isAnimating(void);

// Blocking 60Hz tactile transition sequences (launch / shrink / resume)
void BrickedUI_playLaunchAnim(SDL_Surface* target, const BrickedShelfItem* item,
                              int cart_mode, int slot_num);
void BrickedUI_playShrinkAnim(SDL_Surface* target, SDL_Surface* paused_shot,
                              BrickedViewMode view_mode, int expanding);

// Renders the exact 240x160 Hammer Metal UI (Shelf or List + optional Save States
// or 4-tab Settings Hub) at exact 4x (960x640) inside the 1024x768 GBA bezel.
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
                          int battery_pct);

// Renders the 240x160 Hammer Metal In-Game Pause Menu (4x scaled inside GBA bezel)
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
                               float slide_t);

#endif
