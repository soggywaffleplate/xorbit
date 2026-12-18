# XORBIT

A bytebeat synth firmware for the M-VAVE FM1.

![XORBIT](app/docs/img/banner.png)

**Bytebeat** is music made from a formula instead of instruments or samples. A counter, `t`, goes up by one for
every sample (classically 8,000 a second), and a short line of maths turns it into the sound wave: each result,
0 to 255, is where the speaker is at that moment. Operators like `&`, `|` and `>>` turn the counting into rhythm and
melody: `t&t>>8` plays a Sierpinski triangle, and `t*(42&t>>10)` is one of the first bytebeat tunes. It started with
Viznut and the demoscene in 2011; today most songs are written in [dollchan's bytebeat composer](https://dollchan.net/bytebeat/).

XORBIT puts this on the FM1's keys:

- **Two codes, A and B**, played on the keys and blended with a knob. K1-K4 change the code's best numbers, so
  every turn gives a new sound.
- **The dice** make new codes or change the one you have. You can lock the parts you like and undo the rest.
- **An envelope, arpeggiator, drift (LFO), a loop / filter page** and a **sequencer with live recording**.
- **Song mode** plays whole songs written for [dollchan's bytebeat composer](https://dollchan.net/bytebeat/):
  Bytebeat, Signed Bytebeat, Floatbeat and Funcbeat. 31 songs are built in, and you can send your own from a web
  page over USB.
- **JAM mode** (hold **GLO**): one screen that plays by itself, for live playing: 20 tricks on the black keys
  (reverse, stutter, filter, crush, tape stop...), new codes on the beat, a loop you record over, and a song as a
  backing track: XORBIT finds its beat so your loop stays on it, the tricks work on it, and you can chop it up on
  the keys.
- **JAM's tricks in FULL too**: hold **FX** and the black keys are the tricks for a moment, or **HOME** + **FX**
  pins them, on a code or a song.
- **Every sound draws its own picture** on the screen.

| A code | A song | Presets |
| --- | --- | --- |
| ![a code's picture](app/docs/img/code.png) | ![a song playing](app/docs/img/song.png) | ![Presets](app/docs/img/presets.png) |
| **Hold EDIT: type a code** | **Color visualizer** | **Live REC** |
| ![the code keyboard](app/docs/img/keyboard.png) | ![color visualizer](app/docs/img/colour.png) | ![live recording](app/docs/img/liverec.png) |
| **Sequencer** | **FUNCTION: every number, the dice** | **Settings** |
| ![Sequencer](app/docs/img/seq.png) | ![the FUNCTION page](app/docs/img/function.png) | ![the settings, VISUALS](app/docs/img/settings.png) |

## Install

Download `xorbit-VERSION.fwsc` from [Releases](../../releases) and install it with M-Flasher, or install it from
XORBIT's page on [The Firmware Hub](https://thefirmwarehub.com/firmware/xorbit/).

## How to use it

- **PRESET**: browse the sounds and songs; you hear each one. **K4** keeps it, **HOME** closes the menu.
- **K1-K4**: change the sound. Every click gives a new one.
- **HOME**: a tap takes you home from anywhere; hold it to switch between sound A and B.
- **EDIT**: a tap for the dice, undo and more knobs; hold it to type your own code.
- **PLAY** starts and stops, **REC** records what you play, **SEQ** opens the step sequencer (hold it for the SEQ
  MENU).
- **FX / ENV / ARP / LFO**: time and sync, the envelope, the arpeggiator, drift.
- **SAVE** + a white key saves; hold **EDIT** + a white key loads.
- Hold **GLO** for **JAM mode**, made for playing live: tricks on the black keys, loops, a song as a backing track.
  Tap **GLO** for the settings.
- Hold **FX** and the black keys are JAM's tricks for a moment; **HOME** + **FX** pins them.
- **Lessons**: **OCT-** + **OCT+** together opens them any time. New here? Start with PLAY.

The [READ ME](app/docs/READ%20ME.txt) has the basics on one page.

## Paste songs into the FM1

<img src="app/docs/img/paste.png" alt="the paste page" width="420" align="right">

Send any song from [dollchan's bytebeat composer](https://dollchan.net/bytebeat/) to the FM1 with
[XORBIT paste.html](app/docs/XORBIT%20paste.html):

1. Connect the FM1 by USB with XORBIT running, and open the page in Chrome or Edge on a computer.
2. Paste the song's code, or its dollchan link (a link fills in the mode and the sample rate for you).
3. Pick one of the four PASTE slots, and **A** or **B** (the square at the top: where it goes), and press
   **SEND TO THE FM1**. The FM1 says PASTED and plays it.

The same page backs up your saved sounds: **BACK UP TO A FILE** keeps every MINE sound in a file on your computer,
and **PUT BACK FROM A FILE** returns them to the same slots, for example after a factory reset.

Under **OPENS IN** you can give the song its own view, zoom and speed (as dollchan's library songs have): it opens in
them on the FM1 each time. You can change them later on the song's EDIT page.

The song is saved in its slot, under SONGS > MINE in the presets menu. Before it sends, the page checks the song with
the FM1's own song engine and tells you if something won't play.

Switch the page to **CODE** to send a one-line formula instead: it goes on sound A or B like a preset and plays on
the keys.

Most dollchan songs play. Very heavy ones play at a lower quality, and a few features (very big lists, very deep
recursion) don't fit the FM1. If you write bytebeat, read [BYTEBEAT-NOTES.md](BYTEBEAT-NOTES.md): how both engines
work, how they differ from a computer, and every limit.

<br clear="right">

## Documentation

- [READ ME](app/docs/READ%20ME.txt): the basics on one page (install, the buttons, songs)
- [manual.txt](app/docs/manual.txt): **the complete manual**: every knob, button, page, setting and combination
- [BYTEBEAT-NOTES.md](BYTEBEAT-NOTES.md): for bytebeat writers: both engines, how they differ from a computer, every limit
- [XORBIT paste.html](app/docs/XORBIT%20paste.html): send a song or a code to the FM1 over USB (Chrome or Edge)
- [CREDITS.md](CREDITS.md): the built-in songs and their makers
- [LICENSE](LICENSE): GPL-3.0-or-later

## Build from source

XORBIT is an app for [fm1-base](https://github.com/charlesvestal/fm1-base). Set up fm1-base and its toolchain as
its README says. Apply the patch in `app/tools/fm1-base-patches/` to its felucca-bsp, then build from fm1-base:

```sh
python3 tools/build.py /path/to/xorbit/app            # the firmware: app/build/xorbit.fwsc
python3 tools/build.py /path/to/xorbit/app --host     # the simulator, for the tests in app/tests
```

The UI uses the Terminus font: set `X0X_FONTSET=terminus` before building.

## Credits and licence

XORBIT is made by soggywaffleplate, Copyright (C) 2026, under GPL-3.0-or-later ([LICENSE](LICENSE)). The built-in songs
belong to their makers, who are listed in [CREDITS.md](CREDITS.md). fm1-base and felucca-bsp are MPL-2.0.
