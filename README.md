# MSX

MSX, MSX2 and MSX2+ computers (Sony HitBit and 252 machines in all) for TRX64U MultiCore on the C64 Ultimate and the Ultimate 64 Elite II (XC7A50T).
Ported from [MSX_MiSTer](https://github.com/MiSTer-devel/MSX_MiSTer).

| Core | Folder | Machines | Version |
|---|---|---|---|
| MSX | `cores/msx/` | MSX1 | 0.2.0 |
| MSX2 | `cores/msx2/` (generated from `cores/msx/`) | MSX2, MSX2+ | 0.2.0 |

Each core is a large core: its own bitstream, its own `.cor`, its own app. State in the registry: experimental, listed as a test version.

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

A fork of [trx64-mc/core-example](https://github.com/trx64-mc/core-example). Its guides are in [docs/upstream/](docs/upstream/); this repository takes its
updates by merging its release tags ([docs/upstream/updates.md](docs/upstream/updates.md)).

## Licence

GPL-3.0 ([LICENSE](LICENSE)). Files copied from elsewhere keep their own notices ([LICENSING.md](LICENSING.md),
[PROVENANCE.md](PROVENANCE.md)).
