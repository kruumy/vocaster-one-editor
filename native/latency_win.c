// Times sound from a program to the Vocaster and back, on Windows. Called from src/windows.blood.
// The caller first routes the Vocaster's playback into the tracks it records from.
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <initguid.h>
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <wchar.h>

// The SDK declares these for C but has no library with them.
DEFINE_GUID(CLSID_MMDeviceEnumerator, 0xbcde0395, 0xe52f, 0x467c, 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e);
DEFINE_GUID(IID_IMMDeviceEnumerator, 0xa95664d2, 0x9614, 0x4f35, 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6);
DEFINE_GUID(IID_IAudioClient, 0x1cb9ad4c, 0xdbfa, 0x4c32, 0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2);
DEFINE_GUID(IID_IAudioRenderClient, 0xf294acfc, 0x3146, 0x4483, 0xa7, 0xbf, 0xad, 0xdc, 0xa7, 0xc2, 0x60, 0xe2);
DEFINE_GUID(IID_IAudioCaptureClient, 0xc8adbd64, 0xe71e, 0x48a0, 0xa4, 0xde, 0x18, 0x5c, 0x39, 0x5c, 0xd3, 0x17);

enum { BURSTS = 5, BURST = 256, GAP_MS = 500, MAX_PACKETS = 8192 };
// Failures of Windows' own are a negative HRESULT.
enum { MEASURED = 1, NO_DEVICE = 0, NOT_HEARD = 2, ODD_FORMAT = 3 };

static const float LEVEL = 0.05f;

typedef struct { uint32_t start; int64_t arrived; } Packet;

// Noise that nothing else playing is likely to match, nor another burst.
static void make_burst(int number, float *burst) {
    uint32_t x = 0x1235 + number;
    for (int i = 0; i < BURST; i++) {
        x ^= x << 13, x ^= x >> 17, x ^= x << 5;
        burst[i] = x & 1 ? LEVEL : -LEVEL;
    }
}

// Where this burst starts in sound[from..to), or -1. Works at any volume.
int64_t vocaster_find_burst(int number, const float *sound, int64_t from, int64_t to) {
    float burst[BURST];
    make_burst(number, burst);
    double best = 0.5;
    int64_t found = -1;
    for (int64_t at = from; at + BURST <= to; at++) {
        double match = 0, energy = 0;
        for (int i = 0; i < BURST; i++) {
            match += sound[at + i] * burst[i];
            energy += sound[at + i] * sound[at + i];
        }
        if (energy < 1e-9) continue;
        double likeness = fabs(match) / sqrt(energy * BURST * LEVEL * LEVEL);
        if (likeness > best) best = likeness, found = at;
    }
    return found;
}

static int64_t now(void) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

static BOOL is_vocaster(IMMDevice *device) {
    IPropertyStore *store = NULL;
    PROPVARIANT name;
    BOOL found = FALSE;
    PropVariantInit(&name);
    if (FAILED(IMMDevice_OpenPropertyStore(device, STGM_READ, &store))) return FALSE;
    if (SUCCEEDED(IPropertyStore_GetValue(store, &PKEY_DeviceInterface_FriendlyName, &name)) && name.vt == VT_LPWSTR)
        found = wcsstr(name.pwszVal, L"Vocaster") || wcsstr(name.pwszVal, L"Focusrite USB Audio");
    PropVariantClear(&name);
    IPropertyStore_Release(store);
    return found;
}

// Opens the Vocaster's device after skipping this many, or returns S_FALSE if there is none.
static HRESULT open_client(IMMDeviceEnumerator *all, EDataFlow flow, UINT skip, HANDLE ready, IAudioClient **client, WAVEFORMATEX **format) {
    IMMDeviceCollection *devices = NULL;
    IMMDevice *device = NULL;
    UINT count = 0;
    HRESULT hr = IMMDeviceEnumerator_EnumAudioEndpoints(all, flow, DEVICE_STATE_ACTIVE, &devices);
    if (FAILED(hr)) return hr;
    IMMDeviceCollection_GetCount(devices, &count);
    for (UINT i = 0; i < count && !device; i++) {
        if (FAILED(IMMDeviceCollection_Item(devices, i, &device))) { device = NULL; continue; }
        if (!is_vocaster(device) || skip-- > 0) { IMMDevice_Release(device); device = NULL; }
    }
    IMMDeviceCollection_Release(devices);
    if (!device) return S_FALSE;
    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)client);
    IMMDevice_Release(device);
    if (SUCCEEDED(hr)) hr = IAudioClient_GetMixFormat(*client, format);
    if (SUCCEEDED(hr))
        hr = IAudioClient_Initialize(*client, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 0, 0, *format, NULL);
    if (SUCCEEDED(hr)) hr = IAudioClient_SetEventHandle(*client, ready);
    return hr;
}

static BOOL is_float(const WAVEFORMATEX *f) {
    if (f->wBitsPerSample != 32) return FALSE;
    if (f->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return TRUE;
    return f->wFormatTag == WAVE_FORMAT_EXTENSIBLE && ((const WAVEFORMATEXTENSIBLE *)f)->SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT;
}

static int by_size(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

typedef struct {
    IAudioClient *out, *in;
    IAudioRenderClient *render;
    IAudioCaptureClient *capture;
    WAVEFORMATEX *out_format, *in_format;
    HANDLE ready;
    float *sound;
    Packet *packets;
} Rig;

static HRESULT play(Rig *r, UINT32 frames, const float *burst, int64_t *sent) {
    UINT32 queued = 0;
    BYTE *bytes = NULL;
    HRESULT hr = IAudioClient_GetCurrentPadding(r->out, &queued);
    if (FAILED(hr)) return hr;
    UINT32 room = frames - queued;
    if (!room || (burst && room < BURST)) return S_FALSE;
    hr = IAudioRenderClient_GetBuffer(r->render, room, &bytes);
    if (FAILED(hr)) return hr;
    float *out = (float *)bytes;
    int channels = r->out_format->nChannels;
    for (UINT32 i = 0; i < room; i++)
        for (int c = 0; c < channels; c++) out[i * channels + c] = burst && i < BURST ? burst[i] : 0.0f;
    if (burst) *sent = now();
    return IAudioRenderClient_ReleaseBuffer(r->render, room, 0);
}

static int32_t run(Rig *r, UINT output, double *ms) {
    IMMDeviceEnumerator *all = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&all);
    if (FAILED(hr)) return hr;
    // One event for both: every wake-up looks at both streams.
    r->ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    hr = open_client(all, eRender, output, r->ready, &r->out, &r->out_format);
    if (hr == S_OK) hr = open_client(all, eCapture, 0, r->ready, &r->in, &r->in_format);
    IMMDeviceEnumerator_Release(all);
    if (hr == S_FALSE) return NO_DEVICE;
    if (FAILED(hr)) return hr;
    if (!is_float(r->out_format) || !is_float(r->in_format) || r->out_format->nSamplesPerSec != r->in_format->nSamplesPerSec)
        return ODD_FORMAT;

    UINT32 frames = 0, rate = r->in_format->nSamplesPerSec;
    if (FAILED(hr = IAudioClient_GetBufferSize(r->out, &frames))) return hr;
    if (FAILED(hr = IAudioClient_GetService(r->out, &IID_IAudioRenderClient, (void **)&r->render))) return hr;
    if (FAILED(hr = IAudioClient_GetService(r->in, &IID_IAudioCaptureClient, (void **)&r->capture))) return hr;
    uint32_t space = rate * (BURSTS + 4) * GAP_MS / 1000, heard = 0, packets = 0;
    r->sound = malloc(space * sizeof *r->sound);
    r->packets = malloc(MAX_PACKETS * sizeof *r->packets);
    if (!r->sound || !r->packets) return E_OUTOFMEMORY;

    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    int64_t gap = frequency.QuadPart * GAP_MS / 1000, sent[BURSTS];
    int bursts = 0;
    float burst[BURST];
    if (FAILED(hr = play(r, frames, NULL, NULL))) return hr;
    if (FAILED(hr = IAudioClient_Start(r->in))) return hr;
    if (FAILED(hr = IAudioClient_Start(r->out))) return hr;
    int64_t start = now();
    // The first gap lets the streams settle, and the last one lets the sound come back.
    while (now() - start < gap * (BURSTS + 1)) {
        WaitForSingleObject(r->ready, 20);
        UINT32 size = 0;
        while (SUCCEEDED(hr = IAudioCaptureClient_GetNextPacketSize(r->capture, &size)) && size) {
            BYTE *bytes = NULL;
            DWORD flags = 0;
            if (FAILED(hr = IAudioCaptureClient_GetBuffer(r->capture, &bytes, &size, &flags, NULL, NULL))) return hr;
            if (packets < MAX_PACKETS && size <= space - heard) {
                r->packets[packets++] = (Packet){heard, now()};
                for (UINT32 i = 0; i < size; i++)
                    r->sound[heard++] = flags & AUDCLNT_BUFFERFLAGS_SILENT ? 0.0f : ((float *)bytes)[i * r->in_format->nChannels];
            }
            if (FAILED(hr = IAudioCaptureClient_ReleaseBuffer(r->capture, size))) return hr;
        }
        if (FAILED(hr)) return hr;
        BOOL due = bursts < BURSTS && now() - start >= gap * (bursts + 1);
        if (due) make_burst(bursts, burst);
        if (FAILED(hr = play(r, frames, due ? burst : NULL, due ? &sent[bursts] : NULL))) return hr;
        if (due && hr == S_OK) bursts++;
    }

    double delays[BURSTS];
    int found = 0;
    for (int b = 0; b < bursts; b++) {
        uint32_t p = 0;
        while (p < packets && r->packets[p].arrived < sent[b]) p++;
        int64_t at = p < packets ? vocaster_find_burst(b, r->sound, r->packets[p].start, heard) : -1;
        if (at < 0) continue;
        while (p + 1 < packets && r->packets[p + 1].start <= at) p++;
        delays[found++] = (r->packets[p].arrived - sent[b]) * 1000.0 / frequency.QuadPart;
    }
    if (found <= BURSTS / 2) return NOT_HEARD;
    qsort(delays, found, sizeof *delays, by_size);
    *ms = delays[found / 2];
    return MEASURED;
}

static int32_t measure(UINT output, double *ms) {
    Rig r = {0};
    int32_t result = run(&r, output, ms);
    if (r.out) IAudioClient_Stop(r.out);
    if (r.in) IAudioClient_Stop(r.in);
    if (r.render) IAudioRenderClient_Release(r.render);
    if (r.capture) IAudioCaptureClient_Release(r.capture);
    if (r.out) IAudioClient_Release(r.out);
    if (r.in) IAudioClient_Release(r.in);
    CoTaskMemFree(r.out_format);
    CoTaskMemFree(r.in_format);
    if (r.ready) CloseHandle(r.ready);
    free(r.sound);
    free(r.packets);
    return result;
}

// Takes about 3 seconds for each playback device it tries. `ms` is the median time from handing sound to Windows to
// getting it back.
int32_t vocaster_latency_measure(double *ms) {
    HRESULT com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    int priority = GetThreadPriority(GetCurrentThread());
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    int32_t result = measure(0, ms);
    // Focusrite's driver can show several playback devices, and only one feeds the loopback.
    for (UINT output = 1; result == NOT_HEARD; output++) {
        int32_t next = measure(output, ms);
        if (next == NO_DEVICE) break;
        result = next;
    }
    SetThreadPriority(GetCurrentThread(), priority);
    if (SUCCEEDED(com)) CoUninitialize();
    return result;
}
