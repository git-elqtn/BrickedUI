#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <pthread.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <rcheevos/rc_client.h>
#include <msettings.h>
#include "defines.h"
#include "api.h"
#include "utils.h"
#include "notification.h"
#include "ra_integration.h"
#include "ra_badges.h"
#include "ma_internal.h"
#include "ma_cheats.h"
#include "ma_saves.h"
#include "ma_game.h"
#include "ma_config.h"
#include "ma_video.h"
#include "ma_frontend_opts.h"
#include "ma_menu.h"
#include "brickedui_theme.h"

///////////////////////////////

// TODO: this is a dumb API
SDL_Surface* digits;
#define DIGIT_WIDTH 9
#define DIGIT_HEIGHT 8
#define DIGIT_TRACKING -2
enum {
	DIGIT_SLASH = 10,
	DIGIT_DOT,
	DIGIT_PERCENT,
	DIGIT_X,
	DIGIT_OP, // (
	DIGIT_CP, // )
	DIGIT_COUNT,
};
#define DIGIT_SPACE DIGIT_COUNT
void MSG_init(void) {
	digits = SDL_CreateRGBSurface(SDL_SWSURFACE,SCALE2(DIGIT_WIDTH*DIGIT_COUNT,DIGIT_HEIGHT),FIXED_DEPTH, 0,0,0,0);
	SDL_FillRect(digits, NULL, RGB_BLACK);
	
	SDL_Surface* digit;
	char* chars[] = { "0","1","2","3","4","5","6","7","8","9","/",".","%","x","(",")", NULL };
	char* c;
	int i = 0;
	while ((c = chars[i])) {
		digit = TTF_RenderUTF8_Blended(font.tiny, c, COLOR_WHITE);
		SDL_BlitSurface(digit, NULL, digits, &(SDL_Rect){ (i * SCALE1(DIGIT_WIDTH)) + (SCALE1(DIGIT_WIDTH) - digit->w)/2, (SCALE1(DIGIT_HEIGHT) - digit->h)/2});
		SDL_FreeSurface(digit);
		i += 1;
	}
}
static int MSG_blitChar(int n, int x, int y) {
	if (n!=DIGIT_SPACE) SDL_BlitSurface(digits, &(SDL_Rect){n*SCALE1(DIGIT_WIDTH),0,SCALE2(DIGIT_WIDTH,DIGIT_HEIGHT)}, screen, &(SDL_Rect){x,y});
	return x + SCALE1(DIGIT_WIDTH + DIGIT_TRACKING);
}
static int MSG_blitInt(int num, int x, int y) {
	int i = num;
	int n;
	
	if (i > 999) {
		n = i / 1000;
		i -= n * 1000;
		x = MSG_blitChar(n,x,y);
	}
	if (i > 99) {
		n = i / 100;
		i -= n * 100;
		x = MSG_blitChar(n,x,y);
	}
	else if (num>99) {
		x = MSG_blitChar(0,x,y);
	}
	if (i > 9) {
		n = i / 10;
		i -= n * 10;
		x = MSG_blitChar(n,x,y);
	}
	else if (num>9) {
		x = MSG_blitChar(0,x,y);
	}
	
	n = i;
	x = MSG_blitChar(n,x,y);
	
	return x;
}
static int MSG_blitDouble(double num, int x, int y) {
	int i = num;
	int r = (num-i) * 10;
	int n;
	
	x = MSG_blitInt(i, x,y);

	n = DIGIT_DOT;
	x = MSG_blitChar(n,x,y);
	
	n = r;
	x = MSG_blitChar(n,x,y);
	return x;
}
void MSG_quit(void) {
	SDL_FreeSurface(digits);
}

///////////////////////////////


///////////////////////////////////////

#define MENU_ITEM_COUNT 6
#define MENU_SLOT_COUNT 8

enum {
	ITEM_CONT,
	ITEM_SAVE,
	ITEM_LOAD,
	ITEM_OPTS,
	ITEM_SHRINK,
	ITEM_QUIT,
};

enum {
	STATUS_CONT =  0,
	STATUS_SAVE =  1,
	STATUS_LOAD = 11,
	STATUS_OPTS = 23,
	STATUS_DISC = 24,
	STATUS_QUIT = 30,
	STATUS_RESET= 31,
};

// TODO: I don't love how overloaded this has become
static struct {
	SDL_Surface* bitmap;
	SDL_Surface* overlay;
	char* items[MENU_ITEM_COUNT];
	char* disc_paths[9]; // up to 9 paths, Arc the Lad Collection is 7 discs
	char minui_dir[256];
	char slot_path[256];
	char base_path[256];
	char bmp_path[256];
	char txt_path[256];
	int disc;
	int total_discs;
	int slot;
	int save_exists;
	int preview_exists;
} menu = {
	.bitmap = NULL,
	.disc = -1,
	.total_discs = 0,
	.save_exists = 0,
	.preview_exists = 0,
	
	.items = {
		[ITEM_CONT] = "Resume Game",
		[ITEM_SAVE] = "Save State",
		[ITEM_LOAD] = "Load State",
		[ITEM_OPTS] = "Options",
		[ITEM_SHRINK] = "Pause to Home",
		[ITEM_QUIT] = "Quit Game",
	}
};

void Menu_init(void) {
	menu.overlay = SDL_CreateRGBSurfaceWithFormat(SDL_SWSURFACE,
		DEVICE_WIDTH,DEVICE_HEIGHT,
		screen->format->BitsPerPixel,screen->format->format);
	SDL_SetSurfaceBlendMode(menu.overlay, SDL_BLENDMODE_BLEND);
	Uint32 color = SDL_MapRGBA(menu.overlay->format, 0, 0, 0, 0);
	SDL_FillRect(screen, NULL, color);
	
	char emu_name[256];
	getEmuName(game.path, emu_name);
	sprintf(menu.minui_dir, SHARED_USERDATA_PATH "/.minui/%s", emu_name);
	mkdir(menu.minui_dir, 0755);

#ifndef BRICKED_EMBEDDED_MINARCH
	BrickedUI_init();
#endif
	// always sanitized/outer name, to keep main UI from having to inspect archives
	sprintf(menu.slot_path, "%s/%s.txt", menu.minui_dir, game.name);
	
	if (simple_mode) menu.items[ITEM_OPTS] = "Reset Game";
	
	if (game.m3u_path[0]) {
		char* tmp;
		strcpy(menu.base_path, game.m3u_path);
		tmp = strrchr(menu.base_path, '/') + 1;
		tmp[0] = '\0';
		
		//read m3u file
		FILE* file = fopen(game.m3u_path, "r");
		if (file) {
			char line[256];
			while (fgets(line,256,file)!=NULL) {
				normalizeNewline(line);
				trimTrailingNewlines(line);
				if (strlen(line)==0) continue; // skip empty lines
		
				char disc_path[256];
				strcpy(disc_path, menu.base_path);
				tmp = disc_path + strlen(disc_path);
				strcpy(tmp, line);
				
				// found a valid disc path
				if (exists(disc_path)) {
					menu.disc_paths[menu.total_discs] = strdup(disc_path);
					// matched our current disc
					if (exactMatch(disc_path, game.path)) {
						menu.disc = menu.total_discs;
					}
					menu.total_discs += 1;
				}
			}
			fclose(file);
		}
	}
}
void Menu_quit(void) {
#ifndef BRICKED_EMBEDDED_MINARCH
	BrickedUI_quit();
#endif
	for (int i = 0; i < menu.total_discs; i++) {
		free(menu.disc_paths[i]);
		menu.disc_paths[i] = NULL;
	}
	menu.total_discs = 0;
	menu.disc = -1;
	if (menu.overlay) {
		SDL_FreeSurface(menu.overlay);
		menu.overlay = NULL;
	}
}
void Menu_beforeSleep() {
	SRAM_write();
	RTC_write();
	State_autosave();
	putFile(AUTO_RESUME_PATH, game.path + strlen(SDCARD_PATH));
}
void Menu_afterSleep() {
	unlink(AUTO_RESUME_PATH);
	setOverclock(overclock);
}


// Achievement menu state (stored so on_confirm handler can access achievement data)
static const rc_client_achievement_list_t* ach_menu_list = NULL;
static const rc_client_achievement_t** ach_menu_achievements = NULL; // Flattened array for index lookup
static int ach_menu_count = 0;
static bool ach_filter_locked_only = false;  // Y button toggle: show all or locked only

// Achievement sorting comparison function
static int ach_compare_unlocked_first(const void* a, const void* b) {
	const rc_client_achievement_t* achA = *(const rc_client_achievement_t**)a;
	const rc_client_achievement_t* achB = *(const rc_client_achievement_t**)b;
	// Unlocked achievements come first
	if (achA->unlocked != achB->unlocked) return achB->unlocked - achA->unlocked;
	return 0;
}

static int ach_compare_display_first(const void* a, const void* b) {
	const rc_client_achievement_t* achA = *(const rc_client_achievement_t**)a;
	const rc_client_achievement_t* achB = *(const rc_client_achievement_t**)b;
	// Lower display order first
	return (int)achA->id - (int)achB->id;  // ID is a reasonable proxy for display order
}

static int ach_compare_display_last(const void* a, const void* b) {
	return -ach_compare_display_first(a, b);
}

static int ach_compare_won_by_most(const void* a, const void* b) {
	const rc_client_achievement_t* achA = *(const rc_client_achievement_t**)a;
	const rc_client_achievement_t* achB = *(const rc_client_achievement_t**)b;
	// Higher rarity (more common) first
	if (achA->rarity != achB->rarity) return (achB->rarity - achA->rarity) > 0 ? 1 : -1;
	return 0;
}

static int ach_compare_won_by_least(const void* a, const void* b) {
	return -ach_compare_won_by_most(a, b);
}

static int ach_compare_points_most(const void* a, const void* b) {
	const rc_client_achievement_t* achA = *(const rc_client_achievement_t**)a;
	const rc_client_achievement_t* achB = *(const rc_client_achievement_t**)b;
	return (int)achB->points - (int)achA->points;
}

static int ach_compare_points_least(const void* a, const void* b) {
	return -ach_compare_points_most(a, b);
}

static int ach_compare_title_az(const void* a, const void* b) {
	const rc_client_achievement_t* achA = *(const rc_client_achievement_t**)a;
	const rc_client_achievement_t* achB = *(const rc_client_achievement_t**)b;
	return strcmp(achA->title, achB->title);
}

static int ach_compare_title_za(const void* a, const void* b) {
	return -ach_compare_title_az(a, b);
}

static int ach_compare_type_asc(const void* a, const void* b) {
	const rc_client_achievement_t* achA = *(const rc_client_achievement_t**)a;
	const rc_client_achievement_t* achB = *(const rc_client_achievement_t**)b;
	return (int)achA->type - (int)achB->type;
}

static int ach_compare_type_desc(const void* a, const void* b) {
	return -ach_compare_type_asc(a, b);
}

static void ach_sort_achievements(const rc_client_achievement_t** achievements, int count) {
	int sort_order = CFG_getRAAchievementSortOrder();
	int (*compare)(const void*, const void*) = NULL;
	
	switch (sort_order) {
		case RA_SORT_UNLOCKED_FIRST: compare = ach_compare_unlocked_first; break;
		case RA_SORT_DISPLAY_ORDER_FIRST: compare = ach_compare_display_first; break;
		case RA_SORT_DISPLAY_ORDER_LAST: compare = ach_compare_display_last; break;
		case RA_SORT_WON_BY_MOST: compare = ach_compare_won_by_most; break;
		case RA_SORT_WON_BY_LEAST: compare = ach_compare_won_by_least; break;
		case RA_SORT_POINTS_MOST: compare = ach_compare_points_most; break;
		case RA_SORT_POINTS_LEAST: compare = ach_compare_points_least; break;
		case RA_SORT_TITLE_AZ: compare = ach_compare_title_az; break;
		case RA_SORT_TITLE_ZA: compare = ach_compare_title_za; break;
		case RA_SORT_TYPE_ASC: compare = ach_compare_type_asc; break;
		case RA_SORT_TYPE_DESC: compare = ach_compare_type_desc; break;
		default: compare = ach_compare_unlocked_first; break;
	}
	
	if (compare && count > 1) {
		qsort((void*)achievements, count, sizeof(rc_client_achievement_t*), compare);
	}
}

static int OptionAchievements_showDetail(MenuList* list, int i) {
	(void)list;
	if (!ach_menu_achievements || i < 0 || i >= ach_menu_count) return MENU_CALLBACK_NOP;
	const rc_client_achievement_t* ach = ach_menu_achievements[i];
	if (!ach || !ach->title) return MENU_CALLBACK_NOP;
	int dirty = 1, show_detail = 1;
	while (show_detail) {
		GFX_startFrame();
		PAD_poll();
		if (PAD_justPressed(BTN_B) || PAD_justPressed(BTN_A)) show_detail = 0;
		else if (PAD_justPressed(BTN_X)) { RA_toggleAchievementMute(ach->id); dirty = 1; }
		else if (PAD_justRepeated(BTN_LEFT)) { i = (i - 1 + ach_menu_count) % ach_menu_count; ach = ach_menu_achievements[i]; dirty = 1; }
		else if (PAD_justRepeated(BTN_RIGHT)) { i = (i + 1) % ach_menu_count; ach = ach_menu_achievements[i]; dirty = 1; }
		PWR_update(&dirty, NULL, Menu_beforeSleep, Menu_afterSleep);
		if (dirty) {
			char body[256];
			snprintf(body, sizeof(body), "%s\n\n%u pts * %s%s",
			         ach->description ? ach->description : "",
			         ach->points,
			         ach->unlocked ? "Unlocked" : "Locked",
			         RA_isAchievementMuted(ach->id) ? " (Muted)" : "");
			BrickedUI_renderMessageBox(screen, ach->title, body, "B", "Back");
			GFX_flip(screen);
			dirty = 0;
		} else {
			GFX_delay();
		}
		hdmimon();
	}
	return i;
}

static int OptionAchievements_openMenu(MenuList* list, int i) {
	if (!RA_isGameLoaded()) {
		Menu_message("No achievements found for this game.\n\nThis ROM may need a compatibility patch\nor may not be a supported version.\n\nVisit retroachievements.org to check\nsupported game files.", (char*[]){"B","BACK", NULL});
		return MENU_CALLBACK_NOP;
	}

	uint32_t unlocked, total;
	RA_getAchievementSummary(&unlocked, &total);

	if (total == 0) {
		Menu_message("No achievements available for this game.\n\nThis game may not have achievements yet.\n\nVisit retroachievements.org for details.", (char*[]){"B","BACK", NULL});
		return MENU_CALLBACK_NOP;
	}

	// Clean up any previous achievement list
	if (ach_menu_list) {
		RA_destroyAchievementList(ach_menu_list);
		ach_menu_list = NULL;
	}
	if (ach_menu_achievements) {
		free(ach_menu_achievements);
		ach_menu_achievements = NULL;
	}
	ach_menu_count = 0;

	// Group by progress so rcheevos surfaces a separate ACTIVE_CHALLENGE bucket
	// (achievements whose trigger is currently primed). We pin those to the top.
	ach_menu_list = (const rc_client_achievement_list_t*)RA_createAchievementList(
		RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_PROGRESS);

	if (!ach_menu_list) {
		Menu_message("Failed to load achievements", (char*[]){"B","BACK", NULL});
		return MENU_CALLBACK_NOP;
	}

	// Count total achievements across all buckets and build flattened array
	int total_achievements = 0;
	for (uint32_t b = 0; b < ach_menu_list->num_buckets; b++) {
		total_achievements += ach_menu_list->buckets[b].num_achievements;
	}

	if (total_achievements == 0) {
		RA_destroyAchievementList(ach_menu_list);
		ach_menu_list = NULL;
		// This can happen with unsupported game versions where pseudo-achievements
		// are counted in the summary but not available in the achievement list
		Menu_message("Achievement list not available", (char*[]){"B","BACK", NULL});
		return MENU_CALLBACK_NOP;
	}

	// Create flattened array of all achievement pointers.
	// Two passes so active challenges stay pinned at the top:
	//   1. ACTIVE_CHALLENGE bucket entries, in rcheevos' natural order (no sort)
	//   2. everything else
	// Only the second pass is sorted by the user's chosen order, so the pinned
	// challenges remain at the top regardless of sort.
	const rc_client_achievement_t** all_achievements = calloc(total_achievements, sizeof(rc_client_achievement_t*));
	int idx = 0;

	// Pass 1: pinned active challenges
	for (uint32_t b = 0; b < ach_menu_list->num_buckets && idx < total_achievements; b++) {
		const rc_client_achievement_bucket_t* bucket = &ach_menu_list->buckets[b];
		if (bucket->bucket_type != RC_CLIENT_ACHIEVEMENT_BUCKET_ACTIVE_CHALLENGE) continue;
		for (uint32_t a = 0; a < bucket->num_achievements && idx < total_achievements; a++) {
			all_achievements[idx++] = bucket->achievements[a];
		}
	}
	int challenge_pin_count = idx;

	// Pass 2: all other buckets
	for (uint32_t b = 0; b < ach_menu_list->num_buckets && idx < total_achievements; b++) {
		const rc_client_achievement_bucket_t* bucket = &ach_menu_list->buckets[b];
		if (bucket->bucket_type == RC_CLIENT_ACHIEVEMENT_BUCKET_ACTIVE_CHALLENGE) continue;
		for (uint32_t a = 0; a < bucket->num_achievements && idx < total_achievements; a++) {
			all_achievements[idx++] = bucket->achievements[a];
		}
	}

	// Sort only the non-pinned tail according to settings
	ach_sort_achievements(all_achievements + challenge_pin_count,
	                      total_achievements - challenge_pin_count);

	// Custom menu loop with X (mute) and Y (filter) support
	int dirty = 1;
	int filter_dirty = 1;  // Rebuild filtered list when this is set
	int show_menu = 1;
	int selected = 0;
	int start = 0;
	int max_visible = (screen->h - ((SCALE1(PADDING + PILL_SIZE) * 2) + SCALE1(BUTTON_SIZE))) / SCALE1(BUTTON_SIZE);
	
	// Allocate filtered array once (max size = all achievements)
	const rc_client_achievement_t** filtered = calloc(total_achievements, sizeof(rc_client_achievement_t*));
	int filtered_count = 0;
	
	// Hide "Unknown Emulator" warning (ID 101000001) when hardcore mode is disabled.
	// Show it when enabled so users understand why they only get softcore unlocks.
	// Note: We intentionally show "Unsupported Game Version" so users know to find a supported ROM.
	bool hide_unknown_emulator = !CFG_getRAHardcoreMode();

	while (show_menu) {
		GFX_startFrame();
		PAD_poll();

		// Rebuild filtered list only when filter changes
		if (filter_dirty) {
			filtered_count = 0;
			for (int j = 0; j < total_achievements; j++) {
				// Skip "Unknown Emulator" warning when hardcore mode is disabled
				if (hide_unknown_emulator && all_achievements[j]->id == 101000001) {
					continue;
				}
				if (!ach_filter_locked_only || !all_achievements[j]->unlocked) {
					filtered[filtered_count++] = all_achievements[j];
				}
			}

			if (filtered_count == 0) {
				if (ach_filter_locked_only) {
					// No locked achievements when filter is on - revert filter
					ach_filter_locked_only = false;
					continue;  // Will rebuild with filter off
				}
				// No achievements at all after filtering - exit menu
				free(all_achievements);
				free(filtered);
				RA_destroyAchievementList(ach_menu_list);
				ach_menu_list = NULL;
				ach_menu_achievements = NULL;
				ach_menu_count = 0;
				Menu_message("No achievements found", (char*[]){"B","BACK", NULL});
				return MENU_CALLBACK_NOP;
			}

			// Store for detail view
			ach_menu_achievements = filtered;
			ach_menu_count = filtered_count;

			// Reset scroll position when filter changes
			if (selected >= filtered_count) selected = filtered_count - 1;
			if (selected < 0) selected = 0;
			start = 0;

			filter_dirty = 0;
			dirty = 1;
		}

		int end = MIN(start + max_visible, filtered_count);

		if (PAD_justRepeated(BTN_UP)) {
			selected--;
			if (selected < 0) {
				selected = filtered_count - 1;
				start = MAX(0, filtered_count - max_visible);
			} else if (selected < start) {
				start--;
			}
			dirty = 1;
		} else if (PAD_justRepeated(BTN_DOWN)) {
			selected++;
			if (selected >= filtered_count) {
				selected = 0;
				start = 0;
			} else if (selected >= end) {
				start++;
			}
			dirty = 1;
		} else if (PAD_justRepeated(BTN_LEFT)) {
			// Page up (move up by max_visible items)
			selected -= max_visible;
			if (selected < 0) {
				selected = 0;
				start = 0;
			} else {
				start = selected;
			}
			dirty = 1;
		} else if (PAD_justRepeated(BTN_RIGHT)) {
			// Page down (move down by max_visible items)
			selected += max_visible;
			if (selected >= filtered_count) {
				selected = filtered_count - 1;
				start = MAX(0, filtered_count - max_visible);
			} else {
				start = selected;
			}
			dirty = 1;
		} else if (PAD_justPressed(BTN_B)) {
			show_menu = 0;
		} else if (PAD_justPressed(BTN_A)) {
			// Show detail view (returns updated index after navigation)
			selected = OptionAchievements_showDetail(NULL, selected);
			// Adjust scroll position if needed
			if (selected < start) {
				start = selected;
			} else if (selected >= start + max_visible) {
				start = selected - max_visible + 1;
			}
			dirty = 1;
		} else if (PAD_justPressed(BTN_X)) {
			// Toggle mute for selected achievement
			if (filtered_count > 0) {
				const rc_client_achievement_t* ach = filtered[selected];
				RA_toggleAchievementMute(ach->id);
				dirty = 1;
			}
		} else if (PAD_justPressed(BTN_Y)) {
			// Toggle filter: All <-> Locked Only
			ach_filter_locked_only = !ach_filter_locked_only;
			selected = 0;
			start = 0;
			filter_dirty = 1;
		}

		if (dirty) {
			const char* ach_names[256];
			const char* ach_vals[256];
			char ach_val_buf[256][24];
			int ach_n = (filtered_count < 256) ? filtered_count : 256;
			for (int j = 0; j < ach_n; j++) {
				const rc_client_achievement_t* ach = filtered[j];
				ach_names[j] = ach->title ? ach->title : "Achievement";
				if (RA_isAchievementMuted(ach->id)) {
					snprintf(ach_val_buf[j], sizeof(ach_val_buf[j]), "Muted");
				} else if (ach->unlocked) {
					snprintf(ach_val_buf[j], sizeof(ach_val_buf[j]), "%upts *", ach->points);
				} else {
					snprintf(ach_val_buf[j], sizeof(ach_val_buf[j]), "%upts", ach->points);
				}
				ach_vals[j] = ach_val_buf[j];
			}
			char hdr[64];
			snprintf(hdr, sizeof(hdr), "Achievements (%u/%u)", unlocked, total);
			const char* desc = (selected >= 0 && selected < filtered_count && filtered[selected]->description)
				? filtered[selected]->description
				: (ach_filter_locked_only ? "Filter: Locked Only (Y: All)" : "Y: Locked Only * X: Mute");
			BrickedUI_renderOptionsList(screen, hdr, ach_names, ach_vals, ach_n, selected, desc, 0);
			GFX_flip(screen);
			dirty = 0;
		} else {
			GFX_delay();
		}
	}

	// Cleanup
	free(all_achievements);
	free(filtered);  // This was assigned to ach_menu_achievements
	ach_menu_achievements = NULL;
	ach_menu_count = 0;
	if (ach_menu_list) {
		RA_destroyAchievementList(ach_menu_list);
		ach_menu_list = NULL;
	}

	return MENU_CALLBACK_NOP;
}

static MenuList options_menu = {
	.type = MENU_LIST,
	.items = (MenuItem[]) {
		{"Display", "Presets, screen size, bezel & FF", .on_confirm=OptionDisplay_openMenu},
		{"Ambient Lights", "Per-zone Brick Hammer RGB LEDs", .on_confirm=OptionAmbient_openMenu},
		{"Emulator", .on_confirm=OptionEmulator_openMenu},
		{"Cheats", .on_confirm=OptionCheats_openMenu},
		{"Controls", .on_confirm=OptionControls_openMenu},
		{"Shortcuts", .on_confirm=OptionShortcuts_openMenu},
		{"Achievements", .on_confirm=OptionAchievements_openMenu},
		{"Save Changes", .on_confirm=OptionSaveChanges_openMenu},
		{NULL},
		{NULL},
	}
};

// Track the index of Save Changes menu item (changes based on RA visibility)
static int save_changes_index = 7;

// Update options menu visibility based on RA enable state
static void Options_updateVisibility(void) {
	if (CFG_getRAEnable()) {
		options_menu.items[6].name = "Achievements";
		options_menu.items[6].on_confirm = OptionAchievements_openMenu;
		options_menu.items[7].name = "Save Changes";
		options_menu.items[7].on_confirm = OptionSaveChanges_openMenu;
		save_changes_index = 7;
	} else {
		options_menu.items[6].name = "Save Changes";
		options_menu.items[6].desc = NULL;
		options_menu.items[6].on_confirm = OptionSaveChanges_openMenu;
		options_menu.items[7].name = NULL;
		options_menu.items[7].on_confirm = NULL;
		save_changes_index = 6;
	}
}

void OptionSaveChanges_updateDesc(void) {
	options_menu.items[save_changes_index].desc = getSaveDesc();
}

// Update the Achievements menu item to show count (only when RA enabled)
static char ach_desc_buffer[64] = {0};
void OptionAchievements_updateDesc(void) {
	if (!CFG_getRAEnable()) return;
	
	if (RA_isGameLoaded()) {
		uint32_t unlocked, total;
		RA_getAchievementSummary(&unlocked, &total);
		if (total > 0) {
			snprintf(ach_desc_buffer, sizeof(ach_desc_buffer), "%u / %u unlocked", unlocked, total);
			options_menu.items[6].desc = ach_desc_buffer;
			return;
		}
	}
	options_menu.items[6].desc = NULL;
}

#define OPTION_PADDING 8
bool getAlias(char* path, char* alias) {
	bool is_alias = false;
	// LOG_info("alias path: %s\n", path);
	char* tmp;
	char map_path[256];
	strcpy(map_path, path);
	tmp = strrchr(map_path, '/');
	if (tmp) {
		tmp += 1;
		strcpy(tmp, "map.txt");
		// LOG_info("map_path: %s\n", map_path);
	}
	char* file_name = strrchr(path,'/');
	if (file_name) file_name += 1;
	// LOG_info("file_name: %s\n", file_name);
	
	if (exists(map_path)) {
		FILE* file = fopen(map_path, "r");
		if (file) {
			char line[256];
			while (fgets(line,256,file)!=NULL) {
				normalizeNewline(line);
				trimTrailingNewlines(line);
				if (strlen(line)==0) continue; // skip empty lines
			
				tmp = strchr(line,'\t');
				if (tmp) {
					tmp[0] = '\0';
					char* key = line;
					char* value = tmp+1;
					if (exactMatch(file_name,key)) {
						strcpy(alias, value);
						is_alias = true;
						break;
					}
				}
			}
			fclose(file);
		}
	}
	return is_alias;
}

int Menu_options(MenuList* list) {
	MenuItem* items = list->items;
	int type = list->type;

	int dirty = 1;
	int show_options = 1;
	int show_settings = 0;
	int await_input = 0;
	
	// dependent on option list offset top and bottom, eg. the gray triangles
	int max_visible_options = (screen->h - ((SCALE1(PADDING + PILL_SIZE) * 2) + SCALE1(BUTTON_SIZE))) / SCALE1(BUTTON_SIZE); // 7 for 480, 10 for 720
	
	int count;
	for (count=0; items[count].name; count++);
	int selected = 0;
	int start = 0;
	int end = MIN(count,max_visible_options);
	int visible_rows = end;
	
	OptionSaveChanges_updateDesc();
	OptionAchievements_updateDesc();
	BrickedUI_onOptionsOpen();
	
	int defer_menu = false;
	while (show_options) {
		if (await_input) {
			defer_menu = true;
			list->on_confirm(list, selected);
			
			selected += 1;
			if (selected>=count) {
				selected = 0;
				start = 0;
				end = visible_rows;
			}
			else if (selected>=end) {
				start += 1;
				end += 1;
			}
			dirty = 1;
			await_input = false;
		}
		
		GFX_startFrame();
		PAD_poll();
		if (PAD_justRepeated(BTN_UP)) {
			selected -= 1;
			if (selected<0) {
				selected = count - 1;
				start = MAX(0,count - max_visible_options);
				end = count;
			}
			else if (selected<start) {
				start -= 1;
				end -= 1;
			}
			dirty = 1;
		}
		else if (PAD_justRepeated(BTN_DOWN)) {
			selected += 1;
			if (selected>=count) {
				selected = 0;
				start = 0;
				end = visible_rows;
			}
			else if (selected>=end) {
				start += 1;
				end += 1;
			}
			dirty = 1;
		}
		else {
			MenuItem* item = &items[selected];
			if (item->values && item->values!=button_labels) { // not an input binding
				if (PAD_justRepeated(BTN_LEFT)) {
					if (item->value>0) item->value -= 1;
					else {
						int j;
						for (j=0; item->values[j]; j++);
						item->value = j - 1;
					}
				
					if (item->on_change) item->on_change(list, selected);
					else if (list->on_change) list->on_change(list, selected);
				
					dirty = 1;
				}
				else if (PAD_justRepeated(BTN_RIGHT)) {
					// first check if its not out of bounds already
					int i = 0;
					while (item->values[i]) i++; 
					if (item->value >= i) item->value = 0;
				
					if (item->values[item->value+1]) item->value += 1;
					else item->value = 0;
				
					if (item->on_change) item->on_change(list, selected);
					else if (list->on_change) list->on_change(list, selected);
				
					dirty = 1;
				}
			}
		}
		
		// uint32_t now = SDL_GetTicks();
		if (PAD_justPressed(BTN_B)) { // || PAD_tappedMenu(now)
			show_options = 0;
		}
		else if (PAD_justPressed(BTN_A)) {
			MenuItem* item = &items[selected];
			int result = MENU_CALLBACK_NOP;
			if (item->on_confirm) result = item->on_confirm(list, selected); // item-specific action, eg. Save for all games
			else if (item->submenu) result = Menu_options(item->submenu); // drill down, eg. main options menu
			// TODO: is there a way to defer on_confirm for MENU_INPUT so we can clear the currently set value to indicate it is awaiting input? 
			// eg. set a flag to call on_confirm at the beginning of the next frame?
			else if (list->on_confirm) {
				if (item->values==button_labels) await_input = 1; // button binding
				else result = list->on_confirm(list, selected); // list-specific action, eg. show item detail view or input binding
			}
			if (result==MENU_CALLBACK_EXIT) show_options = 0;
			else {
				if (result==MENU_CALLBACK_NEXT_ITEM) {
					// copied from PAD_justRepeated(BTN_DOWN) above
					selected += 1;
					if (selected>=count) {
						selected = 0;
						start = 0;
						end = visible_rows;
					}
					else if (selected>=end) {
						start += 1;
						end += 1;
					}
				}
				dirty = 1;
			}
		}
		else if (type==MENU_INPUT) {
			if (PAD_justPressed(BTN_X)) {
				MenuItem* item = &items[selected];
				item->value = 0;
				
				if (item->on_change) item->on_change(list, selected);
				else if (list->on_change) list->on_change(list, selected);
				
				// copied from PAD_justRepeated(BTN_DOWN) above
				selected += 1;
				if (selected>=count) {
					selected = 0;
					start = 0;
					end = visible_rows;
				}
				else if (selected>=end) {
					start += 1;
					end += 1;
				}
				dirty = 1;
			}
		}
		
		if (!defer_menu) PWR_update(&dirty, &show_settings, Menu_beforeSleep, Menu_afterSleep);
		
		if (defer_menu && PAD_justReleased(BTN_MENU)) defer_menu = false;

		if (dirty) {
			const char* opt_names[128];
			const char* opt_vals[128];
			int opt_n = (count < 128) ? count : 128;
			for (int i = 0; i < opt_n; i++) {
				MenuItem* item = &items[i];
				opt_names[i] = item->name;
				opt_vals[i] = NULL;
				if (item->values == NULL) {
					if (item->on_confirm || item->submenu) opt_vals[i] = ">";
				} else if (item->value >= 0) {
					int vc = 0;
					while (item->values[vc]) vc++;
					if (item->value < vc) opt_vals[i] = item->values[item->value];
				}
			}
			const char* desc = (selected >= 0 && selected < count && items[selected].desc) ? items[selected].desc : list->desc;
			const char* title = (list == &options_menu) ? "Options" : (type == MENU_INPUT ? "Controls" : "Settings");
			BrickedUI_setHud(show_settings, GetBrightness(), GetVolume());
			BrickedUI_renderOptionsList(screen, title, opt_names, opt_vals, opt_n, selected, desc, await_input);
			GFX_flip(screen);
			dirty = BrickedUI_isOptionsAnimating() ? 1 : 0;
		} else {
			GFX_delay();
		}
		
		hdmimon();
	}
	
	// GFX_clearAll();
	// GFX_flip(screen);
	
	return 0;
}

static void Menu_scale(SDL_Surface* src, SDL_Surface* dst) {
	// LOG_info("Menu_scale src: %ix%i dst: %ix%i\n", src->w,src->h,dst->w,dst->h);
	
	uint16_t* s = src->pixels;
	uint16_t* d = dst->pixels;
	
	int sw = src->w;
	int sh = src->h;
	int sp = src->pitch / FIXED_BPP;
	
	int dw = dst->w;
	int dh = dst->h;
	int dp = dst->pitch / FIXED_BPP;
	
	int rx = 0;
	int ry = 0;
	int rw = dw;
	int rh = dh;
	
	int scaling = screen_scaling;
	if (scaling==SCALE_CROPPED && DEVICE_WIDTH==HDMI_WIDTH) {
		scaling = SCALE_NATIVE;
	}
	if (scaling==SCALE_NATIVE) {
		// LOG_info("native\n");
		
		rx = renderer.dst_x;
		ry = renderer.dst_y;
		rw = renderer.src_w;
		rh = renderer.src_h;
		if (renderer.scale) {
			// LOG_info("scale: %i\n", renderer.scale);
			rw *= renderer.scale;
			rh *= renderer.scale;
		}
		else {
			// LOG_info("forced crop\n"); // eg. fc on nano, vb on smart
			rw -= renderer.src_x * 2;
			rh -= renderer.src_y * 2;
			sw = rw;
			sh = rh;
		}
		
		if (dw==DEVICE_WIDTH/2) {
			// LOG_info("halve\n");
			rx /= 2;
			ry /= 2;
			rw /= 2;
			rh /= 2;
		}
	}
	else if (scaling==SCALE_CROPPED) {
		// LOG_info("cropped\n");
		sw -= renderer.src_x * 2;
		sh -= renderer.src_y * 2;

		rx = renderer.dst_x;
		ry = renderer.dst_y;
		rw = sw * renderer.scale;
		rh = sh * renderer.scale;
		
		if (dw==DEVICE_WIDTH/2) {
			// LOG_info("halve\n");
			rx /= 2;
			ry /= 2;
			rw /= 2;
			rh /= 2;
		}
	}
	
	if (scaling==SCALE_ASPECT || rw>dw || rh>dh) {
		// LOG_info("aspect\n");
		double fixed_aspect_ratio = ((double)DEVICE_WIDTH) / DEVICE_HEIGHT;
		int core_aspect = core.aspect_ratio * 1000;
		int fixed_aspect = fixed_aspect_ratio * 1000;
		
		if (core_aspect>fixed_aspect) {
			// LOG_info("letterbox\n");
			rw = dw;
			rh = rw / core.aspect_ratio;
			rh += rh%2;
		}
		else if (core_aspect<fixed_aspect) {
			// LOG_info("pillarbox\n");
			rh = dh;
			rw = rh * core.aspect_ratio;
			rw += rw%2;
			rw = (rw/8)*8; // probably necessary here since we're not scaling by an integer
		}
		else {
			// LOG_info("perfect match\n");
			rw = dw;
			rh = dh;
		}
		
		rx = (dw - rw) / 2;
		ry = (dh - rh) / 2;
	}
	
	// LOG_info("Menu_scale (r): %i,%i %ix%i\n",rx,ry,rw,rh);
	// LOG_info("offset: %i,%i\n", renderer.src_x, renderer.src_y);

	// dumb nearest neighbor scaling
	int mx = (sw << 16) / rw;
	int my = (sh << 16) / rh;
	int ox = (renderer.src_x << 16);
	int sx = ox;
	int sy = (renderer.src_y << 16);
	int lr = -1;
	int sr = 0;
	int dr = ry * dp;
	int cp = dp * FIXED_BPP;
	
	// LOG_info("Menu_scale (s): %i,%i %ix%i\n",sx,sy,sw,sh);
	// LOG_info("mx:%i my:%i sx>>16:%i sy>>16:%i\n",mx,my,((sx+mx) >> 16),((sy+my) >> 16));

	for (int dy=0; dy<rh; dy++) {
		sx = ox;
		sr = (sy >> 16) * sp;
		if (sr==lr) {
			memcpy(d+dr,d+dr-dp,cp);
		}
		else {
	        for (int dx=0; dx<rw; dx++) {
	            d[dr + rx + dx] = s[sr + (sx >> 16)];
				sx += mx;
	        }
		}
		lr = sr;
		sy += my;
		dr += dp;
    }
	
	// LOG_info("successful\n");
}

void Menu_initState(void) {
	if (exists(menu.slot_path)) menu.slot = getInt(menu.slot_path);
	if (menu.slot==8) menu.slot = 0;
	
	menu.save_exists = 0;
	menu.preview_exists = 0;
}
static void Menu_updateState(void) {
	// LOG_info("Menu_updateState\n");

	int last_slot = state_slot;
	state_slot = menu.slot;

	char save_path[256];
	State_getPath(save_path);

	state_slot = last_slot;

	// always sanitized/outer name, to keep main UI from having to inspect archives
	sprintf(menu.bmp_path, "%s/%s.%d.bmp", menu.minui_dir, game.name, menu.slot);
	sprintf(menu.txt_path, "%s/%s.%d.txt", menu.minui_dir, game.name, menu.slot);
	
	menu.save_exists = exists(save_path);
	menu.preview_exists = menu.save_exists && exists(menu.bmp_path);

	// LOG_info("save_path: %s (%i)\n", save_path, menu.save_exists);
	// LOG_info("bmp_path: %s txt_path: %s (%i)\n", menu.bmp_path, menu.txt_path, menu.preview_exists);
}

typedef struct {
    char* pixels;
    char* path;
	int w;
	int h;
} SaveImageArgs;

int save_screenshot_thread(void* data) {

    SaveImageArgs* args = (SaveImageArgs*)data;
	SDL_Surface* rawSurface = SDL_CreateRGBSurfaceWithFormatFrom(
		args->pixels, args->w, args->h, 32, args->w * 4, SDL_PIXELFORMAT_ABGR8888
	);
	SDL_Surface* converted = SDL_ConvertSurfaceFormat(rawSurface, SDL_PIXELFORMAT_ARGB8888, 0);
	SDL_FreeSurface(rawSurface);

    SDL_RWops* rw = SDL_RWFromFile(args->path, "wb");
    if (!rw) {
        SDL_Log("Failed to open file for writing: %s", SDL_GetError());
    } else {
        if (IMG_SavePNG_RW(converted, rw, 1) != 0) {
            SDL_Log("Failed to save PNG: %s", SDL_GetError());
        }
    }
	LOG_info("saved screenshot\n");
	SDL_FreeSurface(converted);
    free(args->path);
    free(args->pixels);
    free(args);
    return 0;
}
SDL_Thread* screenshotsavethread;
void Menu_screenshot(void) {
	LOG_info("Menu_screenshot\n");

	char rom_name[256];
	getDisplayName(game.alt_name, rom_name);
	getAlias(game.path, rom_name);

	time_t now = time(NULL);
	struct tm *t = localtime(&now);
	char buffer[100];
	strftime(buffer, sizeof(buffer), "%Y-%m-%d-%H-%M-%S", t);

	// make sure this actually exists
	mkdir(SDCARD_PATH "/Screenshots", 0755);

	char png_path[256];
	sprintf(png_path, SDCARD_PATH "/Screenshots/%s.%s.png", rom_name, buffer);
	int cw, ch;
	unsigned char* pixels = GFX_GL_screenCapture(&cw, &ch);
	SaveImageArgs* args = malloc(sizeof(SaveImageArgs));
	args->pixels = pixels;
	args->w = cw;
	args->h = ch;
	args->path = SDL_strdup(png_path);
	SDL_WaitThread(screenshotsavethread, NULL);
	screenshotsavethread = SDL_CreateThread(save_screenshot_thread, "SaveScreenshotThread", args);
	
	// Show notification if enabled
	if (CFG_getNotifyScreenshot()) {
		Notification_push(NOTIFICATION_SETTING, "Screenshot saved", NULL);
	}
}
void Menu_saveState(void) {
	// LOG_info("Menu_saveState\n");
	Menu_updateState();
	
	if (menu.total_discs) {
		char* disc_path = menu.disc_paths[menu.disc];
		putFile(menu.txt_path, disc_path + strlen(menu.base_path));
	}
	
	// if already in menu use menu.bitmap instead for saving screenshots otherwise create new one on the fly
	if (newScreenshot) {
		int cw, ch;
		unsigned char* pixels = GFX_GL_screenCapture(&cw, &ch);
		SaveImageArgs* args = malloc(sizeof(SaveImageArgs));
		args->pixels = pixels;
		args->w = cw;
		args->h = ch;
		args->path = SDL_strdup(menu.bmp_path); 
		SDL_WaitThread(screenshotsavethread, NULL);
		screenshotsavethread = SDL_CreateThread(save_screenshot_thread, "SaveScreenshotThread", args);
		newScreenshot = 0;
	} else {
		SDL_RWops* rw = SDL_RWFromFile(menu.bmp_path, "wb");
		IMG_SavePNG_RW(menu.bitmap, rw,1);
		LOG_info("saved screenshot\n");
	}
	
	state_slot = menu.slot;
	putInt(menu.slot_path, menu.slot);
	int success = State_write();
	
	// Show notification if enabled
	if (CFG_getNotifyManualSave()) {
		char msg[NOTIFICATION_MAX_MESSAGE];
		// User-facing slots are 1-8 (internal 0-7)
		snprintf(msg, sizeof(msg), success ? "State Saved - Slot %d" : "Save Failed - Slot %d", menu.slot + 1);
		Notification_push(NOTIFICATION_SAVE_STATE, msg, NULL);
	}
}
void Menu_loadState(void) {
	Menu_updateState();

	if (menu.save_exists) {
		if (menu.total_discs) {
			char slot_disc_name[256];
			getFile(menu.txt_path, slot_disc_name, 256);

			char slot_disc_path[256];
			if (slot_disc_name[0]=='/') strcpy(slot_disc_path, slot_disc_name);
			else sprintf(slot_disc_path, "%s%s", menu.base_path, slot_disc_name);

			char* disc_path = menu.disc_paths[menu.disc];
			if (!exactMatch(slot_disc_path, disc_path)) {
				Game_changeDisc(slot_disc_path);
			}
		}

		state_slot = menu.slot;
		putInt(menu.slot_path, menu.slot);
		int success = State_read();
		Rewind_on_state_change();
		
		// Show notification if enabled
		if (CFG_getNotifyLoad()) {
			char msg[NOTIFICATION_MAX_MESSAGE];
			// User-facing slots are 1-8 (internal 0-7)
			snprintf(msg, sizeof(msg), success ? "State Loaded - Slot %d" : "Load Failed - Slot %d", menu.slot + 1);
			Notification_push(NOTIFICATION_LOAD_STATE, msg, NULL);
		}
	}
}

void Menu_loop(void) {
	BRK_timingStart("pause-menu");

	int cw, ch;
	unsigned char* pixels = GFX_GL_screenCapture(&cw, &ch);
	
	renderer.dst = pixels;
	SDL_Surface* rawSurface = SDL_CreateRGBSurfaceWithFormatFrom(
		pixels, cw, ch, 32, cw * 4, SDL_PIXELFORMAT_ABGR8888
	);
	SDL_Surface* converted = SDL_ConvertSurfaceFormat(rawSurface, SDL_PIXELFORMAT_ARGB8888, 0);
	SDL_FreeSurface(rawSurface);
	free(pixels); 

	menu.bitmap = converted;
	BRK_timing("capture game frame");
	SDL_Surface* backing = SDL_CreateRGBSurfaceWithFormat(0,DEVICE_WIDTH,DEVICE_HEIGHT,32,SDL_PIXELFORMAT_ARGB8888); 
	

	SDL_Rect dst = {
		0,
		0,
		screen->w,
		screen->h
	};
	SDL_BlitScaled(menu.bitmap, NULL, backing, &dst);
	
	int restore_w = screen->w;
	int restore_h = screen->h;
	int restore_p = screen->pitch;
	if (restore_w!=DEVICE_WIDTH || restore_h!=DEVICE_HEIGHT) {
		screen = GFX_resize(DEVICE_WIDTH,DEVICE_HEIGHT,DEVICE_PITCH);
	}

	SRAM_write();
	RTC_write();
	BRK_timing("resize + sram write");
	if (!HAS_POWER_BUTTON) PWR_enableSleep();

	GFX_setEffect(EFFECT_NONE);
	
	int rumble_strength = VIB_getStrength();
	VIB_setStrength(0);
	
	PWR_enableAutosleep();
	PAD_reset();
	
	// path and string things
	char* tmp;
	char rom_name[256]; // without extension or cruft
	getDisplayName(game.name, rom_name);
	getAlias(game.path, rom_name);
	
	int rom_disc = -1;
	char disc_name[16];
	if (menu.total_discs) {
		rom_disc = menu.disc;
		sprintf(disc_name, "Disc %i", menu.disc+1);
	}
		
	int selected = 0; // resets every launch
	Menu_initState();
	Menu_updateState();
	
	int status = STATUS_CONT; // TODO: no longer used?
	int show_setting = 0;
	int dirty = 1;
	float pause_slide = 0.0f;
	SDL_Surface* slot_shot = NULL;
	int loaded_slot = -1;

	//set vid.blit to null for menu drawing no need for blitrender drawing
	GFX_clearShaders();
	int logged_first_flip = 0;
	while (show_menu) {

		GFX_startFrame();
		uint32_t now = SDL_GetTicks();
		if (Autopilot_pendingShot()) dirty = 1; // debug autopilot: make sure a frame gets drawn

		PAD_poll();
		
		if (PAD_justPressed(BTN_UP)) {
			selected -= 1;
			if (selected<0) selected += MENU_ITEM_COUNT;
			dirty = 1;
		}
		else if (PAD_justPressed(BTN_DOWN)) {
			selected += 1;
			if (selected>=MENU_ITEM_COUNT) selected -= MENU_ITEM_COUNT;
			dirty = 1;
		}
		else if (PAD_justPressed(BTN_LEFT)) {
			if (menu.total_discs>1 && selected==ITEM_CONT) {
				menu.disc -= 1;
				if (menu.disc<0) menu.disc += menu.total_discs;
				dirty = 1;
				sprintf(disc_name, "Disc %i", menu.disc+1);
			}
			else {
				menu.slot -= 1;
				if (menu.slot<0) menu.slot += MENU_SLOT_COUNT;
				Menu_updateState();
				loaded_slot = -1;
				dirty = 1;
			}
		}
		else if (PAD_justPressed(BTN_RIGHT)) {
			if (menu.total_discs>1 && selected==ITEM_CONT) {
				menu.disc += 1;
				if (menu.disc==menu.total_discs) menu.disc -= menu.total_discs;
				dirty = 1;
				sprintf(disc_name, "Disc %i", menu.disc+1);
			}
			else {
				menu.slot += 1;
				if (menu.slot>=MENU_SLOT_COUNT) menu.slot -= MENU_SLOT_COUNT;
				Menu_updateState();
				loaded_slot = -1;
				dirty = 1;
			}
		}
		
		if (PAD_justPressed(BTN_B) || (BTN_WAKE!=BTN_MENU && PAD_tappedMenu(now))) {
			status = STATUS_CONT;
			show_menu = 0;
		}
		else if (PAD_justPressed(BTN_A)) {
			switch(selected) {
				case ITEM_CONT:
				if (menu.total_discs && rom_disc!=menu.disc) {
						status = STATUS_DISC;
						char* disc_path = menu.disc_paths[menu.disc];
						Game_changeDisc(disc_path);
					}
					else {
						status = STATUS_CONT;
					}
					show_menu = 0;
				break;
				
				case ITEM_SAVE:
				case ITEM_LOAD: {
					// BrickedUI: 2x4 Visual Save States Grid Picker (all 8 slots with timestamps + NEW badge)
					int is_save = (selected == ITEM_SAVE);
					int grid_open = 1, gdirty = 1, gconfirm = 0;
					char emu_tag[64] = {0};
					getEmuName(game.path, emu_tag);
					BrickedUI_onSlotsOpen();
					while (grid_open) {
						GFX_startFrame();
						PAD_poll();
						if (PAD_justRepeated(BTN_LEFT)) { menu.slot = (menu.slot + 7) % 8; BrickedUI_playSFX(BRICKED_SFX_FLICK_PREV); gdirty = 1; }
						else if (PAD_justRepeated(BTN_RIGHT)) { menu.slot = (menu.slot + 1) % 8; BrickedUI_playSFX(BRICKED_SFX_FLICK_NEXT); gdirty = 1; }
						else if (PAD_justRepeated(BTN_UP) || PAD_justRepeated(BTN_DOWN)) { menu.slot = (menu.slot + 4) % 8; BrickedUI_playSFX(BRICKED_SFX_TAB); gdirty = 1; }
						else if (PAD_justPressed(BTN_B)) { BrickedUI_playSFX(BRICKED_SFX_BACK); grid_open = 0; }
						else if (PAD_justPressed(BTN_A)) { gconfirm = 1; grid_open = 0; }
						PWR_update(&gdirty, &show_setting, Menu_beforeSleep, Menu_afterSleep);
						if (gdirty || BrickedUI_isAnimating()) {
							BrickedUI_setHud(show_setting, GetBrightness(), GetVolume());
							BrickedUI_renderSaveGrid(screen, menu.bitmap, emu_tag, game.name, game.path, rom_name, menu.slot, is_save);
							GFX_flip(screen);
							gdirty = 0;
						} else {
							GFX_delay();
						}
						hdmimon();
					}
					if (gconfirm) {
						if (is_save) {
							Menu_saveState();
							BrickedUI_clearSlotCache();
							BrickedUI_flashLedCue(0x42D88A, 350);
							status = STATUS_SAVE;
						} else {
							Menu_loadState();
							BrickedUI_flashLedCue(0x4A90E2, 350);
							status = STATUS_LOAD;
						}
						show_menu = 0;
					} else {
						Menu_updateState();
						loaded_slot = -1;
						dirty = 1;
					}
				}
				break;
				case ITEM_OPTS: {
					if (simple_mode) {
						core.reset();
						status = STATUS_RESET;
						show_menu = 0;
					}
					else {
						int old_scaling = screen_scaling;
						Options_updateVisibility();
						Menu_options(&options_menu);
						if (screen_scaling!=old_scaling) {
							selectScaler(renderer.true_w,renderer.true_h,renderer.src_p);
						
							restore_w = screen->w;
							restore_h = screen->h;
							restore_p = screen->pitch;
							screen = GFX_resize(DEVICE_WIDTH,DEVICE_HEIGHT,DEVICE_PITCH);
							SDL_Rect dst = {0, 0, DEVICE_WIDTH, DEVICE_HEIGHT};
							SDL_BlitScaled(menu.bitmap,NULL,backing,&dst);
						}
						dirty = 1;
					}
				}
				break;
				case ITEM_SHRINK: {
					// BrickedUI: Two-stage switch-off -> save -> shrink handled cleanly on exit in minarch.c
					extern int bricked_shrink_exit;
					bricked_shrink_exit = 1;
					status = STATUS_QUIT;
					show_menu = 0;
					quit = 1;
				}
				break;
				case ITEM_QUIT:
					unlink(BRICKED_SUSPENDED_PATH);
					status = STATUS_QUIT;
					show_menu = 0;
					quit = 1;
				break;
			}
			if (!show_menu) break;
		}

		if (pause_slide < 1.0f) {
			pause_slide += 0.25f;
			if (pause_slide > 1.0f) pause_slide = 1.0f;
			dirty = 1;
		}

		PWR_update(&dirty, &show_setting, Menu_beforeSleep, Menu_afterSleep);
		if(dirty) {
			if (loaded_slot != menu.slot) {
				if (slot_shot) { SDL_FreeSurface(slot_shot); slot_shot = NULL; }
				if (menu.preview_exists) {
					SDL_Surface* bmp = IMG_Load(menu.bmp_path);
					if (bmp) {
						slot_shot = SDL_ConvertSurfaceFormat(bmp, screen->format->format, 0);
						SDL_FreeSurface(bmp);
					}
				}
				loaded_slot = menu.slot;
			}
			char slot_badge[8];
			snprintf(slot_badge, sizeof(slot_badge), "S%d", menu.slot + 1);
			const char* labels[MENU_ITEM_COUNT] = {
				menu.items[ITEM_CONT], menu.items[ITEM_SAVE], menu.items[ITEM_LOAD],
				menu.items[ITEM_OPTS], menu.items[ITEM_SHRINK], menu.items[ITEM_QUIT]
			};
			const char* badges[MENU_ITEM_COUNT] = {
				(menu.total_discs > 1) ? disc_name : NULL,
				slot_badge, slot_badge, NULL, NULL, NULL
			};
			BrickedUI_setHud(show_setting, GetBrightness(), GetVolume());
			BrickedUI_renderPauseMenu(screen, menu.bitmap, rom_name,
			                          labels, badges, MENU_ITEM_COUNT, selected,
			                          menu.slot, MENU_SLOT_COUNT, slot_shot, menu.save_exists,
			                          pause_slide);
			GFX_flip(screen);
			if (!logged_first_flip) { BRK_timing("first menu frame"); logged_first_flip = 1; }
			dirty = (pause_slide < 1.0f) ? 1 : 0;
		} else {
			// please dont flip cause it will cause current_fps dip and audio is weird first seconds
			GFX_delay();
		}
		hdmimon();
	}
	
	if (slot_shot) SDL_FreeSurface(slot_shot);
	if(menu.bitmap) SDL_FreeSurface(menu.bitmap);
	PAD_reset();

	GFX_clearAll();
	
	int count = 0;
	char** overlayList = config.frontend.options[FE_OPT_OVERLAY].values;
	while ( overlayList && overlayList[count]) count++;
	int is_gba = (exactMatch((char*)core.tag, "GBA") || exactMatch((char*)core.tag, "MGBA"));
	if (is_gba) {
		if (screen_scaling == SCALE_ASPECT || screen_scaling == SCALE_NATIVE) {
			const char* fn = BrickedUI_getBezelFilename(BrickedUI_getBezelStyle(), screen_scaling == SCALE_NATIVE);
			GFX_setOverlay(fn, core.tag);
			cfg_screeny = (screen_scaling == SCALE_ASPECT) ? 107 : 112;
		} else {
			GFX_setOverlay("None", core.tag);
			cfg_screeny = 64;
		}
	} else if ((screen_scaling == SCALE_ASPECT || screen_scaling == SCALE_NATIVE) && overlay >= 0 && overlay < count) {
		GFX_setOverlay(overlayList[overlay],core.tag);
		cfg_screeny = 64;
	} else {
		GFX_setOverlay("None",core.tag);
		cfg_screeny = 64;
	}

	GFX_setOffsetX(cfg_screenx);
	GFX_setOffsetY(cfg_screeny);
	if (!quit) {
		if (restore_w!=DEVICE_WIDTH || restore_h!=DEVICE_HEIGHT) {
			screen = GFX_resize(restore_w,restore_h,restore_p);
		}
		GFX_setEffect(screen_effect);

		GFX_clear(screen);

		setOverclock(overclock); // restore overclock value
		if (rumble_strength) VIB_setStrength(rumble_strength);
		
		if (!HAS_POWER_BUTTON) PWR_disableSleep();
	}
	else if (exists(NOUI_PATH)) PWR_powerOff(0); // TODO: won't work with threaded core, only check this once per launch
	

	SDL_FreeSurface(backing);
	PWR_disableAutosleep();
}

void Menu_setCoreVersionDesc(const char* version) {
	options_menu.items[2].desc = (char*)version;
}

void Menu_waitScreenshot(void) {
	SDL_WaitThread(screenshotsavethread, NULL);
}
