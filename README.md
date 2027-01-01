# MSX

MSX, MSX2 and MSX2+ computers (Sony HitBit and 252 machines in all) for TRX64U MultiCore on the C64 Ultimate and the Ultimate 64 Elite II (XC7A50T or XC7A100T).
Ported from [MSX_MiSTer](https://github.com/MiSTer-devel/MSX_MiSTer).

| Core | Folder | Machines | Version |
|---|---|---|---|
| MSX | `cores/msx/` | MSX1 | 0.5.0 |
| MSX2 | `cores/msx2/` (generated from `cores/msx/`) | MSX2, MSX2+ | 0.5.0 |

Each core is a large core: its own bitstream, its own `.cor`, its own app. State in the registry: experimental, listed as a test version.

## New in 0.5.0

- **Apps on F6**: the core's menu has the page `Apps` as soon as an application with a page of its own is installed, for example the terminal (`terminal.u2a`). You add one in the File Browser of the host with **A** (MultiCore 0.4.1).
- **A USB stick comes back** after a failed transfer. Before, one failed read or write gave the stick up until a restart ([#575](https://github.com/Jondalar/TRX64U-MultiCore/issues/575)).
- **`SD` is on the screen only while an SD card is in.**
- Built with SDK 0.13.0. The bitstreams are those of 0.4.0.

## New in 0.4.0

- **LEDs of the case**: they show what you choose in the host's F8 (MultiCore 0.4.1). The floppy motor of the MSX is the drive lamp.
- **Sound on the optical output**: the core's sound also goes out of the optical S/PDIF output in the 3.5 mm jack.
- **Capture devices**: a steadier picture, because the vertical sync now starts together with a horizontal one.
- **Picture changes**: the host's settings `Sync pause` and `Confirm time` (F8, MultiCore 0.4.1) now also count in the core.
- Built with SDK 0.11.0.

## New in 0.3.0

- **For both FPGAs**: a release holds one file for a board with the XC7A50T (`msx.cor` or `msx2.cor`) and one for a board with the XC7A100T (`msx_100T.cor` or `msx2_100T.cor`), with the same version. F8 System of host 0.4.0 shows the board's FPGA. On the card the names are always `msx.cor` and `msx2.cor`.
- **`Reset` and `Restart Core`** are the first two rows of F1. `Reset` resets the machine. `Restart Core` starts the core completely new, as from the host's menu: the core, the ROMs and the settings. The files in the media slots stay in. This needs MultiCore 0.4.0; an older host loads the ROMs again and resets the machine. The row `Restart core` in F8 is gone.
- **A web page for the running core**: open the board's address in a browser and enter the PIN of the host's page. The page shows the core's menu, media and settings. The PIN and the access key for scripts are the host's, one for all cores built with this change; host 0.4.0 sets them (F8, tab Network).
- **One MultiCore folder**: the core finds the library of the network drives in the MultiCore folder of host 0.4.0, no longer only in the flash.

## State of 0.1.0: a test version

| Part | State |
|---|---|
| MSX1: start, keyboard, sound | seen working on the board (Sony HB-75P, BASIC), with a build before cartridges and disks were added |
| MSX2, MSX2+ | builds and passes the emulator round; no result from a board yet |
| Cartridges, disks, saves | new, not tried on a board yet. **Use copies of your `.dsk` files:** the core writes changes back into the image |
| Not in yet | tapes (`.cas`), joystick and mouse, the MSX2 clock setting, savestates |

Please report what works and what does not in the [issues of TRX64U MultiCore](https://github.com/Jondalar/TRX64U-MultiCore/issues), not in this repository, with the machine's name and the message on the screen.

## ROMs

C-BIOS is built in and needs no file of yours; it runs cartridges but has no BASIC. The other machines need their own ROMs, which are not in
this repository and not in a `.cor`. Put them into `cores/msx/roms/` or `cores/msx2/roms/` with openMSX's file names; each core also looks in the other
one's folder. Pick the machine in the menu's F5 tab **Machine**: a missing ROM is named with its file name and SHA1.

## Cartridges and disks

- **Cartridges** `.rom`, `.mx1`, `.mx2` go into slot 1 or 2 and reset the machine. A ROM the database does not know gets a guessed mapper; if it does not
  start, use **choose mapper**. The settings **Slot 1** and **Slot 2** also offer SCC, SCC+, FM-PAC and others.
- **Disks** `.dsk` (720 KB, 360 KB) go into drive A or B, if the chosen machine has the drive. **Write protect** is a setting per drive; the menu also makes
  blank disks.
- **Battery RAM** is saved in the core's `saves/` folder.

## Get it

Install from the host menu (F5 Download) once the cores are in the [registry](https://github.com/trx64-mc/registry), or take the `.cor` of a
[release](https://github.com/trx64-mc/msx/releases) and copy it to `cores/` on the USB stick or the SD card. `manifest.json` and `SHA256SUMS` beside it give its SHA-256.

## Build

[BUILD.md](BUILD.md).

## Contribute

[CONTRIBUTING.md](CONTRIBUTING.md).

## Based on

A fork of [trx64-mc/core-example](https://github.com/trx64-mc/core-example). Its guides are in [docs/upstream/](docs/upstream/); nothing is merged from it
any more. `cores/<core>/stage.toml` lists every file a bitstream is built from, `trx64.sources.toml` names the source of each; newer blocks, scripts and SDKs come
with `trx64mc-cli` ([docs/upstream/both-parts.md](docs/upstream/both-parts.md)).

## Licence

GPL-3.0 ([LICENSE](LICENSE)). Files copied from elsewhere keep their own notices ([LICENSING.md](LICENSING.md),
[PROVENANCE.md](PROVENANCE.md)).
