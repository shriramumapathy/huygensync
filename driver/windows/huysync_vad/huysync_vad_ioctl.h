// UNTESTED: written on Linux, never compiled locally.
// The contract between the HuygenSync virtual audio driver and huysyncd (W5). Shared by kernel and user
// mode, so plain C, fixed-width types and nothing else.
//
// The driver shows Windows one output, "HuygenSync". What applications play into it is kept in the
// stream's cyclic buffer; huysyncd opens \\.\HuygenSyncAudio and:
//   - reads the newest frames with IOCTL_HUYSYNC_READ (never blocks: it returns what is there);
//   - tells the driver how late the speakers play with IOCTL_HUYSYNC_SET_LATENCY. The driver reports that
//     delay to Windows as the device's own (KSRTAUDIO_HWLATENCY.CodecDelay), which is what
//     IAudioClient::GetStreamLatency returns to players, so they hold the picture back by as much.
#pragma once

#if defined(_KERNEL_MODE)
#include <ntddk.h>
#else
#include <windows.h>
#include <winioctl.h>
#endif

#define HUYSYNC_VAD_DEVICE_NAME L"\\Device\\HuygenSyncAudio"
#define HUYSYNC_VAD_SYMLINK_NAME L"\\DosDevices\\HuygenSyncAudio"
#define HUYSYNC_VAD_USER_PATH L"\\\\.\\HuygenSyncAudio"

#define HUYSYNC_VAD_RATE 48000u
#define HUYSYNC_VAD_CHANNELS 2u
#define HUYSYNC_VAD_VERSION 1u

// In: nothing. Out: HUYSYNC_READ_HEADER followed by up to (out length - header) / 8 frames of interleaved
// stereo float32. Frames come in order; when huysyncd was too slow and the cyclic buffer wrapped,
// `dropped` says how many frames it missed.
#define IOCTL_HUYSYNC_READ CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_OUT_DIRECT, FILE_READ_ACCESS)
// In: HUYSYNC_LATENCY. Out: nothing.
#define IOCTL_HUYSYNC_SET_LATENCY CTL_CODE(FILE_DEVICE_UNKNOWN, 0x802, METHOD_BUFFERED, FILE_WRITE_ACCESS)
// In: nothing. Out: HUYSYNC_INFO.
#define IOCTL_HUYSYNC_INFO CTL_CODE(FILE_DEVICE_UNKNOWN, 0x803, METHOD_BUFFERED, FILE_READ_ACCESS)

typedef struct HUYSYNC_READ_HEADER {
  UINT32 version;
  UINT32 frames;       // frames after this header
  UINT64 first_frame;  // stream position of the first one (frames since the stream started)
  UINT64 dropped;      // frames lost since the last read because the buffer wrapped
  INT64 qpc_of_next;   // QueryPerformanceCounter at which the frame after the last one is played
  UINT32 running;      // 0: no application is playing into HuygenSync
  UINT32 reserved;
} HUYSYNC_READ_HEADER;

typedef struct HUYSYNC_LATENCY {
  UINT32 version;
  UINT32 reserved;
  INT64 latency_100ns;  // how late the speakers play what is written now; clamped to 0..5 s
} HUYSYNC_LATENCY;

typedef struct HUYSYNC_INFO {
  UINT32 version;
  UINT32 rate;
  UINT32 channels;
  UINT32 running;
  INT64 latency_100ns;
} HUYSYNC_INFO;
