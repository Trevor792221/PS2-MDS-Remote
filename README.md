<img src="artwork/icon.png" width="96" alt="MiniDisc outline">

# PS2 MDS Remote

Control a Sony MDS-E12 MiniDisc deck from a PlayStation 2 with a USB serial adapter.
It shows disc and track titles, time played and time left, and plays, stops, pauses, searches, skips and ejects.

Homebrew, not a Sony product. Version 0.8.

| | |
|---|---|
| Tested on | A real SCPH-39001 with an MDS-E12 and a PL2303 adapter (version 0.8) |
| Should also work with | MDS-E11 and MDS-E52, which share Sony's protocol |

## The serial connection

**PS2 USB port > USB to RS-232 adapter > crossed (null modem) cable > RS-232C port on the deck**

### 1. USB to RS-232 adapter

- The chip must be **PL2303, FTDI FT232, CP2102 or CH340**. The listing usually says which.
- It needs a real **9-pin RS-232 plug**. Don't use a bare board with 3.3 V or 5 V "TTL" pins: RS-232 voltages can damage it.
- A USB-C adapter works with a USB-C to USB-A converter that carries data.

### 2. Null modem (crossed) cable

The deck and the adapter both send on pin 3 and receive on pin 2, so the cable has to swap them.
A straight cable or a gender changer fits but doesn't work.

| Adapter end (DB9 female) | Deck end (DB9 female) |
|---|---|
| 2 receive | 3 send |
| 3 send | 2 receive |
| 5 ground | 5 ground |

Leave the other pins empty. Sony's manual lists the deck's port as male (pins), but check yours before buying a cable.
If your cable has a shield, connect it to the metal shell at the adapter end only, not to pin 5.
Before plugging it in, check with a meter that 2-3, 3-2 and 5-5 beep and that 2, 3 and 5 don't beep to each other.

The program sets the port itself: 9600 baud, 8 data bits, no parity, 1 stop bit, no flow control.

## Install

You need a PS2 that can run homebrew, such as one with Free McBoot.

### With RiptOPL or Open PS2 Loader

1. Download [MDS-Remote-USB.zip](download/MDS-Remote-USB.zip) and extract it.
2. Drag the `APPS` and `ART` folders to the top level of a USB drive. If the drive already has them, let them merge.
3. In RiptOPL, open **Settings > Devices** and set **BDM Devices Start Mode** to Auto, **USB** on, and **Applications Page Start Mode** to Auto. Save.
4. Open the Apps page and start **MDS Remote**.

The drive should end up like this:

```
APPS/APP_MDSREMOTE/MDSREMOTE.ELF
APPS/APP_MDSREMOTE/title.cfg
ART/MDSREMOTE.ELF_COV.png
ART/MDSREMOTE.ELF_ICO.png
```

For an internal drive, merge both folders into the ones on that drive.

### With uLaunchELF or wLaunchELF

Run `APPS/APP_MDSREMOTE/MDSREMOTE.ELF` from the USB drive.

Once the program is on screen you can unplug the USB drive. The PS2 has two USB ports, so it can stay in too.

## Using it

See the [manual](MANUAL.md) for the controls, the time displays, troubleshooting and diagnostics.

![Time left on the disc](docs/disc-remain.png)

## Build

Run `make` with `PS2DEV` (including gsKit) and `PS2SDK` set.

| Path | What it is |
|---|---|
| `iop/usbserial.c` | USB serial driver for the PS2's I/O processor |
| `ee/mds.c` | the deck's protocol |
| `ee/title.c` | title characters |
| `ee/ui.c`, `ee/main.c` | screen and buttons |
| `tools/bakeart.py`, `artwork/` | background photo and the MiniDisc picture |
| `tools/bakeicon.py`, `ART/` | launcher icon, drawn from `artwork/icon.svg` |
| `tools/bakefont.py` | the font sheet |
| `test/` | tests that run on a PC; `stress.c` presses random buttons over a noisy cable with power cuts and unplugging |
| `test/pcsx2/` | an emulated adapter and deck for PCSX2 |

## License

[GNU GPL version 3 or later](LICENSE). You can use, change and share this program, including commercially. If you share a version of it, or a project that uses its code, you must share that source code under the same license.

There is one [extra permission](LICENSE-EXCEPTION.md), so it can be built with the PS2 libraries. The background photo and the icon come under the same license. The fonts and PS2 libraries keep their own licenses, which are in `licenses/`.

## Credits

- Built with [ps2sdk](https://github.com/ps2dev/ps2sdk) and [gsKit](https://github.com/ps2dev/gsKit). The program includes ps2sdk's `usbd.irx`.
- Fonts: Liberation Sans and Mono, and Noto Sans CJK JP for katakana, all SIL Open Font License 1.1.
- Serial chip setup values were checked against the Linux drivers.
- Sony, MiniDisc, Hi-MD and Walkman are Sony trademarks. Some appear in the background photo of a Sony MZ-RH910.
