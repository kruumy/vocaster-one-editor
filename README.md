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
vocaster preset warm
vocaster export my-voice.json
vocaster import my-voice.json
```

`vocaster --help` lists the rest, and `status` shows the names that `get` and `set` take. Settings files are saved and applied
here only; the window has no file menu. `import` refuses to turn on 48V unless you add `--allow-48v`. `reset --yes` applies
[the defaults](src/defaults.blood), read from a Vocaster One that appeared to be on factory settings.

**Only the mic to PC apps** (`set mic-only on`) sends just the mic over USB. Turn it on if OBS picks up desktop audio in the mic
track or the mic sounds off-center. While it's on, PC apps can't record aux, loopback or the show mix.

## Development

```sh
blood test
```

- `blood run vocaster.demo.main` opens the editor on a simulated Vocaster.
- `blood run vocaster.hardware_check.main` checks a connected one. It briefly changes the sound, then restores it.

The Blood code uses no `std.Unsafe`. All calls into Windows' USB API are in [windows.blood](src/windows.blood). macOS goes
through [macos.blood](src/macos.blood) to [usb_mac.m](native/usb_mac.m). [PROTOCOL.md](PROTOCOL.md) describes what they carry.
