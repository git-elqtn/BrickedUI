<div align="center">

  <img width=128px src="github/logo_outline.png">

</div>

<hr>

<h4 align="center">
  <a href="https://nextui.loveretro.games/usage/#getting-started" target="_blank">Installation Guide</a>
  ·
  <a href="https://nextui.loveretro.games/docs/" target="_blank">Documentation</a>
  ·
  <a href="https://discord.gg/HKd7wqZk3h" target="_blank">Discord</a>
</h4>

<div align="center"><p>
    <a href="https://github.com/LoveRetro/NextUI/releases/latest">
      <img alt="Latest release" src="https://img.shields.io/github/v/release/LoveRetro/NextUI?style=for-the-badge&logo=starship&include_prerelease=false&color=C9CBFF&logoColor=D9E0EE&labelColor=302D41&sort=semver" />
    </a>
    <a href="https://github.com/LoveRetro/NextUI/pulse">
      <img alt="Last commit" src="https://img.shields.io/github/last-commit/LoveRetro/NextUI?style=for-the-badge&logo=starship&color=8bd5ca&logoColor=D9E0EE&labelColor=302D41"/>
    </a>
    <a href="https://github.com/LoveRetro/NextUI/blob/main/LICENSE">
      <img alt="License" src="https://img.shields.io/github/license/LoveRetro/NextUI?style=for-the-badge&logo=starship&color=ee999f&logoColor=D9E0EE&labelColor=302D41" />
    </a>
    <a href="https://github.com/LoveRetro/NextUI/stargazers">
      <img alt="Stars" src="https://img.shields.io/github/stars/LoveRetro/NextUI?style=for-the-badge&logo=starship&color=c69ff5&logoColor=D9E0EE&labelColor=302D41" />
    </a>
    <a href="https://github.com/LoveRetro/NextUI/issues">
      <img alt="Issues" src="https://img.shields.io/github/issues/LoveRetro/NextUI?style=for-the-badge&logo=bilibili&color=F5E0DC&logoColor=D9E0EE&labelColor=302D41" />
    </a>
</div>

---

# BrickedUI

BrickedUI is a fork of [NextUI](https://github.com/LoveRetro/NextUI) for the **TrimUI Brick (Hammer)**. It replaces NextUI's menus with a home menu drawn like a Game Boy Advance game: 240×160 pixel art shown at exactly 4× on the Brick's 1024×768 screen, with GBA bezels and LCD filters. It is built and tested for the Brick only.

What BrickedUI adds on top of NextUI:

- **GBA-style home menu**: list and shelf views, tabs, favourites and status tags (Playing, Beaten, Backlog), playtime, box art.
- **One process for menu and games**: standard emulator paks run inside the menu process, so a game paused to Home stays in memory and resumes instantly.
- **Seamless transitions**: launching flies the cover into a title card that fades into the game; pausing to Home shrinks the game into the paused card; quitting shrinks it back onto its cover. No black screens in between.
- **Themed everything**: Settings, pause menu, save states, options, messages and power menu share one panel style; the game switcher is BrickedUI's own.
- **GBA bezels and LCD filters** for GBA, GBC and GB.
- **Tools**: library search, random game, box-art scraper, and Wi-Fi Drop (upload ROMs from a browser; protected by a PIN shown on the Brick).

## Controls

Home:

- `A` play, `Y` save states, `X` cartridge view, `SELECT` switch list/shelf
- Hold `SELECT` for the game switcher, tap `MENU` or `START` for Settings
- `L2`/`R2` switch tabs, `L1`/`R1` jump by letter, `FN1` favourite, `FN2` status tag

In game:

- Tap `MENU` for the pause menu; hold `MENU` to go Home with the game paused in memory
- `MENU` + `SELECT` opens the game switcher
- `SELECT` + `L1` quick-save, `SELECT` + `R1` quick-load

## Notes

- Updates are installed manually from a release zip; there is no online updater.
- Emulator paks with a customised `launch.sh`, or any installed launch hooks (see [HOOKS.md](HOOKS.md)), run as a separate process like stock NextUI.
- Transition timings are written to the log as `[timing]` lines.

## Developing on a Mac

The desktop build runs the real menu and games in a window. A debug autopilot can drive it and save screenshots: set `BRICKED_AUTOPILOT` to a script file and `BRICKED_SHOT_DIR` to an output folder. Script lines are `wait <polls>`, `press <BUTTON> [hold]`, `shot <name>`, `burst <name> <frames>` and `quit`.

## License

This project is licensed under [PolyForm Noncommercial 1.0.0](https://polyformproject.org/licenses/noncommercial/1.0.0).
Personal, educational, and non-commercial use is freely permitted. Commercial use is not.
See [LICENSE](LICENSE) and [NOTICE](NOTICE) for full details.

> **Note:** This project was previously licensed under GPL 3.0. As of August 15, 2026, the license
> has changed to PolyForm Noncommercial 1.0.0. The full transition history and rationale
> is documented in [issue #765](https://github.com/LoveRetro/NextUI/issues/765).

## Features inherited from NextUI

- Fixed both screen tearing and sync stutter problems of MinUI by rebuilding the emulator engine core
- Game switcher menu (Onion OS style) by [@frysee](https://github.com/frysee)
- High audio quality, due to advanced resampling engine using [libsamplerate](https://github.com/libsndfile/libsamplerate) (with quality/performance setting per emulator)
- Much lower latency (average 20ms, 1 frame of 60fps)
- Shaders!
- Fully OpenGL/GPU based for faster performance!
- native WiFi support
- Game art/media support
- Game time tracker!
- Cheats support
- Integrated WiFi
- Bluetooth Audio
- Overlays support!
- Dynamic cpu speed scaling (keeps your device cool and extends battery life, but gives the performance right when needed)
- Fully GPU OpenGL based for faster performance
- Custom bootlogos contributed by [@SolvalouArt](https://bsky.app/profile/solvalouart.bsky.social)
- Color and font settings to customize the NextUI interface
- Menu animations
- LED control, change colors, effects, brightness
- LED indicators, low battery, stand by, charging (brightness can be set seperately)
- Haptic feedback in the menu by [@ExonakiDev](https://github.com/exonakidev)
- Ambient LED mode, the LEDS act like Ambient light TV's for extra immersion, configurable per emulator
- Display controls (color temperature, brightness, contrast, saturation, exposure)
- Support for automatic NTP time synchronization with timezones and realtime clock (RTC)
- Deep Sleep mode, gives instant ON and avoids the overheat bug on the Brick by [@zhaofengli](https://github.com/zhaofengli)
- Battery Monitoring including history graph and time left prediction
- Scrolling animated titles for longer game names
- Updated and optimized build emulation cores
- Rumble strength fixed and is now variable as used by the games
- FBNeo Arcade screen rotation
- PAL Mode
- Next font supports CJK for JP/CN etc rom names
- Lot of other smaller fixes and optimizations

---

## Installing

Install like NextUI, following the [NextUI installation guide](https://nextui.loveretro.games/usage/#getting-started), using a BrickedUI release zip.

---

## What about X feature?

NextUI supports a variety of optional extras called Paks that are maintained by community members.

Our wiki has a [list of all available Paks](https://nextui.loveretro.games/pak-store/) that can be downloaded from our Pak Store straight on your device.

---

## Credits

- Built on [NextUI](https://github.com/LoveRetro/NextUI) by the LoveRetro team, itself based on [MinUI](https://github.com/shauninman/MinUI) by Shaun Inman

- [josegonzalez](https://github.com/josegonzalez) for [minui-keyboard](https://github.com/josegonzalez/minui-keyboard)
- [knulli-cfw](https://github.com/knulli-cfw)/[Mikhailzrick](https://github.com/Mikhailzrick) for [fan-control-daemon](https://github.com/knulli-cfw/knulli-linux/commit/5c1b4724330b59cbe8af79d0a7f1dac86f1c221a)
- [Kenney](www.kenney.nl) for [Input Prompts](https://kenney.nl/assets/input-prompts)

---

## Play Retro's review of NextUI

[![image](https://github.com/user-attachments/assets/43217a30-e052-4f67-88a9-c4361f82e72f)](https://www.youtube.com/watch?v=m_7ObMHAFK4)

##  Retro Handhelds' coverage of NextUI

[![image](https://github.com/user-attachments/assets/5fd538ea-285b-46e9-add4-1ef99b2ee9e5)](https://www.youtube.com/watch?v=KlYVmtYDqRI)

---

## For all other info visit our website: [nextui.loveretro.games](https://nextui.loveretro.games)
