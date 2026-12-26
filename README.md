# Vocaster One editor

Edit a Focusrite Vocaster One without Vocaster Hub: one native Windows program with a window and a command line, written in
[Blood](https://github.com/anomalyco/blood). Unofficial, and only for the Vocaster One.

![The editor window: microphone, mixer, Enhance, EQ and device settings](screenshot.png)

```sh
blood build vocaster.main -o vocaster.exe
```

Run `vocaster.exe` without arguments to open the window. Close Vocaster Hub first: only one program can hold the control
interface. Changes apply immediately and are saved on the device two seconds later, so the editor only has to run while you edit.

## Command line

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

The code uses no `std.Unsafe`. All calls into Windows' USB API are in [windows.blood](src/windows.blood);
[PROTOCOL.md](PROTOCOL.md) describes what they carry.
