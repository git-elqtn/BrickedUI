#ifndef MA_EMBEDDED_H
#define MA_EMBEDDED_H

#include <SDL2/SDL.h>

#ifdef BRICKED_EMBEDDED_MINARCH

int Minarch_hasPausedGame(void);
const char* Minarch_getPausedRomPath(void);
SDL_Surface* Minarch_getPausedScreenshot(void);
int Minarch_launchOrResume(SDL_Surface** shared_screen, const char* core_path, const char* rom_path, const char* tag_name, int resume_slot);
void Minarch_savePausedStateToDisk(void);
void Minarch_unloadPausedGame(int save_state_first);
SDL_Surface* Minarch_takeExitShot(void); // last frame of a game that was just quit (caller frees)

#endif

#endif // MA_EMBEDDED_H
