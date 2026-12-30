# Vocaster One editor

Edit a Focusrite Vocaster One without Vocaster Hub: one native program with a window and a command line, for Windows and
macOS, written in [Blood](https://github.com/anomalyco/blood). Unofficial, and only for the Vocaster One.

![The editor window](screenshot.png)

```sh
blood build vocaster.main -o vocaster.exe  # Windows
blood build vocaster.main -o vocaster      # macOS
```

macOS needs version 15 or later on Apple silicon, and the Xcode Command Line Tools 16.3 or later.

On Linux, use [alsa-scarlett-gui](https://github.com/geoffreybennett/alsa-scarlett-gui), which works with the kernel's own Vocaster
mixer.

## Command line

```sh
vocaster status
vocaster set gain 45
vocaster mix aux -12
vocaster track 2 show-mix
vocaster preset warm
vocaster export my-voice.json
vocaster import my-voice.json
```

`vocaster --help` lists the rest, and `status` shows the names that `get` and `set` take. Settings files are saved and applied
here only; the window has no file menu. `import` refuses to turn on 48V unless you add `--allow-48v`. `reset --yes` applies
[the defaults](src/defaults.blood), read from a Vocaster One that appeared to be on factory settings.

**Tracks to the PC** shows the four stereo tracks the Vocaster sends over USB, with their levels, and sets what each carries.

**Only the mic to PC apps** (`set mic-only on`) puts just the mic on the PC's usual input: every track with Windows' or Apple's
driver, the first with Focusrite's. Turn it on if OBS picks up desktop audio in the mic track or the mic sounds off-center.

On Windows the editor works with either Windows' own driver or Focusrite's, whichever is installed. If playback crackles and cuts
out after a few seconds of silence, Focusrite's fixes it. It needs **Only the mic to PC apps** too, or the mic is only in the left ear.

These need Focusrite's driver, and are disabled without it. They belong to the PC, so settings files and resets leave them alone:

- **Buffer** (`set buffer 128`): 16 to 1024 samples. Smaller means less delay in ASIO programs, but more risk of dropouts. In
  ordinary Windows programs it made no clear difference when measured.
- **Safe mode** (`set safe-mode off`): on adds delay to avoid dropouts.
- **Shown** (`track 2 show`): makes a track its own Windows recording device. Focusrite names these devices for another firmware,
  so a name may not match what the track carries. The editor's names do.

**Measure latency** (`vocaster latency`), on Windows with either driver, plays five quiet clicks through the Vocaster's loopback and
times their return. That is the round trip an ordinary program gets, including Windows' mixer and buffering the driver doesn't
report, so it can be far more than the driver's own figure. It can differ by 100 ms or more each time, so measure a few times.
ASIO programs skip the mixer. For three seconds PC apps get the clicks instead of your mic, so don't run it during a call. If it's
cut off partway, replug the Vocaster to get the mic back.

## Development

```sh
blood test
```

- `blood run vocaster.demo.main` opens the editor on a simulated Vocaster.
- `blood run vocaster.hardware_check.main` checks a connected one. It briefly changes the sound, then restores it.

The Blood code uses no `std.Unsafe`. All calls into Windows are declared in [windows.blood](src/windows.blood), with the latency
measurement in [latency_win.c](native/latency_win.c), and [focusrite.blood](src/focusrite.blood) talks to Focusrite's driver. macOS
goes through [macos.blood](src/macos.blood) to [usb_mac.m](native/usb_mac.m). [PROTOCOL.md](PROTOCOL.md) describes what they carry.
