<div align="center">

# Dungeon Runners Addons

[![Windows Installer](https://raw.githubusercontent.com/MaxmilianBaron/Dungeon-Runners-Launcher/main/.github/windows-installer.svg)](https://github.com/MaxmilianBaron/Dungeon-Runners-Launcher "Windows Installer")
[![Mac Installer](https://img.shields.io/badge/%E2%80%8B-Installer-2563EB?style=for-the-badge&logo=apple&logoColor=white)](https://github.com/MaxmilianBaron/Dungeon-Runners-Launcher "Mac Installer")
[![Linux Installer](https://img.shields.io/badge/%E2%80%8B-Installer-2563EB?style=for-the-badge&logo=linux&logoColor=white)](https://github.com/MaxmilianBaron/Dungeon-Runners-Launcher "Linux Installer")
[![Steam Deck Installer](https://img.shields.io/badge/%E2%80%8B-Installer-2563EB?style=for-the-badge&logo=steamdeck&logoColor=white)](https://github.com/MaxmilianBaron/Dungeon-Runners-Launcher "Steam Deck Installer")
[![Android Installer](https://img.shields.io/badge/%E2%80%8B-Installer-2563EB?style=for-the-badge&logo=android&logoColor=white)](https://github.com/MaxmilianBaron/Dungeon-Runners-Launcher "Android Installer")

</div>

Use the [Dungeon Runners Launcher](https://github.com/MaxmilianBaron/Dungeon-Runners-Launcher) to install or update individual addons on Windows, macOS, Linux, Steam Deck and Android. Close the game first. In game, open **Esc → Addons**.

## Standalone installation

Extract the [latest installer ZIP](https://github.com/MaxmilianBaron/Dungeon-Runners-Addons/releases/latest), run the installer and select the folder containing `DungeonRunners.exe`. Run updates from the game's `Addons` folder. Settings and history are preserved.

| Platform | Install | Update |
| --- | --- | --- |
| Windows | `Install.cmd` | `Update.cmd` |
| macOS 10.15+ | `Install.command` | `Update.command` |
| Linux · Python 3.8+ | `sh Install.sh` | `sh Update.sh` |

<details>
<summary>Wine, CrossOver and Steam Deck</summary>

On macOS, first set up the game in [CrossOver](https://www.codeweavers.com/crossover) or [Wine](https://www.winehq.org/). On Linux, run the scripts without `sudo`. If addons are missing, set `d3d9` to **Native then Builtin** or append `d3d9=n,b` to `WINEDLLOVERRIDES`. On Steam Deck, select the Steam Input Gamepad template.

</details>

## Addons

| Area | Features |
| --- | --- |
| Combat | **Damage Meter** tracks DPS, accuracy and skill history. **Cooldown Timers** shows skill, buff and curse durations. |
| Characters | **Nameplates** displays player and pet vitals. **Better Character Sheet** adds critical, movement and resistance stats. |
| Loot | **Mythic Drop Sounds** alerts on drops and boss chests. **Mythic Collection** tracks gear in the Quest Log. **Hide Gold Labels** keeps pickup enabled. |
| Exploration | **Wishing Well Tracker** shows cooldowns. **Sally & Sam Finder** marks locations on both maps. |
| Inventory | **Loadouts & Sorting** saves gear and hotbars and sorts inventory or the selected bank page. |
| Community | **Trade Auction** lists offers and item requests. **Leaderboard** shows weekly and all-time PvE and PvP rankings. |
| Controls | **Controller** supports XInput and DualSense. **Cursor Circle** highlights the pointer. **Moveeverything** moves and resizes UI elements. |
| Preferences | **Enhanced Settings** controls the camera, attacks, low-HP alerts, chat timestamps and optional features. |

## Architecture

- [Source](Source/) — x86 C++ runtime, `d3d9.dll` loader and `Addons.dll`.
- [Build](Build/) — Rust build tools, resource generation and package validation.
- [Installer](Installer/) — Rust installation, updates and transaction recovery.
- [TradeService](TradeService/) — Trade Auction API and database migrations.

---

<div align="center">

[![Dungeon Runners Reborn website](https://img.shields.io/badge/Dungeon_Runners_Reborn-Website-994618?style=for-the-badge&labelColor=39251A)](https://dungeonrunnersreborn.com/)
[![Dungeon Runners Community — Discord](https://img.shields.io/badge/Dungeon_Runners_Community-5865F2?style=for-the-badge&logo=discord&logoColor=white)](https://discord.gg/hpXWhuS9Yj)

</div>
