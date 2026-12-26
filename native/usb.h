// The Vocaster's control interface on macOS and Linux. Called from src/unix.blood.
#pragma once

#include <stddef.h>
#include <stdint.h>

enum { VENDOR = 0x1235, PRODUCT = 0x8216, INTERFACE = 3, NOTIFY_PIPE = 0x83, TIMEOUT_MS = 1000 };

// Other failures are a negative errno or IOReturn. These are outside both ranges.
enum { USB_BUSY = -10001, USB_DENIED = -10002, USB_MIXER_DRIVER = -10003 };

// Returns 1, or 0 if no Vocaster One is plugged in.
int32_t vocaster_usb_open(uint64_t *handle);
int32_t vocaster_usb_send(uint64_t handle, uint8_t request, const uint8_t *data, size_t size);
// Returns how many bytes arrived.
int32_t vocaster_usb_receive(uint64_t handle, uint8_t request, uint8_t *data, size_t size);
// Returns how many bytes arrived, or 0 if none did in time.
int32_t vocaster_usb_notification(uint64_t handle, uint8_t *data, size_t size);
void vocaster_usb_close(uint64_t handle);
