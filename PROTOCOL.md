# Vocaster One control protocol

Sources: the Linux `mixer_scarlett2.c` driver, Vocaster Hub's binary, Focusrite's `FocusritePal64.dll`, and a Vocaster One on firmware 1749.

## Transport

USB `1235:8216`, interface 3 (vendor class; bound to WinUSB on Windows, to nothing on macOS). Integers are little-endian.

1. Control OUT `21 02`, index 3: header `u32 command, u16 size, u16 sequence, u32 error, u32 pad`, then the payload.
2. Interrupt IN `0x83` delivers a `u32` of flags. Bit 0 acknowledges the command; other bits report hardware changes.
   Only one unread message is kept, so the next command's acknowledgement overwrites a report nobody was waiting for.
   The editor ignores the reports and polls the settings instead.
3. Control IN `A1 03`: the same header, then the response.

### Through Focusrite's Windows driver

Driver 4.119 takes over the whole device, so interface 3 is gone. It does the framing itself and offers the same commands on
the `\PAL` object of its root device (service `FocusriteUsbSwRoot`), through `DeviceIoControl`:

1. `0x222000` starts a session: 16 bytes back.
2. `0x222008` runs a command: `u64 device, u16 command >> 12, u16 command & 0xFFF, u32 0`, then the payload. The reply is
   `u32 error, u32 size`, then the response.
3. `0x22200C` waits for a notification. The editor doesn't use it.

Commands `0x400xxx`, with device 0, are for the driver itself: `0x400001` attaches, `0x400002` detaches, and `0x400004` returns
88 bytes with the device IDs (`u64`) at 40 and their count (`u32`) at 80. Attach first, or everything fails with Windows error 1.

The driver's own settings, all `u32`. The first two take device 0, the others the device ID:

| Command | Payload | Response |
| --- | --- | --- |
| `0x400004` | | among the above: sample rate at 12, buffer size at 20, its limits (16 and 1024) at 24 and 28 |
| `0x400009` set buffer size | samples; any number within the limits | |
| `0x40100d` latency | rate, buffer size, 0, 0, 0 | rate, buffer size, two latencies in samples, safe mode |
| `0x40101c` Windows' channel pairs | 0 to read; or bit 31, with playback pairs from bit 0 and capture pairs from 16 | the pairs |
| `0x40101e` set safe mode | 0 or 1 | error `0xc0000001` even when it works |

It only accepts 48 kHz for the Vocaster One. The setters come from Focusrite's Notifier. Those for the buffer and safe mode work on a device; showing pairs hasn't been tried yet.

### Commands

| Command | Payload | Response |
| --- | --- | --- |
| `0x0`, then `0x2` | | initialise; the second returns 84 bytes with the firmware version at 8 |
| `0x1001` meters | `u16 0, u16 count, u32 1` | `u32` levels, 4095 is full scale |
| `0x2000` mixer size | | `u8 mixes, u8 inputs, …` |
| `0x2001` / `0x2002` get / set mix | `u16 mix, u16 count` / `u16 mix, u16 gains[]` | gains, 8192 is 0 dB |
| `0x3001` / `0x3002` get / set routing | `u16 0, u16 count` / `u16 0, u16 0, u32 routes[]` | `u32 routes[]`, each `source << 12 \| destination` |
| `0x800000` / `0x800001` read / write settings | `u32 offset, u32 size[, data]` | data |
| `0x800002` apply | `u32 message` | |
| `0x80000c`, `0x80000d` device map | `u32 block` | base64 ending in a NUL byte, zlib-compressed JSON |

The device map names every setting with its offset, type and apply message (`notify-device`), so the editor hard-codes none
of them. Message 27 saves settings to flash.

Gain, mute, 48V, Auto Gain and Enhance are not written in place: put the channel in `parameterChannel` and the value in
`parameterValue`, then send the setting's apply message.

## Mixer

Firmware 1749 has 6 mixes of 8 inputs. The Linux driver assumes 9 inputs, for firmware 1769 and later; **always ask for the
size**, because writing too many gains would spill into the next mix.

| | Mic | Aux | Loopback 1 L, R | Loopback 2 L, R | Show mix L, R |
| --- | --- | --- | --- | --- | --- |
| Input | 0 | 1 | 2, 3 | 4, 5 | 6, 7 |

Mixes 0–1 are the show mix, 2–3 the show mix without aux, 4–5 the show mix's master level, feeding the outputs.
`mixerLevels` (dB) and `mixerMutes` only remember fader positions; the gains do the work.

## USB capture

Firmware 1749 has 21 routes; asking for more returns stale data without an error. Port numbers start at `0x080` for analogue,
`0x300` for the mixer and `0x600` for USB. Source `0x306` is the mic after Enhance.

| Capture channel | 1 | 2 | 3, 4 | 5, 6 | 7, 8 |
| --- | --- | --- | --- | --- | --- |
| Destination | `0x600` | `0x601` | `0x602`, `0x603` | `0x604`, `0x605` | `0x606`, `0x607` |
| Source | mic `0x306` | aux `0x081` | loopback 1 `0x600`, `0x601` | loopback 2 `0x602`, `0x603` | show mix `0x304`, `0x305` |

Windows' own USB audio driver exposes these as one 8-channel microphone without a speaker layout. OBS mixes that down like 7.1,
so the mic leans left and desktop audio leaks in. "Mic only" routes the mic to all eight, which mixes down centered at full level.

Focusrite's driver gives Windows' apps only channels 1 and 2, as "Video Call L + R". Desktop audio can't leak in, but the mic is
on the left and aux on the right, so there "Mic only" routes the mic to just those two. The channel pairs above show the others.

Meter *n* reads the *n*th route's destination, in the routing table's order. Destinations fed by `0x306` read zero; use meter 0,
the mic before Enhance.

## Enhance

- `compressorParams`: enable, then threshold, ratio, knee, attack, release and make-up as Q24.
- `preCompFilterCoeffs`: two biquads, a 4th-order Butterworth high-pass. Hub's Low is 60 Hz, High is 80 Hz.
- `PEQCoeffs`: three biquads and an unused, zeroed fourth.
- Biquads are Q28 `b0, b1, b2, -a1, -a2` at 48 kHz, using the Audio EQ Cookbook formulas.

`inputDSP` (Enhance) is a master switch, both as a setting and as the button on the unit: a change to it also sets
`peqEnable`, `preCompFilterEnable` and the compressor's enable to the same value, a few milliseconds later. Each can then be
changed alone. One that's turned on while Enhance is off is audible by itself, and sending Enhance off again doesn't stop it.

Hub's compression knob is threshold −0.3 dB and make-up +0.05 dB per percent, at 4:1, 3 dB knee, 10 ms attack and 30 ms release.
Its Auto Gain targets are Default −18, Stream −12 and Camera −9 dBFS.

## Auto Gain

It runs for 10 seconds with the gain at a placeholder of 9 dB. The chosen gain arrives 1.5 seconds **after** `autogainInProgress`
returns to 0, so saving earlier stores the placeholder. Cancelling restores the old gain at once.
