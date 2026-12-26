// The Vocaster's control interface on macOS. Called from src/macos.blood.
#import <Foundation/Foundation.h>
#import <IOKit/IOKitLib.h>
#import <IOUSBHost/IOUSBHost.h>

enum { VENDOR = 0x1235, PRODUCT = 0x8216, INTERFACE = 3, NOTIFY_PIPE = 0x83, TIMEOUT_MS = 1000 };

// Other failures are a negative IOReturn. This is outside their range.
enum { USB_BUSY = -10001 };

@interface VocasterLink : NSObject
@property IOUSBHostInterface *interface;
@property IOUSBHostPipe *notifications;
@end
@implementation VocasterLink
@end

static VocasterLink *link_of(uint64_t handle) { return (__bridge VocasterLink *)(void *)handle; }

static int32_t failure(NSError *error) {
    IOReturn code = (IOReturn)error.code;
    if (code == kIOReturnExclusiveAccess) return USB_BUSY;
    return code < 0 ? code : kIOReturnError;
}

static io_service_t find(void) {
    NSDictionary *wanted = @{
        @kIOProviderClassKey : @"IOUSBHostInterface",
        @kIOPropertyMatchKey : @{@"idVendor" : @(VENDOR), @"idProduct" : @(PRODUCT), @"bInterfaceNumber" : @(INTERFACE)},
    };
    return IOServiceGetMatchingService(kIOMainPortDefault, (__bridge_retained CFDictionaryRef)wanted);
}

// Returns 1, or 0 if no Vocaster One is plugged in.
int32_t vocaster_usb_open(uint64_t *handle) {
    @autoreleasepool {
        io_service_t service = find();
        if (!service) return 0;
        NSError *error = nil;
        VocasterLink *link = [VocasterLink new];
        link.interface = [[IOUSBHostInterface alloc] initWithIOService:service
                                                               options:IOUSBHostObjectInitOptionsNone
                                                                 queue:nil
                                                                 error:&error
                                                       interestHandler:nil];
        IOObjectRelease(service);
        if (!link.interface) return failure(error);
        link.notifications = [link.interface copyPipeWithAddress:NOTIFY_PIPE error:&error];
        if (!link.notifications) {
            [link.interface destroy];
            return failure(error);
        }
        *handle = (uint64_t)(__bridge_retained void *)link;
        return 1;
    }
}

static int32_t control(uint64_t handle, uint8_t kind, uint8_t request, NSMutableData *data) {
    IOUSBDeviceRequest setup = {
        .bmRequestType = kind,
        .bRequest = request,
        .wIndex = INTERFACE,
        .wLength = (uint16_t)data.length,
    };
    NSError *error = nil;
    NSUInteger done = 0;
    BOOL sent = [link_of(handle).interface sendDeviceRequest:setup
                                                        data:data
                                            bytesTransferred:&done
                                           completionTimeout:TIMEOUT_MS / 1000.0
                                                       error:&error];
    return sent ? (int32_t)done : failure(error);
}

int32_t vocaster_usb_send(uint64_t handle, uint8_t request, const uint8_t *data, size_t size) {
    @autoreleasepool {
        return control(handle, 0x21, request, [NSMutableData dataWithBytes:data length:size]);
    }
}

// Returns how many bytes arrived.
int32_t vocaster_usb_receive(uint64_t handle, uint8_t request, uint8_t *data, size_t size) {
    @autoreleasepool {
        NSMutableData *reply = [NSMutableData dataWithLength:size];
        int32_t done = control(handle, 0xA1, request, reply);
        if (done > 0) memcpy(data, reply.bytes, (size_t)done);
        return done;
    }
}

// Returns how many bytes arrived, or 0 if none did in time.
int32_t vocaster_usb_notification(uint64_t handle, uint8_t *data, size_t size) {
    @autoreleasepool {
        IOUSBHostPipe *pipe = link_of(handle).notifications;
        NSMutableData *packet = [NSMutableData dataWithLength:size];
        dispatch_semaphore_t finished = dispatch_semaphore_create(0);
        __block IOReturn status = kIOReturnSuccess;
        __block NSUInteger done = 0;
        NSError *error = nil;
        // Interrupt pipes refuse a timeout, so the wait has one instead.
        BOOL queued = [pipe enqueueIORequestWithData:packet
                                   completionTimeout:0
                                               error:&error
                                   completionHandler:^(IOReturn result, NSUInteger count) {
                                       status = result;
                                       done = count;
                                       dispatch_semaphore_signal(finished);
                                   }];
        if (!queued) return failure(error);
        if (dispatch_semaphore_wait(finished, dispatch_time(DISPATCH_TIME_NOW, TIMEOUT_MS * NSEC_PER_MSEC)) != 0) {
            [pipe abortWithOption:IOUSBHostAbortOptionSynchronous error:nil];
            dispatch_semaphore_wait(finished, DISPATCH_TIME_FOREVER);
        }
        if (status == kIOReturnAborted) return 0;
        if (status != kIOReturnSuccess) return status;
        memcpy(data, packet.bytes, done);
        return (int32_t)done;
    }
}

void vocaster_usb_close(uint64_t handle) {
    @autoreleasepool {
        VocasterLink *link = (__bridge_transfer VocasterLink *)(void *)handle;
        [link.interface destroy];
    }
}
