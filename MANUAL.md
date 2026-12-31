# MDS Remote manual

MDS Remote turns a PlayStation 2 into a remote control for a Sony MDS-E12 MiniDisc deck. This manual covers version 0.8.

![MDS Remote playing a track](docs/playing.png)

## 1. What you need

| Item | Details |
|---|---|
| PlayStation 2 | Any model with USB ports that can run homebrew, for example with Free McBoot |
| MiniDisc deck | Sony MDS-E12. The MDS-E11 and MDS-E52 share its protocol but haven't been tried |
| USB to RS-232 adapter | PL2303, FTDI, CP210x or CH340 chip, with a real 9-pin plug |
| Null modem cable | 9-pin, crossed. A straight cable fits but doesn't work |

⚠️ Don't use a bare board with 3.3 V or 5 V "TTL" pins. RS-232 voltages can damage it.

## 2. Connect the deck

PS2 USB port → adapter → null modem cable → RS-232C port on the deck

| Adapter end | Deck end |
|---|---|
| Pin 2, receive | Pin 3, send |
| Pin 3, send | Pin 2, receive |
| Pin 5, ground | Pin 5, ground |

If you make the cable yourself, leave the other pins empty. Connect a cable shield to the metal shell at the adapter end only, not to pin 5.

There is nothing to set on the PS2. The program uses 9600 baud, 8 data bits, no parity, 1 stop bit.

## 3. Install

1. Download [MDS-Remote-USB.zip](download/MDS-Remote-USB.zip) and extract it.
2. Copy the `APPS` and `ART` folders to the top level of a USB drive. If the drive already has them, let them merge.
3. In RiptOPL, open **Settings > Devices**. Set **BDM Devices Start Mode** to Auto, **USB** to on and **Applications Page Start Mode** to Auto, then save.
4. Open the Apps page and start **MDS Remote**.

`APPS` holds the program and `ART` holds its icon. For an internal drive, merge the same two folders into the ones on that drive.

You can also run `APPS/APP_MDSREMOTE/MDSREMOTE.ELF` directly from uLaunchELF or wLaunchELF.

## 4. Controls

| Button | Action |
|---|---|
| Up / Down | Move the bar through the tracks |
| X | Play the track under the bar, or resume it if it's paused |
| Circle | Stop |
| Square | Pause, or resume |
| Left / Right | Previous / next track |
| Hold L1 / R1 | Search backward / forward |
| L2 + R2 | Eject |
| Triangle | Change the time display |
| Select | Open or close the Service page |
| Start | Release the deck and exit |

The bar follows the playing track. If you move it, it goes back six seconds after your last press.

## 5. Time display

Triangle steps through three displays:

| Display | Shows |
|---|---|
| TOTAL 79:49 | Time played in this track, with the disc's total beside it |
| TRACK REMAIN | Time left in this track, with a minus sign |
| DISC REMAIN | Time left in this track and all the tracks after it, with a minus sign |

The deck only reports time played, so the program reads every track's length and works out the rest. Dashes mean it hasn't read them yet. DISC REMAIN needs every length, so it can take a little longer on a disc with many tracks.

DISC REMAIN assumes the tracks play in order. It doesn't allow for repeat.

## 6. Good to know

- **Connecting stops the music.** The deck stops and locks its front panel when remote control turns on. Press X to start the same track again.
- **Always exit with Start.** That unlocks the front panel. If the PS2 was switched off first, start the program again and exit with Start.
- **Titles are read while the deck is stopped.** If you press play early, the rest show "Name not read yet" until the next stop.
- **Loose cable or power cut:** the program reconnects by itself, usually in a few seconds.
- **Characters:** the program shows the full keyboard set, Japanese katakana and accented Western letters. Anything else shows as a box.
- **Blank discs** show the recording time left.
- It can't record, erase or edit titles.

## 7. Troubleshooting

### Messages on screen

| Message | What it means | What to do |
|---|---|---|
| No serial adapter | The PS2 sees no adapter it knows | Try the other USB port. Check that the adapter has one of the four supported chips |
| The adapter did not respond | The adapter was found but setup failed | Unplug it for a few seconds and plug it back in. Note the error code (section 8) |
| Waiting for the deck | The adapter works, but the deck isn't answering | Switch the deck on, then do the loopback test (section 8) |
| Loopback test passed | The adapter hears itself | Normal with a jumper fitted. If there's no jumper, the cable joins pins 2 and 3 |
| No disc | The deck is empty or ejecting | Insert a disc |
| TOC READING | The deck is still reading the disc | Wait. If it stays, eject the disc and insert it again |
| Deck can't do that right now | The deck refused a button press | Wait until it has stopped or finished reading, then try again |
| USB write failed | The adapter didn't accept a button press | Reseat the adapter and press the button again |
| The program could not start | A PS2 driver didn't load | Switch the console off and on. If it repeats, note the name shown |

### Other problems

| Problem | Likely cause | What to do |
|---|---|---|
| MDS Remote isn't in RiptOPL | Folder in the wrong place, or Apps is off | Check for `APPS/APP_MDSREMOTE/title.cfg` at the top of the drive and repeat section 3 |
| It's listed but has no icon | `ART` folder is missing, or artwork is off | Copy `ART` to the same drive and turn on cover art in RiptOPL |
| Front panel buttons do nothing | The deck is still under remote control | Exit with Start |
| Some titles say "Name not read yet" | The deck is playing | Press Circle and wait for the `NAMES` counter to finish |
| A track says "No name" | That track has no title on the disc | Nothing is wrong |
| A title shows boxes | It uses characters the program doesn't have | Put the bar on it, press Select and photograph the `NAME` line |
| Time left stays on dashes | Track lengths aren't in yet, or the deck refused | Press Circle and wait up to half a minute |
| It keeps disconnecting | Loose plug, or a weak USB-C converter | Reseat every plug, then try another converter or port |
| Wrong letters in titles | Electrical noise on the line | Use a shorter or shielded cable, away from power leads |

## 8. Diagnostics

Do these in order. Each one rules out part of the chain.

### Loopback test: is the PS2 side good?

1. Unplug the null modem cable from the adapter.
2. Join pins 2 and 3 on the adapter with a jumper wire or paperclip. Don't touch the other pins.
3. Start MDS Remote.

- **"Loopback test passed":** the PS2, driver and adapter work. The fault is in the cable or the deck.
- **"Waiting for the deck":** the adapter isn't sending or receiving. Check the jumper, then try another adapter.
- **"No serial adapter":** the PS2 doesn't recognise the adapter.

Remove the jumper afterwards.

### Cable test: is it really crossed?

Unplug both ends and use a multimeter set to beep.

| Between | Should beep |
|---|---|
| Pin 2 and pin 3 at the other end | Yes |
| Pin 3 and pin 2 at the other end | Yes |
| Pin 5 and pin 5 | Yes |
| Any two of pins 2, 3 and 5 at the same end | No |

If 2 beeps to 2 and 3 beeps to 3, the cable is straight. Add a null modem adapter or use a crossed cable.

### Service page: what are they saying?

Press Select. Amber `TX` lines go to the deck and white `RX` lines come back.

| You see | Meaning |
|---|---|
| `TX` and `RX` in turn | The link is good |
| Only `TX` | The deck isn't answering: power, cable or wrong port |
| `RX` starting with `7E` | The adapter hears itself: a jumper, or a short between pins 2 and 3 |
| Many `RX … 40 03 FF` | The deck is refusing requests, for example while it's busy |

The most common messages, after the fixed start `7E .. 05 47` or `6F .. 05 47`:

| Bytes | Meaning |
|---|---|
| `10 03` / `10 04` | Remote control on / off |
| `20 20` | Status, asked once a second |
| `20 44`, `20 60` | Track count and total time: request, reply |
| `20 45`, `20 62` | One track's length: request, reply |
| `20 48`, `20 49` | Disc title and its later pieces |
| `20 4A`, `20 4B` | Track title and its later pieces |
| `20 51` | Time played |
| `20 85`, `20 86` | This disc or track has no title |
| `40 03` | Can't do that now |
| `40 01` | Command not known |

The `NAME` line at the bottom shows the exact bytes of the title under the bar.

### Numbers at the top of the Service page

**Adapter** shows the chip and its USB ID, such as `PL2303 067B:23C3`.

**Bytes lost** should stay at 0. If it climbs, the PS2 isn't keeping up; please report it.

**USB error** should be 000. It clears when the adapter reconnects.

| Code | Meaning | Usual fix |
|---|---|---|
| 000 | No error | |
| 001, 002, 003 | Damaged data on the USB cable | Reseat it, or try another cable or converter |
| 004 | The adapter refused a setup step | Replug it. If it repeats, the chip may be a clone or a new version |
| 005 | The adapter stopped answering | Replug it, or try the other port |
| 1000 | No reply in time, or unplugged during setup | Replug it |

### Reporting a problem

Send a photo of the main screen and one of the Service page, plus the PS2 model, the adapter's chip and what you pressed.
