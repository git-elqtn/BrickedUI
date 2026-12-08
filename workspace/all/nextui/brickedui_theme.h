#ifndef __BRICKEDUI_THEME_H__
#define __BRICKEDUI_THEME_H__

#include <stdint.h>
#include "sdl.h"

// BrickedUI v8.0 Hammer Metal 240x160 Pixel-Art Frontend
// Full replacement of stock NextUI menus & HUDs:
// - Locked 60fps spring animations (List + Shelf + Card Switcher)
// - 4x integer AGB-001 reflective LCD pixel-grid blit + GBA Bezel
// - Native 240x160 Hammer Metal Volume/Brightness HUD + A-Z Jump Badge + Micro-Haptics
// - Native 240x160 Settings Hub (Display + Per-Zone Dynamic LEDs | System | Wi-Fi + Keyboard | BT | Tools + Search/Random/OTA)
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
	int tab;       // 0=Display, 1=System, 2=Wi-Fi, 3=BT, 4=Tools
	int idx;       // cursor row in active tab
	int sub_mode;  // 0=main hub, 1=wifi scan list, 2=pixel keyboard, 3=bt scan/paired list
	float slide;   // 0..1 smooth slide-in
	float tab_anim; // smooth tab indicator x interpolation
	float sel_anim; // smooth row cursor interpolation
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
	// Tools list (Tab 4: Search, Surprise Me, Scan & Scrape, OTA Update, + /Tools/<PLATFORM>/*.pak)
	char tool_names[BRICKED_SCAN_MAX][48];
	char tool_paths[BRICKED_SCAN_MAX][256];
	int  tool_count;
	// Inline Wi-Fi / BT scanner list
	char scan_names[BRICKED_SCAN_MAX][64];
	char scan_meta[BRICKED_SCAN_MAX][32];
	int  scan_flags[BRICKED_SCAN_MAX]; // wifi: security enum; bt: 1=paired, 0=new
	int  scan_count;
	int  scan_sel;
	char status_msg[48];
	// Inline 240x160 On-Screen Pixel Keyboard (Wi-Fi pass, RA login, Library Search)
	int  kb_mode; // 0=wifi pass, 1=ra username, 2=ra password, 3=library search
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
// launch hand-off card (see brickedui_theme.c)
void BrickedUI_drawHandoffCard(SDL_Surface* target);
int  BrickedUI_hasHandoffCard(void);
int  BrickedUI_stepHandoffFade(int frame, int frames);
void BrickedUI_dropHandoffCard(void);
void BrickedUI_playExitAnim(SDL_Surface* target, SDL_Surface* game_frame);
void BrickedUI_audioQuitAfterDrain(int max_ms);
void BrickedUI_invalidateBezel(void);

// Hammer Metal 240x160 Volume / Brightness HUD, Hotkey Micro-Toast, A-Z Jump Badge & Micro-Haptics
void BrickedUI_setHud(int show_setting, int brightness, int volume);
void BrickedUI_showToast(const char* msg, uint32_t accent_hex);
void BrickedUI_showAlphaBadge(char letter);
void BrickedUI_haptic(int strength, int duration_ms);
void BrickedUI_clearSlotCache(void);

// Pre-baked synthesized UI SFX (zero per-press math/allocs)
void BrickedUI_playSFX(BrickedSfxId sfx);
int  BrickedUI_getSfxEnabled(void);
void BrickedUI_setSfxEnabled(int enabled);

// Persistent 4-theme switcher (Hammer Metal / GBA Indigo / Spice Orange / Famicom)
BrickedThemeId BrickedUI_getTheme(void);
void BrickedUI_cycleTheme(void);
const char* BrickedUI_getThemeName(BrickedThemeId id);

// Global Persistent Display Settings (shared across Home Settings, In-Game Menu & Hotkeys)
int  BrickedUI_getDisplayPreset(void);
void BrickedUI_setDisplayPreset(int preset);
const char* BrickedUI_getDisplayPresetName(int preset);
int  BrickedUI_getDisplayScale(void); // 0=Full Width (Aspect 1024x682), 1=Native 4x (960x640), 2=Fullscreen
void BrickedUI_setDisplayScale(int scale);
const char* BrickedUI_getDisplayScaleName(int scale);
int  BrickedUI_getBezelStyle(void);   // 0=Hammer, 1=Gunmetal, 2=Indigo, 3=Spice, 4=Famicom, 5=None
void BrickedUI_setBezelStyle(int style);
const char* BrickedUI_getBezelStyleName(int style);
const char* BrickedUI_getBezelFilename(int style, int is_native);

// Persistent TrimUI Brick Ambient RGB Lights (Global + Per-Zone: 0=Bar, 1=Triggers, 2=FN Keys)
// Modes: 0=Off, 1=Theme, 2=Breath, 3=Rainbow, 4=Warm, 5=Game (Dynamic per-game color)
typedef enum {
	BRICKED_LED_ZONE_BAR = 0,
	BRICKED_LED_ZONE_LR  = 1,
	BRICKED_LED_ZONE_FN  = 2,
	BRICKED_LED_ZONE_COUNT = 3
} BrickedLedZone;

int  BrickedUI_getLedMode(void);
void BrickedUI_setLedMode(int mode);
const char* BrickedUI_getLedModeName(int mode);
int  BrickedUI_getLedBrightness(void);
void BrickedUI_setLedBrightness(int pct);
int  BrickedUI_getZoneLedMode(int zone);
void BrickedUI_setZoneLedMode(int zone, int mode);
int  BrickedUI_getZoneLedBrightness(int zone);
void BrickedUI_setZoneLedBrightness(int zone, int pct);
int  BrickedUI_getLedCuesEnabled(void);
void BrickedUI_setLedCuesEnabled(int enabled);
void BrickedUI_flashLedCue(uint32_t rgb, int duration_ms);

// Persistent Favorites (bricked_favorites.txt)
int  BrickedUI_isFavorite(const char* rom_path);
int  BrickedUI_toggleFavorite(const char* rom_path);
int  BrickedUI_getFavoriteCount(void);
const char* BrickedUI_getFavoritePath(int idx);

// Persistent per-game status tags (Playing / Beaten / Backlog)
BrickedStatusTag BrickedUI_getStatusTag(const char* rom_path);
void BrickedUI_setStatusTag(const char* rom_path, BrickedStatusTag tag);
BrickedStatusTag BrickedUI_cycleStatusTag(const char* rom_path);
const char* BrickedUI_statusTagLabel(BrickedStatusTag tag);
int  BrickedUI_getStatusCount(BrickedStatusTag tag);
const char* BrickedUI_getStatusPathByTag(BrickedStatusTag tag, int idx);

// Persistent per-game Playtime tracker (bricked_playtime.txt) & Library Stats
uint32_t BrickedUI_getPlaytime(const char* rom_path);
void     BrickedUI_addPlaytime(const char* rom_path, uint32_t secs);
void     BrickedUI_formatPlaytime(uint32_t secs, char* buf, size_t sz);
void     BrickedUI_getLibraryStats(uint32_t* total_secs, char* top_title, size_t top_sz, uint32_t* top_secs);

// Persistent per-game GBA Core Override (0=Default, 1=mGBA, 2=gpSP)
int         BrickedUI_getCoreOverride(const char* rom_path);
int         BrickedUI_cycleCoreOverride(const char* rom_path);
const char* BrickedUI_coreOverrideLabel(int ov);

// TrimUI Brick Hammer hardware RGB LED sync (throttled on change, supports Dynamic Per-Game color)
uint32_t BrickedUI_getGameAccentColor(const char* title);
void BrickedUI_syncLED(uint32_t accent_rgb, int has_paused_game, int battery_pct);
void BrickedUI_forceSyncLED(void);
void BrickedUI_clearArtCache(void);

// 60fps animation triggers & state (List + Shelf + In-Game Options spring physics)
void BrickedUI_onNavigate(int dir, int view_mode);
void BrickedUI_onViewSwitch(int selected);
void BrickedUI_onSlotsOpen(void);
void BrickedUI_onOptionsOpen(void);
int  BrickedUI_isOptionsAnimating(void);
int  BrickedUI_isAnimating(void);

// Blocking 60Hz vsync-locked tactile transition sequences (launch / quit / shrink / resume / fade-in)
void BrickedUI_playLaunchAnim(SDL_Surface* target, const BrickedShelfItem* item,
                              int cart_mode, int slot_num);
void BrickedUI_playPowerOffCollapse(SDL_Surface* target, SDL_Surface* game_frame);
void BrickedUI_playShrinkAnim(SDL_Surface* target, SDL_Surface* paused_shot,
                              BrickedViewMode view_mode, int expanding);
void BrickedUI_playFadeInHome(SDL_Surface* target);

// Renders the exact 240x160 Hammer Metal UI (List or Shelf + L/R Header Tabs
// + Save States 2x4 Grid or 5-tab Settings Hub + HUD + Micro-Toast + A-Z Badge) at exact 4x AGB-001 LCD + GBA Bezel.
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

// Renders standalone 2x4 Save States Grid (used by both Home and In-Game Save/Load)
void BrickedUI_renderSaveGrid(SDL_Surface* target,
                              SDL_Surface* bg_frame,
                              const char* emu_name,
                              const char* rom_file,
                              const char* rom_path,
                              const char* title,
                              int slot_idx,
                              int is_save_mode);

// Card-Style Game Switcher (Recent Games + Live-in-RAM indicator)
typedef struct {
	const char* title;
	const char* path;
	const char* shot_path;
	const char* art_path;
	SDL_Surface* live_surf;
	int is_in_ram;
} BrickedSwitcherItem;

void BrickedUI_renderSwitcher(SDL_Surface* target,
                              const BrickedSwitcherItem* items,
                              int count,
                              int selected,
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

// Renders the 2.5s Power Hold modal (Sleep / Restart / Shutdown) in Hammer Metal theme
void BrickedUI_renderPowerModal(SDL_Surface* target, int selected);

// Live Gameplay HUD, Fast-Forward/Rewind Badge & Micro-Toast Overlay (OpenGL notification surface)
// Returns 1 if an overlay is active, 0 if hidden/cleared.
int  BrickedUI_renderLiveOverlayLayer(int layer, int show_setting, int brightness, int volume,
                                      int ff_active, int ff_mult, int rew_active);

// Native Hammer Metal Box-Art Scraper Screen (with B: Cancel & Keep)
void BrickedUI_renderScraper(SDL_Surface* target,
                             const char* status_msg,
                             const char* current_game,
                             int done,
                             int total,
                             int scraped,
                             int failed,
                             SDL_Surface* preview_art,
                             int finished);

// On-screen keyboard character lookup helper (shared between renderer & input)
char BrickedUI_kbChar(int shift, int row, int col);

#endif
