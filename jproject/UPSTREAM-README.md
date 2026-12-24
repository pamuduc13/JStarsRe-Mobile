# J-Project Re:+

**J-Project Re:+** is a Windows recompilation mod for the PS4 version of *J-Stars Victory VS+*. It runs your copy of the original game through a modified shadPS4 compatibility core. You can play with the original combat rules, take them into Training Mode, or switch to Re:+ for faster movement, new defensive options, and Tag Battle.

**v0.9.2 - OFFLINE (Hotfix 12)** supports single-player and local two-player play on Windows x64. [Download from GitHub Releases](https://github.com/2ndstatus/JProjectRePlus/releases)

## Choose your ruleset

| Ruleset | What you play |
| --- | --- |
| **Original** | The original game's combat and movement, with PC compatibility and frame-rate fixes. |
| **Re:Lite** | Original combat and movement with Training Mode. Use this to practice matchups under the original rules. |
| **Re:+** | Revised movement and combo routes, Effort Counter, Stamina Burst, character-specific changes, Tag Battle, and Training Mode. |

All three rulesets support **30 or 60 FPS**. Each ruleset has its own save profile.

## What changes in Re:+?

- **Movement and combos.** Ground dashes start sooner, running turns are tighter, and eligible aerial attacks let you steer or cancel into a grounded normal on landing. You can also convert a crumple into standing hitstun if your follow-up connects before the opponent hits the floor.
- **Defense.** To attempt an **Effort Counter**, tap Up on the left stick, release it, then press Up + Square against an incoming normal. A successful parry triggers your character's retaliation. **Stamina Burst** lets you spend half a Level 1 stamina bar with **R1 + Cross** to escape eligible grounded hitstun.
- **Tag Battle.** Your two fighters share health and keep separate stamina. Press **D-pad Left or Right** for a neutral tag, or **D-pad Up or Down** to call one of your partner's two assist attacks and switch in after the assist and your active fighter's recovery finish. Getting hit can interrupt the handoff. Your **L2 Support** is still available separately.
- **Stage variants.** Hold **R1** when confirming a supported stage to play its Destroyed layout or select Otokojuku with its traps disabled.

For individual character changes and move adjustments, see the [v0.9.0 release notes](docs/releases/v0.9.0-OFFLINE.md).

## Practice and local versus

In **Training Mode**, record and loop a dummy's inputs, set an opponent to guard after the first hit, or give control of a dummy to the second controller. Frame step, hitbox display, and adjustable resources let you check whether a follow-up connects and what it costs.

For local versus, enable **2 Player Dual Window** in the launcher to give each player a separate camera window. You can set the internal rendering resolution independently of the window size.

## Installation

You need **64-bit Windows**, an **AVX2-capable CPU**, a **Vulkan-compatible graphics driver**, **.NET Framework 4.8**, and your own **decrypted PS4 copy of J-Stars Victory VS+**. The supported game is **CUSA01593, version 01.02**.

1. Download the Windows client ZIP from Releases and extract it to a writable folder.
2. Open `J-Project-REplus-Launcher.exe` and click **Choose game folder**.
3. Select the root of your game installation. It should contain `eboot.bin` and `sce_sys/param.sfo`.
4. Choose your ruleset and frame rate, then click **Play Offline**. The launcher prepares the HUD from your game files on first launch.

To find your saves, select the ruleset in the launcher and open **Advanced → Open Save Data Folder**.

### RecompLauncher

For a client that includes `recomplauncher.json`, enable **Developer Tools** in RecompLauncher, choose **Add a build**, and select the extracted client folder. Choose your game folder in **Easy Setup**, then press **Play**.

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

## Source and credits

- The Windows runtime uses a modified compatibility core from the [shadPS4 project](https://github.com/shadps4-emu/shadPS4).
- The recompilation framework uses the executable scanner and C code generator from [bloodborne-recomp](https://github.com/bloodborne-native/bloodborne-recomp). Its instruction decoder uses [Zydis](https://github.com/zyantific/zydis) and [Zycore](https://github.com/zyantific/zycore-c).
- The Windows client supports installation through [RecompLauncher](https://github.com/elripalda/RecompLauncher).

The modified runtime and project adaptations are licensed under GPL-2.0-or-later. For the matching source, select the source ZIP for your Windows build on the [J-Project Re:+ releases page](https://github.com/2ndstatus/JProjectRePlus/releases). The Windows download includes third-party licenses and notices.

## License and legal notice

- [Software license](LICENSE) — The modified runtime and project adaptations are licensed under the GNU General Public License, version 2 or later.
- [Legal notice](LEGAL.md) — J-Project Re:+ is an unofficial fan project. Players supply their own copy of *J-Stars Victory VS+*. The game, characters, and artwork belong to their respective rights holders.
- [Third-party notices](THIRD-PARTY-NOTICES.txt) — Copyright notices and license terms for libraries and components included in the Windows release.

