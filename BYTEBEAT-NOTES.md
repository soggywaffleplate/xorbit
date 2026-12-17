# XORBIT for bytebeat people

What XORBIT's two engines do, how they differ from a computer, and what doesn't fit on the FM1. If you write
bytebeat on [dollchan's composer](https://dollchan.net/bytebeat/), read this before you paste your songs in.

XORBIT has two kinds of sound:

- **Codes**: short integer bytebeat played on the keys like a synth (the CODES side of the presets menu).
- **Songs**: whole dollchan songs in Bytebeat, Signed Bytebeat, Floatbeat or Funcbeat (the SONGS side).

They use different engines with different rules.

## Codes (the keys)

A code is one line of integer maths with `t`, read the way C, JavaScript and dollchan read it:

- **The usual order of signs.** From tightest to loosest: a minus in front (`-t`, `t*-3`), then `* / %`, then
  `+ -`, then `<< >>`, then `<`, then `&`, then `^`, then `|`. A one-liner from anywhere online reads the same way.
- 32-bit integers that wrap. `x/0` and `x%0` give 0. Shift amounts are taken `& 31`. `a<b` gives 0 or 1.
- The code is run once for `t` = 0 to 65535 into a 64 KB table, stored as `(v - 128) & 255`. The low byte of `t` is
  one note cycle (256 steps, pitched by the key you play) and the high byte is the rhythm. A code is a wave plus a
  rhythm, not a song. To hear a long one-liner the way it plays on dollchan, send it as a Bytebeat song from the
  paste page.
- Codes saved by early test builds (which used an older order of signs) got the brackets that keep their sound, once, at the
  first start of 1.0.
- Characters you can type: `t`, the digits, `+ - * / % & | ^ << >> <` and brackets. There's no `>`, `==` or `~`.
- K1-K4 change the code's numbers. The dice make new codes.

## Songs (dollchan's JavaScript)

The song engine is a small JavaScript reader written for the FM1. It's not a full JavaScript engine. Before it
sends, the paste page (`XORBIT paste.html`) runs your song through this same engine and tells you if and why it
won't play.

### What works

- All four modes: Bytebeat, Signed Bytebeat, Floatbeat and Funcbeat (with setup lines before `return`).
- Any sample rate, the song's own included.
- Variables, functions (declarations, arrows and closures), `let`, `var`, `const`, `if` / `else`, `for`, `while`, the
  `? :` operator, `?.`, `++` / `--` on list items, and strings with `+`, `charCodeAt` and `parseInt`.
- Lists: `Array(n)`, `length`, `push`, `shift`, `sort`, `fill`, `map`, `forEach`, `reduce`, `concat`, nested lists, and
  stereo `[L, R]` results (even when held in a variable).
- `Math`: `sin cos tan asin acos atan atan2 tanh pow exp log log2 sqrt cbrt hypot abs sign floor ceil round trunc
  fround min max random`, `PI`, `E`.
- Running state: counters, envelopes and echo buffers that live from sample to sample.

### How it differs from a computer

- **Numbers are 32-bit floats** (about 7 digits, where a computer has about 16). Very large values lose precision:
  `sin` of a number in the billions, or `t*t*14`, sounds a little different. After a few minutes `t` itself is too
  big for clean maths. The built-in songs that repeat go back a repeat before then. Your songs do the same with
  their LOOP setting (AUTO guesses it from the code, or set the seconds); OFF keeps counting.
- **Mono.** The FM1 has one speaker. A stereo song plays `(L+R)/2`. A very heavy stereo song plays only its left
  channel, which is half the work.
- **Big lists are stored smaller.** A list longer than 256 numbers is kept as 16-bit floats (about 3 digits). That's
  fine for audio and echo buffers, but not for lists that hold exact phases or counters.
- **Speed.** The FM1 is far slower than a computer. When a song can't make every sample in time, QUALITY drops to
  every 2nd, 3rd ... 16th sample and holds it between (like dollchan's sample-rate divisor), and the tempo stays
  right. Past 1/16 it plays slower and says SLOWED. With CPU CORE 2X (the default), both of the FM1's cores share
  the work. Songs with running state make every sample on one core, because they can't skip.
- **To make a heavy song lighter**, write a lower sample rate into it: `sr`, or counters that step more each sample.
  The FM1 editions of UWA!! (7000 Hz) and SINEWAVE MELODY (6000 Hz) are made that way.
- **Songs that count for themselves** (whose tune steps on every sample made, not on `t`) don't follow the white-key
  jumps, seeking, SPEED or the stutter. Those move `t`, and these songs ignore it.

### What doesn't fit

| Limit | About |
| --- | --- |
| Code length | 3829 characters, and about 1,000 names, numbers and signs (spaces and comments don't count). More says TOO LONG |
| List memory | about 30 KB for all lists together (less for a long code): about 14,000 numbers in big lists |
| One loop in one sample | about 8,000 rounds (a table built at `t == 0` too). More says A LOOP TOO LONG |
| Calls inside calls | about 50 deep. Deep recursion says CALLS TOO DEEP FOR THE FM1 |
| Names | 96 song variables, 48 functions, 16 names inside one function. Only the first 11 letters of a name count, so two long names that start the same are the same name |
| Characters | plain ASCII only. A tune written as a string of other characters won't read |

Not there (yet):

- `null` used as 0.
- Methods called through a name held in a variable (`a[P](x)`).
- Most of the rest of JavaScript: classes, regular expressions, objects as dictionaries, `Date`, typed arrays.

When a song fails, the FM1 shows why: SONG ERROR with what it couldn't read (`CAN'T READ: ...`,
`UNKNOWN: .POP()`), or TOO BIG FOR THE FM1 when it failed while playing.

## Saving and sharing

- Four PASTE slots hold your songs, with their mode, rate, LOOP and QUALITY. They're kept when you install a newer
  XORBIT.
- XORBIT can't read other firmwares' projects or samples, and other firmwares can't read XORBIT's.
- MIDI in and out work on the keys, and the sequencer can send MIDI clock. It can't follow an incoming MIDI clock yet.
