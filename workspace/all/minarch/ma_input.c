#include "ma_internal.h"
#include "ma_input.h"
#include "ma_frontend_opts.h"
#include "../nextui/brickedui_theme.h"

#include <string.h>

int setFastForward(int enable) {
	int val = enable ? 1 : 0;
	if (fast_forward != val) {
		LOG_info("FF state -> %i\n", val);
	}
	fast_forward = val;
	return val;
}

static uint32_t buttons = 0; // RETRO_DEVICE_ID_JOYPAD_* buttons
static int ignore_menu = 0;
static uint32_t menu_press_ms = 0;
static int menu_hold_triggered = 0;
#define BRICKED_MENU_HOLD_MS 350
void input_poll_callback(void) {
	PAD_poll();

	int show_setting = 0;
	PWR_update(NULL, &show_setting, Menu_beforeSleep, Menu_afterSleep);

	// BrickedUI: Tap MENU = Pause/Settings Menu; Hold MENU (350ms) = shrink-to-home (auto-save + screenshot)
	if (PAD_justPressed(BTN_MENU)) {
		ignore_menu = 0;
		menu_press_ms = SDL_GetTicks();
		menu_hold_triggered = 0;
	}
	if (PAD_isPressed(BTN_MENU) && (PAD_isPressed(BTN_PLUS) || PAD_isPressed(BTN_MINUS))) {
		ignore_menu = 1;
	}
	if (PAD_isPressed(BTN_MENU) && PAD_isPressed(BTN_SELECT)) {
		ignore_menu = 1;
		newScreenshot = 1;
		quit = 1;
		Menu_saveState();
		putFile(GAME_SWITCHER_PERSIST_PATH, game.path + strlen(SDCARD_PATH));
		GFX_clear(screen);
	}
	if (PAD_isPressed(BTN_MENU) && !ignore_menu && !menu_hold_triggered) {
		if (SDL_GetTicks() - menu_press_ms >= BRICKED_MENU_HOLD_MS) {
			extern int bricked_shrink_exit;
			menu_hold_triggered = 1;
			ignore_menu = 1;
			// Defer state save until after the instant power-off collapse in minarch.c
			bricked_shrink_exit = 1;
			quit = 1;
		}
	}

	// BrickedUI: SELECT + L1 = Quick Save, SELECT + R1 = Quick Load, SELECT + R2 = Toggle Fast-Forward
	static int sel_chord_used = 0;
	if (!PAD_isPressed(BTN_SELECT)) sel_chord_used = 0;
	if (PAD_isPressed(BTN_SELECT) && !PAD_isPressed(BTN_MENU)) {
		if (PAD_justPressed(BTN_L1)) {
			sel_chord_used = 1;
			newScreenshot = 1;
			Menu_saveState();
			BrickedUI_clearSlotCache();
			BrickedUI_showToast("Quick Saved", 0x22A062);
			BrickedUI_flashLedCue(0x42D88A, 350);
		} else if (PAD_justPressed(BTN_R1)) {
			sel_chord_used = 1;
			Menu_loadState();
			BrickedUI_showToast("Quick Loaded", 0x4A90E2);
			BrickedUI_flashLedCue(0x4A90E2, 350);
		} else if (PAD_justPressed(BTN_R2)) {
			sel_chord_used = 1;
			ff_toggled = !ff_toggled;
			ff_hold_active = 0;
			setFastForward(ff_toggled);
			if (ff_toggled && rewind_toggle) {
				rewind_toggle = 0; rewind_pressed = 0;
				Rewind_sync_encode_state(); rewinding = 0;
			}
			char ffmsg[40];
			if (ff_toggled) {
				const char* sp = (max_ff_speed >= 0 && max_ff_speed < config.frontend.options[FE_OPT_MAXFF].count)
				                 ? config.frontend.options[FE_OPT_MAXFF].labels[max_ff_speed] : "4x";
				snprintf(ffmsg, sizeof(ffmsg), "Fast-Forward: ON (%s)", sp);
			} else {
				snprintf(ffmsg, sizeof(ffmsg), "Fast-Forward: OFF");
			}
			BrickedUI_showToast(ffmsg, ff_toggled ? 0xE25A18 : 0x565E6A);
		}
	}

	if (PAD_justPressed(BTN_POWER)) {

	}
	else if (PAD_justReleased(BTN_POWER)) {

	}

	static int toggled_ff_on = 0; // this logic only works because TOGGLE_FF is before HOLD_FF in the menu...
	rewind_pressed = 0;
	for (int i=0; i<SHORTCUT_COUNT; i++) {
		ButtonMapping* mapping = &config.shortcuts[i];
		int btn = 1 << mapping->local;
		if (btn==BTN_NONE) continue; // not bound
		if (!mapping->mod || PAD_isPressed(BTN_MENU)) {
			if (i==SHORTCUT_TOGGLE_FF) {
				if (PAD_justPressed(btn)) {
					toggled_ff_on = setFastForward(!fast_forward);
					ff_toggled = toggled_ff_on;
					ff_hold_active = 0;
					if (ff_toggled && rewind_toggle) {
						// last toggle wins: disable rewind toggle when FF toggle is enabled
						rewind_toggle = 0;
						rewind_pressed = 0;
						Rewind_sync_encode_state();
						rewinding = 0;
					}
					if (mapping->mod) ignore_menu = 1;
					break;
				}
				else if (PAD_justReleased(btn)) {
					if (mapping->mod) ignore_menu = 1;
					break;
				}
			}
			else if (i==SHORTCUT_HOLD_FF) {
				// don't allow turn off fast_forward with a release of the hold button
				// if it was initially turned on with the toggle button
				if (PAD_justPressed(btn) || (!toggled_ff_on && PAD_justReleased(btn))) {
					int pressed = PAD_isPressed(btn);
					fast_forward = setFastForward(pressed);
					ff_hold_active = pressed ? 1 : 0;
					if (mapping->mod) ignore_menu = 1; // very unlikely but just in case
				}
				if (PAD_justReleased(btn) && toggled_ff_on) {
					ff_hold_active = 0;
				}
			}
			else if (i==SHORTCUT_HOLD_REWIND) {
				rewind_pressed = PAD_isPressed(btn) ? 1 : 0;
				if (rewind_pressed != last_rewind_pressed) {
					LOG_info("Rewind hotkey %s\n", rewind_pressed ? "pressed" : "released");
					last_rewind_pressed = rewind_pressed;
				}
				if (rewind_pressed && ff_toggled && !ff_paused_by_rewind_hold) {
					ff_paused_by_rewind_hold = 1;
					fast_forward = setFastForward(0);
				}
				else if (!rewind_pressed && ff_paused_by_rewind_hold) {
					ff_paused_by_rewind_hold = 0;
					if (ff_toggled) fast_forward = setFastForward(1);
				}
				if (mapping->mod && rewind_pressed) ignore_menu = 1;
			}
			else if (i==SHORTCUT_TOGGLE_REWIND) {
				if (PAD_justPressed(btn)) {
					rewind_toggle = !rewind_toggle;
					if (rewind_toggle && ff_toggled) {
						// disable fast forward toggle when rewinding is toggled on
						ff_toggled = 0;
						fast_forward = setFastForward(0);
						ff_paused_by_rewind_hold = 0;
					}
					if (mapping->mod) ignore_menu = 1;
					break;
				}
				else if (PAD_justReleased(btn)) {
					if (mapping->mod) ignore_menu = 1;
					break;
				}
			}
			// Trimui only
			else if (PLAT_canTurbo() && i>=SHORTCUT_TOGGLE_TURBO_A && i<=SHORTCUT_TOGGLE_TURBO_R2) {
				if (PAD_justPressed(btn)) {
					switch(i) {
						case SHORTCUT_TOGGLE_TURBO_A:  PLAT_toggleTurbo(BTN_ID_A); break;
						case SHORTCUT_TOGGLE_TURBO_B:  PLAT_toggleTurbo(BTN_ID_B); break;
						case SHORTCUT_TOGGLE_TURBO_X:  PLAT_toggleTurbo(BTN_ID_X); break;
						case SHORTCUT_TOGGLE_TURBO_Y:  PLAT_toggleTurbo(BTN_ID_Y); break;
						case SHORTCUT_TOGGLE_TURBO_L:  PLAT_toggleTurbo(BTN_ID_L1); break;
						case SHORTCUT_TOGGLE_TURBO_L2: PLAT_toggleTurbo(BTN_ID_L2); break;
						case SHORTCUT_TOGGLE_TURBO_R:  PLAT_toggleTurbo(BTN_ID_R1); break;
						case SHORTCUT_TOGGLE_TURBO_R2: PLAT_toggleTurbo(BTN_ID_R2); break;
						default: break;
					}
					break;
				}
				else if (PAD_justReleased(btn)) {
					break;
				}
			}
			else if (PAD_justPressed(btn)) {
				switch (i) {
					case SHORTCUT_SAVE_STATE:
						newScreenshot = 1;
						Menu_saveState();
						break;
					case SHORTCUT_LOAD_STATE: Menu_loadState(); break;
					case SHORTCUT_SCREENSHOT:
						Menu_screenshot();
						break;
					case SHORTCUT_RESET_GAME: core.reset(); break;
					case SHORTCUT_SAVE_QUIT:
						newScreenshot = 1;
						quit = 1;
						Menu_saveState();
						break;
					case SHORTCUT_GAMESWITCHER:
						newScreenshot = 1;
						quit = 1;
						Menu_saveState();
						putFile(GAME_SWITCHER_PERSIST_PATH, game.path + strlen(SDCARD_PATH));
						break;
					case SHORTCUT_CYCLE_SCALE:
						screen_scaling = (screen_scaling + 1) % config.frontend.options[FE_OPT_SCALING].count;
						Config_syncFrontend(config.frontend.options[FE_OPT_SCALING].key, screen_scaling);
						break;
					case SHORTCUT_CYCLE_EFFECT:
						screen_effect = (screen_effect + 1) % config.frontend.options[FE_OPT_EFFECT].count;
						Config_syncFrontend(config.frontend.options[FE_OPT_EFFECT].key, screen_effect);
						break;
					default: break;
				}

				if (mapping->mod) ignore_menu = 1;
			}
		}
	}

	if (!ignore_menu && !menu_hold_triggered && PAD_justReleased(BTN_MENU)) {
		// BrickedUI: Tap MENU opens In-Game Pause/Settings Menu
		show_menu = 1;
	}

	// Block buttons used in MENU+button shortcuts until they are physically released.
	// Tracking persists across frames so releasing MENU before the button doesn't leak.
	static int consumed_mask = 0; // bit i = BTN_ID i is consumed
	for (int i = 0; i < LOCAL_BUTTON_COUNT; i++) {
		if ((consumed_mask >> i) & 1) {
			if (!PAD_isPressed(1 << i)) consumed_mask &= ~(1 << i);
		}
	}
	if (PAD_isPressed(BTN_MENU)) {
		for (int i = 0; i < SHORTCUT_COUNT; i++) {
			ButtonMapping *mapping = &config.shortcuts[i];
			if (!mapping->mod || mapping->local < 0 || mapping->local >= LOCAL_BUTTON_COUNT) continue;
			if (PAD_isPressed(1 << mapping->local)) consumed_mask |= (1 << mapping->local);
		}
	}
	if (sel_chord_used) {
		consumed_mask |= (1 << BTN_ID_SELECT) | (1 << BTN_ID_L1) | (1 << BTN_ID_R1) | (1 << BTN_ID_R2);
	}

	// BrickedUI: Back triggers L2 = Hold Rewind, R2 = Hold Fast-Forward when unbound by core (e.g. GBA/GBC/GB)
	int l2_bound = 0, r2_bound = 0;
	for (int i = 0; config.controls[i].name; i++) {
		if (config.controls[i].ignore) continue;
		if (config.controls[i].local == BTN_ID_L2) l2_bound = 1;
		if (config.controls[i].local == BTN_ID_R2) r2_bound = 1;
	}
	if (!l2_bound && PAD_isPressed(BTN_L2)) {
		rewind_pressed = 1;
	}
	static int r2_ff_active = 0;
	if (!r2_bound && !PAD_isPressed(BTN_SELECT)) {
		if (PAD_isPressed(BTN_R2) && !r2_ff_active) { r2_ff_active = 1; ff_hold_active = 1; setFastForward(1); }
		else if (!PAD_isPressed(BTN_R2) && r2_ff_active) { r2_ff_active = 0; ff_hold_active = 0; if (!ff_toggled) setFastForward(0); }
	} else if (!PAD_isPressed(BTN_R2) && r2_ff_active) {
		r2_ff_active = 0; ff_hold_active = 0; if (!ff_toggled) setFastForward(0);
	}
	// BrickedUI: While Fast-Forward is active, FN1/FN2 step & persist FF speed; otherwise Display Tweaker!
	if (fast_forward) {
		static const int ff_steps[5] = { 1, 2, 3, 5, 7 }; // 2x, 3x, 4x, 6x, 8x
		int delta = PAD_justPressed(BTN_FN2) ? 1 : (PAD_justPressed(BTN_FN1) ? -1 : 0);
		if (delta != 0) {
			int ci = 2; // default 4x
			for (int k = 0; k < 5; k++) if (ff_steps[k] == max_ff_speed) { ci = k; break; }
			ci += delta;
			if (ci < 0) ci = 0;
			if (ci > 4) ci = 4;
			BrickedDisplay_saveFFSpeed(ff_steps[ci]);
			char ffm[32];
			snprintf(ffm, sizeof(ffm), "FF Speed: %s", config.frontend.options[FE_OPT_MAXFF].labels[max_ff_speed]);
			BrickedUI_showToast(ffm, 0xE25A18);
		}
	} else if (!PAD_isPressed(BTN_MENU)) {
		// Display Tweaker: FN1 = Cycle Screen Size, FN2 = Cycle Display Preset (saved per-game)
		if (PAD_justPressed(BTN_FN1)) {
			BrickedDisplay_cycleScaling();
		} else if (PAD_justPressed(BTN_FN2)) {
			BrickedDisplay_cyclePreset();
		}
	}

	buttons = 0;
	for (int i=0; config.controls[i].name; i++) {
		ButtonMapping* mapping = &config.controls[i];
		int btn = 1 << mapping->local;
		if (btn==BTN_NONE) continue; // present buttons can still be unbound
		if (mapping->local >= 0 && mapping->local < LOCAL_BUTTON_COUNT && (consumed_mask >> mapping->local) & 1) continue;
		if (gamepad_type==0) {
			switch(btn) {
				case BTN_DPAD_UP:    btn = BTN_UP;    break;
				case BTN_DPAD_DOWN:  btn = BTN_DOWN;  break;
				case BTN_DPAD_LEFT:  btn = BTN_LEFT;  break;
				case BTN_DPAD_RIGHT: btn = BTN_RIGHT; break;
			}
		}
		if (PAD_isPressed(btn) && (!mapping->mod || PAD_isPressed(BTN_MENU))) {
			buttons |= 1 << mapping->retro;
			if (mapping->mod) ignore_menu = 1;
		}
		//  && !PWR_ignoreSettingInput(btn, show_setting)
	}

}
int16_t input_state_callback(unsigned port, unsigned device, unsigned index, unsigned id) {
	if (port==0 && device==RETRO_DEVICE_JOYPAD && index==0) {
		if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return buttons;
		return (buttons >> id) & 1;
	}
	else if (port==0 && device==RETRO_DEVICE_ANALOG) {
		if (index==RETRO_DEVICE_INDEX_ANALOG_LEFT) {
			if (id==RETRO_DEVICE_ID_ANALOG_X) return pad.laxis.x;
			else if (id==RETRO_DEVICE_ID_ANALOG_Y) return pad.laxis.y;
		}
		else if (index==RETRO_DEVICE_INDEX_ANALOG_RIGHT) {
			if (id==RETRO_DEVICE_ID_ANALOG_X) return pad.raxis.x;
			else if (id==RETRO_DEVICE_ID_ANALOG_Y) return pad.raxis.y;
		}
	}
	return 0;
}
///////////////////////////////

static int input_initialized = 0;

void Input_reset(void) {
	input_initialized = 0;
	ignore_menu = 0;
	menu_hold_triggered = 0;
	buttons = 0;
	has_custom_controllers = 0;
	gamepad_type = 0;
	for (int i = 0; default_button_mapping[i].name; i++) {
		default_button_mapping[i].ignore = 0;
	}
}

void Input_init(const struct retro_input_descriptor *vars) {
	if (input_initialized) return;

	LOG_info("Input_init\n");

	config.controls = core_button_mapping[0].name ? core_button_mapping : default_button_mapping;

	puts("---------------------------------");

	const char* core_button_names[RETRO_BUTTON_COUNT] = {0};
	int present[RETRO_BUTTON_COUNT];
	int core_mapped = 0;
	if (vars) {
		core_mapped = 1;
		// identify buttons available in this core
		for (int i=0; vars[i].description; i++) {
			const struct retro_input_descriptor* var = &vars[i];
			if (var->port!=0 || var->device!=RETRO_DEVICE_JOYPAD || var->index!=0) continue;

			// TODO: don't ignore unavailable buttons, just override them to BTN_ID_NONE!
			if (var->id>=RETRO_BUTTON_COUNT) {
				//printf("UNAVAILABLE: %s\n", var->description); fflush(stdout);
				continue;
			}
			else {
				//printf("PRESENT    : %s\n", var->description); fflush(stdout);
			}
			present[var->id] = 1;
			core_button_names[var->id] = var->description;
		}
	}

	puts("---------------------------------");

	for (int i=0;default_button_mapping[i].name; i++) {
		ButtonMapping* mapping = &default_button_mapping[i];
		//LOG_info("DEFAULT %s (%s): <%s>\n", core_button_names[mapping->retro], mapping->name, (mapping->local==BTN_ID_NONE ? "NONE" : device_button_names[mapping->local]));
		if (core_button_names[mapping->retro]) mapping->name = (char*)core_button_names[mapping->retro];
	}

	puts("---------------------------------");

	for (int i=0; config.controls[i].name; i++) {
		ButtonMapping* mapping = &config.controls[i];
		mapping->default_ = mapping->local;

		// ignore mappings that aren't available in this core
		if (core_mapped && !present[mapping->retro]) {
			mapping->ignore = 1;
			continue;
		}
		//LOG_info("%s: <%s> (%i:%i)\n", mapping->name, (mapping->local==BTN_ID_NONE ? "NONE" : device_button_names[mapping->local]), mapping->local, mapping->retro);
	}

	puts("---------------------------------");
	input_initialized = 1;
}
