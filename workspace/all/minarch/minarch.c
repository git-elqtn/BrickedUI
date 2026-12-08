#include <stdlib.h>
#include <msettings.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif

#include <SDL2/SDL_image.h>

#include "notification.h"
#include "ra_integration.h"

#include "ma_internal.h"
#include "ma_cheats.h"
#include "ma_audio.h"
#include "ma_input.h"
#include "ma_options.h"
#include "ma_frontend_opts.h"
#include "ma_saves.h"
#include "ma_video.h"
#include "ma_core.h"
#include "ma_game.h"
#include "ma_environment.h"
#include "ma_config.h"
#include "ma_runframe.h"
#include "../nextui/brickedui_theme.h"

///////////////////////////////////////

SDL_Surface* screen;
int quit = 0;
int bricked_shrink_exit = 0;
int newScreenshot = 0;
int show_menu = 0;
int simple_mode = 0;
enum retro_pixel_format fmt = RETRO_PIXEL_FORMAT_XRGB8888;

// default frontend options
int screen_scaling = SCALE_ASPECT;
int resampling_quality = 2;
int ambient_mode = 0;
int screen_sharpness = SHARPNESS_SOFT;
int screen_effect = EFFECT_NONE;
int cfg_screenx = 64;
int cfg_screeny = 64;
int overlay = 0; 
int use_core_fps = 0;
int sync_ref = 0;
int show_debug = 0;
int max_ff_speed = 3; // 4x
int ff_audio = 0;
int fast_forward = 0;
int rewind_pressed = 0;
int rewind_toggle = 0;
int last_rewind_pressed = 0;
int ff_toggled = 0;
int ff_hold_active = 0;
int ff_paused_by_rewind_hold = 0;
int rewinding = 0;
int rewind_cfg_enable = MINARCH_DEFAULT_REWIND_ENABLE;
int rewind_cfg_buffer_mb = MINARCH_DEFAULT_REWIND_BUFFER_MB;
int rewind_cfg_granularity = MINARCH_DEFAULT_REWIND_GRANULARITY;
int rewind_cfg_audio = MINARCH_DEFAULT_REWIND_AUDIO;
int rewind_cfg_compress = 1;
int rewind_cfg_lz4_acceleration = MINARCH_DEFAULT_REWIND_LZ4_ACCELERATION;
int rewind_init_ready = 0; // gate Rewind_init from syncFrontend until startup is past Core_load
int overclock = 0; // auto
int has_custom_controllers = 0;
int gamepad_type = 0; // index in gamepad_labels/gamepad_values

// these are no longer constants as of the RG CubeXX (even though they look like it)
int DEVICE_WIDTH = 0;
int DEVICE_HEIGHT = 0;
int DEVICE_PITCH = 0;
int shader_reset_suppressed = 0;

GFX_Renderer renderer;

///////////////////////////////////////

struct Core core;



///////////////////////////////
static struct Special {
	int palette_updated;
} special;
void Special_updatedDMGPalette(int frames) {
	// LOG_info("Special_updatedDMGPalette(%i)\n", frames);
	special.palette_updated = frames; // must wait a few frames
}
static void Special_refreshDMGPalette(void) {
	special.palette_updated -= 1;
	if (special.palette_updated>0) return;
	
	int rgb = getInt("/tmp/dmg_grid_color");
	GFX_setEffectColor(rgb);
}
static void Special_init(void) {
	if (special.palette_updated>1) special.palette_updated = 1;
	// else if (exactMatch((char*)core.tag, "GBC"))  {
	// 	putInt("/tmp/dmg_grid_color",0xF79E);
	// 	special.palette_updated = 1;
	// }
}
void Special_render(void) {
	if (special.palette_updated) Special_refreshDMGPalette();
}
static void Special_quit(void) {
	system("rm -f /tmp/dmg_grid_color");
}
///////////////////////////////

///////////////////////////////

void hdmimon(void) {
	// handle HDMI change
	static int had_hdmi = -1;
	int has_hdmi = GetHDMI();
	if (had_hdmi==-1) had_hdmi = has_hdmi;
	if (has_hdmi!=had_hdmi) {
		had_hdmi = has_hdmi;

		LOG_info("restarting after HDMI change...\n");
		Menu_beforeSleep();
		sleep(1); // cable-seating debounce; the output switch itself happens at next app start
		show_menu = 0;
		quit = 1;
	}
}

#define PWR_UPDATE_FREQ 5
#define PWR_UPDATE_FREQ_INGAME 20

#ifndef BRICKED_EMBEDDED_MINARCH

int main(int argc , char* argv[]) {
	//static char asoundpath[MAX_PATH];
	//sprintf(asoundpath, "%s/.asoundrc", getenv("HOME"));
	//LOG_info("minarch: need asoundrc at %s\n", asoundpath);
	//if(exists(asoundpath))
	//	LOG_info("asoundrc exists at %s\n", asoundpath);
	//else 
	//	LOG_info("asoundrc does not exist at %s\n", asoundpath);

	if(argc < 2)
		return EXIT_FAILURE;

	// keep malloc arenas and thread stacks out of the address range dynarec cores
	// need for their JIT cache (must happen before any thread is created)
	// workaround for libretro/gpsp#248 and NextUI#814
#ifdef __GLIBC__
	mallopt(M_ARENA_MAX, 2); // glibc extension
#endif
	SDL_SetHint(SDL_HINT_THREAD_STACK_SIZE, "1048576");

	PWR_setCPUSpeed(CPU_SPEED_PERFORMANCE); // start in performance mode for fast loading
	PWR_pinToCores(CPU_CORE_PERFORMANCE); // thread affinity

	char core_path[MAX_PATH];
	char rom_path[MAX_PATH];
	char tag_name[MAX_PATH];

	strcpy(core_path, argv[1]);
	strcpy(rom_path, argv[2]);
	getEmuName(rom_path, tag_name);
	
	LOG_info("rom_path: %s\n", rom_path);
	
	screen = GFX_init(MODE_MENU);

	// initialize default shaders
	GFX_initShaders();
	PLAT_initNotificationTexture();

	PAD_init();
	DEVICE_WIDTH = screen->w;
	DEVICE_HEIGHT = screen->h;
	DEVICE_PITCH = screen->pitch;
	// LOG_info("DEVICE_SIZE: %ix%i (%i)\n", DEVICE_WIDTH,DEVICE_HEIGHT,DEVICE_PITCH);
	
	LEDS_initLeds();
	VIB_init();
	PWR_init();
	if (!HAS_POWER_BUTTON)
		PWR_disableSleep();
	MSG_init();
	IMG_Init(IMG_INIT_PNG);
	Core_open(core_path, tag_name);

	Game_open(rom_path); // nes tries to load gamegenie setting before this returns ffs
	if (!game.is_open) goto finish;
	
	simple_mode = exists(SIMPLE_MODE_PATH);
	
	// restore options
	Config_load(); // before init?
	Config_init();
	Config_readOptions(); // cores with boot logo option (eg. gb) need to load options early
	
	Core_init();

	// Initialize RetroAchievements after core.init() but before Core_load()
	// Set up memory accessors for achievement memory reading
	RA_setMemoryAccessors(core.get_memory_data, core.get_memory_size);
	RA_init();

	// TODO: find a better place to do this
	// mixing static and loaded data is messy
	// why not move to Core_init()?
	Menu_setCoreVersionDesc(core.version);
	Core_load();
	
	Input_init(NULL);
	Config_readOptions(); // but others load and report options later (eg. nes)
	Config_readControls(); // restore controls (after the core has reported its defaults)

	// Mute audio during startup to avoid pops (InitSettings would be logical, but too late)
	SND_overrideMute(1);
	SND_init(core.sample_rate, core.fps);
	SND_registerDeviceWatcher(Audio_onSinkChanged);
	InitSettings(); // after we initialize audio
	Menu_init();
	Notification_init();
	
	// Load game for RetroAchievements tracking (must be after Notification_init)
	// Pass ROM data if available, otherwise just path (for cores that load from file)
	{
		char* rom_path_for_ra = game.tmp_path[0] ? game.tmp_path : game.path;
		RA_loadGame(rom_path_for_ra, game.data, game.size, core.tag);
	}
	
	State_resume();
	Menu_initState(); // make ready for state shortcuts

	PWR_disableAutosleep();
	// we dont need five second updates while ingame, and wifi status isnt displayed either
	PWR_updateFrequency(PWR_UPDATE_FREQ, 0); 

	// force a vsync immediately before loop
	// for better frame pacing?
	GFX_clearAll();
	GFX_clearLayers(0);
	GFX_clear(screen);

	// need to draw real black background first otherwise u get weird pixels sometimes

	GFX_flip(screen);

	Special_init(); // after config

	chooseSyncRef();
	
	int has_pending_opt_change = 0;

	// then initialize custom shaders from settings + per-game BrickedUI Display & FF prefs
	initShaders();
	Config_readOptions();
	applyShaderSettings();
	BrickedDisplay_loadGamePrefs();
	{
		int is_gba = (exactMatch((char*)core.tag, "GBA") || exactMatch((char*)core.tag, "MGBA"));
		if (is_gba && screen_scaling == SCALE_ASPECT) cfg_screeny = 107;
		else if (is_gba && screen_scaling == SCALE_NATIVE) cfg_screeny = 112;
		else cfg_screeny = 64;
		GFX_setOffsetY(cfg_screeny);
	}
	int rewind_initialized = Rewind_init(core.serialize_size ? core.serialize_size() : 0);
	rewind_init_ready = 1;  // Mark setup as attempted, even if rewind init failed, so option changes can retry it later.
	if (rewind_initialized && core.serialize_size) Rewind_on_state_change();
	// release config when all is loaded
	Config_free();

	uint32_t session_start_ms = SDL_GetTicks();
	LOG_info("total startup time %ims\n\n", session_start_ms);
	
	// we started in performance mode, now reset to the desired mode
	// if the config didn't specify the desired cpu speed, the default is 0 = auto
	setOverclock(overclock);

	uint32_t last_led_sync_ms = 0;
	while (!quit) {
		GFX_startFrame();
		uint32_t now_ms = SDL_GetTicks();

		run_frame();
		
		// Process RetroAchievements for this frame
		RA_doFrame();
		
		// Update notifications overlay
		Notification_update(now_ms);
		
		// Poll for volume/brightness changes and render Hammer Metal Layer-5 HUD + Micro-Toasts
		{
			static int last_volume = -1;
			static int last_brightness = -1;
			static int live_hud_mode = 0;
			static uint32_t live_hud_until = 0;
			
			int cur_volume = GetVolume();
			int cur_brightness = GetBrightness();
			
			if (last_volume == -1) {
				last_volume = cur_volume;
				last_brightness = cur_brightness;
			} else {
				if (cur_brightness != last_brightness) {
					last_brightness = cur_brightness;
					live_hud_mode = 1;
					live_hud_until = now_ms + 1800;
				}
				if (cur_volume != last_volume) {
					last_volume = cur_volume;
					live_hud_mode = 2;
					live_hud_until = now_ms + 1800;
				}
			}
			if (live_hud_mode && now_ms >= live_hud_until) live_hud_mode = 0;
			if (!BrickedUI_renderLiveOverlayLayer(5, live_hud_mode, cur_brightness, cur_volume, fast_forward, max_ff_speed + 1, rewinding)) {
				Notification_renderToLayer(5);
			}
		}

		// Sync persistent per-zone Ambient Lights + LED cues every 500ms
		if (last_led_sync_ms == 0 || now_ms - last_led_sync_ms >= 500) {
			last_led_sync_ms = now_ms;
			int is_chg = 0, bat_pct = 100;
			PLAT_getBatteryStatusFine(&is_chg, &bat_pct);
			BrickedUI_syncLED(BrickedUI_getGameAccentColor(game.name), 0, bat_pct);
		}

		if (has_pending_opt_change) {
			has_pending_opt_change = 0;
			if (Core_updateAVInfo()) {
				LOG_info("AV info changed, reset sound system");
				SND_resetAudio(core.sample_rate, core.fps);
			}
			chooseSyncRef();
		}

		if (show_menu) {
			PWR_updateFrequency(PWR_UPDATE_FREQ,1);
			Menu_loop();
			// Process RA async operations while menu is shown
			RA_idle();
			PWR_updateFrequency(PWR_UPDATE_FREQ_INGAME,0);
			has_pending_opt_change = config.core.changed;
			chooseSyncRef();
		}

		Audio_checkAndResetIfNeeded();

		hdmimon();
	}
	// Record session playtime for Home & Save State Grid
	{
		uint32_t elapsed_s = (SDL_GetTicks() - session_start_ms) / 1000;
		if (elapsed_s > 0) BrickedUI_addPlaytime(game.path, elapsed_s);
	}
	if (bricked_shrink_exit) {
		// Clean zero-chop fade-to-black -> save state -> exit to Home
		int cw, ch;
		unsigned char* pixels = GFX_GL_screenCapture(&cw, &ch);
		SDL_Surface* converted = NULL;
		if (pixels) {
			renderer.dst = pixels;
			SDL_Surface* rawSurface = SDL_CreateRGBSurfaceWithFormatFrom(
				pixels, cw, ch, 32, cw * 4, SDL_PIXELFORMAT_ABGR8888
			);
			converted = SDL_ConvertSurfaceFormat(rawSurface, screen->format->format, 0);
			SDL_FreeSurface(rawSurface);
			free(pixels);
		}
		SND_overrideMute(1);
		PLAT_clearNotificationSurface();
		GFX_clearLayers(LAYER_ALL);
		if (screen->w != DEVICE_WIDTH || screen->h != DEVICE_HEIGHT) {
			screen = GFX_resize(DEVICE_WIDTH, DEVICE_HEIGHT, DEVICE_PITCH);
		}
		BrickedUI_playPowerOffCollapse(screen, converted);
		newScreenshot = 1;
		Menu_saveState();
		putFile(BRICKED_SUSPENDED_PATH, game.path + strlen(SDCARD_PATH));
		if (converted) SDL_FreeSurface(converted);
	}
	
	Video_cleanup();

	PLAT_clearTurbo();

	Menu_quit();
	QuitSettings();

finish:
    Perf_setCPUMonitorEnabled(0);

	// Unload game and shutdown RetroAchievements before Notification_quit —
	// RA background threads (sync, badge downloads) may call notification
	// APIs, so the notification mutex should outlive all RA threads.
	RA_unloadGame();
	RA_quit();
	Notification_quit();
	
	Game_close();
	Rewind_free();
	Core_unload();
	Core_quit();
	Core_close();
	Config_quit();
	Special_quit();
	MSG_quit();
	PWR_quit();
	VIB_quit();
	SND_removeDeviceWatcher();
	// Disabling this is a dumb hack for bluetooth, we should really be using 
	// bluealsa with --keep-alive=-1 - but SDL wont reconnect the stream on next start.
	// Reenable as soon as we have a more recent SDL available, if ever.
	//SND_quit();
	PAD_quit();
	GFX_quit();
	Menu_waitScreenshot();
	return EXIT_SUCCESS;
}

#else // BRICKED_EMBEDDED_MINARCH — Unified Single-Process + Pause-in-RAM Quick Resume

#include "ma_embedded.h"

static int minarch_subsys_inited = 0;
static int minarch_paused_in_ram = 0;
static char minarch_paused_rom[MAX_PATH] = {0};
static char minarch_paused_core[MAX_PATH] = {0};
static SDL_Surface* minarch_paused_shot = NULL;
static SDL_Surface* minarch_exit_shot = NULL;   // last frame of a game that was just quit
static int minarch_audio_paused = 0;            // game audio device is open but paused (game paused in RAM)

SDL_Surface* Minarch_takeExitShot(void) {
	SDL_Surface* s = minarch_exit_shot;
	minarch_exit_shot = NULL;
	return s;
}
static int last_applied_scale = -1;
static int last_applied_bezel = -1;
static int last_applied_preset = -1;

int Minarch_hasPausedGame(void) {
	return minarch_paused_in_ram;
}

const char* Minarch_getPausedRomPath(void) {
	return minarch_paused_in_ram ? minarch_paused_rom : "";
}

SDL_Surface* Minarch_getPausedScreenshot(void) {
	return minarch_paused_shot;
}

void Minarch_savePausedStateToDisk(void) {
	if (!minarch_paused_in_ram || !core.initialized) return;
	SRAM_write();
	RTC_write();
	State_autosave();
	putFile(AUTO_RESUME_PATH, game.path + strlen(SDCARD_PATH));
}

void Minarch_unloadPausedGame(int save_state_first) {
	if (!minarch_paused_in_ram) return;
	if (save_state_first && core.initialized) {
		SRAM_write();
		RTC_write();
		State_autosave();
	}
	Perf_setCPUMonitorEnabled(0);
	Video_cleanup();
	PLAT_clearTurbo();
	Menu_quit();
	RA_unloadGame();
	RA_quit();
	Notification_quit();
	Game_close();
	Rewind_free();
	Core_unload();
	Core_quit();
	Core_close();
	Config_quit();
	Special_quit();
	Input_reset();
	SND_removeDeviceWatcher();
	SND_quit();
	minarch_audio_paused = 0;
	Menu_waitScreenshot();

	rewind_init_ready = 0;
	minarch_paused_in_ram = 0;
	minarch_paused_rom[0] = '\0';
	minarch_paused_core[0] = '\0';
	last_applied_scale = -1;
	last_applied_bezel = -1;
	last_applied_preset = -1;
	if (minarch_paused_shot) {
		SDL_FreeSurface(minarch_paused_shot);
		minarch_paused_shot = NULL;
	}
}

static void minarchRestoreHomeDisplay(SDL_Surface** shared_screen, const char* tag_for_overlay, int keep_overlay_warm) {
	PLAT_clearNotificationSurface();
	GFX_clearLayers(LAYER_ALL);
	GFX_clearShaders();
	if (!keep_overlay_warm) {
		GFX_setOverlay("None", (tag_for_overlay && tag_for_overlay[0]) ? tag_for_overlay : "GBA");
	}
	GFX_setOffsetX(64);
	GFX_setOffsetY(64);
	GFX_setEffect(EFFECT_NONE);
	if (screen->w != DEVICE_WIDTH || screen->h != DEVICE_HEIGHT) {
		screen = GFX_resize(DEVICE_WIDTH, DEVICE_HEIGHT, DEVICE_PITCH);
	}
	GFX_setMode(MODE_MAIN);
	GFX_setVsync(VSYNC_STRICT);
	PWR_enableAutosleep();
	PWR_updateFrequency(5, 1);
	PWR_setCPUSpeed(CPU_SPEED_AUTO);
	BrickedUI_invalidateBezel();
	BrickedUI_forceSyncLED();
	PAD_reset();
	*shared_screen = screen;
}

int Minarch_launchOrResume(SDL_Surface** shared_screen, const char* core_path, const char* rom_path, const char* tag_name, int resume_slot) {
	if (!shared_screen || !*shared_screen || !core_path || !rom_path || !tag_name) return 0;
	BRK_timing("minarch entered");

	screen = *shared_screen;
	DEVICE_WIDTH = screen->w;
	DEVICE_HEIGHT = screen->h;
	DEVICE_PITCH = screen->pitch;

	int is_ram_resume = (minarch_paused_in_ram &&
	                     exactMatch(minarch_paused_rom, (char*)rom_path) &&
	                     exactMatch(minarch_paused_core, (char*)core_path));

	quit = 0;
	bricked_shrink_exit = 0;
	show_menu = 0;
	fast_forward = 0;
	ff_toggled = 0;
	ff_hold_active = 0;
	ff_paused_by_rewind_hold = 0;
	rewinding = 0;
	rewind_pressed = 0;
	rewind_toggle = 0;

	if (is_ram_resume) {
		LOG_info("BrickedUI Option 3: Instant In-RAM Quick Resume -> %s\n", rom_path);
		minarch_paused_in_ram = 0;

		if (resume_slot >= 0) {
			putInt(RESUME_SLOT_PATH, resume_slot);
			State_resume();
			Rewind_on_state_change();
		}

		GFX_setMode(MODE_MENU);

		// Fast path: if Display settings (Scale / Bezel / LCD preset) did not change on Home,
		// skip shader recompilation, disk config reload, and 4x black-frame GFX_clearAll() stalls!
		int cur_scale = BrickedUI_getDisplayScale();
		int cur_bezel = BrickedUI_getBezelStyle();
		int cur_preset = BrickedUI_getDisplayPreset();
		if (cur_scale != last_applied_scale || cur_bezel != last_applied_bezel || cur_preset != last_applied_preset) {
			initShaders();
			applyShaderSettings();
			BrickedDisplay_loadGamePrefs();
			last_applied_scale = cur_scale;
			last_applied_bezel = cur_bezel;
			last_applied_preset = cur_preset;
			renderer.dst_p = 0;
		} else {
			GFX_resetShaders();
		}
		{
			int is_gba = (exactMatch((char*)core.tag, "GBA") || exactMatch((char*)core.tag, "MGBA"));
			if (is_gba && screen_scaling == SCALE_ASPECT) cfg_screeny = 107;
			else if (is_gba && screen_scaling == SCALE_NATIVE) cfg_screeny = 112;
			else cfg_screeny = 64;
			GFX_setOffsetX(cfg_screenx);
			GFX_setOffsetY(cfg_screeny);
		}
		Video_resetFade(1); // 1-frame instant resume, zero fade delay

		if (minarch_audio_paused) {
			// device stayed open while paused: just unpause it
			SND_pauseAudio(false);
			minarch_audio_paused = 0;
		} else {
			BrickedUI_audioQuitAfterDrain(150); // the menu-sound device yields to the game
			SND_overrideMute(1);
			SND_init(core.sample_rate, core.fps);
			SND_registerDeviceWatcher(Audio_onSinkChanged);
		}
		SND_overrideMute(0);
		SetVolume(GetVolume());

		PWR_disableAutosleep();
		PWR_updateFrequency(PWR_UPDATE_FREQ_INGAME, 0);
		setOverclock(overclock);
		PAD_reset();
	} else {
		// Unload any previously paused game in RAM cleanly before loading a new one
		if (minarch_paused_in_ram) {
			Minarch_unloadPausedGame(1);
		}

		PWR_setCPUSpeed(CPU_SPEED_PERFORMANCE);
		PWR_pinToCores(CPU_CORE_PERFORMANCE);

		if (!minarch_subsys_inited) {
			GFX_initShaders();
			PLAT_initNotificationTexture();
			MSG_init();
			IMG_Init(IMG_INIT_PNG);
			minarch_subsys_inited = 1;
		}

		// Ensure per-system Bios/Saves/Cheats folders exist (replaces launch.sh mkdirs)
		{
			char dpath[MAX_PATH];
			snprintf(dpath, sizeof(dpath), SDCARD_PATH "/Bios/%s", tag_name); mkdir(dpath, 0755);
			snprintf(dpath, sizeof(dpath), SDCARD_PATH "/Saves/%s", tag_name); mkdir(dpath, 0755);
			snprintf(dpath, sizeof(dpath), SDCARD_PATH "/Cheats/%s", tag_name); mkdir(dpath, 0755);
		}

		GFX_setMode(MODE_MENU);
		rewind_init_ready = 0;

		Core_open(core_path, tag_name);
		BRK_timing("core opened (dlopen)");
		if (!core.handle) {
			minarchRestoreHomeDisplay(shared_screen, tag_name, 0);
			return 0;
		}

		Game_open((char*)rom_path);
		BRK_timing("rom opened");
		if (!game.is_open) {
			Core_close();
			minarchRestoreHomeDisplay(shared_screen, tag_name, 0);
			return 0;
		}

		simple_mode = exists(SIMPLE_MODE_PATH);

		Config_load();
		Config_init();
		Config_readOptions();

		Core_init();
		BRK_timing("config + core init");
		RA_setMemoryAccessors(core.get_memory_data, core.get_memory_size);
		RA_init();

		Menu_setCoreVersionDesc(core.version);
		Core_load();
		BRK_timing("ra init + game loaded");

		Input_init(NULL);
		Config_readOptions();
		Config_readControls();

		BrickedUI_audioQuitAfterDrain(150); // the menu-sound device yields to the game
		SND_overrideMute(1);
		SND_init(core.sample_rate, core.fps);
		SND_registerDeviceWatcher(Audio_onSinkChanged);
		SND_overrideMute(0);
		SetVolume(GetVolume());

		Menu_init();
		BRK_timing("input + audio + menu init");
		Notification_init();
		{
			char* rom_path_for_ra = game.tmp_path[0] ? game.tmp_path : game.path;
			RA_loadGame(rom_path_for_ra, game.data, game.size, core.tag);
		}

		if (resume_slot >= 0) {
			putInt(RESUME_SLOT_PATH, resume_slot);
		}
		State_resume();
		Menu_initState();
		BRK_timing("ra game + state resume");

		PWR_disableAutosleep();
		PWR_updateFrequency(PWR_UPDATE_FREQ_INGAME, 0);

		GFX_clearLayers(LAYER_ALL);
		// keep showing the launch card (not black) while the game finishes loading
		BrickedUI_drawHandoffCard(screen);

		Special_init();
		chooseSyncRef();
		BRK_timing("clear + special init");

		initShaders();
		Config_readOptions();
		applyShaderSettings();
		BrickedDisplay_loadGamePrefs();
		last_applied_scale = BrickedUI_getDisplayScale();
		BRK_timing("shaders + display prefs");
		last_applied_bezel = BrickedUI_getBezelStyle();
		last_applied_preset = BrickedUI_getDisplayPreset();
		{
			int is_gba = (exactMatch((char*)core.tag, "GBA") || exactMatch((char*)core.tag, "MGBA"));
			if (is_gba && screen_scaling == SCALE_ASPECT) cfg_screeny = 107;
			else if (is_gba && screen_scaling == SCALE_NATIVE) cfg_screeny = 112;
			else cfg_screeny = 64;
			GFX_setOffsetX(cfg_screenx);
			GFX_setOffsetY(cfg_screeny);
		}
		// with a launch card on screen we crossfade from it instead of fading up from black
		Video_resetFade(BrickedUI_hasHandoffCard() ? 1 : 0);

		int rewind_initialized = Rewind_init(core.serialize_size ? core.serialize_size() : 0);
		rewind_init_ready = 1;
		if (rewind_initialized && core.serialize_size) Rewind_on_state_change();
		Config_free();

		setOverclock(overclock);
		PAD_reset();
	}

	int has_pending_opt_change = 0;
	BRK_timing("setup done");
	uint32_t session_start_ms = SDL_GetTicks();
	uint32_t last_led_sync_ms = 0;
	uint32_t last_sram_flush_ms = session_start_ms;
	int logged_first_frame = 0;
	// put the launch card on the top layer before the first game frame is shown,
	// so the hand-off never flashes a bare frame
	int handoff_frame = 0;
	if (BrickedUI_hasHandoffCard()) BrickedUI_stepHandoffFade(handoff_frame++, 14);

	while (!quit) {
		GFX_startFrame();
		uint32_t now_ms = SDL_GetTicks();

		run_frame();
		if (!logged_first_frame) { BRK_timing("first game frame"); logged_first_frame = 1; }
		RA_doFrame();
		Notification_update(now_ms);

		// Periodic Auto-SRAM Flush every 60 seconds during active gameplay
		if (now_ms - last_sram_flush_ms >= 60000) {
			last_sram_flush_ms = now_ms;
			SRAM_write();
			RTC_write();
		}

		{
			static int last_volume = -1;
			static int last_brightness = -1;
			static int live_hud_mode = 0;
			static uint32_t live_hud_until = 0;

			int cur_volume = GetVolume();
			int cur_brightness = GetBrightness();

			if (last_volume == -1) {
				last_volume = cur_volume;
				last_brightness = cur_brightness;
			} else {
				if (cur_brightness != last_brightness) {
					last_brightness = cur_brightness;
					live_hud_mode = 1;
					live_hud_until = now_ms + 1800;
				}
				if (cur_volume != last_volume) {
					last_volume = cur_volume;
					live_hud_mode = 2;
					live_hud_until = now_ms + 1800;
				}
			}
			if (live_hud_mode && now_ms >= live_hud_until) live_hud_mode = 0;
			if (!BrickedUI_renderLiveOverlayLayer(5, live_hud_mode, cur_brightness, cur_volume, fast_forward, max_ff_speed + 1, rewinding)) {
				Notification_renderToLayer(5);
			}
		}

		// fade the launch card out over the first frames of the game
		if (BrickedUI_hasHandoffCard()) BrickedUI_stepHandoffFade(handoff_frame++, 14);

		if (last_led_sync_ms == 0 || now_ms - last_led_sync_ms >= 500) {
			last_led_sync_ms = now_ms;
			int is_chg = 0, bat_pct = 100;
			PLAT_getBatteryStatusFine(&is_chg, &bat_pct);
			BrickedUI_syncLED(BrickedUI_getGameAccentColor(game.name), 0, bat_pct);
		}

		if (has_pending_opt_change) {
			has_pending_opt_change = 0;
			if (Core_updateAVInfo()) {
				LOG_info("AV info changed, reset sound system");
				SND_resetAudio(core.sample_rate, core.fps);
			}
			chooseSyncRef();
		}

		if (show_menu) {
			PWR_updateFrequency(PWR_UPDATE_FREQ, 1);
			Menu_loop();
			RA_idle();
			PWR_updateFrequency(PWR_UPDATE_FREQ_INGAME, 0);
			has_pending_opt_change = config.core.changed;
			last_applied_scale = BrickedUI_getDisplayScale();
			last_applied_bezel = BrickedUI_getBezelStyle();
			last_applied_preset = BrickedUI_getDisplayPreset();
			chooseSyncRef();
		}

		Audio_checkAndResetIfNeeded();
		hdmimon();
	}

	{
		uint32_t elapsed_s = (SDL_GetTicks() - session_start_ms) / 1000;
		if (elapsed_s > 0) BrickedUI_addPlaytime(game.path, elapsed_s);
	}

	BrickedUI_dropHandoffCard();
	if (bricked_shrink_exit) {
		BRK_timingStart("pause-to-home");
		// Pause-in-RAM: keep the core loaded, keep its last frame for the home
		// screen's "paused" card, and only flush SRAM (the full save state is
		// written at sleep, game switch or shutdown).
		if (minarch_paused_shot) {
			SDL_FreeSurface(minarch_paused_shot);
			minarch_paused_shot = NULL;
		}
		minarch_paused_shot = Video_copyLastFrame();

		// Pause the game's audio device instead of closing it: resuming is then
		// instant, and Bluetooth audio keeps its connection.
		SND_overrideMute(1);
		SDL_Delay(10); // let the muted buffer play out so there is no pop
		SND_pauseAudio(true);
		minarch_audio_paused = 1;

		SRAM_write();
		RTC_write();
		putFile(BRICKED_SUSPENDED_PATH, game.path + strlen(SDCARD_PATH));

		minarch_paused_in_ram = 1;
		snprintf(minarch_paused_rom, sizeof(minarch_paused_rom), "%s", rom_path);
		snprintf(minarch_paused_core, sizeof(minarch_paused_core), "%s", core_path);

		// Keep bezel overlay texture warm in VRAM so RAM Resume is instant on Frame 1
		minarchRestoreHomeDisplay(shared_screen, core.tag, 1);
		BRK_timing("audio off + sram + home display");
		return 1; // Paused live in RAM
	}

	BRK_timingStart("quit-to-home");
	// Full quit: hand the last frame to the home screen, which shrinks it back
	// onto the game's cover while the menu fades in (no black collapse).
	if (minarch_exit_shot) { SDL_FreeSurface(minarch_exit_shot); minarch_exit_shot = NULL; }
	minarch_exit_shot = Video_copyLastFrame();
	char last_tag[16] = {0};
	snprintf(last_tag, sizeof(last_tag), "%s", core.tag);

	SND_overrideMute(1);
	SDL_Delay(10); // let the muted buffer play out so there is no pop
	minarchRestoreHomeDisplay(shared_screen, last_tag, 0);
	BRK_timing("capture last frame");

	minarch_paused_in_ram = 1;
	Minarch_unloadPausedGame(0);
	BRK_timing("core + game unloaded");
	unlink(BRICKED_SUSPENDED_PATH);
	PAD_reset();
	return 0;
}

#endif // BRICKED_EMBEDDED_MINARCH
