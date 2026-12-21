# MHGU World Style Long Sword

[简体中文](README.md) · [Download the player ZIP](https://github.com/hellotheworld00000/MHGU-WORLD-STYLE-LONG-SWORD/releases/download/v1.3.2/MHGU_WORLD_STYLE_v1.3.2_Fixed.zip) · [Releases and source](https://github.com/hellotheworld00000/MHGU-WORLD-STYLE-LONG-SWORD/releases)

This free mod brings the Long Sword moveset from *Monster Hunter World: Iceborne* to MHGU on Windows MHGURecomp. You can keep using GU Hunter Arts with either control layout. [Watch the gameplay demo on Bilibili](https://www.bilibili.com/video/BV1mTC2zKE12/).

**Source license** · Original code and changes that 幼刀CDD can license are available under the [Mulan Permissive Software License, Version 2](LICENSE) (MulanPSL-2.0). See [license scope](NOTICE.md#english) for upstream code, dependencies and game assets.

## How to switch between GU and World controls

**Want Spirit Blade on ZR?** Equip World Style first, then press **X** on its menu entry to change the button layout.

1. Equip a Long Sword. At the **Item Box**, open the menu for changing your hunting style and Hunter Arts (`更改风格·狩技`).
2. Choose **World Style** (`世界风格`, the last entry) and confirm. If it already has an **E** next to it, skip this step.
3. Return to the style list and highlight **世界风格**. Press **X** to toggle the layout. If X does nothing, check that **E** is next to **世界风格**.
4. Read the **first line** in the left panel to see which layout is active. The second line tells you what pressing X will switch to.

| First line | Active layout | Spirit Blade with sword drawn |
| --- | --- | --- |
| 当前操作：GU | GU | **R** |
| 当前操作：世界 | World | **ZR** |

In **World** controls, **R** sheathes your sword and lets you sprint. With your sword sheathed, press **ZR** by itself to draw straight into Spirit Blade I, even while standing still.

![World controls enabled. The first line reads 当前操作：世界 and the equipped World Style row is highlighted on the right.](docs/world-controls.png)

## Installation

1. Close the game and back up your save. Move any other Long Sword moveset mods out of `mods` to avoid conflicts.
2. Download **MHGU_WORLD_STYLE_v1.3.2_Fixed.zip** using the player link above. You only need this ZIP to play.
3. Extract the entire `MHGU_WORLD_STYLE` folder into `mods`. Check that the plugin is at `mods/MHGU_WORLD_STYLE/romfs/nativeNX/plugins/mhw_ls_rebuild.nro`.
4. Enable the mod, start the game, and follow the steps above to equip World Style.

**Before uninstalling**, switch back to a built-in GU hunting style, save, and exit the game. Then remove the mod folder.

Tested with MHGU 1.4.0 and Windows MHGURecomp 0.21.0. Other versions, multiplayer, and combinations with other mods have had limited testing.

## Move list

Buttons use the in-game labels. Press buttons joined by **+** together.

| Move | GU controls | World controls |
| --- | --- | --- |
| Spirit Blade, sword drawn | R | ZR |
| Draw into Spirit Blade I | R + X + A while sprinting | ZR |
| Foresight Slash | R + A after an attack | ZR + A after an attack |
| Special Sheathe | R + B after an attack | ZR + B after an attack |
| Iai Slash | X after Special Sheathe | X after Special Sheathe |
| Iai Spirit Slash | R after Special Sheathe | ZR after Special Sheathe |
| Spirit Thrust | R + X | ZR + X |
| Quick Step Slash | X after a roll | X after a roll |

With a white, yellow, or red Spirit Gauge, landing Spirit Thrust launches you into Spirit Helm Breaker. Press **X** in the air to slash early, or wait for the automatic slash. Timing affects which monster parts take the seven hits.

## Features

- Chain basic attacks, Spirit Blade combos, Fade Slashes, and follow-ups after rolling. The mod also adjusts movement, turning, and input timing.
- Spirit Helm Breaker tracks the parts your blade passes through on the way down. The mod also adjusts motion values, hitstop, and Spirit Gauge recovery.
- Special Sheathe, Iai attacks, Spirit Thrust, and Spirit Helm Breaker have custom effects and sounds alongside GU hunter voices. Some effects were recreated from Iceborne gameplay footage.
- Drink Potions while moving. Healing is gradual and stops if you roll. Max Potions restore health in one go.
- **Skill compatibility:** Evasion compatibility is still in development: GU Evasion +1 / +2 set Foresight Slash invulnerability to 51 / 55 frames respectively, without extending the counter window. **Critical Draw compatibility for both Iai attacks is verified:** both damage hits of Iai Slash and Iai Spirit Slash receive the original 100% affinity bonus from Critical Draw. The bonus does not extend to follow-up normal attacks.

> Evasion-skill compatibility still awaits in-game verification. Critical Draw's 100% affinity bonus on both damage hits of Iai Slash and Iai Spirit Slash has been verified.

## Version history

### v1.3.2 — 2026/12/21

- **Evasion compatibility (in development):** Evasion +1 / +2 set Foresight Slash invulnerability to 51 / 55 frames respectively, without extending the counter window; in-game verification is pending.
- **Critical Draw compatibility (verified):** both damage hits of Iai Slash and Iai Spirit Slash receive the original 100% affinity bonus. The bonus does not extend to follow-up normal attacks.
- Updated the version, package label, and internal plugin build identifier. The full plugin build and relocation checks have passed.

### v1.3.1 — 2026/12/17

- Shipped the draw-related fix (`drawfix`). The v1.3.2 package uses the resource payload from the supplied `MHGU_WORLD_STYLE_v1.3_Fixed_drawfix_install.zip` as its baseline.

## Credits and source

**This mod is free.** [幼刀CDD (CDD0321)](https://github.com/CDD0321) took over maintenance of [Akumi-xu's World Style Long Sword v1.2](https://github.com/Akumi-xu/MHRS-Style-Long-Sword-for-MHGU-Recomp/tree/e2d7d21430db9526118eac789bfe2287fb3925f5) and developed this version with assistance from GPT / Codex. Thanks to everyone who tested the mod and shared feedback. The game and original assets belong to CAPCOM.

The [plugin source](01_plugins/mhw_ls_rebuild/) uses C and Rust. To build it, download the matching Source and Recomp ZIPs from the same release. The [build instructions in Chinese](BUILD.txt) explain how to recover the animation attachment data.
