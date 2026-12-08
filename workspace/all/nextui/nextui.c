#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <msettings.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>
#include <ctype.h>
#include <unistd.h>
#include <fcntl.h>
#include <libgen.h>  // For dirname()
#include "defines.h"
#include "api.h"
#include "utils.h"
#include "config.h"
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include "brickedui_theme.h"
#include "../minarch/ma_embedded.h"
#include <sys/resource.h>
#include <pthread.h>
#include <assert.h>
#include <limits.h>

///////////////////////////////////////

typedef struct Array {
	int count;
	int capacity;
	void** items;
} Array;

static Array* Array_new(void) {
	Array* self = malloc(sizeof(Array));
	self->count = 0;
	self->capacity = 8;
	self->items = malloc(sizeof(void*) * self->capacity);
	return self;
}
static void Array_push(Array* self, void* item) {
	if (self->count>=self->capacity) {
		self->capacity *= 2;
		self->items = realloc(self->items, sizeof(void*) * self->capacity);
	}
	self->items[self->count++] = item;
}
static void Array_unshift(Array* self, void* item) {
	if (self->count==0) return Array_push(self, item);
	Array_push(self, NULL); // ensures we have enough capacity
	for (int i=self->count-2; i>=0; i--) {
		self->items[i+1] = self->items[i];
	}
	self->items[0] = item;
}
static void* Array_pop(Array* self) {
	if (self->count==0) return NULL;
	return self->items[--self->count];
}
static void Array_remove(Array* self, void* item) {
	if (self->count==0 || item == NULL)
		return;
	int i = 0;
	while (self->items[i] != item) i++;
	for (int j = i; j < self->count-1; j++)
		self->items[j] = self->items[j+1];
	self->count--;
}
static void Array_reverse(Array* self) {
	int end = self->count-1;
	int mid = self->count/2;
	for (int i=0; i<mid; i++) {
		void* item = self->items[i];
		self->items[i] = self->items[end-i];
		self->items[end-i] = item;
	}
}
static void Array_free(Array* self) {
	free(self->items);
	free(self);
}
static void Array_yoink(Array* self, Array* other) {
	// append entries to self and take ownership
	for (int i = 0; i < other->count; i++)
        Array_push(self, other->items[i]);
    Array_free(other); // `self` now owns the entries
}

static int StringArray_indexOf(Array* self, char* str) {
	for (int i=0; i<self->count; i++) {
		if (exactMatch(self->items[i], str)) return i;
	}
	return -1;
}
static void StringArray_free(Array* self) {
	for (int i=0; i<self->count; i++) {
		free(self->items[i]);
	}
	Array_free(self);
}

///////////////////////////////////////

typedef struct Hash {
	Array* keys;
	Array* values;
} Hash; // not really a hash

static Hash* Hash_new(void) {
	Hash* self = malloc(sizeof(Hash));
	self->keys = Array_new();
	self->values = Array_new();
	return self;
}
static void Hash_free(Hash* self) {
	StringArray_free(self->keys);
	StringArray_free(self->values);
	free(self);
}
static void Hash_set(Hash* self, char* key, char* value) {
	Array_push(self->keys, strdup(key));
	Array_push(self->values, strdup(value));
}
static char* Hash_get(Hash* self, char* key) {
	int i = StringArray_indexOf(self->keys, key);
	if (i==-1) return NULL;
	return self->values->items[i];
}

///////////////////////////////////////

enum EntryType {
	ENTRY_DIR,
	ENTRY_PAK,
	ENTRY_ROM,
	ENTRY_DIP,
};
typedef struct Entry {
	char* path;
	char* name;
	char* unique;
	int type;
	int alpha; // index in parent Directory's alphas Array, which points to the index of an Entry in its entries Array :sweat_smile:
} Entry;

static Entry* Entry_new(char* path, int type) {
	char display_name[256];
	getDisplayName(path, display_name);
	Entry* self = malloc(sizeof(Entry));
	self->path = strdup(path);
	self->name = strdup(display_name);
	self->unique = NULL;
	self->type = type;
	self->alpha = 0;
	return self;
}

static Entry* Entry_newNamed(char* path, int type, char* displayName) {
	Entry *self = Entry_new(path, type);
	self->name = strdup(displayName);
	return self;
}

static void Entry_free(Entry* self) {
	free(self->path);
	free(self->name);
	if (self->unique) free(self->unique);
	free(self);
}

static int EntryArray_indexOf(Array* self, char* path) {
	for (int i=0; i<self->count; i++) {
		Entry* entry = self->items[i];
		if (exactMatch(entry->path, path)) return i;
	}
	return -1;
}
static int EntryArray_sortEntry(const void* a, const void* b) {
	Entry* item1 = *(Entry**)a;
	Entry* item2 = *(Entry**)b;
	return strcasecmp(item1->name, item2->name);
}
static void EntryArray_sort(Array* self) {
	qsort(self->items, self->count, sizeof(void*), EntryArray_sortEntry);
}

static void EntryArray_free(Array* self) {
	for (int i=0; i<self->count; i++) {
		Entry_free(self->items[i]);
	}
	Array_free(self);
}

///////////////////////////////////////

#define INT_ARRAY_MAX 27
typedef struct IntArray {
	int count;
	int items[INT_ARRAY_MAX];
} IntArray;
static IntArray* IntArray_new(void) {
	IntArray* self = malloc(sizeof(IntArray));
	self->count = 0;
	memset(self->items, 0, sizeof(int) * INT_ARRAY_MAX);
	return self;
}
static void IntArray_push(IntArray* self, int i) {
	self->items[self->count++] = i;
}
static void IntArray_free(IntArray* self) {
	free(self);
}

///////////////////////////////////////

typedef struct Directory {
	char* path;
	char* name;
	Array* entries;
	IntArray* alphas;
	// rendering
	int selected;
	int start;
	int end;
} Directory;

static int getIndexChar(char* str) {
	char i = 0;
	char c = tolower(str[0]);
	if (c>='a' && c<='z') i = (c-'a')+1;
	return i;
}

static void getUniqueName(Entry* entry, char* out_name) {
	char* filename = strrchr(entry->path, '/')+1;
	char emu_tag[256];
	getEmuName(entry->path, emu_tag);

	char *tmp;
	strcpy(out_name, entry->name);
	tmp = out_name + strlen(out_name);
	strcpy(tmp, " (");
	tmp = out_name + strlen(out_name);
	strcpy(tmp, emu_tag);
	tmp = out_name + strlen(out_name);
	strcpy(tmp, ")");
}

static void Directory_index(Directory* self) {
    int is_collection = prefixMatch(COLLECTIONS_PATH, self->path);
    int skip_index = exactMatch(FAUX_RECENT_PATH, self->path) || is_collection; // not alphabetized

    Hash* map = NULL;
    char map_path[256];
    sprintf(map_path, "%s/map.txt", is_collection ? COLLECTIONS_PATH : self->path);

    if (exists(map_path)) {
        FILE* file = fopen(map_path, "r");
        if (file) {
            map = Hash_new();
            char line[256];
            while (fgets(line, 256, file) != NULL) {
                normalizeNewline(line);
                trimTrailingNewlines(line);
                if (strlen(line) == 0) continue; // skip empty lines

                char* tmp = strchr(line, '\t');
                if (tmp) {
                    tmp[0] = '\0';
                    char* key = line;
                    char* value = tmp + 1;
                    Hash_set(map, key, strdup(value)); // Ensure strdup to store value properly
                }
            }
            fclose(file);

            int resort = 0;
            int filter = 0;
            for (int i = 0; i < self->entries->count; i++) {
                Entry* entry = self->entries->items[i];
                char* filename = strrchr(entry->path, '/') + 1;
                char* alias = Hash_get(map, filename);
                if (alias) {
                    free(entry->name);  // Free before overwriting
                    entry->name = strdup(alias);
                    resort = 1;
                    if (!filter && hide(entry->name)) filter = 1;
                }
            }

            if (filter) {
                Array* entries = Array_new();
                for (int i = 0; i < self->entries->count; i++) {
                    Entry* entry = self->entries->items[i];
                    if (hide(entry->name)) {
                        Entry_free(entry); // Ensure Entry_free handles all memory cleanup
                    } else {
                        Array_push(entries, entry);
                    }
                }
                Array_free(self->entries);
                self->entries = entries;
            }
            if (resort) EntryArray_sort(self->entries);
        }
    }

    Entry* prior = NULL;
    int alpha = -1;
    int index = 0;
    for (int i = 0; i < self->entries->count; i++) {
        Entry* entry = self->entries->items[i];
        if (map) {
            char* filename = strrchr(entry->path, '/') + 1;
            char* alias = Hash_get(map, filename);
            if (alias) {
                free(entry->name);  // Free before overwriting
                entry->name = strdup(alias);
            }
        }

        if (prior != NULL && exactMatch(prior->name, entry->name)) {
            free(prior->unique);
            free(entry->unique);
            prior->unique = NULL;
            entry->unique = NULL;

            char* prior_filename = strrchr(prior->path, '/') + 1;
            char* entry_filename = strrchr(entry->path, '/') + 1;
            if (exactMatch(prior_filename, entry_filename)) {
                char prior_unique[256];
                char entry_unique[256];
                getUniqueName(prior, prior_unique);
                getUniqueName(entry, entry_unique);

                prior->unique = strdup(prior_unique);
                entry->unique = strdup(entry_unique);
            } else {
                prior->unique = strdup(prior_filename);
                entry->unique = strdup(entry_filename);
            }
        }

        if (!skip_index) {
            int a = getIndexChar(entry->name);
            if (a != alpha) {
                index = self->alphas->count;
                IntArray_push(self->alphas, i);
                alpha = a;
            }
            entry->alpha = index;
        }

        prior = entry;
    }

    if (map) Hash_free(map);  // Free the map at the end
}

#define FAUX_FAVS_PATH    SDCARD_PATH "/.bricked_favorites"
#define FAUX_PLAYING_PATH SDCARD_PATH "/.bricked_playing"
#define FAUX_BACKLOG_PATH SDCARD_PATH "/.bricked_backlog"
static Array* getRoot(void);
static Array* getRoms(void);
static Array* getRecents(void);
static Array* getFavorites(void);
static Array* getPlaying(void);
static Array* getBacklogBeaten(void);
static Array* getCollection(char* path);
static Array* getDiscs(char* path);
static Array* getEntries(char* path);

static Directory* Directory_new(char* path, int selected) {
	char display_name[256];
	getDisplayName(path, display_name);

	Directory* self = malloc(sizeof(Directory));
	self->path = strdup(path);
	const char* faux_name = exactMatch(path, FAUX_FAVS_PATH) ? "Favorites" :
	                        (exactMatch(path, FAUX_PLAYING_PATH) ? "Playing" :
	                        (exactMatch(path, FAUX_BACKLOG_PATH) ? "Backlog" : display_name));
	self->name = strdup(faux_name);
	if (exactMatch(path, SDCARD_PATH)) {
		self->entries = getRoot();
	}
	else if (exactMatch(path, FAUX_RECENT_PATH)) {
		self->entries = getRecents();
	}
	else if (exactMatch(path, FAUX_FAVS_PATH)) {
		self->entries = getFavorites();
	}
	else if (exactMatch(path, FAUX_PLAYING_PATH)) {
		self->entries = getPlaying();
	}
	else if (exactMatch(path, FAUX_BACKLOG_PATH)) {
		self->entries = getBacklogBeaten();
	}
	else if (exactMatch(path, ROMS_PATH)) {
		self->entries = getRoms();
	}
	else if (!exactMatch(path, COLLECTIONS_PATH) && prefixMatch(COLLECTIONS_PATH, path) && suffixMatch(".txt", path)) {
		self->entries = getCollection(path);
	}
	else if (suffixMatch(".m3u", path)) {
		self->entries = getDiscs(path);
	}
	else {
		self->entries = getEntries(path);
	}
	self->alphas = IntArray_new();
	self->selected = selected;
	Directory_index(self);
	return self;
}
static void Directory_free(Directory* self) {
	free(self->path);
	free(self->name);
	EntryArray_free(self->entries);
	IntArray_free(self->alphas);
	free(self);
}

static void DirectoryArray_pop(Array* self) {
	Directory_free(Array_pop(self));
}
static void DirectoryArray_free(Array* self) {
	for (int i=0; i<self->count; i++) {
		Directory_free(self->items[i]);
	}
	Array_free(self);
}

///////////////////////////////////////

typedef struct Recent {
	char* path; // NOTE: this is without the SDCARD_PATH prefix!
	char* alias;
	int available;
} Recent;
 // yiiikes
static char* recent_alias = NULL;

static int hasEmu(char* emu_name);
static Recent* Recent_new(char* path, char* alias) {
	Recent* self = malloc(sizeof(Recent));

	char sd_path[256]; // only need to get emu name
	sprintf(sd_path, "%s%s", SDCARD_PATH, path);

	char emu_name[256];
	getEmuName(sd_path, emu_name);

	self->path = strdup(path);
	self->alias = alias ? strdup(alias) : NULL;
	self->available = hasEmu(emu_name);
	return self;
}
static void Recent_free(Recent* self) {
	free(self->path);
	if (self->alias) free(self->alias);
	free(self);
}

static int RecentArray_indexOf(Array* self, char* str) {
	for (int i=0; i<self->count; i++) {
		Recent* item = self->items[i];
		if (exactMatch(item->path, str)) return i;
	}
	return -1;
}
static void RecentArray_free(Array* self) {
	for (int i=0; i<self->count; i++) {
		Recent_free(self->items[i]);
	}
	Array_free(self);
}

///////////////////////////////////////

static Directory* top;
static Array* stack; // DirectoryArray
static Array* recents; // RecentArray
static Array *quick; // EntryArray
static Array *quickActions; // EntryArray

static int quit = 0;
static int can_resume = 0;
static int should_resume = 0; // set to 1 on BTN_RESUME but only if can_resume==1
static int has_preview = 0;
static int simple_mode = 0;
static int switcher_selected = 0;
static char slot_path[256];
static char preview_path[256];
static int animationdirection = 0;

// BrickedUI: Hammer Metal List/Shelf frontend, L/R Header Tabs, Favorites & Cached Render State
#define BRICKED_MAX_TABS 16
typedef struct {
	char label[24];
	char path[256];
} BrickedTab;
static BrickedTab bricked_tabs[BRICKED_MAX_TABS];
static const char* bricked_tab_labels[BRICKED_MAX_TABS];
static int bricked_tab_count = 0;
static int bricked_active_tab = 0;

static BrickedShelfItem* bricked_cached_items = NULL;
static char (*bricked_cached_art)[512] = NULL;
static int bricked_cached_count = 0;
static Directory* bricked_cached_dir = NULL;
static int bricked_cache_dirty = 1;
static uint32_t bricked_last_poll_ms = 0;
static int bricked_bat_pct = 100;

static char bricked_suspended_rom[256] = {0};
static char bricked_suspended_shot[256] = {0};
static SDL_Surface* bricked_suspended_surf = NULL;
static int bricked_just_shrunk = 0;
static int bricked_just_exited = 0;
static uint32_t bricked_menu_press_ms = 0;
static int bricked_menu_hold_fired = 0;
static BrickedViewMode bricked_view_mode = BRICKED_VIEW_LIST;
static int bricked_cart_mode = 0;
static int bricked_slots_open = 0;
static int bricked_slot_idx = 0;
static int bricked_resume_slot = -1;
static int bricked_switcher_open = 0;
static int bricked_switcher_idx = 0;
static uint32_t bricked_select_press_ms = 0;
static int bricked_select_hold_fired = 0;
static BrickedSettingsState bricked_cfg = {0};
#define BRICKED_MENU_HOLD_MS 350
#define BRICKED_SELECT_HOLD_MS 320



static int restore_depth = -1;
static int restore_relative = -1;
static int restore_selected = 0;
static int restore_start = 0;
static int restore_end = 0;
static int startgame = 0;
static int dirty = 1;
static SDL_Surface* screen = NULL;
///////////////////////////////////////

#define MAX_RECENTS 24 // a multiple of all menu rows
static void saveRecents(void) {
	FILE* file = fopen(RECENT_PATH, "w");
	if (file) {
		for (int i=0; i<recents->count; i++) {
			Recent* recent = recents->items[i];
			fputs(recent->path, file);
			if (recent->alias) {
				fputs("\t", file);
				fputs(recent->alias, file);
			}
			putc('\n', file);
		}
		fclose(file);
	}
}
static void addRecent(char* path, char* alias) {
	path += strlen(SDCARD_PATH); // makes paths platform agnostic
	int id = RecentArray_indexOf(recents, path);
	if (id==-1) { // add
		while (recents->count>=MAX_RECENTS) {
			Recent_free(Array_pop(recents));
		}
		Array_unshift(recents, Recent_new(path, alias));
	}
	else if (id>0) { // bump to top
		for (int i=id; i>0; i--) {
			void* tmp = recents->items[i-1];
			recents->items[i-1] = recents->items[i];
			recents->items[i] = tmp;
		}
	}
	saveRecents();
}

static Entry* entryFromPakName(char* pak_name)
{
	char pak_path[256];
	// Check in Tools
	sprintf(pak_path, "%s/Tools/%s/%s.pak", SDCARD_PATH, PLATFORM, pak_name);
	if(exists(pak_path))
		return Entry_newNamed(pak_path, ENTRY_PAK, pak_name);

	// Check in Emus
	sprintf(pak_path, "%s/Emus/%s.pak", PAKS_PATH, pak_name);
	if(exists(pak_path))
		return Entry_newNamed(pak_path, ENTRY_PAK, pak_name);

	// Check in platform Emus
	sprintf(pak_path, "%s/Emus/%s/%s.pak", SDCARD_PATH, PLATFORM, pak_name);
	if(exists(pak_path))
		return Entry_newNamed(pak_path, ENTRY_PAK, pak_name);

	return NULL;
}

static int hasEmu(char* emu_name) {
	char pak_path[256];
	sprintf(pak_path, "%s/Emus/%s.pak/launch.sh", PAKS_PATH, emu_name);
	if (exists(pak_path)) return 1;

	sprintf(pak_path, "%s/Emus/%s/%s.pak/launch.sh", SDCARD_PATH, PLATFORM, emu_name);
	return exists(pak_path);
}
static int hasCue(char* dir_path, char* cue_path) { // NOTE: dir_path not rom_path
	char* tmp = strrchr(dir_path, '/') + 1; // folder name
	sprintf(cue_path, "%s/%s.cue", dir_path, tmp);
	return exists(cue_path);
}
static int hasM3u(char* rom_path, char* m3u_path) { // NOTE: rom_path not dir_path
	char* tmp;

	strcpy(m3u_path, rom_path);
	tmp = strrchr(m3u_path, '/') + 1;
	tmp[0] = '\0';

	// path to parent directory
	char base_path[256];
	strcpy(base_path, m3u_path);

	tmp = strrchr(m3u_path, '/');
	tmp[0] = '\0';

	// get parent directory name
	char dir_name[256];
	tmp = strrchr(m3u_path, '/');
	strcpy(dir_name, tmp);

	// dir_name is also our m3u file name
	tmp = m3u_path + strlen(m3u_path);
	strcpy(tmp, dir_name);

	// add extension
	tmp = m3u_path + strlen(m3u_path);
	strcpy(tmp, ".m3u");

	return exists(m3u_path);
}

static int hasRecents(void) {
	LOG_info("hasRecents %s\n", RECENT_PATH);
	int has = 0;
	RecentArray_free(recents);
	recents = Array_new();

	Array* parent_paths = Array_new();
	if (exists(CHANGE_DISC_PATH)) {
		char sd_path[256];
		getFile(CHANGE_DISC_PATH, sd_path, 256);
		if (exists(sd_path)) {
			char* disc_path = sd_path + strlen(SDCARD_PATH); // makes path platform agnostic
			Recent* recent = Recent_new(disc_path, NULL);
			if (recent->available) has += 1;
			Array_push(recents, recent);

			char parent_path[256];
			strcpy(parent_path, disc_path);
			char* tmp = strrchr(parent_path, '/') + 1;
			tmp[0] = '\0';
			Array_push(parent_paths, strdup(parent_path));
		}
		unlink(CHANGE_DISC_PATH);
	}

	FILE *file = fopen(RECENT_PATH, "r"); // newest at top
	if (file) {
		char line[256];
		while (fgets(line,256,file)!=NULL) {
			normalizeNewline(line);
			trimTrailingNewlines(line);
			if (strlen(line)==0) continue; // skip empty lines

			// LOG_info("line: %s\n", line);

			char* path = line;
			char* alias = NULL;
			char* tmp = strchr(line,'\t');
			if (tmp) {
				tmp[0] = '\0';
				alias = tmp+1;
			}

			char sd_path[256];
			sprintf(sd_path, "%s%s", SDCARD_PATH, path);
			if (exists(sd_path)) {
				if (recents->count<MAX_RECENTS) {
					// this logic replaces an existing disc from a multi-disc game with the last used
					char m3u_path[256];
					if (hasM3u(sd_path, m3u_path)) { // TODO: this might tank launch speed
						char parent_path[256];
						strcpy(parent_path, path);
						char* tmp = strrchr(parent_path, '/') + 1;
						tmp[0] = '\0';

						int found = 0;
						for (int i=0; i<parent_paths->count; i++) {
							char* path = parent_paths->items[i];
							if (prefixMatch(path, parent_path)) {
								found = 1;
								break;
							}
						}
						if (found) continue;

						Array_push(parent_paths, strdup(parent_path));
					}

					// LOG_info("path:%s alias:%s\n", path, alias);

					Recent* recent = Recent_new(path, alias);
					if (recent->available) has += 1;
					Array_push(recents, recent);
				}
			}
		}
		fclose(file);
	}

	saveRecents();

	StringArray_free(parent_paths);
	return has>0;
}
static int hasCollections(void) {
	int has = 0;
	if (!exists(COLLECTIONS_PATH)) return has;

	DIR *dh = opendir(COLLECTIONS_PATH);
	struct dirent *dp;
	while((dp = readdir(dh)) != NULL) {
		if (hide(dp->d_name)) continue;
		has = 1;
		break;
	}
	closedir(dh);
	return has;
}
static int isBiosFile(const char* name) {
	if (!name || !name[0]) return 0;
	char low[256];
	size_t i = 0;
	for (; name[i] && i < sizeof(low) - 1; i++) low[i] = (char)tolower((unsigned char)name[i]);
	low[i] = '\0';
	return strstr(low, "bios") != NULL || strncmp(low, "scph", 4) == 0 || strcmp(low, "disksys.rom") == 0;
}

static int hasRoms(char* dir_name) {
	int has = 0;
	char emu_name[256];
	char rom_path[256];

	getEmuName(dir_name, emu_name);

	// check for emu pak
	if (!hasEmu(emu_name)) return has;

	// check for at least one non-hidden file (we're going to assume it's a rom)
	sprintf(rom_path, "%s/%s/", ROMS_PATH, dir_name);
	DIR *dh = opendir(rom_path);
	if (dh!=NULL) {
		struct dirent *dp;
		while((dp = readdir(dh)) != NULL) {
			if (hide(dp->d_name) || isBiosFile(dp->d_name)) continue;
			has = 1;
			break;
		}
		closedir(dh);
	}
	// if (!has) printf("No roms for %s!\n", dir_name);
	return has;
}

static int hasTools(void) {
	char tools_path[256];
    snprintf(tools_path, sizeof(tools_path), "%s/Tools/%s", SDCARD_PATH, PLATFORM);
	return exists(tools_path);
}

static Array* getRoms()
{
	Array* entries = Array_new();
    DIR* dh = opendir(ROMS_PATH);
    if (dh) {
        struct dirent* dp;
        char full_path[256];
        snprintf(full_path, sizeof(full_path), "%s/", ROMS_PATH);
        char* tmp = full_path + strlen(full_path);

        Array* emus = Array_new();
        while ((dp = readdir(dh)) != NULL) {
            if (hide(dp->d_name)) continue;
            if (hasRoms(dp->d_name)) {
                strcpy(tmp, dp->d_name);
                Array_push(emus, Entry_new(full_path, ENTRY_DIR));
            }
        }
        closedir(dh); // Ensure directory is closed immediately after use

        EntryArray_sort(emus);
        Entry* prev_entry = NULL;
        for (int i = 0; i < emus->count; i++) {
            Entry* entry = emus->items[i];
            if (prev_entry && exactMatch(prev_entry->name, entry->name)) {
                Entry_free(entry);
                continue;
            }
            Array_push(entries, entry);
            prev_entry = entry;
        }
        Array_free(emus); // Only frees container, entries now owns the items
    }

	// Handle mapping logic
    char map_path[256];
    snprintf(map_path, sizeof(map_path), "%s/map.txt", ROMS_PATH);
    if (entries->count > 0 && exists(map_path)) {
        FILE* file = fopen(map_path, "r");
        if (file) {
            Hash* map = Hash_new();
            char line[256];

            while (fgets(line, sizeof(line), file)) {
                normalizeNewline(line);
                trimTrailingNewlines(line);
                if (strlen(line) == 0) continue; // Skip empty lines

                char* tmp = strchr(line, '\t');
                if (tmp) {
                    *tmp = '\0';
                    char* key = line;
                    char* value = tmp + 1;
                    Hash_set(map, key, strdup(value)); // Ensure strdup
                }
            }
            fclose(file);

            int resort = 0;
            for (int i = 0; i < entries->count; i++) {
                Entry* entry = entries->items[i];
                char* filename = strrchr(entry->path, '/') + 1;
                char* alias = Hash_get(map, filename);
                if (alias) {
                    free(entry->name);  // Free before overwriting
                    entry->name = strdup(alias);
                    resort = 1;
                }
            }
            if (resort) EntryArray_sort(entries);
            Hash_free(map);
        }
    }

	return entries;
}

static Array* getCollections(void)
{
	DIR* dh = opendir(COLLECTIONS_PATH);
	if (dh) {
		struct dirent* dp;
		char full_path[256];
		snprintf(full_path, sizeof(full_path), "%s/", COLLECTIONS_PATH);
		char* tmp = full_path + strlen(full_path);

		Array* collections = Array_new();
		while ((dp = readdir(dh)) != NULL) {
			if (hide(dp->d_name)) continue;
			strcpy(tmp, dp->d_name);
			Array_push(collections, Entry_new(full_path, ENTRY_DIR)); // Collections are fake directories
		}
		closedir(dh); // Close immediately after use
		EntryArray_sort(collections);
		return collections;
	}
	return NULL;
}

static Array* getQuickEntries(void) {
	Array* entries = Array_new();

	// We assume Menu_init was already called and populated this
	if (recents && recents->count)
		Array_push(entries, Entry_newNamed(FAUX_RECENT_PATH, ENTRY_DIR, "Recents"));

	if (hasCollections())
		Array_push(entries, Entry_new(COLLECTIONS_PATH, ENTRY_DIR));

	// Not sure we need this, its just a button press away (B)
	Array_push(entries, Entry_newNamed(ROMS_PATH, ENTRY_DIR, "Games"));

	// Add tools if applicable
    if (hasTools() && !simple_mode) {
		char tools_path[256];
		snprintf(tools_path, sizeof(tools_path), "%s/Tools/%s", SDCARD_PATH, PLATFORM);
        Array_push(entries, Entry_new(tools_path, ENTRY_DIR));
    }

	return entries;
}

static Array* getQuickToggles(void) {
	Array *entries = Array_new();

	Entry *settings = entryFromPakName("Settings");
	if (settings)
		Array_push(entries, settings);

	Entry *scraper = entryFromPakName("Scan & Scrape");
	if (scraper)
		Array_push(entries, scraper);

	Entry *wifidrop = entryFromPakName("Wi-Fi Drop");
	if (wifidrop)
		Array_push(entries, wifidrop);

	Entry *store = entryFromPakName("Pak Store");
	if (store)
		Array_push(entries, store);

	// quick actions
	if(WIFI_supported())
		Array_push(entries, Entry_new("Wifi", ENTRY_DIP));
	if(BT_supported())
		Array_push(entries, Entry_new("Bluetooth", ENTRY_DIP));
	if(PLAT_supportsDeepSleep() && !simple_mode)
		Array_push(entries, Entry_new("Sleep", ENTRY_DIP));
	Array_push(entries, Entry_new("Reboot", ENTRY_DIP));
	Array_push(entries, Entry_new("Poweroff", ENTRY_DIP));

	return entries;
}

static Array* getRoot(void) {
    Array* root = Array_new();

    if (hasRecents() && CFG_getShowRecents())
		Array_push(root, Entry_new(FAUX_RECENT_PATH, ENTRY_DIR));

	Array *entries = getRoms();

	// Handle collections
	if (hasCollections() && CFG_getShowCollections()) {
        if (entries->count) {
            Array_push(root, Entry_new(COLLECTIONS_PATH, ENTRY_DIR));
        } else { // No visible systems, promote collections to root
			Array *collections = getCollections();
			Array_yoink(entries, collections);
        }
    }

    // Move entries to root
	Array_yoink(root, entries);

	// Add tools if applicable
    if (hasTools() && CFG_getShowTools() && !simple_mode) {
		char tools_path[256];
		snprintf(tools_path, sizeof(tools_path), "%s/Tools/%s", SDCARD_PATH, PLATFORM);
        Array_push(root, Entry_new(tools_path, ENTRY_DIR));
    }

    return root;
}

static Entry* entryFromRecent(Recent* recent)
{
	if(!recent || !recent->available)
		return NULL;

	char sd_path[256];
	sprintf(sd_path, "%s%s", SDCARD_PATH, recent->path);
	int type = suffixMatch(".pak", sd_path) ? ENTRY_PAK : ENTRY_ROM; // ???
	Entry* entry = Entry_new(sd_path, type);
	if (recent->alias) {
		free(entry->name);
		entry->name = strdup(recent->alias);
	}
	return entry;
}

static Array* getRecents(void) {
	Array* entries = Array_new();
	for (int i=0; i<recents->count; i++) {
		Recent *recent = recents->items[i];
		Entry *entry = entryFromRecent(recent);
		if(entry)
			Array_push(entries, entry);
	}
	return entries;
}

static Array* getFavorites(void) {
	Array* entries = Array_new();
	int n = BrickedUI_getFavoriteCount();
	for (int i = 0; i < n; i++) {
		const char* fp = BrickedUI_getFavoritePath(i);
		if (fp && exists((char*)fp)) {
			int type = suffixMatch(".pak", (char*)fp) ? ENTRY_PAK : ENTRY_ROM;
			Array_push(entries, Entry_new((char*)fp, type));
		}
	}
	EntryArray_sort(entries);
	return entries;
}

static Array* getPlaying(void) {
	Array* entries = Array_new();
	int n = BrickedUI_getStatusCount(BRICKED_STATUS_PLAYING);
	for (int i = 0; i < n; i++) {
		const char* fp = BrickedUI_getStatusPathByTag(BRICKED_STATUS_PLAYING, i);
		if (fp && exists((char*)fp)) {
			Array_push(entries, Entry_new((char*)fp, ENTRY_ROM));
		}
	}
	EntryArray_sort(entries);
	return entries;
}

static Array* getBacklogBeaten(void) {
	Array* entries = Array_new();
	int nb = BrickedUI_getStatusCount(BRICKED_STATUS_BACKLOG);
	for (int i = 0; i < nb; i++) {
		const char* fp = BrickedUI_getStatusPathByTag(BRICKED_STATUS_BACKLOG, i);
		if (fp && exists((char*)fp)) {
			Array_push(entries, Entry_new((char*)fp, ENTRY_ROM));
		}
	}
	int nd = BrickedUI_getStatusCount(BRICKED_STATUS_BEATEN);
	for (int i = 0; i < nd; i++) {
		const char* fp = BrickedUI_getStatusPathByTag(BRICKED_STATUS_BEATEN, i);
		if (fp && exists((char*)fp)) {
			Array_push(entries, Entry_new((char*)fp, ENTRY_ROM));
		}
	}
	return entries;
}

static void populateBrickedTools(BrickedSettingsState* cfg) {
	cfg->tool_count = 0;
	// Built-in BrickedUI Tools: Search, Surprise Me, Scan & Scrape, OTA Update
	snprintf(cfg->tool_names[cfg->tool_count], sizeof(cfg->tool_names[0]), "Search Library");
	snprintf(cfg->tool_paths[cfg->tool_count], sizeof(cfg->tool_paths[0]), "__BRICKED_SEARCH__");
	cfg->tool_count++;
	snprintf(cfg->tool_names[cfg->tool_count], sizeof(cfg->tool_names[0]), "Surprise Me!");
	snprintf(cfg->tool_paths[cfg->tool_count], sizeof(cfg->tool_paths[0]), "__BRICKED_RANDOM__");
	cfg->tool_count++;
	snprintf(cfg->tool_names[cfg->tool_count], sizeof(cfg->tool_names[0]), "Scan & Scrape");
	snprintf(cfg->tool_paths[cfg->tool_count], sizeof(cfg->tool_paths[0]), "__BRICKED_SCRAPER__");
	cfg->tool_count++;
	snprintf(cfg->tool_names[cfg->tool_count], sizeof(cfg->tool_names[0]), "Check for Update");
	snprintf(cfg->tool_paths[cfg->tool_count], sizeof(cfg->tool_paths[0]), "__BRICKED_OTA__");
	cfg->tool_count++;

	char tools_dir[256];
	snprintf(tools_dir, sizeof(tools_dir), "%s/Tools/%s", SDCARD_PATH, PLATFORM);
	DIR* dh = opendir(tools_dir);
	if (dh) {
		struct dirent* dp;
		while ((dp = readdir(dh)) != NULL && cfg->tool_count < BRICKED_SCAN_MAX) {
			if (hide(dp->d_name) || !suffixMatch(".pak", dp->d_name)) continue;
			if (strcmp(dp->d_name, "Scan & Scrape.pak") == 0) continue;
			char full[256];
			snprintf(full, sizeof(full), "%s/%s", tools_dir, dp->d_name);
			int dup = 0;
			for (int j = 0; j < cfg->tool_count; j++) if (strcmp(cfg->tool_paths[j], full) == 0) dup = 1;
			if (dup) continue;
			char disp[64];
			getDisplayName(full, disp);
			snprintf(cfg->tool_names[cfg->tool_count], sizeof(cfg->tool_names[0]), "%.47s", disp);
			snprintf(cfg->tool_paths[cfg->tool_count], sizeof(cfg->tool_paths[0]), "%s", full);
			cfg->tool_count++;
		}
		closedir(dh);
	}
}

static Array* getCollection(char* path) {
	Array* entries = Array_new();
	FILE* file = fopen(path, "r");
	if (file) {
		char line[256];
		while (fgets(line,256,file)!=NULL) {
			normalizeNewline(line);
			trimTrailingNewlines(line);
			if (strlen(line)==0) continue; // skip empty lines

			char sd_path[256];
			sprintf(sd_path, "%s%s", SDCARD_PATH, line);
			if (exists(sd_path)) {
				int type = suffixMatch(".pak", sd_path) ? ENTRY_PAK : ENTRY_ROM; // ???
				Array_push(entries, Entry_new(sd_path, type));

				// char emu_name[256];
				// getEmuName(sd_path, emu_name);
				// if (hasEmu(emu_name)) {
					// Array_push(entries, Entry_new(sd_path, ENTRY_ROM));
				// }
			}
		}
		fclose(file);
	}
	return entries;
}
static Array* getDiscs(char* path){

	// TODO: does path have SDCARD_PATH prefix?

	Array* entries = Array_new();

	char base_path[256];
	strcpy(base_path, path);
	char* tmp = strrchr(base_path, '/') + 1;
	tmp[0] = '\0';

	// TODO: limit number of discs supported (to 9?)
	FILE* file = fopen(path, "r");
	if (file) {
		char line[256];
		int disc = 0;
		while (fgets(line,256,file)!=NULL) {
			normalizeNewline(line);
			trimTrailingNewlines(line);
			if (strlen(line)==0) continue; // skip empty lines

			char disc_path[256];
			sprintf(disc_path, "%s%s", base_path, line);

			if (exists(disc_path)) {
				disc += 1;
				Entry* entry = Entry_new(disc_path, ENTRY_ROM);
				free(entry->name);
				char name[16];
				sprintf(name, "Disc %i", disc);
				entry->name = strdup(name);
				Array_push(entries, entry);
			}
		}
		fclose(file);
	}
	return entries;
}
static int getFirstDisc(char* m3u_path, char* disc_path) { // based on getDiscs() natch
	int found = 0;

	char base_path[256];
	strcpy(base_path, m3u_path);
	char* tmp = strrchr(base_path, '/') + 1;
	tmp[0] = '\0';

	FILE* file = fopen(m3u_path, "r");
	if (file) {
		char line[256];
		while (fgets(line,256,file)!=NULL) {
			normalizeNewline(line);
			trimTrailingNewlines(line);
			if (strlen(line)==0) continue; // skip empty lines

			sprintf(disc_path, "%s%s", base_path, line);

			if (exists(disc_path)) found = 1;
			break;
		}
		fclose(file);
	}
	return found;
}

static void addEntries(Array* entries, char* path) {
	DIR *dh = opendir(path);
	if (dh!=NULL) {
		struct dirent *dp;
		char* tmp;
		char full_path[256];
		sprintf(full_path, "%s/", path);
		tmp = full_path + strlen(full_path);
		while((dp = readdir(dh)) != NULL) {
			if (hide(dp->d_name)) continue;
			if (prefixMatch(ROMS_PATH, path) && isBiosFile(dp->d_name)) continue;
			strcpy(tmp, dp->d_name);
			int is_dir = dp->d_type==DT_DIR;
			int type;
			if (is_dir) {
				// TODO: this should make sure launch.sh exists
				if (suffixMatch(".pak", dp->d_name)) {
					type = ENTRY_PAK;
				}
				else {
					type = ENTRY_DIR;
				}
			}
			else {
				if (prefixMatch(COLLECTIONS_PATH, full_path)) {
					type = ENTRY_DIR; // :shrug:
				}
				else {
					type = ENTRY_ROM;
				}
			}
			Array_push(entries, Entry_new(full_path, type));
		}
		closedir(dh);
	}
}

static int isConsoleDir(char* path) {
	char* tmp;
	char parent_dir[256];
	strcpy(parent_dir, path);
	tmp = strrchr(parent_dir, '/');
	tmp[0] = '\0';

	return exactMatch(parent_dir, ROMS_PATH);
}

static Array* getEntries(char* path){
	Array* entries = Array_new();

	if (isConsoleDir(path)) { // top-level console folder, might collate
		char collated_path[256];
		strcpy(collated_path, path);
		char* tmp = strrchr(collated_path, '(');
		// 1 because we want to keep the opening parenthesis to avoid collating "Game Boy Color" and "Game Boy Advance" into "Game Boy"
		// but conditional so we can continue to support a bare tag name as a folder name
		if (tmp) tmp[1] = '\0';

		DIR *dh = opendir(ROMS_PATH);
		if (dh!=NULL) {
			struct dirent *dp;
			char full_path[256];
			sprintf(full_path, "%s/", ROMS_PATH);
			tmp = full_path + strlen(full_path);
			// while loop so we can collate paths, see above
			while((dp = readdir(dh)) != NULL) {
				if (hide(dp->d_name)) continue;
				if (dp->d_type!=DT_DIR) continue;
				strcpy(tmp, dp->d_name);

				if (!prefixMatch(collated_path, full_path)) continue;
				addEntries(entries, full_path);
			}
			closedir(dh);
		}
	}
	else addEntries(entries, path); // just a subfolder

	EntryArray_sort(entries);
	return entries;
}

///////////////////////////////////////

static void queueNext(char* cmd) {
	LOG_info("cmd: %s\n", cmd);
	putFile("/tmp/next", cmd);
	quit = 1;
}

// based on https://stackoverflow.com/a/31775567/145965
static int replaceString(char *line, const char *search, const char *replace) {
   char *sp; // start of pattern
   if ((sp = strstr(line, search)) == NULL) {
      return 0;
   }
   int count = 1;
   int sLen = strlen(search);
   int rLen = strlen(replace);
   if (sLen > rLen) {
      // move from right to left
      char *src = sp + sLen;
      char *dst = sp + rLen;
      while((*dst = *src) != '\0') { dst++; src++; }
   } else if (sLen < rLen) {
      // move from left to right
      int tLen = strlen(sp) - sLen;
      char *stop = sp + rLen;
      char *src = sp + sLen + tLen;
      char *dst = sp + rLen + tLen;
      while(dst >= stop) { *dst = *src; dst--; src--; }
   }
   memcpy(sp, replace, rLen);
   count += replaceString(sp + rLen, search, replace);
   return count;
}
static char* escapeSingleQuotes(char* str) {
	// why not call replaceString directly?
	// call points require the modified string be returned
	// but replaceString is recursive and depends on its
	// own return value (but does it need to?)
	replaceString(str, "'", "'\\''");
	return str;
}

///////////////////////////////////////

static void readyResumePath(char* rom_path, int type) {
	char* tmp;
	can_resume = 0;
	has_preview = 0;
	char path[256];
	strcpy(path, rom_path);

	if (!prefixMatch(ROMS_PATH, path)) return;

	char auto_path[256];
	if (type==ENTRY_DIR) {
		if (!hasCue(path, auto_path)) { // no cue?
			tmp = strrchr(auto_path, '.') + 1; // extension
			strcpy(tmp, "m3u"); // replace with m3u
			if (!exists(auto_path)) return; // no m3u
		}
		strcpy(path, auto_path); // cue or m3u if one exists
	}

	if (!suffixMatch(".m3u", path)) {
		char m3u_path[256];
		if (hasM3u(path, m3u_path)) {
			// change path to m3u path
			strcpy(path, m3u_path);
		}
	}

	char emu_name[256];
	getEmuName(path, emu_name);

	char rom_file[256];
	tmp = strrchr(path, '/') + 1;
	strcpy(rom_file, tmp);

	sprintf(slot_path, "%s/.minui/%s/%s.txt", SHARED_USERDATA_PATH, emu_name, rom_file); // /.userdata/.minui/<EMU>/<romname>.ext.txt
	can_resume = exists(slot_path);

	// slot_path contains a single integer representing the last used slot
	if (can_resume) {
		char slot[16];
		getFile(slot_path, slot, 16);
		int s = atoi(slot);
		sprintf(preview_path, "%s/.minui/%s/%s.%0d.bmp", SHARED_USERDATA_PATH, emu_name, rom_file, s); // /.userdata/.minui/<EMU>/<romname>.ext.<n>.bmp
		has_preview = exists(preview_path);
	}
}
static void readyResume(Entry* entry) {
	readyResumePath(entry->path, entry->type);
}

static void saveLast(char* path);
static void loadLast(void);

static int autoResume(void) {
	// NOTE: bypasses recents

	if (!exists(AUTO_RESUME_PATH)) return 0;

	char path[256];
	getFile(AUTO_RESUME_PATH, path, 256);
	unlink(AUTO_RESUME_PATH);
	sync();

	// make sure rom still exists
	char sd_path[256];
	sprintf(sd_path, "%s%s", SDCARD_PATH, path);
	if (!exists(sd_path)) return 0;

	// make sure emu still exists
	char emu_name[256];
	getEmuName(sd_path, emu_name);

	char emu_path[256];
	getEmuPath(emu_name, emu_path);

	if (!exists(emu_path)) return 0;

	// putFile(LAST_PATH, FAUX_RECENT_PATH); // saveLast() will crash here because top is NULL

	char act[272];
	sprintf(act, "gametimectl.elf start '%s' >/dev/null 2>&1 &", escapeSingleQuotes(sd_path));
	system(act);

	char cmd[256];
	// dont escape sd_path again because it was already escaped for gametimectl and function modifies input str aswell
	sprintf(cmd, "'%s' '%s'", escapeSingleQuotes(emu_path), sd_path);
	putInt(RESUME_SLOT_PATH, AUTO_RESUME_SLOT);
	queueNext(cmd);
	return 1;
}

static void openPak(char* path) {
#ifdef BRICKED_EMBEDDED_MINARCH
	Minarch_unloadPausedGame(1);
#endif
	BrickedUI_audioQuit();
	saveLast(path);

	char cmd[256];
	sprintf(cmd, "'%s/launch.sh'", escapeSingleQuotes(path));
	queueNext(cmd);
}

// Run the action bound to a user-assignable button (0 == FN1, 1 == FN2).
// Returns 1 if something was launched.
static int runFnAction(int index) {
	const char* action = CFG_getFnAction(index);
	if (!action || !action[0]) return 0; // unassigned

	// only "launch a Tools pak" exists so far; ignore kinds we don't know so a card
	// configured on a newer build just does nothing here instead of misfiring
	size_t prefix_len = strlen(FN_ACTION_PAK_PREFIX);
	if (strncmp(action, FN_ACTION_PAK_PREFIX, prefix_len)!=0) return 0;

	const char* rel = action + prefix_len;
	if (!rel[0]) return 0;

	char pak_path[256];
	snprintf(pak_path, sizeof(pak_path), "%s/Tools/%s/%s", SDCARD_PATH, PLATFORM, rel);

	char launch_path[256];
	snprintf(launch_path, sizeof(launch_path), "%s/launch.sh", pak_path);
	if (!exists(launch_path)) return 0; // stale binding, eg. the pak was deleted

	// unlike openPak() we save where the user *is*, not the pak itself, so exiting
	// the pak comes back to the same spot in the list
	if (top && top->entries->count>0) {
		Entry* entry = top->entries->items[top->selected];
		saveLast(entry->path);
	}

	char cmd[256];
	// NOTE: escapeSingleQuotes() modifies pak_path in place
	snprintf(cmd, sizeof(cmd), "'%s/launch.sh'", escapeSingleQuotes(pak_path));
	queueNext(cmd);
	return 1;
}
static int bricked_log_home_frame = 0; // timing log: report the first home frame after a game
#ifdef BRICKED_EMBEDDED_MINARCH
static int brickedResolveLibretroCore(const char* emu_launch_sh, char* core_out, size_t core_sz) {
	FILE* f = fopen(emu_launch_sh, "r");
	if (!f) return 0;
	int uses_minarch = 0;
	char emu_exe[128] = {0};
	char line[512];
	while (fgets(line, sizeof(line), f)) {
		if (strstr(line, "minarch.elf")) uses_minarch = 1;
		if (strncmp(line, "EMU_EXE=", 8) == 0) {
			const char* v = line + 8;
			while (*v == '"' || *v == '\'' || *v == ' ') v++;
			size_t j = 0;
			while (*v && *v != '"' && *v != '\'' && *v != '\n' && *v != '\r' && *v != ' ' && j + 1 < sizeof(emu_exe)) {
				emu_exe[j++] = *v++;
			}
			emu_exe[j] = '\0';
		}
	}
	fclose(f);
	if (!uses_minarch || !emu_exe[0]) return 0;

	// 1. Check inside the .pak directory first (EXTRAS cores like MGBA.pak/mgba_libretro.so)
	char pak_dir[256];
	snprintf(pak_dir, sizeof(pak_dir), "%s", emu_launch_sh);
	char* sl = strrchr(pak_dir, '/');
	if (sl) {
		*sl = '\0';
		snprintf(core_out, core_sz, "%s/%s_libretro.so", pak_dir, emu_exe);
		if (exists(core_out)) return 1;
	}
	// 2. Check CORES_PATH (stock cores like gpsp_libretro.so)
	const char* cdir = getenv("CORES_PATH");
	if (!cdir || !cdir[0]) cdir = SYSTEM_PATH "/cores";
	snprintf(core_out, core_sz, "%s/%s_libretro.so", cdir, emu_exe);
	if (exists(core_out)) return 1;
	return 0;
}
#endif

static void openRom(char* path, char* last) {
	LOG_info("openRom(%s,%s)\n", path, last);

	char sd_path[256];
	strcpy(sd_path, path);

	char m3u_path[256];
	int has_m3u = hasM3u(sd_path, m3u_path);

	char recent_path[256];
	strcpy(recent_path, has_m3u ? m3u_path : sd_path);

	if (has_m3u && suffixMatch(".m3u", sd_path)) {
		getFirstDisc(m3u_path, sd_path);
	}

	char emu_name[256];
	getEmuName(sd_path, emu_name);

	int explicit_slot = -1;
	if (bricked_resume_slot >= 0) {
		explicit_slot = bricked_resume_slot;
		putInt(RESUME_SLOT_PATH, bricked_resume_slot);
		bricked_resume_slot = -1;
		should_resume = 0;
	}
	else if (should_resume) {
		char slot[16];
		getFile(slot_path, slot, 16);
		explicit_slot = atoi(slot);
		putFile(RESUME_SLOT_PATH, slot);
		should_resume = 0;

		if (has_m3u) {
			char rom_file[256];
			strcpy(rom_file, strrchr(m3u_path, '/') + 1);

			// get disc for state
			char disc_path_path[256];
			sprintf(disc_path_path, "%s/.minui/%s/%s.%s.txt", SHARED_USERDATA_PATH, emu_name, rom_file, slot);

			if (exists(disc_path_path)) {
				// switch to disc path
				char disc_path[256];
				getFile(disc_path_path, disc_path, 256);
				if (disc_path[0]=='/') strcpy(sd_path, disc_path); // absolute
				else { // relative
					strcpy(sd_path, m3u_path);
					char* tmp = strrchr(sd_path, '/') + 1;
					strcpy(tmp, disc_path);
				}
			}
		}
	}
	else putInt(RESUME_SLOT_PATH,8); // resume hidden default state

	char emu_path[256];
	getEmuPath(emu_name, emu_path);

	// Smart Playing auto-tag: untagged games automatically become Playing when launched
	if (BrickedUI_getStatusTag(sd_path) == BRICKED_STATUS_NONE) {
		BrickedUI_setStatusTag(sd_path, BRICKED_STATUS_PLAYING);
	}
	addRecent(recent_path, recent_alias); // yiiikes
	saveLast(last==NULL ? sd_path : last);

#ifdef BRICKED_EMBEDDED_MINARCH
	{
		char core_path[256];
		if (brickedResolveLibretroCore(emu_path, core_path, sizeof(core_path))) {
			// Per-game GBA core override (1=mGBA, 2=gpSP)
			if (exactMatch(emu_name, "GBA") || exactMatch(emu_name, "MGBA")) {
				int ov = BrickedUI_getCoreOverride(sd_path);
				if (ov == 1) {
					const char* cands[3] = {
						SDCARD_PATH "/Emus/" PLATFORM "/MGBA.pak/mgba_libretro.so",
						PAKS_PATH "/Emus/MGBA.pak/mgba_libretro.so",
						SYSTEM_PATH "/cores/mgba_libretro.so"
					};
					for (int k = 0; k < 3; k++) { if (exists((char*)cands[k])) { snprintf(core_path, sizeof(core_path), "%s", cands[k]); break; } }
				} else if (ov == 2) {
					const char* cands[3] = {
						PAKS_PATH "/Emus/GBA.pak/gpsp_libretro.so",
						SDCARD_PATH "/Emus/" PLATFORM "/GBA.pak/gpsp_libretro.so",
						SYSTEM_PATH "/cores/gpsp_libretro.so"
					};
					for (int k = 0; k < 3; k++) { if (exists((char*)cands[k])) { snprintf(core_path, sizeof(core_path), "%s", cands[k]); break; } }
				}
			}
			char sd_esc[256];
			snprintf(sd_esc, sizeof(sd_esc), "%s", sd_path);
			char act[272];
			sprintf(act, "gametimectl.elf start '%s' >/dev/null 2>&1 &", escapeSingleQuotes(sd_esc));
			system(act);

			// If resuming the live in-RAM paused game without an explicit Y-drawer slot, pass -1 for instant resume
			int in_ram_same = (Minarch_hasPausedGame() && exactMatch((char*)Minarch_getPausedRomPath(), sd_path));
			int pass_slot = in_ram_same ? ((explicit_slot >= 0 && explicit_slot < 8) ? explicit_slot : -1) : ((explicit_slot >= 0) ? explicit_slot : 8);

			BRK_timing("nextui handing off to minarch");
			int paused_in_ram = Minarch_launchOrResume(&screen, core_path, sd_path, emu_name, pass_slot);
			BRK_timing("back in nextui");
			bricked_log_home_frame = 1;
			// in-game "game switcher" shortcut (MENU+SELECT): open BrickedUI's switcher on return
			if (exists(GAME_SWITCHER_PERSIST_PATH)) {
				unlink(GAME_SWITCHER_PERSIST_PATH);
				bricked_switcher_open = 1;
				bricked_switcher_idx = 0;
			}
			system("gametimectl.elf stop_all >/dev/null 2>&1 &");

			if (paused_in_ram) {
				snprintf(bricked_suspended_rom, sizeof(bricked_suspended_rom), "%s", sd_path);
				if (bricked_suspended_surf) { SDL_FreeSurface(bricked_suspended_surf); bricked_suspended_surf = NULL; }
				bricked_just_shrunk = 1;
				bricked_just_exited = 0;
			} else {
				bricked_suspended_rom[0] = '\0';
				if (bricked_suspended_surf) { SDL_FreeSurface(bricked_suspended_surf); bricked_suspended_surf = NULL; }
				bricked_just_shrunk = 0;
				bricked_just_exited = 1;
			}
			startgame = 0;
			bricked_cache_dirty = 1;
			BrickedUI_clearSlotCache();
			dirty = 1;
			return;
		}
		// Non-libretro standalone emulator: flush any paused RAM game before handing off process
		Minarch_unloadPausedGame(1);
	}
#endif

	// handing off to another process: let the launch sound finish, then free the device
	BrickedUI_audioQuitAfterDrain(150);

	// NOTE: escapeSingleQuotes() modifies the passed string
	// so we need to save the path before we call that
	char act[272];
	sprintf(act, "gametimectl.elf start '%s' >/dev/null 2>&1 &", escapeSingleQuotes(sd_path));
	system(act);
	char cmd[256];
	// dont escape sd_path again because it was already escaped for gametimectl and function modifies input str aswell
	sprintf(cmd, "'%s' '%s'", escapeSingleQuotes(emu_path), sd_path);
	queueNext(cmd);
}

static bool isDirectSubdirectory(const Directory* parent, const char* child_path) {
    const char* parent_path = parent->path;

    size_t parent_len = strlen(parent_path);
    size_t child_len = strlen(child_path);

    // Child must be longer than parent to be a subdirectory
    if (child_len <= parent_len || strncmp(child_path, parent_path, parent_len) != 0) {
        return false;
    }

    // Next char after parent path must be '/'
    if (child_path[parent_len] != '/') return false;

    // Walk through the child path after parent, skipping PLATFORM segments
    const char* cursor = child_path + parent_len + 1; // skip the slash

    int levels = 0;
    while (*cursor) {
        const char* next = strchr(cursor, '/');
        size_t segment_len = next ? (size_t)(next - cursor) : strlen(cursor);

        if (segment_len == 0) break;

        // Copy segment into a buffer to compare
        char segment[PATH_MAX];
        if (segment_len >= PATH_MAX) return false;
        strncpy(segment, cursor, segment_len);
        segment[segment_len] = '\0';

        // Count level only if it's not PLATFORM
        if (strcmp(segment, PLATFORM) != 0 && strcmp(segment, "Roms") != 0) {
            levels++;
        }

        if (!next) break;
        cursor = next + 1;
    }

    return (levels == 1);  // exactly one meaningful level deeper
}

Array* pathToStack(const char* path) {
	Array* array = Array_new();

	if (!path || strlen(path) == 0) return array;

	if (!prefixMatch(SDCARD_PATH, path)) return array;

	// Always include root directory
	Directory* root_dir = Directory_new(SDCARD_PATH, 0);
	root_dir->start = 0;
	root_dir->end = (root_dir->entries->count < MAIN_ROW_COUNT) ? root_dir->entries->count : MAIN_ROW_COUNT;
	Array_push(array, root_dir);

	if (exactMatch(path, SDCARD_PATH)) return array;

	char temp_path[PATH_MAX];
	strcpy(temp_path, SDCARD_PATH);
	size_t current_len = strlen(SDCARD_PATH);

	const char* cursor = path + current_len;
	if (*cursor == '/') cursor++;

	while (*cursor) {
		const char* next = strchr(cursor, '/');
		size_t segment_len = next ? (size_t)(next - cursor) : strlen(cursor);
		if (segment_len == 0 || segment_len >= PATH_MAX) break;

		char segment[PATH_MAX];
		strncpy(segment, cursor, segment_len);
		segment[segment_len] = '\0';

		// Append '/' if needed
		if (temp_path[current_len - 1] != '/') {
			if (current_len + 1 >= PATH_MAX) break;
			temp_path[current_len++] = '/';
			temp_path[current_len] = '\0';
		}

		// Append segment
		if (current_len + segment_len >= PATH_MAX) break;
		strcat(temp_path, segment);
		current_len += segment_len;

		if (strcmp(segment, PLATFORM) == 0) {
			// Merge with previous directory
			if (array->count > 0) {
				// Remove the previous directory
				Directory* last = (Directory*)array->items[array->count - 1];
				Array_pop(array);
				Directory_free(last); // assuming you have a Directory_free

				// Replace with updated one using combined path
				Directory* merged = Directory_new(temp_path, 0);
				merged->start = 0;
				merged->end = (merged->entries->count < MAIN_ROW_COUNT) ? merged->entries->count : MAIN_ROW_COUNT;
				Array_push(array, merged);
			}
		} else {
			Directory* dir = Directory_new(temp_path, 0);
			dir->start = 0;
			dir->end = (dir->entries->count < MAIN_ROW_COUNT) ? dir->entries->count : MAIN_ROW_COUNT;
			Array_push(array, dir);
		}

		if (!next) break;
		cursor = next + 1;
	}

	return array;
}

static void openDirectory(char* path, int auto_launch) {
	char auto_path[256];
	if (hasCue(path, auto_path) && auto_launch) {
		openRom(auto_path, path);
		return;
	}

	char m3u_path[256];
	strcpy(m3u_path, auto_path);
	char* tmp = strrchr(m3u_path, '.') + 1; // extension
	strcpy(tmp, "m3u"); // replace with m3u
	if (exists(m3u_path) && auto_launch) {
		auto_path[0] = '\0';
		if (getFirstDisc(m3u_path, auto_path)) {
			openRom(auto_path, path);
			return;
		}
		// TODO: doesn't handle empty m3u files
	}

	// If this is the exact same directory for some reason, just return.
	if(top && strcmp(top->path, path) == 0)
		return;

	// If this path is a direct subdirectory of top, push it on top of the stack
	// If it isnt, we need to recreate the stack to keep navigation consistent
	if(!top || isDirectSubdirectory(top, path)) {
		int selected = 0;
		int start = 0;
		int end = 0;
		if (top && top->entries->count>0) {
			if (restore_depth==stack->count && top->selected==restore_relative) {
				selected = restore_selected;
				start = restore_start;
				end = restore_end;
			}
		}

		top = Directory_new(path, selected);
		top->start = start;
		top->end = end ? end : ((top->entries->count<MAIN_ROW_COUNT) ? top->entries->count : MAIN_ROW_COUNT);

		Array_push(stack, top);
	}
	else {
		// keep a copy of path, which might be a reference into stack which is about to be freed
		char temp_path[256];
		strcpy(temp_path, path);

		// construct a fresh stack by walking upwards until SDCARD_ROOT
		DirectoryArray_free(stack);

		stack = pathToStack(temp_path);
		top = stack->items[stack->count - 1];
	}
}

static void closeDirectory(void) {
	restore_selected = top->selected;
	restore_start = top->start;
	restore_end = top->end;
	DirectoryArray_pop(stack);
	restore_depth = stack->count;
	top = stack->items[stack->count-1];
	restore_relative = top->selected;
}

static void cleanupImageLoaderPool(void); // Forward declaration

static void toggleQuick(Entry* self)
{
	if(!self)
		return;

	if(!strcmp(self->name, "Wifi")) {
		WIFI_enable(!WIFI_enabled());
	}
	else if(!strcmp(self->name, "Bluetooth")) {
		BT_enable(!BT_enabled());
	}
	else if(!strcmp(self->name, "Sleep")) {
		PWR_sleep();
	}
	else if(!strcmp(self->name, "Reboot")) {
#ifdef BRICKED_EMBEDDED_MINARCH
		Minarch_unloadPausedGame(1);
#endif
		cleanupImageLoaderPool();  // Stop worker threads before SDL cleanup
		PWR_powerOff(1);
	}
	else if(!strcmp(self->name, "Poweroff")) {
#ifdef BRICKED_EMBEDDED_MINARCH
		Minarch_unloadPausedGame(1);
#endif
		cleanupImageLoaderPool();  // Stop worker threads before SDL cleanup
		PWR_powerOff(0);
	}
}

static void Entry_open(Entry* self) {
	recent_alias = self->name;  // yiiikes
	if (self->type==ENTRY_ROM) {
		startgame = 1;
		char *last = NULL;
		if (prefixMatch(COLLECTIONS_PATH, top->path)) {
			char* tmp;
			char filename[256];

			tmp = strrchr(self->path, '/');
			if (tmp) strcpy(filename, tmp+1);

			char last_path[256];
			sprintf(last_path, "%s/%s", top->path, filename);
			last = last_path;
		}
		openRom(self->path, last);
	}
	else if (self->type==ENTRY_PAK) {
		startgame = 1;
		openPak(self->path);
	}
	else if (self->type==ENTRY_DIR) {
		openDirectory(self->path, 1);
	}
	else if (self->type==ENTRY_DIP) {
		toggleQuick(self);
	}
}

///////////////////////////////////////

static void saveLast(char* path) {
	// special case for recently played
	if (exactMatch(top->path, FAUX_RECENT_PATH)) {
		// NOTE: that we don't have to save the file because
		// your most recently played game will always be at
		// the top which is also the default selection
		path = FAUX_RECENT_PATH;
	}
	putFile(LAST_PATH, path);
}
static void loadLast(void) { // call after loading root directory
	if (!exists(LAST_PATH)) return;

	char last_path[256];
	getFile(LAST_PATH, last_path, 256);

	char full_path[256];
	strcpy(full_path, last_path);

	char* tmp;
	char filename[256];
	tmp = strrchr(last_path, '/');
	if (tmp) strcpy(filename, tmp);

	Array* last = Array_new();
	while (!exactMatch(last_path, SDCARD_PATH)) {
		Array_push(last, strdup(last_path));

		char* slash = strrchr(last_path, '/');
		last_path[(slash-last_path)] = '\0';
	}

	while (last->count>0) {
		char* path = Array_pop(last);
		if (!exactMatch(path, ROMS_PATH)) { // romsDir is effectively root as far as restoring state after a game
			char collated_path[256];
			collated_path[0] = '\0';
			if (suffixMatch(")", path) && isConsoleDir(path)) {
				strcpy(collated_path, path);
				tmp = strrchr(collated_path, '(');
				if (tmp) tmp[1] = '\0'; // 1 because we want to keep the opening parenthesis to avoid collating "Game Boy Color" and "Game Boy Advance" into "Game Boy"
			}

			for (int i=0; i<top->entries->count; i++) {
				Entry* entry = top->entries->items[i];

				// NOTE: strlen() is required for collated_path, '\0' wasn't reading as NULL for some reason
				if (exactMatch(entry->path, path) || (strlen(collated_path) && prefixMatch(collated_path, entry->path)) || (prefixMatch(COLLECTIONS_PATH, full_path) && suffixMatch(filename, entry->path))) {
					top->selected = i;
					if (i>=top->end) {
						top->start = i;
						top->end = top->start + MAIN_ROW_COUNT;
						if (top->end>top->entries->count) {
							top->end = top->entries->count;
							top->start = top->end - MAIN_ROW_COUNT;
						}
					}
					if (last->count==0 && !exactMatch(entry->path, FAUX_RECENT_PATH) && !(!exactMatch(entry->path, COLLECTIONS_PATH) && prefixMatch(COLLECTIONS_PATH, entry->path))) break; // don't show contents of auto-launch dirs

					if (entry->type==ENTRY_DIR) {
						openDirectory(entry->path, 0);
						break;
					}
				}
			}
		}
		free(path); // we took ownership when we popped it
	}

	StringArray_free(last);

	if (top->selected >= 0 && top->selected < top->entries->count) {
		Entry *selected_entry = top->entries->items[top->selected];
		readyResume(selected_entry);
	}
}

///////////////////////////////////////

static void QuickMenu_init(void) {
	quick = getQuickEntries();
	quickActions = getQuickToggles();
}
static void QuickMenu_quit(void) {
	EntryArray_free(quick);
	EntryArray_free(quickActions);
}

static void Menu_init(void) {
	stack = Array_new(); // array of open Directories
	recents = Array_new();

	openDirectory(SDCARD_PATH, 0);
	loadLast(); // restore state when available

	QuickMenu_init(); // needs Menu_init
}
static void Menu_quit(void) {
	RecentArray_free(recents);
	DirectoryArray_free(stack);

	QuickMenu_quit();
}

///////////////////////////////////////

// dirty declared above openRom()
static int previous_row = 0;
static int previous_depth = 0;

///////////////////////////////////////

enum {
	ANIM_NONE = 0,
	SLIDE_LEFT = 1,
	SLIDE_RIGHT = 2,
};

typedef void (*BackgroundLoadedCallback)(SDL_Surface* surface);

typedef struct {
    char imagePath[MAX_PATH];
    BackgroundLoadedCallback callback;
    void* userData;
} LoadBackgroundTask;

typedef struct finishedTask {
	int startX;
	int targetX;
	int startY;
	int targetY;
	int targetTextY;
	int move_y;
	int move_w;
	int move_h;
	int frames;
	int done;
	void* userData;
	  char *entry_name;
	SDL_Rect dst;
} finishedTask;

typedef void (*AnimTaskCallback)(finishedTask *task);
typedef struct AnimTask {
	int startX;
	int targetX;
	int startY;
	int targetY;
	int targetTextY;
	int move_w;
	int move_h;
	int frames;
	AnimTaskCallback callback;
	void* userData;
	 char *entry_name;
	SDL_Rect dst;
} AnimTask;

typedef struct TaskNode {
    LoadBackgroundTask* task;
    struct TaskNode* next;
} TaskNode;
typedef struct AnimTaskNode {
	AnimTask* task;
    struct AnimTaskNode* next;
} AnimTaskNode;

static TaskNode* taskBGQueueHead = NULL;
static TaskNode* taskBGQueueTail = NULL;
static TaskNode* taskThumbQueueHead = NULL;
static TaskNode* taskThumbQueueTail = NULL;
static AnimTaskNode* animTaskQueueHead = NULL;
static AnimTaskNode* animTtaskQueueTail = NULL;
static SDL_mutex* bgqueueMutex = NULL;
static SDL_mutex* thumbqueueMutex = NULL;
static SDL_mutex* animqueueMutex = NULL;
static SDL_cond* bgqueueCond = NULL;
static SDL_cond* thumbqueueCond = NULL;
static SDL_cond* animqueueCond = NULL;

static SDL_mutex* bgMutex = NULL;
static SDL_mutex* thumbMutex = NULL;
static SDL_mutex* animMutex = NULL;
static SDL_mutex* frameMutex = NULL;
static SDL_mutex* fontMutex = NULL;
static SDL_cond* flipCond = NULL;

static SDL_Thread* bgLoadThread = NULL;
static SDL_Thread* thumbLoadThread = NULL;
static SDL_Thread* animWorkerThread = NULL;

static SDL_atomic_t workerThreadsShutdown; // Flag to signal threads to exit (atomic for thread safety)

static SDL_Surface* folderbgbmp = NULL;
static SDL_Surface* thumbbmp = NULL;
// screen declared above openRom()
static SDL_Surface* globalpill = NULL;
static SDL_Surface* globalText = NULL;

static int had_thumb = 0;
static int ox;
static int oy;
static SDL_atomic_t animationDrawAtomic;
static SDL_atomic_t needDrawAtomic;

static inline void setAnimationDraw(int v) { SDL_AtomicSet(&animationDrawAtomic, v); }
static inline int getAnimationDraw(void) { return SDL_AtomicGet(&animationDrawAtomic); }
static inline void setNeedDraw(int v) { SDL_AtomicSet(&needDrawAtomic, v); }
static inline int getNeedDraw(void) { return SDL_AtomicGet(&needDrawAtomic); }

static void updatePillTextSurface(const char* entry_name, int move_w, SDL_Color text_color) {
	int crop_w = move_w - SCALE1(BUTTON_PADDING * 2);
	if (crop_w <= 0) return;

	SDL_LockMutex(fontMutex);
	SDL_Surface* tmp = TTF_RenderUTF8_Blended(font.large, entry_name, text_color);
	SDL_UnlockMutex(fontMutex);
	if (!tmp) return;

	SDL_Surface* converted = SDL_ConvertSurfaceFormat(tmp, screen->format->format, 0);
	SDL_FreeSurface(tmp);
	if (!converted) return;

	SDL_Rect crop_rect = { 0, 0, crop_w, converted->h };
	SDL_Surface* cropped = SDL_CreateRGBSurfaceWithFormat(
		0, crop_rect.w, crop_rect.h, screen->format->BitsPerPixel, screen->format->format
	);
	if (cropped) {
		SDL_BlitSurface(converted, &crop_rect, cropped, NULL);
	}
	SDL_FreeSurface(converted);
	if (!cropped) return;

	SDL_LockMutex(animMutex);
	if (globalText) SDL_FreeSurface(globalText);
	globalText = cropped;
	SDL_UnlockMutex(animMutex);
}
int folderbgchanged=0;
int thumbchanged=0;

// queue a new image load task :D
#define MAX_QUEUE_SIZE 1

int currentBGQueueSize = 0;
int currentThumbQueueSize = 0;
int currentAnimQueueSize = 0;

void enqueueBGTask(LoadBackgroundTask* task) {
	SDL_LockMutex(bgqueueMutex);
    TaskNode* node = (TaskNode*)malloc(sizeof(TaskNode));
    node->task = task;
    node->next = NULL;

    // If queue is full, drop the oldest task (head)
    if (currentBGQueueSize >= MAX_QUEUE_SIZE) {
        TaskNode* oldNode = taskBGQueueHead;
        if (oldNode) {
            taskBGQueueHead = oldNode->next;
            if (!taskBGQueueHead) {
                taskBGQueueTail = NULL;
            }
            if (oldNode->task) {
                free(oldNode->task);  // Only if task was malloc'd
            }
            free(oldNode);
            currentBGQueueSize--;
        }
    }

    // Enqueue the new task
    if (taskBGQueueTail) {
        taskBGQueueTail->next = node;
        taskBGQueueTail = node;
    } else {
        taskBGQueueHead = taskBGQueueTail = node;
    }

    currentBGQueueSize++;
    SDL_CondSignal(bgqueueCond);
    SDL_UnlockMutex(bgqueueMutex);
}
void enqueueThumbTask(LoadBackgroundTask* task) {
	SDL_LockMutex(thumbqueueMutex);
    TaskNode* node = (TaskNode*)malloc(sizeof(TaskNode));
    node->task = task;
    node->next = NULL;

    // If queue is full, drop the oldest task (head)
    if (currentThumbQueueSize >= MAX_QUEUE_SIZE) {
        TaskNode* oldNode = taskThumbQueueHead;
        if (oldNode) {
            taskThumbQueueHead = oldNode->next;
            if (!taskThumbQueueHead) {
                taskThumbQueueTail = NULL;
            }
            if (oldNode->task) {
                free(oldNode->task);  // Only if task was malloc'd
            }
            free(oldNode);
            currentThumbQueueSize--;
        }
    }

    // Enqueue the new task
    if (taskThumbQueueTail) {
        taskThumbQueueTail->next = node;
        taskThumbQueueTail = node;
    } else {
        taskThumbQueueHead = taskThumbQueueTail = node;
    }

    currentThumbQueueSize++;
    SDL_CondSignal(thumbqueueCond);
    SDL_UnlockMutex(thumbqueueMutex);
}

// Worker thread
int BGLoadWorker(void* unused) {
    while (!SDL_AtomicGet(&workerThreadsShutdown)) {
        SDL_LockMutex(bgqueueMutex);
        while (!taskBGQueueHead && !SDL_AtomicGet(&workerThreadsShutdown)) {
        	SDL_CondWait(bgqueueCond, bgqueueMutex);
        }
        if (SDL_AtomicGet(&workerThreadsShutdown)) {
            SDL_UnlockMutex(bgqueueMutex);
            break;
        }
        TaskNode* node = taskBGQueueHead;
        taskBGQueueHead = node->next;
        if (!taskBGQueueHead) taskBGQueueTail = NULL;
        SDL_UnlockMutex(bgqueueMutex);
		// give processor lil space in between queue items for other shit
		//SDL_Delay(100);
        LoadBackgroundTask* task = node->task;
        free(node);

        SDL_Surface* result = NULL;
        if (access(task->imagePath, F_OK) == 0) {
            SDL_Surface* image = IMG_Load(task->imagePath);
            if (image) {
                SDL_Surface* imageRGBA = SDL_ConvertSurfaceFormat(image, screen->format->format, 0);
                SDL_FreeSurface(image);
                result = imageRGBA;
            }
        }

        if (task->callback) {
			task->callback(result);
		}
        free(task);
		SDL_LockMutex(bgqueueMutex);
		if (!taskBGQueueHead) taskBGQueueTail = NULL;
		currentBGQueueSize--;  // <-- add this
		SDL_UnlockMutex(bgqueueMutex);
    }
    return 0;
}
int ThumbLoadWorker(void* unused) {
    while (!SDL_AtomicGet(&workerThreadsShutdown)) {
        SDL_LockMutex(thumbqueueMutex);
        while (!taskThumbQueueHead && !SDL_AtomicGet(&workerThreadsShutdown)) {
        	SDL_CondWait(thumbqueueCond, thumbqueueMutex);
        }
        if (SDL_AtomicGet(&workerThreadsShutdown)) {
            SDL_UnlockMutex(thumbqueueMutex);
            break;
        }
        TaskNode* node = taskThumbQueueHead;
        taskThumbQueueHead = node->next;
        if (!taskThumbQueueHead) taskThumbQueueTail = NULL;
        SDL_UnlockMutex(thumbqueueMutex);
		// give processor lil space in between queue items for other shit
		//SDL_Delay(100);
        LoadBackgroundTask* task = node->task;
        free(node);

        SDL_Surface* result = NULL;
        if (access(task->imagePath, F_OK) == 0) {
            SDL_Surface* image = IMG_Load(task->imagePath);
            if (image) {
                SDL_Surface* imageRGBA = SDL_ConvertSurfaceFormat(image, screen->format->format, 0);
                SDL_FreeSurface(image);
                result = imageRGBA;
            }
        }

        if (task->callback) {
			task->callback(result);
		}
        free(task);
		SDL_LockMutex(thumbqueueMutex);
		if (!taskThumbQueueHead) taskThumbQueueTail = NULL;
		currentThumbQueueSize--;  // <-- add this
		SDL_UnlockMutex(thumbqueueMutex);
    }
    return 0;
}

void startLoadFolderBackground(const char* imagePath, BackgroundLoadedCallback callback, void* userData) {
    LoadBackgroundTask* task = malloc(sizeof(LoadBackgroundTask));
    if (!task) return;

 	snprintf(task->imagePath, sizeof(task->imagePath), "%s", imagePath);
    task->callback = callback;
    task->userData = userData;
    enqueueBGTask(task);
}

void onBackgroundLoaded(SDL_Surface* surface) {
	SDL_LockMutex(bgMutex);
	folderbgchanged = 1;
	if (folderbgbmp) SDL_FreeSurface(folderbgbmp);
    if (!surface) {
		folderbgbmp = NULL;
		SDL_UnlockMutex(bgMutex);
		return;
	}
    folderbgbmp = surface;
	setNeedDraw(1);
	SDL_UnlockMutex(bgMutex);
}

void startLoadThumb(const char* thumbpath, BackgroundLoadedCallback callback, void* userData) {
    LoadBackgroundTask* task = malloc(sizeof(LoadBackgroundTask));
    if (!task) return;

    snprintf(task->imagePath, sizeof(task->imagePath), "%s", thumbpath);
    task->callback = callback;
    task->userData = userData;
    enqueueThumbTask(task);
}
void onThumbLoaded(SDL_Surface* surface) {
	SDL_LockMutex(thumbMutex);
	thumbchanged = 1;
	if (thumbbmp) SDL_FreeSurface(thumbbmp);
    if (!surface) {
		thumbbmp = NULL;
		SDL_UnlockMutex(thumbMutex);
		return;
	}


    thumbbmp = surface;
	int img_w = thumbbmp->w;
	int img_h = thumbbmp->h;
	double aspect_ratio = (double)img_h / img_w;
	int max_w = (int)(screen->w * CFG_getGameArtWidth());
	int max_h = (int)(screen->h * 0.6);
	int new_w = max_w;
	int new_h = (int)(new_w * aspect_ratio);

	if (new_h > max_h) {
		new_h = max_h;
		new_w = (int)(new_h / aspect_ratio);
	}

	GFX_ApplyRoundedCorners_8888(
		thumbbmp,
		&(SDL_Rect){0, 0, thumbbmp->w, thumbbmp->h},
		SCALE1((float)CFG_getThumbnailRadius() * ((float)img_w / (float)new_w))
	);
	setNeedDraw(1);
	SDL_UnlockMutex(thumbMutex);
}

SDL_Rect pillRect;
int pilltargetY =0;
int pilltargetTextY =0;
void animcallback(finishedTask *task) {
	SDL_LockMutex(animMutex);
	pillRect = task->dst;
	if(pillRect.w > 0 && pillRect.h > 0) {
		pilltargetY = +screen->w; // move offscreen
		if(task->done) {
			pilltargetY = task->targetY;
			pilltargetTextY = task->targetTextY;
		}
		setNeedDraw(1);
	}
	SDL_UnlockMutex(animMutex);
	setAnimationDraw(1);
}
bool frameReady = true;
bool pillanimdone = false;

int animWorker(void* unused) {
	  while (!SDL_AtomicGet(&workerThreadsShutdown)) {
 		SDL_LockMutex(animqueueMutex);
    while (!animTaskQueueHead && !SDL_AtomicGet(&workerThreadsShutdown)) {
        SDL_CondWait(animqueueCond, animqueueMutex);
    }
    if (SDL_AtomicGet(&workerThreadsShutdown)) {
        SDL_UnlockMutex(animqueueMutex);
        break;
    }
    AnimTaskNode* node = animTaskQueueHead;
    animTaskQueueHead = node->next;
    if (!animTaskQueueHead) animTtaskQueueTail = NULL;
		SDL_UnlockMutex(animqueueMutex);

    AnimTask* task = node->task;
		finishedTask* finaltask = (finishedTask*)malloc(sizeof(finishedTask));
		int total_frames = task->frames;
		for (int frame = 0; frame <= total_frames; frame++) {
			// Check for shutdown at start of each frame
			if (SDL_AtomicGet(&workerThreadsShutdown)) break;

			float t = (float)frame / total_frames;
			if (t > 1.0f) t = 1.0f;

			int current_x = task->startX + (int)((task->targetX - task->startX) * t);
			int current_y = task->startY + (int)(( task->targetY -  task->startY) * t);

			SDL_Rect moveDst = { current_x, current_y, task->move_w, task->move_h };
			finaltask->dst = moveDst;
			finaltask->entry_name = task->entry_name;
			finaltask->move_w = task->move_w;
			finaltask->move_h = task->move_h;
			finaltask->targetY = task->targetY;
			finaltask->targetTextY = task->targetTextY;
			finaltask->move_y = SCALE1(PADDING + task->targetY) + (task->targetTextY - task->targetY);
			finaltask->done = 0;
			if(frame >= total_frames) finaltask->done=1;
			task->callback(finaltask);
			SDL_LockMutex(frameMutex);
			while (!frameReady && !SDL_AtomicGet(&workerThreadsShutdown)) {
				SDL_CondWait(flipCond, frameMutex);
			}
			frameReady = false;
			SDL_UnlockMutex(frameMutex);

		}
		SDL_LockMutex(animqueueMutex);
		if (!animTaskQueueHead) animTtaskQueueTail = NULL;
		currentAnimQueueSize--;  // <-- add this
		SDL_UnlockMutex(animqueueMutex);

		SDL_LockMutex(animMutex);
		pillanimdone = true;
		free(finaltask);
		SDL_UnlockMutex(animMutex);
	}
}

void enqueueanmimtask(AnimTask* task) {
    AnimTaskNode* node = (AnimTaskNode*)malloc(sizeof(AnimTaskNode));
    node->task = task;
    node->next = NULL;

    SDL_LockMutex(animqueueMutex);
	pillanimdone = false;
    // If queue is full, drop the oldest task (head)
    if (currentAnimQueueSize >= 1) {
        AnimTaskNode* oldNode = animTaskQueueHead;
        if (oldNode) {
            animTaskQueueHead = oldNode->next;
            if (!animTaskQueueHead) {
                animTtaskQueueTail = NULL;
            }
            if (oldNode->task) {
                free(oldNode->task);  // Only if task was malloc'd
            }
            free(oldNode);
            currentAnimQueueSize--;
        }
    }

    // Enqueue the new task
    if (animTtaskQueueTail) {
        animTtaskQueueTail->next = node;
        animTtaskQueueTail = node;
    } else {
        animTaskQueueHead = animTtaskQueueTail = node;
    }

    currentAnimQueueSize++;
    SDL_CondSignal(animqueueCond);
    SDL_UnlockMutex(animqueueMutex);
}

void animPill(AnimTask *task) {
	task->callback = animcallback;
	enqueueanmimtask(task);
}

void initImageLoaderPool() {
	// Initialize shutdown flag to 0
	SDL_AtomicSet(&workerThreadsShutdown, 0);
	SDL_AtomicSet(&animationDrawAtomic, 1);
	SDL_AtomicSet(&needDrawAtomic, 0);

    thumbqueueMutex = SDL_CreateMutex();
    bgqueueMutex = SDL_CreateMutex();
    bgqueueCond = SDL_CreateCond();
    thumbqueueCond = SDL_CreateCond();
	bgMutex = SDL_CreateMutex();
	thumbMutex = SDL_CreateMutex();
	animMutex = SDL_CreateMutex();
	animqueueMutex = SDL_CreateMutex();
	animqueueCond = SDL_CreateCond();
	frameMutex = SDL_CreateMutex();
	fontMutex = SDL_CreateMutex();
	flipCond = SDL_CreateCond();

    bgLoadThread = SDL_CreateThread(BGLoadWorker, "BGLoadWorker", NULL);
    thumbLoadThread = SDL_CreateThread(ThumbLoadWorker, "ThumbLoadWorker", NULL);
	animWorkerThread = SDL_CreateThread(animWorker, "animWorker", NULL);
}

void cleanupImageLoaderPool() {
	// Signal all worker threads to exit (atomic set for thread safety)
	SDL_AtomicSet(&workerThreadsShutdown, 1);

	// Wake up all waiting threads
	if (bgqueueCond) SDL_CondSignal(bgqueueCond);
	if (thumbqueueCond) SDL_CondSignal(thumbqueueCond);
	if (animqueueCond) SDL_CondSignal(animqueueCond);
	if (flipCond) SDL_CondSignal(flipCond);  // Wake up animWorker if stuck waiting for frame flip

	// Wait for all worker threads to finish
	if (bgLoadThread) {
		SDL_WaitThread(bgLoadThread, NULL);
		bgLoadThread = NULL;
	}
	if (thumbLoadThread) {
		SDL_WaitThread(thumbLoadThread, NULL);
		thumbLoadThread = NULL;
	}
	if (animWorkerThread) {
		SDL_WaitThread(animWorkerThread, NULL);
		animWorkerThread = NULL;
	}

	// Small delay to ensure llvmpipe/OpenGL threads have completed any pending operations
	SDL_Delay(10);

	// Acquire and release each mutex before destroying to ensure no thread is in a critical section
	// This creates a memory barrier and ensures proper synchronization
	if (bgqueueMutex) { SDL_LockMutex(bgqueueMutex); SDL_UnlockMutex(bgqueueMutex); }
	if (thumbqueueMutex) { SDL_LockMutex(thumbqueueMutex); SDL_UnlockMutex(thumbqueueMutex); }
	if (animqueueMutex) { SDL_LockMutex(animqueueMutex); SDL_UnlockMutex(animqueueMutex); }
	if (bgMutex) { SDL_LockMutex(bgMutex); SDL_UnlockMutex(bgMutex); }
	if (thumbMutex) { SDL_LockMutex(thumbMutex); SDL_UnlockMutex(thumbMutex); }
	if (animMutex) { SDL_LockMutex(animMutex); SDL_UnlockMutex(animMutex); }
	if (frameMutex) { SDL_LockMutex(frameMutex); SDL_UnlockMutex(frameMutex); }
	if (fontMutex) { SDL_LockMutex(fontMutex); SDL_UnlockMutex(fontMutex); }

	// Destroy mutexes and condition variables
	if (bgqueueMutex) SDL_DestroyMutex(bgqueueMutex);
	if (thumbqueueMutex) SDL_DestroyMutex(thumbqueueMutex);
	if (animqueueMutex) SDL_DestroyMutex(animqueueMutex);
	if (bgMutex) SDL_DestroyMutex(bgMutex);
	if (thumbMutex) SDL_DestroyMutex(thumbMutex);
	if (animMutex) SDL_DestroyMutex(animMutex);
	if (frameMutex) SDL_DestroyMutex(frameMutex);
	if (fontMutex) SDL_DestroyMutex(fontMutex);

	if (bgqueueCond) SDL_DestroyCond(bgqueueCond);
	if (thumbqueueCond) SDL_DestroyCond(thumbqueueCond);
	if (animqueueCond) SDL_DestroyCond(animqueueCond);
	if (flipCond) SDL_DestroyCond(flipCond);

	// Set pointers to NULL after destruction
	bgqueueMutex = NULL;
	thumbqueueMutex = NULL;
	animqueueMutex = NULL;
	bgMutex = NULL;
	thumbMutex = NULL;
	animMutex = NULL;
	frameMutex = NULL;
	fontMutex = NULL;
	bgqueueCond = NULL;
	thumbqueueCond = NULL;
	animqueueCond = NULL;
	flipCond = NULL;
}
///////////////////////////////////////

static void loadBrickedSuspended(void) {
	bricked_suspended_rom[0] = '\0';
	bricked_suspended_shot[0] = '\0';
	if (bricked_suspended_surf) { SDL_FreeSurface(bricked_suspended_surf); bricked_suspended_surf = NULL; }
	if (!exists(BRICKED_SUSPENDED_PATH)) return;
	char rel_path[256];
	getFile(BRICKED_SUSPENDED_PATH, rel_path, sizeof(rel_path));
	trimTrailingNewlines(rel_path);
	if (!rel_path[0]) return;
	snprintf(bricked_suspended_rom, sizeof(bricked_suspended_rom), "%s%s", SDCARD_PATH, rel_path);
	if (!exists(bricked_suspended_rom)) {
		bricked_suspended_rom[0] = '\0';
		unlink(BRICKED_SUSPENDED_PATH);
		return;
	}
	readyResumePath(bricked_suspended_rom, ENTRY_ROM);
	if (has_preview && exists(preview_path)) {
		strncpy(bricked_suspended_shot, preview_path, sizeof(bricked_suspended_shot) - 1);
		SDL_Surface* bmp = IMG_Load(bricked_suspended_shot);
		if (bmp) {
			bricked_suspended_surf = SDL_ConvertSurfaceFormat(bmp, screen->format->format, 0);
			SDL_FreeSurface(bmp);
		}
	}
	bricked_just_shrunk = 1;
}

static void getBrickedDockRect(SDL_Rect* card, SDL_Rect* shot) {
	int shot_w = SCALE1(72); // exact 3:2 GBA thumbnail
	int shot_h = SCALE1(48);
	int pad = SCALE1(4);
	int hdr_h = SCALE1(12);
	card->w = shot_w + pad * 2;
	card->h = hdr_h + shot_h + pad * 2;
	card->x = screen->w - card->w - SCALE1(PADDING);
	card->y = screen->h - card->h - SCALE1(PADDING + PILL_SIZE + 4);
	shot->x = card->x + pad;
	shot->y = card->y + hdr_h + pad;
	shot->w = shot_w;
	shot->h = shot_h;
}

static void drawBrickedPausedDock(SDL_Surface* target) {
	if (!bricked_suspended_rom[0]) return;
	SDL_Rect card, shot;
	getBrickedDockRect(&card, &shot);
	SDL_FillRect(target, &card, SDL_MapRGBA(target->format, 28, 32, 38, 255));
	SDL_Rect hdr = { card.x + 2, card.y + 2, card.w - 4, SCALE1(11) };
	SDL_FillRect(target, &hdr, SDL_MapRGBA(target->format, 34, 160, 98, 255));
	SDL_LockMutex(fontMutex);
	SDL_Surface* lbl = TTF_RenderUTF8_Blended(font.tiny, "PAUSED", COLOR_WHITE);
	SDL_UnlockMutex(fontMutex);
	if (lbl) {
		SDL_BlitSurface(lbl, NULL, target, &(SDL_Rect){ hdr.x + SCALE1(6), hdr.y + (hdr.h - lbl->h) / 2 });
		SDL_FreeSurface(lbl);
	}
	if (bricked_suspended_surf) {
		SDL_BlitScaled(bricked_suspended_surf, NULL, target, &shot);
	} else {
		SDL_FillRect(target, &shot, SDL_MapRGBA(target->format, 16, 18, 22, 255));
	}
}

// ---------------------------------------------------------------------------
// Native Hammer Metal Box-Art Scraper (with instant B: Cancel & Keep)
// ---------------------------------------------------------------------------
typedef struct {
	char dir_path[256];
	char rom_name[256];
	char stem[256];
	char sys_name[64];
} BrickedScrapeItem;

typedef struct {
	BrickedScrapeItem* items;
	int total;
	int done;
	int scraped;
	int failed;
	volatile int cancel;
	volatile int finished;
	char status[64];
	char current[128];
	char last_saved_art[512];
	int  art_dirty;
	SDL_mutex* mtx;
} BrickedScrapeCtx;

static const char* brickedMapLibretroSystem(const char* emu, const char* dir_name) {
	if (emu && emu[0]) {
		if (strcasecmp(emu, "GBA") == 0 || strcasecmp(emu, "MGBA") == 0 || strcasecmp(emu, "GPSP") == 0) return "Nintendo - Game Boy Advance";
		if (strcasecmp(emu, "GB") == 0) return "Nintendo - Game Boy";
		if (strcasecmp(emu, "GBC") == 0) return "Nintendo - Game Boy Color";
		if (strcasecmp(emu, "NES") == 0 || strcasecmp(emu, "FC") == 0 || strcasecmp(emu, "FDS") == 0) return "Nintendo - Nintendo Entertainment System";
		if (strcasecmp(emu, "SNES") == 0 || strcasecmp(emu, "SFC") == 0) return "Nintendo - Super Nintendo Entertainment System";
		if (strcasecmp(emu, "MD") == 0 || strcasecmp(emu, "GEN") == 0 || strcasecmp(emu, "MEGADRIVE") == 0) return "Sega - Mega Drive - Genesis";
		if (strcasecmp(emu, "PS") == 0 || strcasecmp(emu, "PSX") == 0 || strcasecmp(emu, "PS1") == 0) return "Sony - PlayStation";
		if (strcasecmp(emu, "PCE") == 0 || strcasecmp(emu, "TG16") == 0) return "NEC - PC Engine - TurboGrafx 16";
		if (strcasecmp(emu, "GG") == 0) return "Sega - Game Gear";
		if (strcasecmp(emu, "SMS") == 0) return "Sega - Master System - Mark III";
		if (strcasecmp(emu, "N64") == 0) return "Nintendo - Nintendo 64";
		if (strcasecmp(emu, "NDS") == 0 || strcasecmp(emu, "DS") == 0) return "Nintendo - Nintendo DS";
		if (strcasecmp(emu, "NGP") == 0 || strcasecmp(emu, "NGPC") == 0) return "SNK - Neo Geo Pocket Color";
		if (strcasecmp(emu, "WS") == 0 || strcasecmp(emu, "WSC") == 0) return "Bandai - WonderSwan Color";
		if (strcasecmp(emu, "PICO") == 0 || strcasecmp(emu, "PICO8") == 0) return "PICO-8";
		if (strcasecmp(emu, "FBA") == 0 || strcasecmp(emu, "FBNEO") == 0 || strcasecmp(emu, "MAME") == 0 || strcasecmp(emu, "ARCADE") == 0) return "MAME";
	}
	if (dir_name && dir_name[0]) {
		char low[128];
		size_t i = 0;
		for (; dir_name[i] && i < sizeof(low) - 1; i++) low[i] = (char)tolower((unsigned char)dir_name[i]);
		low[i] = '\0';
		if (strstr(low, "advance") || strstr(low, "gba")) return "Nintendo - Game Boy Advance";
		if (strstr(low, "color") || strstr(low, "gbc")) return "Nintendo - Game Boy Color";
		if (strstr(low, "game boy") || strstr(low, "gameboy")) return "Nintendo - Game Boy";
		if (strstr(low, "super nintendo") || strstr(low, "snes") || strstr(low, "sfc")) return "Nintendo - Super Nintendo Entertainment System";
		if (strstr(low, "nes") || strstr(low, "famicom")) return "Nintendo - Nintendo Entertainment System";
		if (strstr(low, "playstation") || strstr(low, "psx") || strstr(low, "ps1")) return "Sony - PlayStation";
		if (strstr(low, "genesis") || strstr(low, "mega drive")) return "Sega - Mega Drive - Genesis";
		if (strstr(low, "game gear")) return "Sega - Game Gear";
		if (strstr(low, "master system")) return "Sega - Master System - Mark III";
		if (strstr(low, "nintendo 64") || strstr(low, "n64")) return "Nintendo - Nintendo 64";
		if (strstr(low, "nintendo ds") || strstr(low, "nds")) return "Nintendo - Nintendo DS";
		if (strstr(low, "pc engine") || strstr(low, "turbografx")) return "NEC - PC Engine - TurboGrafx 16";
	}
	return NULL;
}

static void brickedUrlEncode(const char* in, char* out, size_t out_sz) {
	size_t j = 0;
	for (size_t i = 0; in[i] && j + 4 < out_sz; i++) {
		unsigned char c = (unsigned char)in[i];
		// Libretro thumbnail convention replaces & * / : ` < > ? \ | with _
		if (c == '&' || c == '*' || c == '/' || c == ':' || c == '`' || c == '<' || c == '>' || c == '?' || c == '\\' || c == '|') c = '_';
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
			out[j++] = (char)c;
		} else {
			snprintf(out + j, out_sz - j, "%%%02X", c);
			j += 3;
		}
	}
	out[j] = '\0';
}

static int brickedHexVal(char c) {
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

static void brickedUrlDecode(const char* in, char* out, size_t out_sz) {
	size_t j = 0;
	for (size_t i = 0; in[i] && j + 1 < out_sz; i++) {
		if (in[i] == '%' && in[i + 1] && in[i + 2]) {
			int hi = brickedHexVal(in[i + 1]);
			int lo = brickedHexVal(in[i + 2]);
			if (hi >= 0 && lo >= 0) {
				out[j++] = (char)((hi << 4) | lo);
				i += 2;
				continue;
			}
		}
		out[j++] = in[i];
	}
	out[j] = '\0';
}

static void brickedShellEscape(const char* in, char* out, size_t out_sz) {
	size_t j = 0;
	for (size_t i = 0; in[i] && j + 5 < out_sz; i++) {
		if (in[i] == '\'') {
			out[j++] = '\''; out[j++] = '\\'; out[j++] = '\''; out[j++] = '\'';
		} else {
			out[j++] = in[i];
		}
	}
	out[j] = '\0';
}

static int brickedHttpDownload(const char* url, const char* out_path, int timeout_s, int use_curl) {
	char e_url[1024], e_out[640], cmd[2048];
	brickedShellEscape(url, e_url, sizeof(e_url));
	brickedShellEscape(out_path, e_out, sizeof(e_out));
	if (use_curl) {
		snprintf(cmd, sizeof(cmd),
		         "curl -k -L -s -f -A 'BrickedUI/1.0' --connect-timeout 8 --max-time %d '%s' -o '%s' >/dev/null 2>&1",
		         timeout_s, e_url, e_out);
	} else {
		snprintf(cmd, sizeof(cmd),
		         "wget --no-check-certificate -U 'BrickedUI/1.0' -q -T %d -O '%s' '%s' >/dev/null 2>&1",
		         timeout_s, e_out, e_url);
	}
	return (system(cmd) == 0);
}

static int brickedIsValidPng(const char* path) {
	FILE* f = fopen(path, "rb");
	if (!f) return 0;
	unsigned char hdr[8] = {0};
	size_t n = fread(hdr, 1, 8, f);
	fclose(f);
	return (n == 8 && hdr[0] == 0x89 && hdr[1] == 'P' && hdr[2] == 'N' && hdr[3] == 'G');
}

// Normalize a ROM or Libretro thumbnail title into lowercase ASCII tokens (strips numbering, (), [], accents)
static void brickedNormalizeTitle(const char* in, char* out_norm, size_t norm_sz, char* out_compact, size_t comp_sz) {
	const char* p = in;
	// Strip leading ROM numbering like "0123 - ", "12. ", "004_"
	if (isdigit((unsigned char)p[0])) {
		const char* q = p;
		while (isdigit((unsigned char)*q)) q++;
		if (q - p <= 5) {
			while (*q == ' ') q++;
			if (*q == '-' || *q == '.' || *q == '_') {
				q++;
				while (*q == ' ' || *q == '-') q++;
				if (*q) p = q;
			}
		}
	}

	size_t nj = 0, cj = 0;
	int in_paren = 0, in_brack = 0, prev_space = 1;
	for (; *p; p++) {
		unsigned char c = (unsigned char)*p;
		if (c == '(') { in_paren++; continue; }
		if (c == ')') { if (in_paren > 0) in_paren--; continue; }
		if (c == '[') { in_brack++; continue; }
		if (c == ']') { if (in_brack > 0) in_brack--; continue; }
		if (in_paren || in_brack) continue;

		// Fold common UTF-8 Latin-1 accents (e.g. Pokémon -> pokemon)
		if (c == 0xC3 && p[1]) {
			unsigned char n = (unsigned char)p[1];
			char folded = 0;
			if ((n >= 0x80 && n <= 0x85) || (n >= 0xA0 && n <= 0xA5)) folded = 'a';
			else if ((n >= 0x88 && n <= 0x8B) || (n >= 0xA8 && n <= 0xAB)) folded = 'e';
			else if ((n >= 0x8C && n <= 0x8F) || (n >= 0xAC && n <= 0xAF)) folded = 'i';
			else if ((n >= 0x92 && n <= 0x96) || (n >= 0xB2 && n <= 0xB6)) folded = 'o';
			else if ((n >= 0x99 && n <= 0x9C) || (n >= 0xB9 && n <= 0xBC)) folded = 'u';
			else if (n == 0x91 || n == 0xB1) folded = 'n';
			else if (n == 0x87 || n == 0xA7) folded = 'c';
			p++;
			if (folded) {
				if (nj + 1 < norm_sz) out_norm[nj++] = folded;
				if (cj + 1 < comp_sz) out_compact[cj++] = folded;
				prev_space = 0;
			}
			continue;
		}
		// Ignore apostrophes so "Yoshi's" and "Yoshis" match cleanly
		if (c == '\'' || (c == 0xE2 && (unsigned char)p[1] == 0x80 && (unsigned char)p[2] == 0x99)) {
			if (c == 0xE2) p += 2;
			continue;
		}
		if (isalnum(c)) {
			char lc = (char)tolower(c);
			if (nj + 1 < norm_sz) out_norm[nj++] = lc;
			if (cj + 1 < comp_sz) out_compact[cj++] = lc;
			prev_space = 0;
		} else if (!prev_space) {
			if (nj + 1 < norm_sz) out_norm[nj++] = ' ';
			prev_space = 1;
		}
	}
	if (nj > 0 && out_norm[nj - 1] == ' ') nj--;
	out_norm[nj] = '\0';
	out_compact[cj] = '\0';
}

static void brickedCleanStemForUrl(const char* in, char* out, size_t out_sz) {
	const char* p = in;
	if (isdigit((unsigned char)p[0])) {
		const char* q = p;
		while (isdigit((unsigned char)*q)) q++;
		if (q - p <= 5) {
			while (*q == ' ') q++;
			if (*q == '-' || *q == '.' || *q == '_') {
				q++;
				while (*q == ' ' || *q == '-') q++;
				if (*q) p = q;
			}
		}
	}
	size_t j = 0;
	int in_p = 0, in_b = 0;
	for (; *p && j + 1 < out_sz; p++) {
		unsigned char c = (unsigned char)*p;
		if (c == '(') { in_p++; continue; }
		if (c == ')') { if (in_p > 0) in_p--; continue; }
		if (c == '[') { in_b++; continue; }
		if (c == ']') { if (in_b > 0) in_b--; continue; }
		if (in_p || in_b) continue;
		if (c == 0xC3 && p[1]) {
			unsigned char n = (unsigned char)p[1];
			p++;
			if ((n >= 0xA8 && n <= 0xAB)) out[j++] = 'e';
			else if ((n >= 0x88 && n <= 0x8B)) out[j++] = 'E';
			continue;
		}
		out[j++] = (char)c;
	}
	while (j > 0 && out[j - 1] == ' ') j--;
	out[j] = '\0';
}

static int brickedRegionScore(const char* decoded, int want_japan) {
	int s = 0;
	if (strstr(decoded, "(USA)") || strstr(decoded, "(USA,")) s += 12;
	else if (strstr(decoded, "(World)")) s += 10;
	else if (strstr(decoded, "(Europe)")) s += 6;
	else if (strstr(decoded, "(Japan)")) s += (want_japan ? 14 : -4);
	else if (strstr(decoded, "(Korea)") || strstr(decoded, "(China)") || strstr(decoded, "(Taiwan)")) s -= 5;
	if (strstr(decoded, "(Beta") || strstr(decoded, "(Proto") || strstr(decoded, "(Demo") || strstr(decoded, "(Sample")) s -= 12;
	if (strstr(decoded, "(Virtual Console)") || strstr(decoded, "(Switch Online)")) s -= 6;
	return s;
}

typedef struct {
	char* href;
	char* norm;
	char* compact;
	int   is_japan;
	int   reg_score;
} BrickedIdxEntry;

typedef struct {
	BrickedIdxEntry* entries;
	int count;
	int cap;
} BrickedIdx;

static void brickedIdxFree(BrickedIdx* idx) {
	for (int i = 0; i < idx->count; i++) {
		free(idx->entries[i].href);
		free(idx->entries[i].norm);
		free(idx->entries[i].compact);
	}
	free(idx->entries);
	idx->entries = NULL;
	idx->count = 0;
	idx->cap = 0;
}

static void brickedMakeGhRepo(const char* sys_name, char* out, size_t out_sz) {
	size_t j = 0;
	for (size_t i = 0; sys_name[i] && j + 1 < out_sz; i++) {
		out[j++] = (sys_name[i] == ' ') ? '_' : sys_name[i];
	}
	out[j] = '\0';
}

static int brickedIdxLoad(BrickedIdx* idx, const char* sys_name, int use_curl) {
	brickedIdxFree(idx);
	const char* idx_file = "/tmp/bricked_idx.json";
	char gh_repo[128], url[512];
	brickedMakeGhRepo(sys_name, gh_repo, sizeof(gh_repo));
	snprintf(url, sizeof(url), "https://data.jsdelivr.com/v1/packages/gh/libretro-thumbnails/%s@master?structure=flat", gh_repo);
	if (!brickedHttpDownload(url, idx_file, 30, use_curl)) return 0;

	FILE* f = fopen(idx_file, "rb");
	if (!f) return 0;
	fseek(f, 0, SEEK_END);
	long fsz = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (fsz <= 0 || fsz > 16 * 1024 * 1024) { fclose(f); unlink(idx_file); return 0; }
	char* buf = malloc((size_t)fsz + 1);
	if (!buf) { fclose(f); unlink(idx_file); return 0; }
	size_t nread = fread(buf, 1, (size_t)fsz, f);
	buf[nread] = '\0';
	fclose(f);
	unlink(idx_file);

	const char* needle = "Named_Boxarts/";
	size_t nlen = strlen(needle);
	char* p = buf;
	while ((p = strstr(p, needle)) != NULL) {
		p += nlen;
		char fname[512];
		size_t fl = 0;
		while (*p && *p != '"' && fl + 1 < sizeof(fname)) {
			if (*p == '\\' && p[1]) { p++; fname[fl++] = *p++; }
			else { fname[fl++] = *p++; }
		}
		fname[fl] = '\0';
		if (fl > 4 && strncasecmp(fname + fl - 4, ".png", 4) == 0 && strchr(fname, '/') == NULL) {
			char base[512], href[640], norm[256], comp[256];
			memcpy(base, fname, fl - 4);
			base[fl - 4] = '\0';
			brickedUrlEncode(fname, href, sizeof(href));
			brickedNormalizeTitle(base, norm, sizeof(norm), comp, sizeof(comp));
			if (norm[0]) {
				if (idx->count >= idx->cap) {
					int ncap = idx->cap ? idx->cap * 2 : 512;
					BrickedIdxEntry* ne = realloc(idx->entries, sizeof(BrickedIdxEntry) * (size_t)ncap);
					if (!ne) break;
					idx->entries = ne;
					idx->cap = ncap;
				}
				BrickedIdxEntry* e = &idx->entries[idx->count++];
				e->href = strdup(href);
				e->norm = strdup(norm);
				e->compact = strdup(comp);
				e->is_japan = (strstr(base, "(Japan)") != NULL);
				e->reg_score = brickedRegionScore(base, 0);
			}
		}
	}
	free(buf);
	return idx->count > 0;
}

static int brickedSplitTokens(const char* norm, char toks[24][32]) {
	int n = 0;
	const char* p = norm;
	while (*p && n < 24) {
		while (*p == ' ') p++;
		if (!*p) break;
		int k = 0;
		while (*p && *p != ' ' && k < 31) toks[n][k++] = *p++;
		toks[n][k] = '\0';
		while (*p && *p != ' ') p++;
		n++;
	}
	return n;
}

static const char* brickedIdxFindBest(const BrickedIdx* idx, const char* stem, const char* enc_stem) {
	if (!idx || idx->count == 0) return NULL;
	char rom_norm[256], rom_comp[256];
	brickedNormalizeTitle(stem, rom_norm, sizeof(rom_norm), rom_comp, sizeof(rom_comp));
	if (!rom_norm[0]) return NULL;

	int want_japan = (strstr(stem, "(Japan)") != NULL || strstr(stem, "(J)") != NULL || strstr(stem, "(JP)") != NULL);
	char enc_png[520];
	snprintf(enc_png, sizeof(enc_png), "%s.png", enc_stem);

	char rtoks[24][32];
	int rcnt = brickedSplitTokens(rom_norm, rtoks);
	size_t rcomp_len = strlen(rom_comp);

	int best_score = 0;
	const char* best_href = NULL;

	for (int i = 0; i < idx->count; i++) {
		const BrickedIdxEntry* e = &idx->entries[i];
		int reg = e->reg_score + (want_japan && e->is_japan ? 20 : 0);

		if (strcasecmp(e->href, enc_png) == 0) return e->href;

		int score = 0;
		if (strcmp(e->norm, rom_norm) == 0) {
			score = 50000 + reg;
		} else if (rcomp_len >= 4 && strcmp(e->compact, rom_comp) == 0) {
			score = 45000 + reg;
		} else {
			char itoks[24][32];
			int icnt = brickedSplitTokens(e->norm, itoks);
			int matched = 0;
			for (int r = 0; r < rcnt; r++) {
				for (int k = 0; k < icnt; k++) {
					if (strcmp(rtoks[r], itoks[k]) == 0) { matched++; break; }
				}
			}
			if (rcnt > 0 && matched == rcnt) {
				int extra = icnt - matched;
				if (extra < 0) extra = 0;
				score = 10000 + matched * 200 - extra * 45 + reg;
			} else if (rcnt >= 2 && matched * 4 >= rcnt * 3) {
				int missed = rcnt - matched;
				int extra = icnt - matched;
				if (extra < 0) extra = 0;
				score = 4000 + matched * 200 - missed * 350 - extra * 45 + reg;
			} else if (rcomp_len >= 6 && strstr(e->compact, rom_comp) != NULL) {
				int diff = (int)strlen(e->compact) - (int)rcomp_len;
				if (diff >= 0 && diff <= 16) {
					score = 7000 - diff * 30 + reg;
				}
			}
		}

		if (score > best_score) {
			best_score = score;
			best_href = e->href;
		}
	}
	return best_href;
}

static int brickedScraperWorker(void* userdata) {
	BrickedScrapeCtx* ctx = (BrickedScrapeCtx*)userdata;
	int use_curl = (system("command -v curl >/dev/null 2>&1") == 0);
	BrickedIdx idx = {0};
	char loaded_sys[64] = {0};

	for (int i = 0; i < ctx->total && !ctx->cancel; i++) {
		BrickedScrapeItem* it = &ctx->items[i];

		char media_dir[320], out_png[512], tmp_png[360];
		snprintf(media_dir, sizeof(media_dir), "%s/.media", it->dir_path);
		mkdir(media_dir, 0755);
		snprintf(out_png, sizeof(out_png), "%s/%s.png", media_dir, it->stem);
		// Safe temp filename on same filesystem (avoids apostrophe shell issues & EXDEV on rename)
		snprintf(tmp_png, sizeof(tmp_png), "%s/.bricked_tmp.png", media_dir);

		if (exists(out_png)) {
			SDL_LockMutex(ctx->mtx);
			ctx->done++;
			SDL_UnlockMutex(ctx->mtx);
			continue;
		}

		char enc_sys[192], enc_game[512], gh_repo[128];
		brickedUrlEncode(it->sys_name, enc_sys, sizeof(enc_sys));
		brickedUrlEncode(it->stem, enc_game, sizeof(enc_game));
		brickedMakeGhRepo(it->sys_name, gh_repo, sizeof(gh_repo));

		if (strcmp(loaded_sys, it->sys_name) != 0) {
			SDL_LockMutex(ctx->mtx);
			snprintf(ctx->current, sizeof(ctx->current), "Loading box-art index...");
			snprintf(ctx->status, sizeof(ctx->status), "Indexing %s", it->sys_name);
			SDL_UnlockMutex(ctx->mtx);
			brickedIdxLoad(&idx, it->sys_name, use_curl);
			snprintf(loaded_sys, sizeof(loaded_sys), "%s", it->sys_name);
			if (ctx->cancel) break;
		}

		SDL_LockMutex(ctx->mtx);
		snprintf(ctx->current, sizeof(ctx->current), "%s", it->stem);
		snprintf(ctx->status, sizeof(ctx->status), "Scraping %s...", it->sys_name);
		SDL_UnlockMutex(ctx->mtx);

		int ok = 0;
		// 1. Fuzzy-matched entry from live Libretro Named_Boxarts index
		const char* matched_href = brickedIdxFindBest(&idx, it->stem, enc_game);
		if (matched_href && !ctx->cancel) {
			char url[1024];
			snprintf(url, sizeof(url), "https://cdn.jsdelivr.net/gh/libretro-thumbnails/%s@master/Named_Boxarts/%s", gh_repo, matched_href);
			if (brickedHttpDownload(url, tmp_png, 15, use_curl) && !ctx->cancel && brickedIsValidPng(tmp_png)) {
				if (rename(tmp_png, out_png) == 0) ok = 1;
			} else {
				unlink(tmp_png);
			}
		}

		// 2. Direct URL fallbacks (exact stem, common No-Intro region suffixes, and Named_Snaps)
		if (!ok && !ctx->cancel) {
			char clean[256];
			brickedCleanStemForUrl(it->stem, clean, sizeof(clean));
			const char* regions[3] = { " (USA)", " (USA, Europe)", " (World)" };
			for (int a = 0; a < 5 && !ok && !ctx->cancel; a++) {
				char cand[320], enc_cand[512], url[1024];
				const char* folder = (a == 4) ? "Named_Snaps" : "Named_Boxarts";
				if (a == 0 || a == 4) {
					snprintf(cand, sizeof(cand), "%s", it->stem);
				} else {
					if (!clean[0]) continue;
					snprintf(cand, sizeof(cand), "%s%s", clean, regions[a - 1]);
				}
				brickedUrlEncode(cand, enc_cand, sizeof(enc_cand));
				snprintf(url, sizeof(url), "https://cdn.jsdelivr.net/gh/libretro-thumbnails/%s@master/%s/%s.png", gh_repo, folder, enc_cand);
				if (brickedHttpDownload(url, tmp_png, 12, use_curl) && !ctx->cancel && brickedIsValidPng(tmp_png)) {
					if (rename(tmp_png, out_png) == 0) ok = 1;
				} else {
					unlink(tmp_png);
				}
			}
		}
		if (ctx->cancel) { unlink(tmp_png); break; }

		SDL_LockMutex(ctx->mtx);
		ctx->done++;
		if (ok) {
			ctx->scraped++;
			snprintf(ctx->last_saved_art, sizeof(ctx->last_saved_art), "%s", out_png);
			ctx->art_dirty = 1;
		} else {
			ctx->failed++;
		}
		SDL_UnlockMutex(ctx->mtx);
	}

	brickedIdxFree(&idx);
	unlink("/tmp/bricked_idx.json");

	SDL_LockMutex(ctx->mtx);
	if (ctx->cancel) snprintf(ctx->status, sizeof(ctx->status), "Canceled (%d kept)", ctx->scraped);
	else snprintf(ctx->status, sizeof(ctx->status), "Complete (%d saved)", ctx->scraped);
	ctx->finished = 1;
	SDL_UnlockMutex(ctx->mtx);
	return 0;
}

static void runBrickedScraper(void) {
	if (!WIFI_connected()) {
		BrickedUI_showToast("Connect Wi-Fi first!", 0xCC2830);
		BrickedUI_playSFX(BRICKED_SFX_BACK);
		return;
	}

	// Collect ROMs missing box art across all ROMS_PATH console folders
	int cap = 64, count = 0;
	BrickedScrapeItem* items = malloc(sizeof(BrickedScrapeItem) * (size_t)cap);
	if (!items) return;

	DIR* rdh = opendir(ROMS_PATH);
	if (rdh) {
		struct dirent* rdp;
		while ((rdp = readdir(rdh)) != NULL) {
			if (hide(rdp->d_name)) continue;
			char dir_full[256];
			snprintf(dir_full, sizeof(dir_full), "%s/%s", ROMS_PATH, rdp->d_name);
			struct stat st;
			if (stat(dir_full, &st) != 0 || !S_ISDIR(st.st_mode)) continue;

			char emu[64];
			getEmuName(dir_full, emu);
			const char* sys_name = brickedMapLibretroSystem(emu, rdp->d_name);
			if (!sys_name) continue;

			DIR* fdh = opendir(dir_full);
			if (!fdh) continue;
			struct dirent* fdp;
			while ((fdp = readdir(fdh)) != NULL) {
				if (hide(fdp->d_name) || isBiosFile(fdp->d_name)) continue;
				if (suffixMatch(".txt", fdp->d_name) || suffixMatch(".png", fdp->d_name) || suffixMatch(".bmp", fdp->d_name)) continue;
				char ffull[320];
				snprintf(ffull, sizeof(ffull), "%s/%s", dir_full, fdp->d_name);
				if (stat(ffull, &st) != 0 || S_ISDIR(st.st_mode)) continue;

				char stem[256];
				snprintf(stem, sizeof(stem), "%s", fdp->d_name);
				char* dot = strrchr(stem, '.');
				if (dot) *dot = '\0';
				char art_chk[512];
				snprintf(art_chk, sizeof(art_chk), "%s/.media/%s.png", dir_full, stem);
				if (exists(art_chk)) continue;

				if (count >= cap) {
					cap *= 2;
					BrickedScrapeItem* ni = realloc(items, sizeof(BrickedScrapeItem) * (size_t)cap);
					if (!ni) break;
					items = ni;
				}
				snprintf(items[count].dir_path, sizeof(items[count].dir_path), "%s", dir_full);
				snprintf(items[count].rom_name, sizeof(items[count].rom_name), "%s", fdp->d_name);
				snprintf(items[count].stem, sizeof(items[count].stem), "%s", stem);
				snprintf(items[count].sys_name, sizeof(items[count].sys_name), "%s", sys_name);
				count++;
			}
			closedir(fdh);
		}
		closedir(rdh);
	}

	if (count == 0) {
		free(items);
		BrickedUI_showToast("All games already have art!", 0x22A062);
		BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
		return;
	}

	BrickedScrapeCtx ctx;
	memset(&ctx, 0, sizeof(ctx));
	ctx.items = items;
	ctx.total = count;
	ctx.mtx = SDL_CreateMutex();
	snprintf(ctx.status, sizeof(ctx.status), "Starting...");

	SDL_Thread* worker = SDL_CreateThread(brickedScraperWorker, "BrickedScraper", &ctx);
	SDL_Surface* preview = NULL;
	int s_dirty = 1, s_show = 0;
	PAD_reset();
	while (1) {
		GFX_startFrame();
		PAD_poll();
		PWR_update(&s_dirty, &s_show, NULL, NULL);

		int fin, done, scraped, failed, art_dirty;
		char status[64], current[128], art_path[512];
		SDL_LockMutex(ctx.mtx);
		fin = ctx.finished;
		done = ctx.done;
		scraped = ctx.scraped;
		failed = ctx.failed;
		art_dirty = ctx.art_dirty;
		ctx.art_dirty = 0;
		snprintf(status, sizeof(status), "%s", ctx.status);
		snprintf(current, sizeof(current), "%s", ctx.current);
		snprintf(art_path, sizeof(art_path), "%s", ctx.last_saved_art);
		SDL_UnlockMutex(ctx.mtx);

		if (art_dirty && art_path[0]) {
			if (preview) { SDL_FreeSurface(preview); preview = NULL; }
			SDL_Surface* raw = IMG_Load(art_path);
			if (raw) {
				preview = SDL_ConvertSurfaceFormat(raw, screen->format->format, 0);
				SDL_FreeSurface(raw);
			}
		}

		if (!fin && PAD_justPressed(BTN_B)) {
			ctx.cancel = 1;
			system("killall -9 curl wget >/dev/null 2>&1");
			BrickedUI_playSFX(BRICKED_SFX_BACK);
		}
		else if (fin && (PAD_justPressed(BTN_A) || PAD_justPressed(BTN_B))) {
			BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
			break;
		}

		BrickedUI_setHud(s_show, GetBrightness(), GetVolume());
		BrickedUI_renderScraper(screen, status, current, done, count, scraped, failed, preview, fin);
		GFX_flip(screen);
	}

	ctx.cancel = 1;
	if (worker) SDL_WaitThread(worker, NULL);
	if (preview) SDL_FreeSurface(preview);
	if (ctx.mtx) SDL_DestroyMutex(ctx.mtx);
	free(items);

	BrickedUI_clearArtCache();
	bricked_cache_dirty = 1;
	BrickedUI_invalidateBezel();
	PAD_reset();
}


static int brickedStrCaseContains(const char* haystack, const char* needle) {
	if (!haystack || !needle || !needle[0]) return 0;
	size_t nlen = strlen(needle);
	for (const char* p = haystack; *p; p++) {
		size_t k = 0;
		while (k < nlen && p[k] && tolower((unsigned char)p[k]) == tolower((unsigned char)needle[k])) k++;
		if (k == nlen) return 1;
	}
	return 0;
}

static void runBrickedOtaCheck(void) {
	if (!WIFI_connected()) {
		BrickedUI_showToast("Connect Wi-Fi first!", 0xCC2830);
		BrickedUI_playSFX(BRICKED_SFX_BACK);
		return;
	}
	// Optional local OTA script override
	const char* custom_sh = SHARED_USERDATA_PATH "/.minui/bricked_ota.sh";
	if (exists((char*)custom_sh)) {
		char cmd[320];
		snprintf(cmd, sizeof(cmd), "sh '%s' >/tmp/bricked_ota.log 2>&1", custom_sh);
		int rc = system(cmd);
		BrickedUI_showToast(rc == 0 ? "Update staged! Reboot to apply" : "OTA check failed", rc == 0 ? 0x22A062 : 0xCC2830);
		BrickedUI_haptic(3, 22);
		return;
	}
	// Check for user-configured OTA endpoint or default GitHub Releases endpoint
	char api_url[256] = {0};
	const char* url_cfg = SHARED_USERDATA_PATH "/.minui/bricked_ota_url.txt";
	if (exists((char*)url_cfg)) {
		getFile((char*)url_cfg, api_url, sizeof(api_url));
		trimTrailingNewlines(api_url);
	}
	if (!api_url[0]) {
		snprintf(api_url, sizeof(api_url), "%s%s/%s/%s/releases/latest",
		         "https://", "api.github.com", "repos/git-elqtn", "BrickedUI");
	}
	BrickedUI_showToast("Checking for updates...", 0x4A90E2);
	BrickedUI_renderHome(screen, bricked_view_mode, bricked_tab_labels, bricked_tab_count, bricked_active_tab,
	                     bricked_cached_items, bricked_cached_count, top ? top->selected : 0,
	                     bricked_cart_mode, NULL, 0, NULL, NULL, 0, &bricked_cfg, bricked_bat_pct);
	GFX_flip(screen);

	int use_curl = (system("command -v curl >/dev/null 2>&1") == 0);
	const char* rel_json = "/tmp/bricked_rel.json";
	if (!brickedHttpDownload(api_url, rel_json, 12, use_curl)) {
		BrickedUI_showToast("No releases or network error", 0xCC2830);
		BrickedUI_playSFX(BRICKED_SFX_BACK);
		return;
	}
	FILE* f = fopen(rel_json, "rb");
	if (!f) { BrickedUI_showToast("OTA read failed", 0xCC2830); return; }
	fseek(f, 0, SEEK_END);
	long fsz = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (fsz <= 0 || fsz > 262144) { fclose(f); unlink(rel_json); BrickedUI_showToast("No release found", 0xCC2830); return; }
	char* buf = malloc((size_t)fsz + 1);
	if (!buf) { fclose(f); unlink(rel_json); return; }
	size_t nr = fread(buf, 1, (size_t)fsz, f);
	buf[nr] = '\0';
	fclose(f);
	unlink(rel_json);

	char tag[64] = {0}, dl_url[512] = {0};
	char* tp = strstr(buf, "\"tag_name\"");
	if (tp) {
		tp = strchr(tp + 10, '"');
		if (tp) {
			tp++;
			size_t j = 0;
			while (*tp && *tp != '"' && j + 1 < sizeof(tag)) tag[j++] = *tp++;
			tag[j] = '\0';
		}
	}
	char* up = buf;
	while ((up = strstr(up, "\"browser_download_url\"")) != NULL) {
		up = strchr(up + 22, '"');
		if (!up) break;
		up++;
		char cand[512];
		size_t j = 0;
		while (*up && *up != '"' && j + 1 < sizeof(cand)) cand[j++] = *up++;
		cand[j] = '\0';
		if (strstr(cand, "MinUI.zip") || strstr(cand, "BrickedUI") || strstr(cand, ".zip")) {
			snprintf(dl_url, sizeof(dl_url), "%s", cand);
			if (strstr(cand, "MinUI.zip")) break;
		}
	}
	free(buf);

	if (!tag[0] || !dl_url[0]) {
		BrickedUI_showToast("No OTA zip in latest release", 0xD89818);
		return;
	}
	const char* tag_file = SHARED_USERDATA_PATH "/.minui/bricked_ota_tag.txt";
	char cur_tag[64] = {0};
	if (exists((char*)tag_file)) {
		getFile((char*)tag_file, cur_tag, sizeof(cur_tag));
		trimTrailingNewlines(cur_tag);
	}
	if (cur_tag[0] && strcmp(cur_tag, tag) == 0) {
		char msg[64];
		snprintf(msg, sizeof(msg), "Up to date (%s)", tag);
		BrickedUI_showToast(msg, 0x22A062);
		BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
		return;
	}
	char dl_msg[64];
	snprintf(dl_msg, sizeof(dl_msg), "Downloading %s...", tag);
	BrickedUI_showToast(dl_msg, 0x4A90E2);
	BrickedUI_renderHome(screen, bricked_view_mode, bricked_tab_labels, bricked_tab_count, bricked_active_tab,
	                     bricked_cached_items, bricked_cached_count, top ? top->selected : 0,
	                     bricked_cart_mode, NULL, 0, NULL, NULL, 0, &bricked_cfg, bricked_bat_pct);
	GFX_flip(screen);

	const char* tmp_zip = SDCARD_PATH "/.bricked_ota.zip";
	const char* dst_zip = SDCARD_PATH "/MinUI.zip";
	if (brickedHttpDownload(dl_url, tmp_zip, 120, use_curl) && exists((char*)tmp_zip)) {
		rename(tmp_zip, dst_zip);
		putFile((char*)tag_file, tag);
		char ok_msg[64];
		snprintf(ok_msg, sizeof(ok_msg), "Staged %s! Reboot to update", tag);
		BrickedUI_showToast(ok_msg, 0x22A062);
		BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
		BrickedUI_haptic(5, 40);
	} else {
		unlink(tmp_zip);
		BrickedUI_showToast("OTA download failed", 0xCC2830);
		BrickedUI_playSFX(BRICKED_SFX_BACK);
	}
}

typedef struct {
	char title[256];
	char path[256];
	char shot_path[512];
	char art_path[512];
	SDL_Surface* live_surf;
	int is_in_ram;
} BrickedSwitcherBuf;

static void brickedFillSwitcherPaths(const char* rom_path, char* shot_out, size_t shot_sz, char* art_out, size_t art_sz) {
	shot_out[0] = '\0';
	art_out[0] = '\0';
	if (!rom_path || !rom_path[0]) return;
	readyResumePath((char*)rom_path, ENTRY_ROM);
	if (has_preview && exists(preview_path)) {
		snprintf(shot_out, shot_sz, "%s", preview_path);
	}
	char pcopy[512];
	snprintf(pcopy, sizeof(pcopy), "%s", rom_path);
	char* sl = strrchr(pcopy, '/');
	if (sl) {
		*sl = '\0';
		char stem[256];
		snprintf(stem, sizeof(stem), "%s", sl + 1);
		char* dt = strrchr(stem, '.');
		if (dt) *dt = '\0';
		snprintf(art_out, art_sz, "%s/.media/%s.png", pcopy, stem);
	}
}

static int brickedBuildSwitcher(BrickedSwitcherBuf* buf, BrickedSwitcherItem* items, int max_items) {
	int n = 0;
	int has_ram = 0;
	SDL_Surface* ram_surf = NULL;
#ifdef BRICKED_EMBEDDED_MINARCH
	has_ram = Minarch_hasPausedGame();
	ram_surf = Minarch_getPausedScreenshot();
#endif
	if (bricked_suspended_rom[0] && exists(bricked_suspended_rom) && n < max_items) {
		getDisplayName(bricked_suspended_rom, buf[n].title);
		snprintf(buf[n].path, sizeof(buf[n].path), "%s", bricked_suspended_rom);
		brickedFillSwitcherPaths(bricked_suspended_rom, buf[n].shot_path, sizeof(buf[n].shot_path), buf[n].art_path, sizeof(buf[n].art_path));
		buf[n].live_surf = ram_surf ? ram_surf : bricked_suspended_surf;
		buf[n].is_in_ram = has_ram ? 1 : 0;
		items[n].title = buf[n].title;
		items[n].path = buf[n].path;
		items[n].shot_path = buf[n].shot_path;
		items[n].art_path = buf[n].art_path;
		items[n].live_surf = buf[n].live_surf;
		items[n].is_in_ram = buf[n].is_in_ram;
		n++;
	}
	if (recents) {
		for (int i = 0; i < recents->count && n < max_items; i++) {
			Recent* r = recents->items[i];
			if (!r || !r->available) continue;
			char full[256];
			snprintf(full, sizeof(full), "%s%s", SDCARD_PATH, r->path);
			if (!exists(full)) continue;
			if (bricked_suspended_rom[0] && exactMatch(full, bricked_suspended_rom)) continue;
			if (r->alias && r->alias[0]) snprintf(buf[n].title, sizeof(buf[n].title), "%s", r->alias);
			else getDisplayName(full, buf[n].title);
			snprintf(buf[n].path, sizeof(buf[n].path), "%s", full);
			brickedFillSwitcherPaths(full, buf[n].shot_path, sizeof(buf[n].shot_path), buf[n].art_path, sizeof(buf[n].art_path));
			buf[n].live_surf = NULL;
			buf[n].is_in_ram = 0;
			items[n].title = buf[n].title;
			items[n].path = buf[n].path;
			items[n].shot_path = buf[n].shot_path;
			items[n].art_path = buf[n].art_path;
			items[n].live_surf = NULL;
			items[n].is_in_ram = 0;
			n++;
		}
	}
	return n;
}

static void brickedBeforeSleep(void) {
#ifdef BRICKED_EMBEDDED_MINARCH
	Minarch_savePausedStateToDisk();
#endif
}

int main (int argc, char *argv[]) {
	// Keep malloc arenas & thread stacks out of dynarec JIT range (required for gpsp in unified process)
#ifdef __GLIBC__
	mallopt(M_ARENA_MAX, 2);
#endif
	SDL_SetHint(SDL_HINT_THREAD_STACK_SIZE, "1048576");
	// LOG_info("time from launch to:\n");
	// unsigned long main_begin = SDL_GetTicks();
	// unsigned long first_draw = 0;

	if (autoResume()) return 0; // nothing to do

	simple_mode = exists(SIMPLE_MODE_PATH);

	LOG_info("NextUI\n");
	InitSettings();

	screen = GFX_init(MODE_MAIN);
// LOG_info("- graphics init: %lu\n", SDL_GetTicks() - main_begin);

	PAD_init();
	// LOG_info("- input init: %lu\n", SDL_GetTicks() - main_begin);
	VIB_init();
	PWR_init();
	if (!HAS_POWER_BUTTON && !simple_mode) PWR_disableSleep();
	// LOG_info("- power init: %lu\n", SDL_GetTicks() - main_begin);

	// start my threaded image loader :D
	initImageLoaderPool();
	BrickedUI_init();
	Menu_init();
	// Streamlined Option B 4-Tab Home: Playing | All Games | Fav | Backlog (Tools moved to Settings Hub)
	bricked_tab_count = 0;
	{
		Array* rom_dirs = getRoms();
		char all_games_path[256];
		if (rom_dirs->count == 1) {
			Entry* only = rom_dirs->items[0];
			snprintf(all_games_path, sizeof(all_games_path), "%s", only->path);
		} else {
			snprintf(all_games_path, sizeof(all_games_path), "%s", ROMS_PATH);
		}
		EntryArray_free(rom_dirs);

		snprintf(bricked_tabs[0].label, sizeof(bricked_tabs[0].label), "Playing");
		snprintf(bricked_tabs[0].path,  sizeof(bricked_tabs[0].path),  "%s", FAUX_PLAYING_PATH);
		bricked_tab_labels[0] = bricked_tabs[0].label;

		snprintf(bricked_tabs[1].label, sizeof(bricked_tabs[1].label), "Games");
		snprintf(bricked_tabs[1].path,  sizeof(bricked_tabs[1].path),  "%s", all_games_path);
		bricked_tab_labels[1] = bricked_tabs[1].label;

		snprintf(bricked_tabs[2].label, sizeof(bricked_tabs[2].label), "Fav");
		snprintf(bricked_tabs[2].path,  sizeof(bricked_tabs[2].path),  "%s", FAUX_FAVS_PATH);
		bricked_tab_labels[2] = bricked_tabs[2].label;

		snprintf(bricked_tabs[3].label, sizeof(bricked_tabs[3].label), "Backlog");
		snprintf(bricked_tabs[3].path,  sizeof(bricked_tabs[3].path),  "%s", FAUX_BACKLOG_PATH);
		bricked_tab_labels[3] = bricked_tabs[3].label;
		bricked_tab_count = 4;

		int matched = -1;
		for (int i = 0; i < bricked_tab_count; i++) {
			if (top && exactMatch(top->path, bricked_tabs[i].path)) { matched = i; break; }
		}
		if (matched >= 0) {
			bricked_active_tab = matched;
		} else {
			// Start on Playing if populated, otherwise jump straight to Games
			bricked_active_tab = (BrickedUI_getStatusCount(BRICKED_STATUS_PLAYING) > 0) ? 0 : 1;
			openDirectory(bricked_tabs[bricked_active_tab].path, 0);
		}
		bricked_cache_dirty = 1;
	}
	int qm_row = 0;
	int qm_col = 0;
	int qm_slot = 0;
	int qm_shift = 0;
	int qm_slots = QUICK_SWITCHER_COUNT > quick->count ? quick->count : QUICK_SWITCHER_COUNT;
	// LOG_info("- menu init: %lu\n", SDL_GetTicks() - main_begin);

	int lastScreen = SCREEN_OFF;
	int currentScreen = SCREEN_GAMELIST;

	if(exists(GAME_SWITCHER_PERSIST_PATH)) {
		// consider this "consumed", dont bring up the switcher next time we regularly exit a game.
		// BrickedUI has its own card-style switcher; never fall back to the stock one.
		unlink(GAME_SWITCHER_PERSIST_PATH);
		bricked_switcher_open = 1;
		bricked_switcher_idx = 0;
	}
	loadBrickedSuspended();

	// add a nice fade into the game switcher
	if(currentScreen == SCREEN_GAMESWITCHER)
		lastScreen = SCREEN_GAME;

	// make sure we have no running games logged as active anymore (we might be launching back into the UI here)
	system("gametimectl.elf stop_all >/dev/null 2>&1 &");

	GFX_setVsync(VSYNC_STRICT);
	PWR_setCPUSpeed(CPU_SPEED_AUTO);

	PAD_reset();
	GFX_clearLayers(LAYER_ALL);
	GFX_clear(screen);

	int show_setting = 0; // 1=brightness,2=volume
	int was_online = PWR_isOnline();
    int had_bt = PLAT_btIsConnected();
	int had_sink = GetAudioSink();

	int selected_row = top->selected - top->start;
	float targetY;
	float previousY;
	int is_scrolling = 0;
	bool list_show_entry_names = true;

	char folderBgPath[1024];
	folderbgbmp = NULL;

	SDL_Surface * blackBG = SDL_CreateRGBSurfaceWithFormat(0,screen->w,screen->h,screen->format->BitsPerPixel,screen->format->format);
	SDL_FillRect(blackBG,NULL,SDL_MapRGBA(screen->format,0,0,0,255));

	SDL_LockMutex(animMutex);
	globalpill = SDL_CreateRGBSurfaceWithFormat(SDL_SWSURFACE, screen->w, SCALE1(PILL_SIZE), FIXED_DEPTH, screen->format->format);
	globalText = SDL_CreateRGBSurfaceWithFormat(SDL_SWSURFACE, screen->w, SCALE1(PILL_SIZE), FIXED_DEPTH, screen->format->format);
	static int globallpillW = 0;
	SDL_UnlockMutex(animMutex);

	//LOG_info("Start time time %ims\n",SDL_GetTicks());
	while (!quit) {
		GFX_startFrame();
		unsigned long now = SDL_GetTicks();

		PAD_poll();
		if (Autopilot_pendingShot()) dirty = 1; // debug autopilot: make sure a frame gets drawn

		int selected = top->selected;
		int total = top->entries->count;

		PWR_update(&dirty, &show_setting, brickedBeforeSleep, NULL);

		// user-assignable buttons, handled before the per-screen input so they work
		// from the game list, the game switcher and the quick menu alike.
		// skipped while the brightness/volume overlay owns input, same as L1/R1 below.
		if (!show_setting && currentScreen != SCREEN_GAMELIST) {
			if (PAD_justPressed(BTN_FN1)) runFnAction(0);
			else if (PAD_justPressed(BTN_FN2)) runFnAction(1);
			else if (PAD_justPressed(BTN_FN3)) runFnAction(2);
		}

		int is_online = PWR_isOnline();
		if (was_online!=is_online)
			dirty = 1;
		was_online = is_online;

        int has_bt = PLAT_btIsConnected();
        if (had_bt != has_bt)
            dirty = 1;
        had_bt = has_bt;

		int has_sink = GetAudioSink();
		if (had_sink != has_sink)
			dirty = 1;
		had_sink = has_sink;

		int gsanimdir = ANIM_NONE;

		if (currentScreen == SCREEN_QUICKMENU) {
			int qm_total = qm_row == 0 ? quick->count : quickActions->count;

			if (PAD_justPressed(BTN_B) || PAD_tappedMenu(now)) {
				currentScreen = SCREEN_GAMELIST;
				folderbgchanged = 1; // The background painting code is a clusterfuck, just force a repaint here
				dirty = 1;
			}
			else if (PAD_justReleased(BTN_A)) {
				Entry *selected = qm_row == 0 ? quick->items[qm_col] : quickActions->items[qm_col];
				if(selected->type != ENTRY_DIP) {
					currentScreen = SCREEN_GAMELIST;
					total = top->entries->count;
					// prevent restoring list state, game list screen currently isnt our nav origin
					top->selected = 0;
					top->start = 0;
					top->end = top->start + MAIN_ROW_COUNT;
					restore_depth = -1;
					restore_relative = -1;
					restore_selected = 0;
					restore_start = 0;
					restore_end = 0;
				}
				Entry_open(selected);
				if (top->entries->count > 0) readyResume(top->entries->items[top->selected]);
				dirty = 1;
			}
			else if (PAD_justPressed(BTN_RIGHT)) {
				if(qm_row == 0 && qm_total > qm_slots) {
					qm_col++;
					if(qm_col >= qm_total) {
						qm_col = 0;
						qm_shift = 0;
						qm_slot = 0;
					}
					else {
						qm_slot++;
						if(qm_slot >= qm_slots) {
							qm_slot = qm_slots - 1;
							qm_shift++;
						}
					}
				}
				else {
					qm_col += 1;
					if(qm_col >= qm_total) {
						qm_col = 0;
					}
				}
				dirty = 1;
			}
			else if (PAD_justPressed(BTN_LEFT)) {
				if(qm_row == 0  && qm_total > qm_slots) {
					qm_col -= 1;
					if(qm_col < 0) {
						qm_col = qm_total - 1;
						qm_shift = qm_total - qm_slots;
						qm_slot = qm_slots - 1;
					}
					else {
						qm_slot--;
						if(qm_slot < 0) {
							qm_slot = 0;
							qm_shift--;
						}
					}
				}
				else {
					qm_col -= 1;
					if(qm_col < 0) {
						qm_col = qm_total - 1;
					}
				}
				dirty = 1;
			}
			else if(PAD_justPressed(BTN_DOWN)) {
				if(qm_row == 0) {
					qm_row = 1;
					qm_col = 0;
					dirty = 1;
				}
			}
			else if(PAD_justPressed(BTN_UP)) {
				if(qm_row == 1) {
					qm_row = 0;
					qm_col = qm_slot + qm_shift;
					dirty = 1;
				}
			}
		}
		else if(currentScreen == SCREEN_GAMESWITCHER) {
			if (PAD_justPressed(BTN_B) || PAD_tappedSelect(now)) {
				currentScreen = SCREEN_GAMELIST;
				switcher_selected = 0;
				dirty = 1;
				folderbgchanged = 1; // The background painting code is a clusterfuck, just force a repaint here
			}
			else if (recents->count > 0 && PAD_justReleased(BTN_A)) {
				// this will drop us back into game switcher after leaving the game
				putFile(GAME_SWITCHER_PERSIST_PATH, "unused");
				startgame = 1;
				Entry *selectedEntry = entryFromRecent(recents->items[switcher_selected]);
				should_resume = can_resume;
				Entry_open(selectedEntry);
				dirty = 1;
				Entry_free(selectedEntry);
			}
			else if (recents->count > 0 && PAD_justReleased(BTN_Y)) {
				// remove
				Recent* recentEntry = recents->items[switcher_selected--];
				Array_remove(recents, recentEntry);
				Recent_free(recentEntry);
				saveRecents();
				if(switcher_selected < 0)
					switcher_selected = recents->count - 1; // wrap
				dirty = 1;
			}
			else if (PAD_justPressed(BTN_RIGHT)) {
				switcher_selected++;
				if(switcher_selected == recents->count)
					switcher_selected = 0; // wrap
				dirty = 1;
				gsanimdir = SLIDE_LEFT;
			}
			else if (PAD_justPressed(BTN_LEFT)) {
				switcher_selected--;
				if(switcher_selected < 0)
					switcher_selected = recents->count - 1; // wrap
				dirty = 1;
				gsanimdir = SLIDE_RIGHT;
			}
		}
		else {
			if (PAD_justPressed(BTN_MENU)) {
				bricked_menu_press_ms = now;
				bricked_menu_hold_fired = 0;
			}
			if (PAD_isPressed(BTN_MENU) && !bricked_menu_hold_fired && bricked_suspended_rom[0] && exists(bricked_suspended_rom)) {
				if (now - bricked_menu_press_ms >= BRICKED_MENU_HOLD_MS) {
					// BrickedUI: Long-press MENU resumes pinned PAUSED game (instant in-RAM if live!)
					bricked_menu_hold_fired = 1;
					int in_ram = 0;
					SDL_Surface* rshot = bricked_suspended_surf;
#ifdef BRICKED_EMBEDDED_MINARCH
					in_ram = (Minarch_hasPausedGame() && exactMatch((char*)Minarch_getPausedRomPath(), bricked_suspended_rom));
					if (Minarch_getPausedScreenshot()) rshot = Minarch_getPausedScreenshot();
#endif
					BrickedUI_playShrinkAnim(screen, rshot, bricked_view_mode, 1);
					readyResumePath(bricked_suspended_rom, ENTRY_ROM);
					should_resume = in_ram ? 0 : can_resume;
					startgame = 1;
					openRom(bricked_suspended_rom, NULL);
					dirty = 1;
				}
			}
			if (bricked_cfg.open) {
				if (bricked_cfg.sub_mode == 2) {
					// Inline 240x160 Pixel Keyboard (Wi-Fi Password & RA Account)
					if (PAD_justRepeated(BTN_UP)) { bricked_cfg.kb_row = (bricked_cfg.kb_row + 3) % 4; BrickedUI_playSFX(BRICKED_SFX_FLICK_PREV); dirty = 1; }
					else if (PAD_justRepeated(BTN_DOWN)) { bricked_cfg.kb_row = (bricked_cfg.kb_row + 1) % 4; BrickedUI_playSFX(BRICKED_SFX_FLICK_NEXT); dirty = 1; }
					else if (PAD_justRepeated(BTN_LEFT)) { bricked_cfg.kb_col = (bricked_cfg.kb_col + 9) % 10; BrickedUI_playSFX(BRICKED_SFX_FLICK_PREV); dirty = 1; }
					else if (PAD_justRepeated(BTN_RIGHT)) { bricked_cfg.kb_col = (bricked_cfg.kb_col + 1) % 10; BrickedUI_playSFX(BRICKED_SFX_FLICK_NEXT); dirty = 1; }
					else if (PAD_justPressed(BTN_Y) || PAD_justPressed(BTN_L1) || PAD_justPressed(BTN_R1)) {
						bricked_cfg.kb_shift = (bricked_cfg.kb_shift + 1) % 3;
						BrickedUI_playSFX(BRICKED_SFX_TAB);
						dirty = 1;
					}
					else if (PAD_justPressed(BTN_X)) {
						if (bricked_cfg.kb_len > 0) {
							bricked_cfg.kb_buf[--bricked_cfg.kb_len] = '\0';
							BrickedUI_playSFX(BRICKED_SFX_BACK);
							dirty = 1;
						}
					}
					else if (PAD_justPressed(BTN_A)) {
						if (bricked_cfg.kb_len < 62) {
							bricked_cfg.kb_buf[bricked_cfg.kb_len++] = BrickedUI_kbChar(bricked_cfg.kb_shift, bricked_cfg.kb_row, bricked_cfg.kb_col);
							bricked_cfg.kb_buf[bricked_cfg.kb_len] = '\0';
							BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
							dirty = 1;
						}
					}
					else if (PAD_justPressed(BTN_START)) {
						if (bricked_cfg.kb_mode == 3) {
							// Library Search: jump to first case-insensitive match in Games tab
							if (bricked_tab_count > 1) {
								bricked_active_tab = 1;
								openDirectory(bricked_tabs[1].path, 0);
								bricked_cache_dirty = 1;
								total = top->entries->count;
							}
							int found_i = -1;
							for (int k = 0; k < top->entries->count; k++) {
								Entry* e = top->entries->items[k];
								if (brickedStrCaseContains(e->name, bricked_cfg.kb_buf)) { found_i = k; break; }
							}
							bricked_cfg.kb_mode = 0;
							bricked_cfg.sub_mode = 0;
							if (found_i >= 0) {
								top->selected = found_i;
								top->start = found_i;
								top->end = MIN(top->entries->count, top->start + MAIN_ROW_COUNT);
								if (top->end - top->start < MAIN_ROW_COUNT && top->entries->count >= MAIN_ROW_COUNT) top->start = top->entries->count - MAIN_ROW_COUNT;
								bricked_cfg.open = 0;
								BrickedUI_onViewSwitch(top->selected);
								BrickedUI_showToast("Found!", 0x22A062);
								BrickedUI_haptic(3, 18);
							} else {
								BrickedUI_showToast("No match found", 0xCC2830);
							}
						} else if (bricked_cfg.kb_mode == 1) {
							CFG_setRAUsername(bricked_cfg.kb_buf);
							snprintf(bricked_cfg.ra_user, sizeof(bricked_cfg.ra_user), "%s", bricked_cfg.kb_buf);
							bricked_cfg.kb_mode = 2;
							bricked_cfg.kb_buf[0] = '\0';
							bricked_cfg.kb_len = 0;
							bricked_cfg.kb_row = 1;
							bricked_cfg.kb_col = 0;
							bricked_cfg.kb_shift = 0;
						} else if (bricked_cfg.kb_mode == 2) {
							CFG_setRAPassword(bricked_cfg.kb_buf);
							snprintf(bricked_cfg.status_msg, sizeof(bricked_cfg.status_msg), "RA Account Saved");
							bricked_cfg.kb_mode = 0;
							bricked_cfg.sub_mode = 0;
							bricked_last_poll_ms = 0;
						} else {
							WIFI_connectPass(bricked_cfg.kb_target_ssid, (WifiSecurityType)bricked_cfg.kb_target_sec, bricked_cfg.kb_buf);
							snprintf(bricked_cfg.status_msg, sizeof(bricked_cfg.status_msg), "Connecting to %.24s...", bricked_cfg.kb_target_ssid);
							bricked_cfg.sub_mode = 0;
							bricked_last_poll_ms = 0;
						}
						BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
						dirty = 1;
					}
					else if (PAD_justPressed(BTN_B)) {
						if (bricked_cfg.kb_mode == 1 || bricked_cfg.kb_mode == 2 || bricked_cfg.kb_mode == 3) {
							bricked_cfg.kb_mode = 0;
							bricked_cfg.sub_mode = 0;
						} else {
							bricked_cfg.sub_mode = 1;
						}
						BrickedUI_playSFX(BRICKED_SFX_BACK);
						dirty = 1;
					}
				}
				else if (bricked_cfg.sub_mode == 1) {
					// Inline Wi-Fi Network Scanner List
					if (bricked_cfg.scan_count > 0 && PAD_justRepeated(BTN_UP)) {
						bricked_cfg.scan_sel = (bricked_cfg.scan_sel + bricked_cfg.scan_count - 1) % bricked_cfg.scan_count;
						BrickedUI_playSFX(BRICKED_SFX_FLICK_PREV);
						dirty = 1;
					}
					else if (bricked_cfg.scan_count > 0 && PAD_justRepeated(BTN_DOWN)) {
						bricked_cfg.scan_sel = (bricked_cfg.scan_sel + 1) % bricked_cfg.scan_count;
						BrickedUI_playSFX(BRICKED_SFX_FLICK_NEXT);
						dirty = 1;
					}
					else if (PAD_justPressed(BTN_Y)) {
						struct WIFI_network nets[BRICKED_SCAN_MAX];
						int found = WIFI_scan(nets, BRICKED_SCAN_MAX);
						if (found < 0) found = 0;
						bricked_cfg.scan_count = 0;
						for (int i = 0; i < found && bricked_cfg.scan_count < BRICKED_SCAN_MAX; i++) {
							if (!nets[i].ssid[0]) continue;
							int k = bricked_cfg.scan_count++;
							snprintf(bricked_cfg.scan_names[k], sizeof(bricked_cfg.scan_names[0]), "%s", nets[i].ssid);
							snprintf(bricked_cfg.scan_meta[k], sizeof(bricked_cfg.scan_meta[0]), "%s", (nets[i].security == SECURITY_NONE) ? "Open" : "WPA");
							bricked_cfg.scan_flags[k] = (int)nets[i].security;
						}
						bricked_cfg.scan_sel = 0;
						bricked_cfg.status_msg[0] = '\0';
						BrickedUI_playSFX(BRICKED_SFX_TAB);
						dirty = 1;
					}
					else if (PAD_justPressed(BTN_A) && bricked_cfg.scan_count > 0) {
						int sel = bricked_cfg.scan_sel;
						WifiSecurityType sec = (WifiSecurityType)bricked_cfg.scan_flags[sel];
						if (sec == SECURITY_NONE || WIFI_isKnown(bricked_cfg.scan_names[sel], sec)) {
							WIFI_connect(bricked_cfg.scan_names[sel], sec);
							snprintf(bricked_cfg.status_msg, sizeof(bricked_cfg.status_msg), "Connecting to %.24s...", bricked_cfg.scan_names[sel]);
							bricked_cfg.sub_mode = 0;
							bricked_last_poll_ms = 0;
						} else {
							snprintf(bricked_cfg.kb_target_ssid, sizeof(bricked_cfg.kb_target_ssid), "%s", bricked_cfg.scan_names[sel]);
							bricked_cfg.kb_target_sec = (int)sec;
							bricked_cfg.kb_mode = 0;
							bricked_cfg.kb_buf[0] = '\0';
							bricked_cfg.kb_len = 0;
							bricked_cfg.kb_row = 1;
							bricked_cfg.kb_col = 0;
							bricked_cfg.kb_shift = 0;
							bricked_cfg.sub_mode = 2;
						}
						BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
						dirty = 1;
					}
					else if (PAD_justPressed(BTN_B)) {
						bricked_cfg.sub_mode = 0;
						BrickedUI_playSFX(BRICKED_SFX_BACK);
						dirty = 1;
					}
				}
				else if (bricked_cfg.sub_mode == 3) {
					// Inline Bluetooth Paired & Discovered Devices List
					if (bricked_cfg.scan_count > 0 && PAD_justRepeated(BTN_UP)) {
						bricked_cfg.scan_sel = (bricked_cfg.scan_sel + bricked_cfg.scan_count - 1) % bricked_cfg.scan_count;
						BrickedUI_playSFX(BRICKED_SFX_FLICK_PREV);
						dirty = 1;
					}
					else if (bricked_cfg.scan_count > 0 && PAD_justRepeated(BTN_DOWN)) {
						bricked_cfg.scan_sel = (bricked_cfg.scan_sel + 1) % bricked_cfg.scan_count;
						BrickedUI_playSFX(BRICKED_SFX_FLICK_NEXT);
						dirty = 1;
					}
					else if (PAD_justPressed(BTN_Y)) {
						BT_discovery(1);
						struct BT_devicePaired paired[BRICKED_SCAN_MAX];
						struct BT_device avail[BRICKED_SCAN_MAX];
						int np = BT_pairedDevices(paired, BRICKED_SCAN_MAX);
						int na = BT_availableDevices(avail, BRICKED_SCAN_MAX);
						if (np < 0) np = 0;
						if (na < 0) na = 0;
						bricked_cfg.scan_count = 0;
						for (int i = 0; i < np && bricked_cfg.scan_count < BRICKED_SCAN_MAX; i++) {
							int k = bricked_cfg.scan_count++;
							snprintf(bricked_cfg.scan_names[k], sizeof(bricked_cfg.scan_names[0]), "%s", paired[i].remote_name[0] ? paired[i].remote_name : paired[i].remote_addr);
							snprintf(bricked_cfg.scan_meta[k], sizeof(bricked_cfg.scan_meta[0]), "%s", paired[i].remote_addr);
							bricked_cfg.scan_flags[k] = 1;
						}
						for (int i = 0; i < na && bricked_cfg.scan_count < BRICKED_SCAN_MAX; i++) {
							int dup = 0;
							for (int j = 0; j < bricked_cfg.scan_count; j++) if (strcmp(bricked_cfg.scan_meta[j], avail[i].addr) == 0) dup = 1;
							if (dup) continue;
							int k = bricked_cfg.scan_count++;
							snprintf(bricked_cfg.scan_names[k], sizeof(bricked_cfg.scan_names[0]), "%s", avail[i].name[0] ? avail[i].name : avail[i].addr);
							snprintf(bricked_cfg.scan_meta[k], sizeof(bricked_cfg.scan_meta[0]), "%s", avail[i].addr);
							bricked_cfg.scan_flags[k] = 0;
						}
						bricked_cfg.scan_sel = 0;
						bricked_cfg.status_msg[0] = '\0';
						BrickedUI_playSFX(BRICKED_SFX_TAB);
						dirty = 1;
					}
					else if (PAD_justPressed(BTN_A) && bricked_cfg.scan_count > 0) {
						int sel = bricked_cfg.scan_sel;
						if (!bricked_cfg.scan_flags[sel]) {
							BT_pair(bricked_cfg.scan_meta[sel]);
							bricked_cfg.scan_flags[sel] = 1;
						}
						BT_connect(bricked_cfg.scan_meta[sel]);
						snprintf(bricked_cfg.status_msg, sizeof(bricked_cfg.status_msg), "Connecting %.26s...", bricked_cfg.scan_names[sel]);
						bricked_last_poll_ms = 0;
						BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
						dirty = 1;
					}
					else if (PAD_justPressed(BTN_B)) {
						BT_discovery(0);
						bricked_cfg.sub_mode = 0;
						BrickedUI_playSFX(BRICKED_SFX_BACK);
						dirty = 1;
					}
				}
				else {
					int tab_rows[5] = { 17, 10, 6, 3, bricked_cfg.tool_count > 0 ? bricked_cfg.tool_count : 1 };
					int max_rows = (bricked_cfg.tab >= 0 && bricked_cfg.tab < 5) ? tab_rows[bricked_cfg.tab] : 1;
					if (PAD_justPressed(BTN_L1) && !PWR_ignoreSettingInput(BTN_L1, show_setting)) {
						bricked_cfg.tab = (bricked_cfg.tab + 4) % 5;
						bricked_cfg.idx = 0;
						bricked_cfg.sel_anim = 0.0f;
						bricked_cfg.status_msg[0] = '\0';
						BrickedUI_playSFX(BRICKED_SFX_TAB);
						dirty = 1;
					}
					else if (PAD_justPressed(BTN_R1) && !PWR_ignoreSettingInput(BTN_R1, show_setting)) {
						bricked_cfg.tab = (bricked_cfg.tab + 1) % 5;
						bricked_cfg.idx = 0;
						bricked_cfg.sel_anim = 0.0f;
						bricked_cfg.status_msg[0] = '\0';
						BrickedUI_playSFX(BRICKED_SFX_TAB);
						dirty = 1;
					}
					else if (PAD_justRepeated(BTN_UP)) {
						bricked_cfg.idx = (bricked_cfg.idx + max_rows - 1) % max_rows;
						BrickedUI_playSFX(BRICKED_SFX_FLICK_PREV);
						dirty = 1;
					}
					else if (PAD_justRepeated(BTN_DOWN)) {
						bricked_cfg.idx = (bricked_cfg.idx + 1) % max_rows;
						BrickedUI_playSFX(BRICKED_SFX_FLICK_NEXT);
						dirty = 1;
					}
					else if (PAD_justPressed(BTN_B) || PAD_justPressed(BTN_START)) {
						bricked_cfg.open = 0;
						bricked_cfg.sub_mode = 0;
						bricked_cfg.kb_mode = 0;
						BrickedUI_playSFX(BRICKED_SFX_BACK);
						dirty = 1;
					}
					else if (PAD_justPressed(BTN_A) || PAD_justRepeated(BTN_LEFT) || PAD_justRepeated(BTN_RIGHT)) {
						int is_a = PAD_justPressed(BTN_A);
						int is_l = PAD_justRepeated(BTN_LEFT);
						int is_r = PAD_justRepeated(BTN_RIGHT);
						if (bricked_cfg.tab == 0) {
							if (bricked_cfg.idx == 0) { BrickedUI_setDisplayScale(BrickedUI_getDisplayScale() + (is_l ? -1 : 1)); BrickedUI_playSFX(BRICKED_SFX_TOGGLE); }
							else if (bricked_cfg.idx == 1) { BrickedUI_setBezelStyle(BrickedUI_getBezelStyle() + (is_l ? -1 : 1)); BrickedUI_playSFX(BRICKED_SFX_TOGGLE); }
							else if (bricked_cfg.idx == 2) { BrickedUI_setDisplayPreset(BrickedUI_getDisplayPreset() + (is_l ? -1 : 1)); BrickedUI_playSFX(BRICKED_SFX_TOGGLE); }
							else if (bricked_cfg.idx == 3) { BrickedUI_cycleTheme(); BrickedUI_playSFX(BRICKED_SFX_TOGGLE); }
							else if (bricked_cfg.idx == 4) { BrickedUI_setSfxEnabled(!BrickedUI_getSfxEnabled()); if (BrickedUI_getSfxEnabled()) BrickedUI_playSFX(BRICKED_SFX_TOGGLE); }
							else if (bricked_cfg.idx == 5) { bricked_view_mode = (bricked_view_mode == BRICKED_VIEW_SHELF) ? BRICKED_VIEW_LIST : BRICKED_VIEW_SHELF; BrickedUI_onViewSwitch(top->selected); }
							else if (bricked_cfg.idx == 6) { bricked_cart_mode = !bricked_cart_mode; BrickedUI_playSFX(BRICKED_SFX_FLIP); }
							else if (bricked_cfg.idx == 7) {
								int nb = GetBrightness() + (is_l ? -1 : 1);
								if (nb < 0) nb = 0; if (nb > 10) nb = 10;
								SetBrightness(nb); bricked_cfg.brightness = nb;
								BrickedUI_playSFX(is_l ? BRICKED_SFX_FLICK_PREV : BRICKED_SFX_FLICK_NEXT);
							}
							else if (bricked_cfg.idx == 8) {
								int nc = GetColortemp() + (is_l ? -1 : 1);
								if (nc < 0) nc = 0; if (nc > 40) nc = 40;
								SetColortemp(nc); bricked_cfg.colortemp = nc;
								BrickedUI_playSFX(is_l ? BRICKED_SFX_FLICK_PREV : BRICKED_SFX_FLICK_NEXT);
							}
							else if (bricked_cfg.idx == 9) {
								int nv = GetVolume() + (is_l ? -1 : 1);
								if (nv < 0) nv = 0; if (nv > 20) nv = 20;
								SetVolume(nv); bricked_cfg.volume = nv;
								BrickedUI_playSFX(is_l ? BRICKED_SFX_FLICK_PREV : BRICKED_SFX_FLICK_NEXT);
							}
							else if (bricked_cfg.idx == 10 || bricked_cfg.idx == 12 || bricked_cfg.idx == 14) {
								int z = (bricked_cfg.idx - 10) / 2;
								BrickedUI_setZoneLedMode(z, BrickedUI_getZoneLedMode(z) + (is_l ? -1 : 1));
								BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
							}
							else if (bricked_cfg.idx == 11 || bricked_cfg.idx == 13 || bricked_cfg.idx == 15) {
								int z = (bricked_cfg.idx - 11) / 2;
								int lb = BrickedUI_getZoneLedBrightness(z) + (is_l ? -20 : 20);
								if (lb < 20) lb = 20; if (lb > 100) lb = 100;
								BrickedUI_setZoneLedBrightness(z, lb);
								BrickedUI_playSFX(is_l ? BRICKED_SFX_FLICK_PREV : BRICKED_SFX_FLICK_NEXT);
							}
							else if (bricked_cfg.idx == 16) {
								BrickedUI_setLedCuesEnabled(!BrickedUI_getLedCuesEnabled());
								BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
							}
						}
						else if (bricked_cfg.tab == 1) {
							static const int st_opts[6] = { 0, 15, 30, 60, 120, 300 };
							static const int sl_opts[6] = { 0, 30, 60, 120, 300, 600 };
							if (bricked_cfg.idx == 0) {
								int cur = (int)CFG_getScreenTimeoutSecs(), ci = 0;
								for (int k = 0; k < 6; k++) if (st_opts[k] == cur) { ci = k; break; }
								ci = (ci + (is_l ? 5 : 1)) % 6;
								CFG_setScreenTimeoutSecs((uint32_t)st_opts[ci]);
								bricked_cfg.screen_timeout = st_opts[ci];
								BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
							}
							else if (bricked_cfg.idx == 1) {
								int cur = (int)CFG_getSuspendTimeoutSecs(), ci = 0;
								for (int k = 0; k < 6; k++) if (sl_opts[k] == cur) { ci = k; break; }
								ci = (ci + (is_l ? 5 : 1)) % 6;
								CFG_setSuspendTimeoutSecs((uint32_t)sl_opts[ci]);
								bricked_cfg.suspend_timeout = sl_opts[ci];
								BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
							}
							else if (bricked_cfg.idx == 2) { CFG_setClock24H(!CFG_getClock24H()); bricked_cfg.clock_24h = CFG_getClock24H(); BrickedUI_playSFX(BRICKED_SFX_TOGGLE); }
							else if (bricked_cfg.idx == 3) { CFG_setNTP(!CFG_getNTP()); bricked_cfg.ntp_on = CFG_getNTP(); BrickedUI_playSFX(BRICKED_SFX_TOGGLE); }
							else if (bricked_cfg.idx == 4) { CFG_setHaptics(!CFG_getHaptics()); bricked_cfg.haptics = CFG_getHaptics(); BrickedUI_playSFX(BRICKED_SFX_TOGGLE); }
							else if (bricked_cfg.idx == 5) { CFG_setMuteLEDs(!CFG_getMuteLEDs()); bricked_cfg.mute_leds = CFG_getMuteLEDs(); BrickedUI_playSFX(BRICKED_SFX_TOGGLE); }
							else if (bricked_cfg.idx == 6) {
								int nf = (CFG_getSaveFormat() + (is_l ? 2 : 1)) % 3;
								CFG_setSaveFormat(nf);
								bricked_cfg.save_format = nf;
								BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
							}
							else if (bricked_cfg.idx == 7) {
								int nf = (CFG_getStateFormat() + (is_l ? 2 : 1)) % 3;
								CFG_setStateFormat(nf);
								bricked_cfg.state_format = nf;
								BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
							}
							else if (bricked_cfg.idx == 8 && is_a) {
								BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
#ifdef BRICKED_EMBEDDED_MINARCH
								Minarch_unloadPausedGame(1);
#endif
								cleanupImageLoaderPool();
								PWR_powerOff(1);
							}
							else if (bricked_cfg.idx == 9 && is_a) {
								BrickedUI_playSFX(BRICKED_SFX_QUIT);
#ifdef BRICKED_EMBEDDED_MINARCH
								Minarch_unloadPausedGame(1);
#endif
								cleanupImageLoaderPool();
								PWR_powerOff(0);
							}
						}
						else if (bricked_cfg.tab == 2) {
							if (bricked_cfg.idx == 0 && WIFI_supported()) {
								WIFI_enable(!WIFI_enabled());
								bricked_last_poll_ms = 0;
								BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
							}
							else if (bricked_cfg.idx == 1 && is_a && WIFI_supported()) {
								static int bricked_wifi_inited = 0;
								if (!bricked_wifi_inited) { WIFI_init(); bricked_wifi_inited = 1; }
								if (!WIFI_enabled()) WIFI_enable(1);
								struct WIFI_network nets[BRICKED_SCAN_MAX];
								int found = WIFI_scan(nets, BRICKED_SCAN_MAX);
								if (found < 0) found = 0;
								bricked_cfg.scan_count = 0;
								for (int i = 0; i < found && bricked_cfg.scan_count < BRICKED_SCAN_MAX; i++) {
									if (!nets[i].ssid[0]) continue;
									int k = bricked_cfg.scan_count++;
									snprintf(bricked_cfg.scan_names[k], sizeof(bricked_cfg.scan_names[0]), "%s", nets[i].ssid);
									snprintf(bricked_cfg.scan_meta[k], sizeof(bricked_cfg.scan_meta[0]), "%s", (nets[i].security == SECURITY_NONE) ? "Open" : "WPA");
									bricked_cfg.scan_flags[k] = (int)nets[i].security;
								}
								bricked_cfg.scan_sel = 0;
								bricked_cfg.status_msg[0] = '\0';
								bricked_cfg.sub_mode = 1;
								BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
							}
							else if (bricked_cfg.idx == 2 && is_a) {
								Entry* pak = entryFromPakName("Wi-Fi Drop");
								if (pak) { BrickedUI_playSFX(BRICKED_SFX_TOGGLE); bricked_cfg.open = 0; Entry_open(pak); Entry_free(pak); }
							}
							else if (bricked_cfg.idx == 3) {
								CFG_setRAEnable(!CFG_getRAEnable());
								bricked_cfg.ra_enabled = CFG_getRAEnable();
								BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
							}
							else if (bricked_cfg.idx == 4) {
								CFG_setRAHardcoreMode(!CFG_getRAHardcoreMode());
								bricked_cfg.ra_hardcore = CFG_getRAHardcoreMode();
								BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
							}
							else if (bricked_cfg.idx == 5 && is_a) {
								const char* u = CFG_getRAUsername();
								bricked_cfg.kb_mode = 1;
								snprintf(bricked_cfg.kb_buf, sizeof(bricked_cfg.kb_buf), "%s", u ? u : "");
								bricked_cfg.kb_len = (int)strlen(bricked_cfg.kb_buf);
								bricked_cfg.kb_row = 1;
								bricked_cfg.kb_col = 0;
								bricked_cfg.kb_shift = 0;
								bricked_cfg.sub_mode = 2;
								BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
							}
						}
						else if (bricked_cfg.tab == 3) {
							if (bricked_cfg.idx == 0 && BT_supported()) {
								BT_enable(!BT_enabled());
								bricked_last_poll_ms = 0;
								BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
							}
							else if (bricked_cfg.idx == 1 && is_a && BT_supported()) {
								static int bricked_bt_inited = 0;
								if (!bricked_bt_inited) { BT_init(); bricked_bt_inited = 1; }
								if (!BT_enabled()) BT_enable(1);
								BT_discovery(1);
								struct BT_devicePaired paired[BRICKED_SCAN_MAX];
								struct BT_device avail[BRICKED_SCAN_MAX];
								int np = BT_pairedDevices(paired, BRICKED_SCAN_MAX);
								int na = BT_availableDevices(avail, BRICKED_SCAN_MAX);
								if (np < 0) np = 0;
								if (na < 0) na = 0;
								bricked_cfg.scan_count = 0;
								for (int i = 0; i < np && bricked_cfg.scan_count < BRICKED_SCAN_MAX; i++) {
									int k = bricked_cfg.scan_count++;
									snprintf(bricked_cfg.scan_names[k], sizeof(bricked_cfg.scan_names[0]), "%s", paired[i].remote_name[0] ? paired[i].remote_name : paired[i].remote_addr);
									snprintf(bricked_cfg.scan_meta[k], sizeof(bricked_cfg.scan_meta[0]), "%s", paired[i].remote_addr);
									bricked_cfg.scan_flags[k] = 1;
								}
								for (int i = 0; i < na && bricked_cfg.scan_count < BRICKED_SCAN_MAX; i++) {
									int dup = 0;
									for (int j = 0; j < bricked_cfg.scan_count; j++) if (strcmp(bricked_cfg.scan_meta[j], avail[i].addr) == 0) dup = 1;
									if (dup) continue;
									int k = bricked_cfg.scan_count++;
									snprintf(bricked_cfg.scan_names[k], sizeof(bricked_cfg.scan_names[0]), "%s", avail[i].name[0] ? avail[i].name : avail[i].addr);
									snprintf(bricked_cfg.scan_meta[k], sizeof(bricked_cfg.scan_meta[0]), "%s", avail[i].addr);
									bricked_cfg.scan_flags[k] = 0;
								}
								bricked_cfg.scan_sel = 0;
								bricked_cfg.status_msg[0] = '\0';
								bricked_cfg.sub_mode = 3;
								BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
							}
							else if (bricked_cfg.idx == 2) {
								int ns = (GetAudioSink() + (is_l ? 2 : 1)) % 3;
								SetAudioSink(ns);
								bricked_cfg.audio_sink = ns;
								BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
							}
						}
						else if (bricked_cfg.tab == 4 && is_a && bricked_cfg.idx >= 0 && bricked_cfg.idx < bricked_cfg.tool_count) {
							BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
							const char* tp = bricked_cfg.tool_paths[bricked_cfg.idx];
							if (strcmp(tp, "__BRICKED_SEARCH__") == 0) {
								bricked_cfg.kb_mode = 3;
								bricked_cfg.kb_buf[0] = '\0';
								bricked_cfg.kb_len = 0;
								bricked_cfg.kb_row = 1;
								bricked_cfg.kb_col = 0;
								bricked_cfg.kb_shift = 0;
								bricked_cfg.sub_mode = 2;
							} else if (strcmp(tp, "__BRICKED_RANDOM__") == 0) {
								bricked_cfg.open = 0;
								if (bricked_tab_count > 1) {
									bricked_active_tab = 1;
									openDirectory(bricked_tabs[1].path, 0);
									bricked_cache_dirty = 1;
								}
								int rom_idxs[512], rc = 0;
								for (int k = 0; k < top->entries->count && rc < 512; k++) {
									Entry* e = top->entries->items[k];
									if (e->type == ENTRY_ROM) rom_idxs[rc++] = k;
								}
								if (rc > 0) {
									srand((unsigned int)SDL_GetTicks());
									int pick = rom_idxs[rand() % rc];
									top->selected = pick;
									top->start = pick;
									top->end = MIN(top->entries->count, top->start + MAIN_ROW_COUNT);
									Entry* chosen = top->entries->items[pick];
									char ap[512] = {0}, pc[512];
									strncpy(pc, chosen->path, sizeof(pc) - 1); pc[sizeof(pc) - 1] = '\0';
									char* sl = strrchr(pc, '/');
									if (sl) { *sl = '\0'; char st[256]; strncpy(st, sl + 1, sizeof(st) - 1); st[sizeof(st) - 1] = '\0'; char* dt = strrchr(st, '.'); if (dt) *dt = '\0'; snprintf(ap, sizeof(ap), "%s/.media/%s.png", pc, st); }
									BrickedShelfItem li = { chosen->name, chosen->path, ap, 0 };
									BrickedUI_haptic(4, 24);
									BrickedUI_playLaunchAnim(screen, &li, bricked_cart_mode, -1);
									Entry_open(chosen);
								} else {
									BrickedUI_showToast("No games found", 0xCC2830);
								}
							} else if (strcmp(tp, "__BRICKED_SCRAPER__") == 0) {
								bricked_cfg.open = 0;
								runBrickedScraper();
							} else if (strcmp(tp, "__BRICKED_OTA__") == 0) {
								bricked_cfg.open = 0;
								runBrickedOtaCheck();
							} else {
								bricked_cfg.open = 0;
								Entry* pak = Entry_newNamed(bricked_cfg.tool_paths[bricked_cfg.idx], ENTRY_PAK, bricked_cfg.tool_names[bricked_cfg.idx]);
								if (pak) { Entry_open(pak); Entry_free(pak); }
							}
						}
						(void)is_r;
						dirty = 1;
					}
				}
			}
			else if (bricked_switcher_open) {
				BrickedSwitcherBuf sw_buf[MAX_RECENTS + 1];
				BrickedSwitcherItem sw_items[MAX_RECENTS + 1];
				int sw_cnt = brickedBuildSwitcher(sw_buf, sw_items, MAX_RECENTS + 1);
				if (sw_cnt > 0 && bricked_switcher_idx >= sw_cnt) bricked_switcher_idx = sw_cnt - 1;
				if (sw_cnt > 0 && PAD_justRepeated(BTN_LEFT)) {
					bricked_switcher_idx = (bricked_switcher_idx + sw_cnt - 1) % sw_cnt;
					BrickedUI_playSFX(BRICKED_SFX_FLICK_PREV);
					BrickedUI_haptic(1, 8);
					dirty = 1;
				}
				else if (sw_cnt > 0 && PAD_justRepeated(BTN_RIGHT)) {
					bricked_switcher_idx = (bricked_switcher_idx + 1) % sw_cnt;
					BrickedUI_playSFX(BRICKED_SFX_FLICK_NEXT);
					BrickedUI_haptic(1, 8);
					dirty = 1;
				}
				else if (PAD_justPressed(BTN_B) || PAD_justPressed(BTN_SELECT)) {
					bricked_switcher_open = 0;
					BrickedUI_playSFX(BRICKED_SFX_BACK);
					dirty = 1;
				}
				else if (sw_cnt > 0 && PAD_justPressed(BTN_X) && sw_items[bricked_switcher_idx].is_in_ram) {
#ifdef BRICKED_EMBEDDED_MINARCH
					Minarch_unloadPausedGame(1);
#endif
					bricked_suspended_rom[0] = '\0';
					if (bricked_suspended_surf) { SDL_FreeSurface(bricked_suspended_surf); bricked_suspended_surf = NULL; }
					unlink(BRICKED_SUSPENDED_PATH);
					BrickedUI_showToast("Closed RAM Game", 0x565E6A);
					BrickedUI_playSFX(BRICKED_SFX_QUIT);
					BrickedUI_haptic(3, 20);
					dirty = 1;
				}
				else if (sw_cnt > 0 && PAD_justPressed(BTN_A)) {
					char rpath[256];
					snprintf(rpath, sizeof(rpath), "%s", sw_buf[bricked_switcher_idx].path);
					int in_ram = sw_items[bricked_switcher_idx].is_in_ram;
					SDL_Surface* rshot = sw_items[bricked_switcher_idx].live_surf;
					bricked_switcher_open = 0;
					if (in_ram) {
						BrickedUI_playShrinkAnim(screen, rshot, bricked_view_mode, 1);
					} else {
						BrickedShelfItem li = { sw_buf[bricked_switcher_idx].title, rpath, sw_buf[bricked_switcher_idx].art_path, 0 };
						BrickedUI_playLaunchAnim(screen, &li, bricked_cart_mode, -1);
					}
					readyResumePath(rpath, ENTRY_ROM);
					should_resume = in_ram ? 0 : can_resume;
					startgame = 1;
					openRom(rpath, NULL);
					dirty = 1;
				}
			}
			else if (bricked_slots_open) {
				// 2x4 Save States Grid navigation (Left/Right = +-1, Up/Down = +-4, X = Per-Game Core)
				if (PAD_justRepeated(BTN_LEFT)) {
					bricked_slot_idx = (bricked_slot_idx + 7) % 8;
					BrickedUI_playSFX(BRICKED_SFX_FLICK_PREV);
					dirty = 1;
				}
				else if (PAD_justRepeated(BTN_RIGHT)) {
					bricked_slot_idx = (bricked_slot_idx + 1) % 8;
					BrickedUI_playSFX(BRICKED_SFX_FLICK_NEXT);
					dirty = 1;
				}
				else if (PAD_justRepeated(BTN_UP) || PAD_justRepeated(BTN_DOWN)) {
					bricked_slot_idx = (bricked_slot_idx + 4) % 8;
					BrickedUI_playSFX(BRICKED_SFX_TAB);
					dirty = 1;
				}
				else if (PAD_justPressed(BTN_X) && total > 0) {
					Entry* slot_entry = top->entries->items[top->selected];
					if (slot_entry && slot_entry->type == ENTRY_ROM) {
						int ov = BrickedUI_cycleCoreOverride(slot_entry->path);
						char msg[48];
						snprintf(msg, sizeof(msg), "Core: %s", BrickedUI_coreOverrideLabel(ov));
						BrickedUI_showToast(msg, 0x4A90E2);
						BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
						BrickedUI_haptic(2, 14);
						dirty = 1;
					}
				}
				else if (PAD_justPressed(BTN_B) || PAD_justPressed(BTN_Y)) {
					bricked_slots_open = 0;
					BrickedUI_playSFX(BRICKED_SFX_BACK);
					dirty = 1;
				}
				else if (PAD_justPressed(BTN_A) && total > 0) {
					Entry* slot_entry = top->entries->items[top->selected];
					bricked_resume_slot = bricked_slot_idx;
					bricked_slots_open = 0;
					BrickedUI_haptic(3, 18);
					if (slot_entry->type == ENTRY_ROM) {
						char ap[512] = {0}, pc[512];
						strncpy(pc, slot_entry->path, sizeof(pc) - 1); pc[sizeof(pc) - 1] = '\0';
						char* sl = strrchr(pc, '/');
						if (sl) { *sl = '\0'; char st[256]; strncpy(st, sl + 1, sizeof(st) - 1); st[sizeof(st) - 1] = '\0'; char* dt = strrchr(st, '.'); if (dt) *dt = '\0'; snprintf(ap, sizeof(ap), "%s/.media/%s.png", pc, st); }
						BrickedShelfItem li = { slot_entry->name, slot_entry->path, ap, 0 };
						BrickedUI_playLaunchAnim(screen, &li, bricked_cart_mode, bricked_resume_slot);
					}
					Entry_open(slot_entry);
					dirty = 1;
				}
			}
			else {
				if (PAD_justPressed(BTN_SELECT)) {
					bricked_select_press_ms = now;
					bricked_select_hold_fired = 0;
				}
				if (PAD_isPressed(BTN_SELECT) && !bricked_select_hold_fired && (now - bricked_select_press_ms >= BRICKED_SELECT_HOLD_MS)) {
					// Hold SELECT opens Card-Style Game Switcher
					bricked_select_hold_fired = 1;
					bricked_switcher_open = 1;
					bricked_switcher_idx = 0;
					BrickedUI_playSFX(BRICKED_SFX_TAB);
					BrickedUI_haptic(3, 18);
					dirty = 1;
				}
				else if (PAD_justPressed(BTN_START) || (!bricked_menu_hold_fired && PAD_tappedMenu(now))) {
					// BrickedUI: Tap MENU or START opens 240x160 5-tab Settings Hub
					bricked_cfg.open = 1;
					bricked_cfg.sub_mode = 0;
					bricked_cfg.kb_mode = 0;
					bricked_cfg.status_msg[0] = '\0';
					bricked_cfg.slide = 0.0f;
					bricked_cfg.tab_anim = (float)bricked_cfg.tab;
					bricked_cfg.sel_anim = 0.0f;
					populateBrickedTools(&bricked_cfg);
					bricked_cfg.brightness = GetBrightness();
					bricked_cfg.colortemp = GetColortemp();
					bricked_cfg.volume = GetVolume();
					bricked_cfg.screen_timeout = (int)CFG_getScreenTimeoutSecs();
					bricked_cfg.suspend_timeout = (int)CFG_getSuspendTimeoutSecs();
					bricked_cfg.clock_24h = CFG_getClock24H();
					bricked_cfg.ntp_on = CFG_getNTP();
					bricked_cfg.haptics = CFG_getHaptics();
					bricked_cfg.mute_leds = CFG_getMuteLEDs();
					bricked_cfg.save_format = CFG_getSaveFormat();
					bricked_cfg.state_format = CFG_getStateFormat();
					bricked_cfg.audio_sink = GetAudioSink();
					bricked_cfg.ra_enabled = CFG_getRAEnable();
					bricked_cfg.ra_hardcore = CFG_getRAHardcoreMode();
					{ const char* u = CFG_getRAUsername(); snprintf(bricked_cfg.ra_user, sizeof(bricked_cfg.ra_user), "%s", u ? u : ""); }
					bricked_last_poll_ms = 0;
					BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
					dirty = 1;
				}
				else if (PAD_justReleased(BTN_SELECT) && !bricked_select_hold_fired) {
					// BrickedUI: Tap SELECT cleanly toggles List <-> Shelf View
					bricked_view_mode = (bricked_view_mode == BRICKED_VIEW_SHELF) ? BRICKED_VIEW_LIST : BRICKED_VIEW_SHELF;
					BrickedUI_onViewSwitch(top->selected);
					dirty = 1;
				}
				else if (bricked_tab_count > 1 && PAD_justPressed(BTN_L2) && !PAD_isPressed(BTN_R2)) {
					// BrickedUI: L2 switches to previous Header Tab (GBA / Recent / Fav / Tools)
					bricked_active_tab = (bricked_active_tab + bricked_tab_count - 1) % bricked_tab_count;
					openDirectory(bricked_tabs[bricked_active_tab].path, 0);
					bricked_cache_dirty = 1;
					total = top->entries->count;
					selected = top->selected;
					BrickedUI_onViewSwitch(top->selected);
					BrickedUI_playSFX(BRICKED_SFX_TAB);
					dirty = 1;
				}
				else if (bricked_tab_count > 1 && PAD_justPressed(BTN_R2) && !PAD_isPressed(BTN_L2)) {
					// BrickedUI: R2 switches to next Header Tab (GBA / Recent / Fav / Tools)
					bricked_active_tab = (bricked_active_tab + 1) % bricked_tab_count;
					openDirectory(bricked_tabs[bricked_active_tab].path, 0);
					bricked_cache_dirty = 1;
					total = top->entries->count;
					selected = top->selected;
					BrickedUI_onViewSwitch(top->selected);
					BrickedUI_playSFX(BRICKED_SFX_TAB);
					dirty = 1;
				}
				else if (total > 0 && top->alphas->count > 1 && PAD_justRepeated(BTN_L1) && !PWR_ignoreSettingInput(BTN_L1, show_setting)) {
					// BrickedUI: L1 hops to previous letter in the list + big A-Z badge + haptic
					Entry* ce = top->entries->items[selected];
					int ai = ce->alpha - 1;
					if (ai < 0) ai = top->alphas->count - 1;
					selected = top->alphas->items[ai];
					top->start = selected;
					top->end = MIN(total, top->start + MAIN_ROW_COUNT);
					if (top->end - top->start < MAIN_ROW_COUNT && total >= MAIN_ROW_COUNT) top->start = total - MAIN_ROW_COUNT;
					Entry* te = top->entries->items[selected];
					if (te && te->name && te->name[0]) BrickedUI_showAlphaBadge(te->name[0]);
					BrickedUI_haptic(2, 12);
				}
				else if (total > 0 && top->alphas->count > 1 && PAD_justRepeated(BTN_R1) && !PWR_ignoreSettingInput(BTN_R1, show_setting)) {
					// BrickedUI: R1 hops to next letter in the list + big A-Z badge + haptic
					Entry* ce = top->entries->items[selected];
					int ai = ce->alpha + 1;
					if (ai >= top->alphas->count) ai = 0;
					selected = top->alphas->items[ai];
					top->start = selected;
					top->end = MIN(total, top->start + MAIN_ROW_COUNT);
					if (top->end - top->start < MAIN_ROW_COUNT && total >= MAIN_ROW_COUNT) top->start = total - MAIN_ROW_COUNT;
					Entry* te = top->entries->items[selected];
					if (te && te->name && te->name[0]) BrickedUI_showAlphaBadge(te->name[0]);
					BrickedUI_haptic(2, 12);
				}
				else if (total>0) {
					if (bricked_view_mode == BRICKED_VIEW_SHELF) {
						if (PAD_justRepeated(BTN_LEFT) || PAD_justRepeated(BTN_UP)) {
							selected = (selected - 1 + total) % total;
						}
						else if (PAD_justRepeated(BTN_RIGHT) || PAD_justRepeated(BTN_DOWN)) {
							selected = (selected + 1) % total;
						}
						if (selected < top->start) { top->start = selected; top->end = MIN(total, top->start + MAIN_ROW_COUNT); }
						else if (selected >= top->end) { top->end = selected + 1; top->start = MAX(0, top->end - MAIN_ROW_COUNT); }
					}
					else {
						if (PAD_justRepeated(BTN_UP)) {
							if (selected==0 && !PAD_justPressed(BTN_UP)) {
								// stop at top
							}
							else {
								selected -= 1;
								if (selected<0) {
									selected = total-1;
									int start = total - MAIN_ROW_COUNT;
									top->start = (start<0) ? 0 : start;
									top->end = total;
								}
								else if (selected<top->start) {
									top->start -= 1;
									top->end -= 1;
								}
							}
						}
						else if (PAD_justRepeated(BTN_DOWN)) {
							if (selected==total-1 && !PAD_justPressed(BTN_DOWN)) {
								// stop at bottom
							}
							else {
								selected += 1;
								if (selected>=total) {
									selected = 0;
									top->start = 0;
									top->end = (total<MAIN_ROW_COUNT) ? total : MAIN_ROW_COUNT;
								}
								else if (selected>=top->end) {
									top->start += 1;
									top->end += 1;
								}
							}
						}
						if (PAD_justRepeated(BTN_LEFT)) {
							selected -= MAIN_ROW_COUNT;
							if (selected<0) {
								selected = 0;
								top->start = 0;
								top->end = (total<MAIN_ROW_COUNT) ? total : MAIN_ROW_COUNT;
							}
							else if (selected<top->start) {
								top->start -= MAIN_ROW_COUNT;
								if (top->start<0) top->start = 0;
								top->end = top->start + MAIN_ROW_COUNT;
							}
						}
						else if (PAD_justRepeated(BTN_RIGHT)) {
							selected += MAIN_ROW_COUNT;
							if (selected>=total) {
								selected = total-1;
								int start = total - MAIN_ROW_COUNT;
								top->start = (start<0) ? 0 : start;
								top->end = total;
							}
							else if (selected>=top->end) {
								top->end += MAIN_ROW_COUNT;
								if (top->end>total) top->end = total;
								top->start = top->end - MAIN_ROW_COUNT;
							}
						}
					}
				}

				if (selected!=top->selected) {
					int nav_dir = ((selected > top->selected && !(top->selected == 0 && selected == total - 1)) || (top->selected == total - 1 && selected == 0)) ? 1 : -1;
					top->selected = selected;
					BrickedUI_onNavigate(nav_dir, bricked_view_mode);
					dirty = 1;
				}

				Entry* entry = (total > 0) ? top->entries->items[top->selected] : NULL;

				if (dirty && total>0)
					readyResume(entry);

				if (total>0 && entry && entry->type == ENTRY_ROM && PAD_justPressed(BTN_FN1)) {
					// BrickedUI: FN1 toggles Favorite on selected game + micro-toast + haptic
					int added = BrickedUI_toggleFavorite(entry->path);
					BrickedUI_showToast(added ? "Added to Favorites" : "Removed Favorite", added ? 0xF5B818 : 0x565E6A);
					BrickedUI_haptic(2, 14);
					if (exactMatch(top->path, FAUX_FAVS_PATH)) {
						Directory* old_top = top;
						top = Directory_new(FAUX_FAVS_PATH, 0);
						stack->items[stack->count - 1] = top;
						Directory_free(old_top);
						bricked_cache_dirty = 1;
						total = top->entries->count;
					}
					dirty = 1;
				}
				else if (total>0 && entry && entry->type == ENTRY_ROM && PAD_justPressed(BTN_FN2)) {
					// BrickedUI: FN2 cycles game status tag (Playing / Beaten / Backlog / None) + micro-toast + haptic
					BrickedStatusTag nt = BrickedUI_cycleStatusTag(entry->path);
					const char* tl = BrickedUI_statusTagLabel(nt);
					char tmsg[48];
					if (tl) snprintf(tmsg, sizeof(tmsg), "Tagged: %s", tl);
					else snprintf(tmsg, sizeof(tmsg), "Tag Cleared");
					uint32_t tc = (nt == BRICKED_STATUS_PLAYING) ? 0x22A062 : ((nt == BRICKED_STATUS_BEATEN) ? 0xD89818 : ((nt == BRICKED_STATUS_BACKLOG) ? 0x4A6FA5 : 0x565E6A));
					BrickedUI_showToast(tmsg, tc);
					BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
					BrickedUI_haptic(2, 14);
					if (exactMatch(top->path, FAUX_PLAYING_PATH) || exactMatch(top->path, FAUX_BACKLOG_PATH)) {
						char rpath[256]; snprintf(rpath, sizeof(rpath), "%s", top->path);
						Directory* old_top = top;
						top = Directory_new(rpath, 0);
						stack->items[stack->count - 1] = top;
						Directory_free(old_top);
						bricked_cache_dirty = 1;
						total = top->entries->count;
					}
					dirty = 1;
				}
				else if (total>0 && entry && entry->type == ENTRY_ROM && PAD_justPressed(BTN_Y)) {
					// BrickedUI: Y opens 3:2 Screenshot Save States Drawer
					bricked_slots_open = 1;
					bricked_slot_idx = 0;
					BrickedUI_onSlotsOpen();
					dirty = 1;
				}
				else if (PAD_justPressed(BTN_X)) {
					// BrickedUI: X toggles Box Art <-> Physical GBA Cartridge in both Shelf & List views
					bricked_cart_mode = !bricked_cart_mode;
					BrickedUI_playSFX(BRICKED_SFX_FLIP);
					dirty = 1;
				}
				else if (total>0 && entry && PAD_justPressed(BTN_A)) {
					if (entry->type == ENTRY_ROM) {
						int in_ram_resume = 0;
						SDL_Surface* rshot = bricked_suspended_surf;
#ifdef BRICKED_EMBEDDED_MINARCH
						in_ram_resume = (Minarch_hasPausedGame() && exactMatch((char*)Minarch_getPausedRomPath(), entry->path));
						if (Minarch_getPausedScreenshot()) rshot = Minarch_getPausedScreenshot();
#endif
						if (in_ram_resume) {
							BrickedUI_playShrinkAnim(screen, rshot, bricked_view_mode, 1);
						} else {
							char ap[512] = {0}, pc[512];
							strncpy(pc, entry->path, sizeof(pc) - 1); pc[sizeof(pc) - 1] = '\0';
							char* sl = strrchr(pc, '/');
							if (sl) { *sl = '\0'; char st[256]; strncpy(st, sl + 1, sizeof(st) - 1); st[sizeof(st) - 1] = '\0'; char* dt = strrchr(st, '.'); if (dt) *dt = '\0'; snprintf(ap, sizeof(ap), "%s/.media/%s.png", pc, st); }
							BrickedShelfItem li = { entry->name, entry->path, ap, 0 };
							BrickedUI_playLaunchAnim(screen, &li, bricked_cart_mode, -1);
						}
					} else if (entry->type == ENTRY_DIR) {
						BrickedUI_playSFX(BRICKED_SFX_TAB);
					} else {
						BrickedUI_playSFX(BRICKED_SFX_TOGGLE);
					}
					Entry_open(entry);
					if(entry->type == ENTRY_DIR) {
						animationdirection = ANIM_NONE;
						total = top->entries->count;
						bricked_cache_dirty = 1;
						BrickedUI_onViewSwitch(top->selected);
					}
					dirty = 1;

					if (total>0) readyResume(top->entries->items[top->selected]);
				}
				else if (PAD_justPressed(BTN_B) && stack->count>1 && (bricked_tab_count == 0 || !exactMatch(top->path, bricked_tabs[bricked_active_tab].path))) {
					closeDirectory();
					BrickedUI_playSFX(BRICKED_SFX_BACK);
					bricked_cache_dirty = 1;
					BrickedUI_onViewSwitch(top->selected);
					animationdirection = ANIM_NONE;
					total = top->entries->count;
					dirty = 1;

					if (total>0) readyResume(top->entries->items[top->selected]);
				}
			}
		}

		if (currentScreen == SCREEN_GAMELIST && !startgame && (BrickedUI_isAnimating() || (bricked_cfg.open && (bricked_cfg.slide < 0.99f || fabsf((float)bricked_cfg.tab - bricked_cfg.tab_anim) > 0.02f)))) {
			dirty = 1;
		}

		if(dirty) {
			int bricked_skip_flip = 0;
			SDL_Surface *tmpOldScreen = NULL;
			SDL_Surface * switcherSur = NULL;
			// NOTE:22 This causes slowdown when CFG_getMenuTransitions is set to false because animationdirection turns > 0 somewhere but is never set back to 0 and so this code runs on every action, will fix later
			if(animationdirection != ANIM_NONE || (lastScreen==SCREEN_GAMELIST && currentScreen == SCREEN_GAMESWITCHER)) {
				if(tmpOldScreen) SDL_FreeSurface(tmpOldScreen);
				tmpOldScreen = GFX_captureRendererToSurface();
				SDL_SetSurfaceBlendMode(tmpOldScreen,SDL_BLENDMODE_BLEND);
			}

			// clear only background layer on start
			if(lastScreen==SCREEN_GAME || lastScreen==SCREEN_OFF) {
				GFX_clearLayers(LAYER_ALL);
			}
			else {
				GFX_clearLayers(LAYER_TRANSITION);
				if(lastScreen!=SCREEN_GAMELIST)
					GFX_clearLayers(LAYER_THUMBNAIL);
				GFX_clearLayers(LAYER_SCROLLTEXT);
				GFX_clearLayers(LAYER_IDK2);
			}
			if (currentScreen != SCREEN_GAMELIST) GFX_clear(screen);

			if(CFG_getGameSwitcherCurtain() > 0 && currentScreen == SCREEN_GAMESWITCHER) {
				GFX_blitTopCurtain(screen);
				GFX_blitBottomCurtain(screen);
			}

			int ow = (currentScreen != SCREEN_GAMELIST) ? GFX_blitHardwareGroup(screen, show_setting) : 0;
			if (currentScreen == SCREEN_QUICKMENU) {
				if(lastScreen != SCREEN_QUICKMENU) {
					GFX_clearLayers(LAYER_BACKGROUND);
					GFX_clearLayers(LAYER_THUMBNAIL);
				}

				Entry *current = qm_row == 0 ? quick->items[qm_col] : quickActions->items[qm_col];
				char newBgPath[MAX_PATH];
				char fallbackBgPath[MAX_PATH];

				sprintf(newBgPath, SDCARD_PATH "/.media/quick_%s%s.png", current->name, 
					!strcmp(current->name,"Wifi") && !CFG_getWifi() || 							// wifi or wifi_off, based on state
					!strcmp(current->name,"Bluetooth") && !CFG_getBluetooth() ? "_off" : "");	// bluetooth or bluetooth_off, based on state
				sprintf(fallbackBgPath, SDCARD_PATH "/.media/quick.png");

				// background
				if(!exists(newBgPath))
					strncpy(newBgPath, fallbackBgPath, sizeof(newBgPath) - 1);

				if(strcmp(newBgPath, folderBgPath) != 0) {
					strncpy(folderBgPath, newBgPath, sizeof(folderBgPath) - 1);
					startLoadFolderBackground(newBgPath, onBackgroundLoaded, NULL);
				}

				// buttons (duped and trimmed from below)
				if (show_setting && !GetHDMI()) GFX_blitHardwareHints(screen, show_setting);
				else GFX_blitButtonGroup((char*[]){ BTN_SLEEP==BTN_POWER?"POWER":"MENU","SLEEP",  NULL }, 0, screen, 0);

				GFX_blitButtonGroup((char*[]){ "B","BACK", "A","OPEN", NULL }, 1, screen, 1);

				if(CFG_getShowQuickswitcherUI()) {
					#define MENU_ITEM_SIZE 72 // item size, top line
					#define MENU_MARGIN_Y 32 // space between main UI elements and quick menu
					#define MENU_MARGIN_X 40 // space between main UI elements and quick menu
					#define MENU_ITEM_MARGIN 18 // space between items, top line
					#define MENU_TOGGLE_MARGIN 8 // space between items, bottom line
					#define MENU_LINE_MARGIN 8 // space between top and bottom line

					// this is flexible, not sure I like it at smaller scales than 3 though
					//int item_size = screen->h - SCALE1(PADDING + PILL_SIZE + BUTTON_MARGIN + // top pill area
					//	MENU_MARGIN_Y + MENU_LINE_MARGIN + PILL_SIZE + MENU_MARGIN_Y + // our own area
					//	BUTTON_MARGIN + PILL_SIZE + PADDING); // bottom pill area

					int item_space_y = screen->h - SCALE1(PADDING + PILL_SIZE + BUTTON_MARGIN + // top pill area
						MENU_MARGIN_Y + MENU_LINE_MARGIN + PILL_SIZE + MENU_MARGIN_Y + // our own area
						BUTTON_MARGIN + PILL_SIZE + PADDING);
					int item_size = SCALE1(MENU_ITEM_SIZE);
					int item_extra_y = item_space_y - item_size;
					int item_space_x = screen->w - SCALE1(PADDING + MENU_MARGIN_X + MENU_MARGIN_X + PADDING);
					// extra left margin for the first item in order to properly center all of them in the
					// available space
					int item_inset_x = (item_space_x - SCALE1(qm_slots * MENU_ITEM_SIZE + (qm_slots - 1) * MENU_ITEM_MARGIN)) / 2;

					// primary
					ox = SCALE1(PADDING + MENU_MARGIN_X) + item_inset_x;
					oy = SCALE1(PADDING + PILL_SIZE + BUTTON_MARGIN + MENU_MARGIN_Y) + item_extra_y / 2;
					// just to keep selection visible.
					// every display should be able to fit three items, we shift horizontally to accomodate.
					ox -= qm_shift * (item_size + SCALE1(MENU_ITEM_MARGIN));
					for (int c = 0; c < quick->count; c++)
					{
						SDL_Rect item_rect = {ox, oy, item_size, item_size};
						Entry *item = quick->items[c];

						SDL_Color text_color = uintToColour(THEME_COLOR4_255);
						uint32_t item_color = THEME_COLOR3;
						uint32_t icon_color = THEME_COLOR4;

						if(qm_row == 0 && qm_col == c) {
							text_color = uintToColour(THEME_COLOR5_255);
							item_color = THEME_COLOR1;
							icon_color = THEME_COLOR5;
						}

						GFX_blitRectColor(ASSET_STATE_BG, screen, &item_rect, item_color);

						char icon_path[MAX_PATH];
						sprintf(icon_path, SDCARD_PATH "/.system/res/%s@%ix.png", item->name, FIXED_SCALE);
						SDL_Surface* bmp = IMG_Load(icon_path);
						if(bmp) {
							SDL_Surface* converted = SDL_ConvertSurfaceFormat(bmp, screen->format->format, 0);
							if (converted) {
								SDL_FreeSurface(bmp);
								bmp = converted;
							}
						}
						if(bmp) {
							// Calculate the position to center the source surface
							int x = (item_rect.w - bmp->w) / 2;
							int y = (item_rect.h - SCALE1(FONT_TINY + BUTTON_MARGIN) - bmp->h) / 2;
							SDL_Rect destRect = { ox+x, oy+y, 0, 0 };  // width/height not required
							//SDL_BlitSurface(bmp, NULL, screen, &destRect);

							GFX_blitSurfaceColor(bmp, NULL, screen, &destRect, icon_color);
						}

						int w, h;
						GFX_sizeText(font.tiny, item->name, SCALE1(FONT_TINY), &w, &h);
						SDL_Rect text_rect = {item_rect.x + (item_size - w) / 2, item_rect.y + item_size - h - SCALE1(BUTTON_MARGIN), w, h};
						GFX_blitText(font.tiny, item->name, SCALE1(FONT_TINY), text_color, screen, &text_rect);

						ox += item_rect.w + SCALE1(MENU_ITEM_MARGIN);
					}

					// secondary
					ox = SCALE1(PADDING + MENU_MARGIN_X);
					ox += (screen->w - SCALE1(PADDING + MENU_MARGIN_X + MENU_MARGIN_X + PADDING) - SCALE1(quickActions->count * PILL_SIZE) - SCALE1((quickActions->count - 1) * MENU_TOGGLE_MARGIN))/2;
					oy = SCALE1(PADDING + PILL_SIZE + BUTTON_MARGIN + MENU_MARGIN_Y + MENU_LINE_MARGIN) + item_size + item_extra_y / 2;
					for (int c = 0; c < quickActions->count; c++) {
						SDL_Rect item_rect = {ox, oy, SCALE1(PILL_SIZE), SCALE1(PILL_SIZE)};
						Entry *item = quickActions->items[c];

						SDL_Color text_color = uintToColour(THEME_COLOR4_255);
						uint32_t item_color = THEME_COLOR3;
						uint32_t icon_color = THEME_COLOR4;

						if(qm_row == 1 && qm_col == c) {
							text_color = uintToColour(THEME_COLOR5_255);
							item_color = THEME_COLOR1;
							icon_color = THEME_COLOR5;
						}

						GFX_blitPillColor(ASSET_WHITE_PILL, screen, &item_rect, item_color, RGB_WHITE);

						int asset = ASSET_WIFI_OFF;
						if (!strcmp(item->name,"Wifi"))
							asset = CFG_getWifi() ? ASSET_WIFI : ASSET_WIFI_OFF;
						else if (!strcmp(item->name,"Bluetooth"))
							asset = CFG_getBluetooth() ? ASSET_BLUETOOTH : ASSET_BLUETOOTH_OFF;
						else if (!strcmp(item->name,"Sleep"))
							asset = ASSET_SUSPEND;
						else if (!strcmp(item->name,"Reboot"))
							asset = ASSET_RESTART;
						else if (!strcmp(item->name,"Poweroff"))
							asset = ASSET_POWEROFF;
						else if (!strcmp(item->name,"Settings"))
							asset = ASSET_SETTINGS;
						else if (!strcmp(item->name,"Pak Store"))
							asset = ASSET_STORE;

						SDL_Rect rect;
						GFX_assetRect(asset, &rect);
						int x = item_rect.x;
						int y = item_rect.y;
						x += (SCALE1(PILL_SIZE) - rect.w) / 2;
						y += (SCALE1(PILL_SIZE) - rect.h) / 2;

						GFX_blitAssetColor(asset, NULL, screen, &(SDL_Rect){x,y}, icon_color);

						ox += item_rect.w + SCALE1(MENU_TOGGLE_MARGIN);
					}
				}
				lastScreen = SCREEN_QUICKMENU;
			}
			else if(startgame) {
				GFX_clearLayers(LAYER_ALL);
				GFX_clear(screen);
			}
			else if(currentScreen == SCREEN_GAMESWITCHER) {
				GFX_clearLayers(LAYER_ALL);
				ox = 0;
				oy = 0;

				// For all recents with resumable state (i.e. has savegame), show game switcher carousel
				if(recents->count > 0) {
					Entry *selectedEntry = entryFromRecent(recents->items[switcher_selected]);
					readyResume(selectedEntry);
					// title pill
					{
						int max_width = screen->w - SCALE1(PADDING * 2) - ow;

						char display_name[256];
						int text_width = GFX_truncateText(font.large, selectedEntry->name, display_name, max_width, SCALE1(BUTTON_PADDING*2));
						max_width = MIN(max_width, text_width);

						SDL_Surface* text;
						SDL_Color textColor = uintToColour(THEME_COLOR6_255);
						SDL_LockMutex(fontMutex);
						text = TTF_RenderUTF8_Blended(font.large, display_name, textColor);
						SDL_UnlockMutex(fontMutex);
						const int text_offset_y = (SCALE1(PILL_SIZE) - text->h + 1) >> 1;
						GFX_blitPillLight(ASSET_WHITE_PILL, screen, &(SDL_Rect){
							SCALE1(PADDING),
							SCALE1(PADDING),
							max_width,
							SCALE1(PILL_SIZE)
						});
						SDL_BlitSurface(text, &(SDL_Rect){
							0,
							0,
							max_width-SCALE1(BUTTON_PADDING*2),
							text->h
						}, screen, &(SDL_Rect){
							SCALE1(PADDING+BUTTON_PADDING),
							SCALE1(PADDING) + text_offset_y,
						});
						SDL_FreeSurface(text);
					}

					GFX_blitButtonGroup((char*[]){ "B","BACK",  NULL }, 0, screen, 0);

					if(can_resume) GFX_blitButtonGroup((char*[]){ "Y", "REMOVE", "A","RESUME", NULL }, 1, screen, 1);
					else GFX_blitButtonGroup((char*[]){ "A","OPEN", NULL }, 1, screen, 1);

					if(has_preview) {
						// lotta memory churn here

						SDL_Surface* bmp = IMG_Load(preview_path);
						SDL_Surface* raw_preview = SDL_ConvertSurfaceFormat(bmp, screen->format->format, 0);
						if (raw_preview) {
							SDL_FreeSurface(bmp);
							bmp = raw_preview;
						}
						if(bmp) {
							int aw = screen->w;
							int ah = screen->h;
							int ax = 0;
							int ay = 0;

							float aspectRatio = (float)bmp->w / (float)bmp->h;
							float screenRatio = (float)screen->w / (float)screen->h;

							if (screenRatio > aspectRatio) {
								aw = (int)(screen->h * aspectRatio);
								ah = screen->h;
							} else {
								aw = screen->w;
								ah = (int)(screen->w / aspectRatio);
							}
							ax = (screen->w - aw) / 2;
							ay = (screen->h - ah) / 2;

							if(lastScreen == SCREEN_GAME) {
								// need to flip once so streaming_texture1 is updated
								GFX_flipHidden();
								GFX_animateSurfaceOpacity(bmp,0,0,screen->w,screen->h,0,255,CFG_getMenuTransitions() ? 150:20,LAYER_ALL);
							} else if(lastScreen == SCREEN_GAMELIST) {

								GFX_drawOnLayer(blackBG,0,0,screen->w,screen->h,1.0f,0,LAYER_BACKGROUND);
								GFX_drawOnLayer(bmp,ax,ay,aw, ah,1.0f,0,LAYER_BACKGROUND);
								GFX_flipHidden();
								SDL_Surface *tmpNewScreen = GFX_captureRendererToSurface();
								GFX_clearLayers(LAYER_ALL);
								folderbgchanged=1;
								GFX_drawOnLayer(tmpOldScreen,0,0,screen->w, screen->h,1.0f,0,LAYER_ALL);
								GFX_animateSurface(tmpNewScreen,0,0-screen->h,0,0,screen->w,screen->h,CFG_getMenuTransitions() ? 100:20,255,255,LAYER_BACKGROUND);
								SDL_FreeSurface(tmpNewScreen);

							} else if(lastScreen == SCREEN_GAMESWITCHER) {
								GFX_flipHidden();
								GFX_drawOnLayer(blackBG,0,0,screen->w, screen->h,1.0f,0,LAYER_BACKGROUND);
								if(gsanimdir == SLIDE_LEFT)
									GFX_animateSurface(bmp,ax+screen->w,ay,ax,ay,aw,ah,CFG_getMenuTransitions() ? 80:20,0,255,LAYER_ALL);
								else if(gsanimdir == SLIDE_RIGHT)
									GFX_animateSurface(bmp,ax-screen->w,ay,ax,ay,aw,ah,CFG_getMenuTransitions() ? 80:20,0,255,LAYER_ALL);

								GFX_drawOnLayer(bmp,ax,ay,aw,ah,1.0f,0,LAYER_BACKGROUND);
							} else if(lastScreen == SCREEN_QUICKMENU) {
								GFX_flipHidden();
								GFX_drawOnLayer(blackBG,0,0,screen->w, screen->h,1.0f,0,LAYER_BACKGROUND);
								GFX_drawOnLayer(bmp,ax,ay,aw,ah,1.0f,0,LAYER_BACKGROUND);
							}
							SDL_FreeSurface(bmp);  // Free after rendering
						}
					}
					else {
						SDL_Rect preview_rect = {ox,oy,screen->w,screen->h};
						SDL_Surface * tmpsur = SDL_CreateRGBSurfaceWithFormat(0,screen->w,screen->h,screen->format->BitsPerPixel,screen->format->format);
						SDL_FillRect(tmpsur, &preview_rect, THEME_COLOR7);
						if(lastScreen == SCREEN_GAME) {
							GFX_animateSurfaceOpacity(tmpsur,0,0,screen->w,screen->h,255,0,CFG_getMenuTransitions() ? 150:20,LAYER_BACKGROUND);
						} else if(lastScreen == SCREEN_GAMELIST) {
							GFX_animateSurface(tmpsur,0,0-screen->h,0,0,screen->w,screen->h,CFG_getMenuTransitions() ? 100:20,255,255,LAYER_ALL);
						} else if(lastScreen == SCREEN_GAMESWITCHER) {
							GFX_flipHidden();
							if(gsanimdir == SLIDE_LEFT)
								GFX_animateSurface(tmpsur,0+screen->w,0,0,0,screen->w,screen->h,CFG_getMenuTransitions() ? 80:20,0,255,LAYER_ALL);
							else if(gsanimdir == SLIDE_RIGHT)
								GFX_animateSurface(tmpsur,0-screen->w,0,0,0,screen->w,screen->h,CFG_getMenuTransitions() ? 80:20,0,255,LAYER_ALL);
						}
						SDL_FreeSurface(tmpsur);
						GFX_blitMessage(font.large, "No Preview", screen, &preview_rect);
					}
					Entry_free(selectedEntry);
				}
				else {
					SDL_Rect preview_rect = {ox,oy,screen->w,screen->h};
					SDL_FillRect(screen, &preview_rect, 0);
					GFX_blitMessage(font.large, "No Recents", screen, &preview_rect);
					GFX_blitButtonGroup((char*[]){ "B","BACK", NULL }, 1, screen, 1);
				}

				GFX_flipHidden();

				if(switcherSur) SDL_FreeSurface(switcherSur);
				switcherSur = GFX_captureRendererToSurface();
				lastScreen = SCREEN_GAMESWITCHER;
			}
			else { // if currentscreen == SCREEN_GAMELIST — locked 60fps 240x160 Hammer Metal UI (4x AGB-001 LCD + GBA Bezel)
				if (lastScreen != SCREEN_GAMELIST) {
					GFX_clearLayers(LAYER_ALL);
					BrickedUI_invalidateBezel();
				}
				is_scrolling = 0;
				if (bricked_cache_dirty || bricked_cached_dir != top || bricked_cached_count != total) {
					free(bricked_cached_items); bricked_cached_items = NULL;
					free(bricked_cached_art);   bricked_cached_art = NULL;
					bricked_cached_count = total;
					bricked_cached_dir = top;
					bricked_cache_dirty = 0;
					if (total > 0) {
						bricked_cached_items = calloc((size_t)total, sizeof(BrickedShelfItem));
						bricked_cached_art   = calloc((size_t)total, 512);
						if (bricked_cached_items && bricked_cached_art) {
							for (int i = 0; i < total; i++) {
								Entry* se = top->entries->items[i];
								bricked_cached_items[i].title = se->name;
								bricked_cached_items[i].path = se->path;
								bricked_cached_items[i].is_dir = (se->type == ENTRY_DIR);
								char pcopy[512];
								strncpy(pcopy, se->path, sizeof(pcopy) - 1); pcopy[sizeof(pcopy) - 1] = '\0';
								char* slash = strrchr(pcopy, '/');
								if (slash) {
									*slash = '\0';
									char stem[256];
									strncpy(stem, slash + 1, sizeof(stem) - 1); stem[sizeof(stem) - 1] = '\0';
									char* dot = strrchr(stem, '.');
									if (dot) *dot = '\0';
									snprintf(bricked_cached_art[i], 512, "%s/.media/%s.png", pcopy, stem);
									bricked_cached_items[i].art_path = bricked_cached_art[i];
								}
							}
						}
					}
				}
				char slot_emu[256] = {0};
				const char* slot_rf = NULL;
				if (bricked_slots_open && total > 0) {
					Entry* slot_e = top->entries->items[top->selected];
					getEmuName(slot_e->path, slot_emu);
					const char* rf = strrchr(slot_e->path, '/');
					slot_rf = rf ? (rf + 1) : slot_e->path;
				}
				if (bricked_last_poll_ms == 0 || (now - bricked_last_poll_ms >= 2000)) {
					bricked_last_poll_ms = now;
					int is_chg = 0;
					PLAT_getBatteryStatusFine(&is_chg, &bricked_bat_pct);
					bricked_cfg.brightness = GetBrightness();
					bricked_cfg.colortemp = GetColortemp();
					bricked_cfg.volume = GetVolume();
					bricked_cfg.screen_timeout = (int)CFG_getScreenTimeoutSecs();
					bricked_cfg.suspend_timeout = (int)CFG_getSuspendTimeoutSecs();
					bricked_cfg.clock_24h = CFG_getClock24H();
					bricked_cfg.ntp_on = CFG_getNTP();
					bricked_cfg.haptics = CFG_getHaptics();
					bricked_cfg.mute_leds = CFG_getMuteLEDs();
					bricked_cfg.save_format = CFG_getSaveFormat();
					bricked_cfg.state_format = CFG_getStateFormat();
					bricked_cfg.audio_sink = GetAudioSink();
					bricked_cfg.ra_enabled = CFG_getRAEnable();
					bricked_cfg.ra_hardcore = CFG_getRAHardcoreMode();
					{ const char* u = CFG_getRAUsername(); snprintf(bricked_cfg.ra_user, sizeof(bricked_cfg.ra_user), "%s", u ? u : ""); }
					bricked_cfg.wifi_on = WIFI_enabled();
					bricked_cfg.wifi_connected = bricked_cfg.wifi_on && WIFI_connected();
					if (bricked_cfg.wifi_connected) {
						struct WIFI_connection wc;
						memset(&wc, 0, sizeof(wc));
						WIFI_connectionInfo(&wc);
						snprintf(bricked_cfg.wifi_ssid, sizeof(bricked_cfg.wifi_ssid), "%s", wc.ssid);
						snprintf(bricked_cfg.wifi_ip, sizeof(bricked_cfg.wifi_ip), "%s", wc.ip);
					} else {
						bricked_cfg.wifi_ssid[0] = '\0';
						bricked_cfg.wifi_ip[0] = '\0';
					}
					bricked_cfg.bt_on = BT_enabled();
					bricked_cfg.bt_connected = PLAT_btIsConnected();
				}
				BrickedUI_setHud(show_setting, GetBrightness(), GetVolume());
				SDL_Surface* paused_surf = bricked_suspended_surf;
#ifdef BRICKED_EMBEDDED_MINARCH
				if (Minarch_getPausedScreenshot()) paused_surf = Minarch_getPausedScreenshot();
#endif
				if (bricked_switcher_open) {
					BrickedSwitcherBuf sw_buf[MAX_RECENTS + 1];
					BrickedSwitcherItem sw_items[MAX_RECENTS + 1];
					int sw_cnt = brickedBuildSwitcher(sw_buf, sw_items, MAX_RECENTS + 1);
					if (sw_cnt > 0 && bricked_switcher_idx >= sw_cnt) bricked_switcher_idx = sw_cnt - 1;
					BrickedUI_renderSwitcher(screen, sw_items, sw_cnt, bricked_switcher_idx, bricked_bat_pct);
					const char* sw_title = (sw_cnt > 0 && bricked_switcher_idx >= 0) ? sw_buf[bricked_switcher_idx].title : "";
					BrickedUI_syncLED(BrickedUI_getGameAccentColor(sw_title), bricked_suspended_rom[0] != '\0', bricked_bat_pct);
				} else {
					BrickedUI_renderHome(screen, bricked_view_mode, bricked_tab_labels, bricked_tab_count, bricked_active_tab,
					                     bricked_cached_items, total, top->selected,
					                     bricked_cart_mode, paused_surf,
					                     bricked_slots_open, slot_emu, slot_rf, bricked_slot_idx, &bricked_cfg, bricked_bat_pct);
					const char* cur_title = (total > 0 && top->selected >= 0 && top->selected < total) ? ((Entry*)top->entries->items[top->selected])->name : "";
					BrickedUI_syncLED(BrickedUI_getGameAccentColor(cur_title), bricked_suspended_rom[0] != '\0', bricked_bat_pct);
				}
				if (bricked_just_shrunk) {
					BrickedUI_playShrinkAnim(screen, paused_surf, bricked_view_mode, 0);
					bricked_just_shrunk = 0;
					bricked_skip_flip = 1;
				} else if (bricked_just_exited) {
					SDL_Surface* exit_shot = NULL;
#ifdef BRICKED_EMBEDDED_MINARCH
					exit_shot = Minarch_takeExitShot();
#endif
					if (exit_shot) { BrickedUI_playExitAnim(screen, exit_shot); SDL_FreeSurface(exit_shot); }
					else BrickedUI_playFadeInHome(screen);
					bricked_just_exited = 0;
					bricked_skip_flip = 1;
				}
				if (bricked_log_home_frame) { BRK_timing("home frame drawn"); bricked_log_home_frame = 0; }
				lastScreen = SCREEN_GAMELIST;
			}

			if(animationdirection != ANIM_NONE) {
				if(CFG_getMenuTransitions()) {
					SDL_LockMutex(bgMutex);
					if(folderbgbmp) {
						GFX_drawOnLayer(folderbgbmp, 0, 0, screen->w, screen->h, 1.0f, 0, LAYER_BACKGROUND);
					} else {
						GFX_clearLayers(LAYER_BACKGROUND);
					}
					SDL_UnlockMutex(bgMutex);
					folderbgchanged = 1;
					GFX_clearLayers(LAYER_TRANSITION);
					// Draw the selection pill at its target position before capturing the new
					// screen, so the cursor is present in the incoming slide surface rather than
					// blinking in after the transition animation ends.
					if (currentScreen == SCREEN_GAMELIST && total > 0 && globalpill && list_show_entry_names) {
						SDL_LockMutex(animMutex);
						GFX_drawOnLayer(globalpill, SCALE1(BUTTON_MARGIN), (int)SCALE1(targetY + PADDING), globallpillW, globalpill->h, 1.0f, 0, LAYER_TRANSITION);
						if (globalText) {
							GFX_drawOnLayer(globalText, SCALE1(BUTTON_MARGIN + BUTTON_PADDING), pilltargetTextY, globalText->w, globalText->h, 1.0f, 0, LAYER_SCROLLTEXT);
						}
						SDL_UnlockMutex(animMutex);
					}
					GFX_flipHidden();
					SDL_Surface *tmpNewScreen = GFX_captureRendererToSurface();
					SDL_SetSurfaceBlendMode(tmpNewScreen,SDL_BLENDMODE_BLEND);
					GFX_clearLayers(LAYER_SCROLLTEXT); // baked into tmpNewScreen; must clear or it floats above the animation
					GFX_clearLayers(LAYER_THUMBNAIL);
					{
						int _duration = (CFG_getMenuTransitions() == TRANSITION_COMFY)
							? TRANSITION_COMFY_DURATION
							: TRANSITION_SNAPPY_DURATION;
						if(animationdirection == SLIDE_LEFT) GFX_animateAndFadeSurface(tmpOldScreen,0,0,-250,0,FIXED_WIDTH,FIXED_HEIGHT,_duration,tmpNewScreen,FIXED_WIDTH,0,0,0,FIXED_WIDTH,FIXED_HEIGHT,255,255,LAYER_THUMBNAIL,TRANSITION_CURVE,TRANSITION_CURVE,TRANSITION_INTENSITY);
						if(animationdirection == SLIDE_RIGHT) GFX_animateAndFadeSurface(tmpNewScreen,-250,0,0,0,FIXED_WIDTH,FIXED_HEIGHT,_duration,tmpOldScreen,0,0,FIXED_WIDTH,0,FIXED_WIDTH,FIXED_HEIGHT,255,255,LAYER_THUMBNAIL,TRANSITION_CURVE,TRANSITION_CURVE,TRANSITION_INTENSITY);
					}
					GFX_clearLayers(LAYER_THUMBNAIL);
					SDL_FreeSurface(tmpNewScreen);
				}
				// animation done
				animationdirection = ANIM_NONE;
			}

			if(lastScreen == SCREEN_QUICKMENU) {
				SDL_LockMutex(bgMutex);
				if(folderbgchanged) {
					if(folderbgbmp)
						GFX_drawOnLayer(folderbgbmp,0, 0, screen->w, screen->h,1.0f,0,LAYER_BACKGROUND);
					else {
						GFX_clearLayers(LAYER_BACKGROUND);
					}
					folderbgchanged = 0;
				}
				SDL_UnlockMutex(bgMutex);
			}
			else if(0 && lastScreen == SCREEN_GAMELIST) {
				SDL_LockMutex(bgMutex);
				if(folderbgchanged) {
					if(folderbgbmp)
						GFX_drawOnLayer(folderbgbmp,0, 0, screen->w, screen->h,1.0f,0,LAYER_BACKGROUND);
					else {
						GFX_clearLayers(LAYER_BACKGROUND);
					}
					folderbgchanged = 0;
				}
				SDL_UnlockMutex(bgMutex);
				SDL_LockMutex(thumbMutex);
				if(thumbbmp && thumbchanged) {
					int img_w = thumbbmp->w;
					int img_h = thumbbmp->h;
					double aspect_ratio = (double)img_h / img_w;
					int max_w = (int)(screen->w * CFG_getGameArtWidth());
					int max_h = (int)(screen->h * 0.6);
					int new_w = max_w;
					int new_h = (int)(new_w * aspect_ratio);

					if (new_h > max_h) {
						new_h = max_h;
						new_w = (int)(new_h / aspect_ratio);
					}

					int target_x = screen->w-(new_w + SCALE1(BUTTON_MARGIN*3));
					int target_y = (int)(screen->h * 0.50);
					int center_y = target_y - (new_h / 2); // FIX: use new_h instead of thumbbmp->h
					GFX_clearLayers(LAYER_THUMBNAIL);
					GFX_drawOnLayer(thumbbmp,target_x,center_y,new_w,new_h,1.0f,0,LAYER_THUMBNAIL);
				} else if(thumbchanged) {
					GFX_clearLayers(LAYER_THUMBNAIL);
				}
				SDL_UnlockMutex(thumbMutex);

				GFX_clearLayers(LAYER_TRANSITION);
				GFX_clearLayers(LAYER_SCROLLTEXT);

				SDL_LockMutex(animMutex);
				if (list_show_entry_names) {
					GFX_drawOnLayer(globalpill, pillRect.x, pillRect.y, globallpillW, globalpill->h, 1.0f, 0, LAYER_TRANSITION);
					GFX_drawOnLayer(globalText, SCALE1(BUTTON_MARGIN + BUTTON_PADDING), pilltargetTextY, globalText->w, globalText->h, 1.0f, 0, LAYER_SCROLLTEXT);
				}
				SDL_UnlockMutex(animMutex);
			}
			if(!startgame && !bricked_skip_flip) // dont flip if game gonna start or transition already flipped
				GFX_flip(screen);

			dirty = 0;
		} else if(currentScreen != SCREEN_GAMELIST && (getAnimationDraw() || folderbgchanged || thumbchanged || is_scrolling)) {
			// honestly this whole thing is here only for the scrolling text, I set it now to run this at 30fps which is enough for scrolling text, should move this to seperate animation function eventually
			Uint32 now = SDL_GetTicks();
			Uint32 frame_start = now;
			static char cached_display_name[256] = "";
			SDL_LockMutex(bgMutex);
			if(folderbgchanged) {
				if(folderbgbmp)
					GFX_drawOnLayer(folderbgbmp,0, 0, screen->w, screen->h,1.0f,0,LAYER_BACKGROUND);
				else {
					GFX_clearLayers(LAYER_BACKGROUND);
				}
				folderbgchanged = 0;
			}
			SDL_UnlockMutex(bgMutex);
			SDL_LockMutex(thumbMutex);
			if(thumbbmp && thumbchanged) {
				int img_w = thumbbmp->w;
				int img_h = thumbbmp->h;
				double aspect_ratio = (double)img_h / img_w;

				int max_w = (int)(screen->w * CFG_getGameArtWidth());
				int max_h = (int)(screen->h * 0.6);

				int new_w = max_w;
				int new_h = (int)(new_w * aspect_ratio);

				if (new_h > max_h) {
					new_h = max_h;
					new_w = (int)(new_h / aspect_ratio);
				}

				int target_x = screen->w-(new_w + SCALE1(BUTTON_MARGIN*3));
				int target_y = (int)(screen->h * 0.50);
				int center_y = target_y - (new_h / 2); // FIX: use new_h instead of thumbbmp->h
				GFX_clearLayers(LAYER_THUMBNAIL);
				GFX_drawOnLayer(thumbbmp,target_x,center_y,new_w,new_h,1.0f,0,LAYER_THUMBNAIL);
				thumbchanged = 0;
			} else if(thumbchanged) {
				GFX_clearLayers(LAYER_THUMBNAIL);
				thumbchanged = 0;
			}
			SDL_UnlockMutex(thumbMutex);
			SDL_LockMutex(animMutex);
			if (getAnimationDraw()) {
				GFX_clearLayers(LAYER_TRANSITION);
				if (list_show_entry_names)
					GFX_drawOnLayer(globalpill, pillRect.x, pillRect.y, globallpillW, globalpill->h, 1.0f, 0, LAYER_TRANSITION);
				setAnimationDraw(0);
			}
			SDL_UnlockMutex(animMutex);
			if (currentScreen != SCREEN_GAMESWITCHER && currentScreen != SCREEN_QUICKMENU) {
				if(is_scrolling && pillanimdone && currentAnimQueueSize < 1) {
					int ow = GFX_blitHardwareGroup(screen, show_setting);
					Entry* entry = top->entries->items[top->selected];
					trimSortingMeta(&entry->name);
					char* entry_text = entry->name;
					if (entry->unique) {
						trimSortingMeta(&entry->unique);
						entry_text = entry->unique;
					}

					int available_width = (had_thumb ? ox + SCALE1(BUTTON_MARGIN) : screen->w - SCALE1(BUTTON_MARGIN)) - SCALE1(PADDING * 2);
					if (top->selected == top->start && !had_thumb) available_width -= ow;

					SDL_Color text_color = uintToColour(THEME_COLOR5_255);

					int text_width = GFX_getTextWidth(font.large, entry_text, cached_display_name, available_width, SCALE1(BUTTON_PADDING * 2));
					int max_width = MIN(available_width, text_width);
					int text_offset_y = (SCALE1(PILL_SIZE) - TTF_FontHeight(font.large) + 1) >> 1;

					GFX_clearLayers(LAYER_SCROLLTEXT);
					if (list_show_entry_names) {
						GFX_scrollTextTexture(
							font.large,
							entry_text,
							SCALE1(BUTTON_MARGIN + BUTTON_PADDING), SCALE1(PADDING + previous_row * PILL_SIZE) + text_offset_y,
							max_width - SCALE1(BUTTON_PADDING * 2),
							0,
							text_color,
							1,
							fontMutex  // Thread-safe font access
						);
					}
				}
				else {
					GFX_clearLayers(LAYER_TRANSITION);
					GFX_clearLayers(LAYER_SCROLLTEXT);
					SDL_LockMutex(animMutex);
					if (list_show_entry_names) {
						GFX_drawOnLayer(globalpill, pillRect.x, pillRect.y, globallpillW, globalpill->h, 1.0f, 0, LAYER_TRANSITION);
						GFX_drawOnLayer(globalText, SCALE1(BUTTON_MARGIN + BUTTON_PADDING),pilltargetTextY, globalText->w, globalText->h, 1.0f, 0, LAYER_SCROLLTEXT);
					}
					SDL_UnlockMutex(animMutex);
					PLAT_GPU_Flip();
				}
			}
			else {
				GFX_sync();
			}
			dirty = 0;
		}
		else {
			// want to draw only if needed
			SDL_LockMutex(bgqueueMutex);
			SDL_LockMutex(thumbqueueMutex);
			SDL_LockMutex(animqueueMutex);
			if(getNeedDraw()) {
				PLAT_GPU_Flip();
				setNeedDraw(0);
			} else {
				GFX_sync();
			}
			SDL_UnlockMutex(animqueueMutex);
			SDL_UnlockMutex(thumbqueueMutex);
			SDL_UnlockMutex(bgqueueMutex);
		}

		SDL_LockMutex(frameMutex);
		frameReady = true;
		SDL_CondSignal(flipCond);
		SDL_UnlockMutex(frameMutex);

		// animation does not carry over between loops, this should only ever be set by
		// input handling and directly consumed by the following render pass
		assert(animationdirection == ANIM_NONE);

		// handle HDMI change
		static int had_hdmi = -1;
		int has_hdmi = GetHDMI();
		if (had_hdmi==-1) had_hdmi = has_hdmi;
		if (has_hdmi!=had_hdmi) {
			had_hdmi = has_hdmi;

			Entry* entry = top->entries->items[top->selected];
			LOG_info("restarting after HDMI change... (%s)\n", entry->path);
			saveLast(entry->path); // NOTE: doesn't work in Recents (by design)
			sleep(1); // cable-seating debounce; the output switch itself happens at next app start
			quit = 1;
		}
	}

#ifdef BRICKED_EMBEDDED_MINARCH
	Minarch_unloadPausedGame(1);
#endif
	free(bricked_cached_items); bricked_cached_items = NULL;
	free(bricked_cached_art);   bricked_cached_art = NULL;
	BrickedUI_quit();
	Menu_quit();
	PWR_quit();
	PAD_quit();

	// Cleanup worker threads and their synchronization primitives
	cleanupImageLoaderPool();

	GFX_quit(); // Cleanup video subsystem first to stop GPU threads

	// Now safe to free surfaces after GPU threads are stopped
	if(blackBG)	SDL_FreeSurface(blackBG);
	if (folderbgbmp) SDL_FreeSurface(folderbgbmp);
	if (thumbbmp) SDL_FreeSurface(thumbbmp);
	if (bricked_suspended_surf) SDL_FreeSurface(bricked_suspended_surf);

	QuitSettings();
}
