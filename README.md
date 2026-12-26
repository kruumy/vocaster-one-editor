# Vocaster One editor

Edit a Focusrite Vocaster One without Vocaster Hub: one native program with a window and a command line, for Windows, macOS
and Linux, written in [Blood](https://github.com/anomalyco/blood). Unofficial, and only for the Vocaster One.

The macOS and Linux versions are new and haven't been tried on a real Vocaster yet.

![The editor window: microphone, mixer, Enhance, EQ and device settings](screenshot.png)

```sh
blood build vocaster.main -o vocaster.exe  # Windows
blood build vocaster.main -o vocaster      # macOS and Linux
```

macOS needs version 15 or later on Apple silicon, and the Xcode Command Line Tools 16.3 or later. For Linux, see [below](#linux).

Run the program without arguments to open the window. Close Vocaster Hub first: only one program can hold the control
interface. Changes apply immediately and are saved on the device two seconds later, so the editor only has to run while you edit.

## Linux

The window needs a Vulkan driver and, to build it, Clang 19 or later, LLD and these libraries. On Ubuntu or Debian:

```sh
sudo apt install clang lld libwayland-dev libxcb1-dev libxcb-randr0-dev libxkbcommon-dev libfreetype-dev libharfbuzz-dev libfontconfig-dev
```

It also needs [wgpu-native](https://github.com/gfx-rs/wgpu-native/releases) v29. Put its `include` and `lib` folders in `/usr/local`:
Blood doesn't accept them anywhere else. Without the libraries, only the command line works.

Recent kernels have their own mixer for the Vocaster, which can't share it with the editor. These files turn that mixer off, so
`alsamixer` and `alsa-scarlett-gui` lose its controls, and let you use the Vocaster without `sudo`. Sound keeps working.

```sh
sudo cp linux/70-vocaster.rules /etc/udev/rules.d/
sudo cp linux/vocaster.conf /etc/modprobe.d/
```

Then restart the computer. To undo it, delete both files and restart.

## Command line

On macOS and Linux, write `./vocaster` instead of `.\vocaster.exe`.

```sh
.\vocaster.exe status
.\vocaster.exe set gain 45
.\vocaster.exe mix aux -12
.\vocaster.exe preset warm
.\vocaster.exe export my-voice.json
.\vocaster.exe import my-voice.json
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

The Blood code uses no `std.Unsafe`. All calls into Windows' USB API are in [windows.blood](src/windows.blood). macOS and Linux go
through [unix.blood](src/unix.blood) to a small C file each in [native](native/). [PROTOCOL.md](PROTOCOL.md) describes what they carry.
