// usbfs, so that the editor needs no USB library.
#define _GNU_SOURCE
#include "usb.h"

#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <linux/usbdevice_fs.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static bool exists(const char *pattern) {
    glob_t found;
    bool any = glob(pattern, GLOB_NOSORT, NULL, &found) == 0;
    globfree(&found);
    return any;
}

// Reads a number from a device's folder in sysfs, or returns -1.
static int attribute(const char *folder, const char *name, const char *format) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s", folder, name);
    FILE *file = fopen(path, "re");
    if (!file) return -1;
    unsigned value;
    int read = fscanf(file, format, &value);
    fclose(file);
    return read == 1 ? (int)value : -1;
}

static bool find(char *folder, size_t size) {
    glob_t devices;
    bool found = false;
    if (glob("/sys/bus/usb/devices/*", GLOB_NOSORT, NULL, &devices) == 0) {
        for (size_t i = 0; i < devices.gl_pathc && !found; i++) {
            const char *path = devices.gl_pathv[i];
            if (attribute(path, "idVendor", "%x") != VENDOR || attribute(path, "idProduct", "%x") != PRODUCT) continue;
            found = (size_t)snprintf(folder, size, "%s", path) < size;
        }
    }
    globfree(&devices);
    return found;
}

// The kernel's mixer driver doesn't claim the interface, but takes the acknowledgements. Only it adds a hwdep device.
static bool has_mixer_driver(const char *folder) {
    char pattern[512];
    snprintf(pattern, sizeof pattern, "%s/*/sound/card*/hwC*D*", folder);
    return exists(pattern);
}

int32_t vocaster_usb_open(uint64_t *handle) {
    char folder[256], node[64];
    if (!find(folder, sizeof folder)) return 0;
    int bus = attribute(folder, "busnum", "%u"), device = attribute(folder, "devnum", "%u");
    if (bus < 0 || device < 0) return 0;
    if (has_mixer_driver(folder)) return USB_MIXER_DRIVER;
    snprintf(node, sizeof node, "/dev/bus/usb/%03d/%03d", bus, device);
    int file = open(node, O_RDWR | O_CLOEXEC);
    if (file < 0) return errno == EACCES || errno == EPERM ? USB_DENIED : -errno;
    unsigned interface = INTERFACE;
    if (ioctl(file, USBDEVFS_CLAIMINTERFACE, &interface) < 0) {
        int error = errno;
        close(file);
        return error == EBUSY ? USB_BUSY : -error;
    }
    *handle = (uint64_t)file;
    return 1;
}

static int32_t control(uint64_t handle, uint8_t kind, uint8_t request, void *data, size_t size) {
    struct usbdevfs_ctrltransfer transfer = {
        .bRequestType = kind,
        .bRequest = request,
        .wIndex = INTERFACE,
        .wLength = (uint16_t)size,
        .timeout = TIMEOUT_MS,
        .data = data,
    };
    int done = ioctl((int)handle, USBDEVFS_CONTROL, &transfer);
    return done < 0 ? -errno : done;
}

int32_t vocaster_usb_send(uint64_t handle, uint8_t request, const uint8_t *data, size_t size) {
    return control(handle, 0x21, request, (void *)data, size);
}

int32_t vocaster_usb_receive(uint64_t handle, uint8_t request, uint8_t *data, size_t size) {
    return control(handle, 0xA1, request, data, size);
}

int32_t vocaster_usb_notification(uint64_t handle, uint8_t *data, size_t size) {
    // The kernel turns this into an interrupt transfer when the endpoint is one.
    struct usbdevfs_bulktransfer transfer = {
        .ep = NOTIFY_PIPE,
        .len = (unsigned)size,
        .timeout = TIMEOUT_MS,
        .data = data,
    };
    int done = ioctl((int)handle, USBDEVFS_BULK, &transfer);
    if (done >= 0) return done;
    return errno == ETIMEDOUT ? 0 : -errno;
}

void vocaster_usb_close(uint64_t handle) {
    unsigned interface = INTERFACE;
    ioctl((int)handle, USBDEVFS_RELEASEINTERFACE, &interface);
    close((int)handle);
}
