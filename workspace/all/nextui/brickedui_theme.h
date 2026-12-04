#ifndef __BRICKEDUI_THEME_H__
#define __BRICKEDUI_THEME_H__

#include <stdint.h>
#include "sdl.h"

// BrickedUI v7.5 Hammer Metal 240x160 Pixel-Art Frontend
// Full replacement of stock NextUI menus & HUDs:
// - Locked 60fps spring animations (List + Shelf)
// - 4x integer AGB-001 reflective LCD pixel-grid blit + GBA Bezel
// - Native 240x160 Hammer Metal Volume/Brightness HUD
// - Native 240x160 Settings Hub (Display + Brightness/Vol | Scrape | Wi-Fi Scan+Keyboard | BT Scan+Pair)
// - Native 240x160 In-Game Pause Menu AND In-Game Options Submenu renderer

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
	BRICKED_SFX_BOOT,
	BRICKED_SFX_COUNT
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

#define BRICKED_SCAN_MAX 12

typedef struct {
	int open;
	int tab;       // 0=Display, 1=System, 2=Wi-Fi, 3=BT, 4=Scrape
	int idx;       // cursor row in active tab
	int sub_mode;  // 0=main hub, 1=wifi scan list, 2=pixel keyboard, 3=bt scan/paired list
	float slide;   // 0..1 smooth slide-in
	int brightness; // 0..10
	int colortemp;  // 0..40
	int volume;     // 0..20
	// System settings (replaces stock Settings.pak)
	int screen_timeout;  // secs
	int suspend_timeout; // secs
	int clock_24h;
	int ntp_on;
	int haptics;
	int mute_leds;
	int save_format;
	int state_format;
	int audio_sink;
	// Wi-Fi & RetroAchievements
	int wifi_on;
	int wifi_connected;
	char wifi_ssid[64];
	char wifi_ip[32];
	int ra_enabled;
	int ra_hardcore;
	char ra_user[64];
	// Bluetooth
	int bt_on;
	int bt_connected;
	// Inline Wi-Fi / BT scanner list
	char scan_names[BRICKED_SCAN_MAX][64];
	char scan_meta[BRICKED_SCAN_MAX][32];
	int  scan_flags[BRICKED_SCAN_MAX]; // wifi: security enum; bt: 1=paired, 0=new
	int  scan_count;
	int  scan_sel;
	char status_msg[48];
	// Inline 240x160 On-Screen Pixel Keyboard (Wi-Fi password & RA login)
	int  kb_mode; // 0=wifi pass, 1=ra username, 2=ra password
	char kb_target_ssid[64];
	int  kb_target_sec;
	char kb_buf[64];
	int  kb_len;
	int  kb_row;   // 0..3
	int  kb_col;   // 0..9
	int  kb_shift; // 0=lower, 1=UPPER, 2=symbols
} BrickedSettingsState;

void BrickedUI_init(void);
void BrickedUI_quit(void);
void BrickedUI_audioQuit(void);
void BrickedUI_invalidateBezel(void);

// Hammer Metal 240x160 Volume / Brightness HUD (replaces stock NextUI pill)
void BrickedUI_setHud(int show_setting, int brightness, int volume);

// Pre-baked synthesized UI SFX (zero per-press math/allocs)
void BrickedUI_playSFX(BrickedSfxId sfx);
int  BrickedUI_getSfxEnabled(void);
void BrickedUI_setSfxEnabled(int enabled);

// Persistent 4-theme switcher (Hammer Metal / GBA Indigo / Spice Orange / Famicom)
BrickedThemeId BrickedUI_getTheme(void);
void BrickedUI_cycleTheme(void);
const char* BrickedUI_getThemeName(BrickedThemeId id);

// Persistent TrimUI Brick Ambient RGB Lights (0=Off, 1=Theme, 2=Breath, 3=Rainbow, 4=Warm)
int  BrickedUI_getLedMode(void);
void BrickedUI_setLedMode(int mode);
const char* BrickedUI_getLedModeName(int mode);
int  BrickedUI_getLedBrightness(void);
void BrickedUI_setLedBrightness(int pct);

// Persistent Favorites (bricked_favorites.txt)
int  BrickedUI_isFavorite(const char* rom_path);
int  BrickedUI_toggleFavorite(const char* rom_path);
int  BrickedUI_getFavoriteCount(void);
const char* BrickedUI_getFavoritePath(int idx);

// Persistent per-game status tags (Playing / Beaten / Backlog)
BrickedStatusTag BrickedUI_getStatusTag(const char* rom_path);
BrickedStatusTag BrickedUI_cycleStatusTag(const char* rom_path);
const char* BrickedUI_statusTagLabel(BrickedStatusTag tag);

// TrimUI Brick Hammer hardware RGB LED sync (throttled on change)
void BrickedUI_syncLED(uint32_t accent_rgb, int has_paused_game, int battery_pct);

// 60fps animation triggers & state (List + Shelf spring physics)
void BrickedUI_onNavigate(int dir, int view_mode);
void BrickedUI_onViewSwitch(int selected);
void BrickedUI_onSlotsOpen(void);
int  BrickedUI_isAnimating(void);

// Blocking 60Hz tactile transition sequences (launch / shrink / resume)
void BrickedUI_playLaunchAnim(SDL_Surface* target, const BrickedShelfItem* item,
                              int cart_mode, int slot_num);
void BrickedUI_playShrinkAnim(SDL_Surface* target, SDL_Surface* paused_shot,
                              BrickedViewMode view_mode, int expanding);

// Renders the exact 240x160 Hammer Metal UI (List or Shelf + L/R Header Tabs
// + Save States or 4-tab Settings Hub + HUD) at exact 4x AGB-001 LCD + GBA Bezel.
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
                          int battery_pct);

// Renders the 240x160 Hammer Metal In-Game Pause Menu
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

// Renders any minarch Options/Settings submenu in our 240x160 Hammer Metal theme
void BrickedUI_renderOptionsList(SDL_Surface* target,
                                 const char* title,
                                 const char** names,
                                 const char** values,
                                 int count,
                                 int selected,
                                 const char* desc,
                                 int await_input);

// Renders any in-game confirmation/alert prompt in our 240x160 Hammer Metal theme
void BrickedUI_renderMessageBox(SDL_Surface* target,
                                const char* title,
                                const char* message,
                                const char* btn_key,
                                const char* btn_label);

// On-screen keyboard character lookup helper (shared between renderer & input)
char BrickedUI_kbChar(int shift, int row, int col);

#endif
