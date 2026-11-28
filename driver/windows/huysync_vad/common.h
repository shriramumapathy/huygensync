// UNTESTED: written on Linux, never compiled locally.
// What the parts of the HuygenSync virtual audio driver share. One adapter; its device extension holds,
// after PortCls's own part, a Shared: the render stream that is open (if any) and the latency huysyncd
// last reported. The control device (\\.\HuygenSyncAudio) and the wave miniport reach it through the
// pointer they are given at creation; there is no global state.
#pragma once

// Kernel headers depend on each other's order; keep the formatter from sorting them.
// clang-format off
extern "C" {
#include <wdm.h>
}
#include <portcls.h>
#include <stdunk.h>
#include <ksdebug.h>
// clang-format on

#include "huysync_vad_ioctl.h"

#define HUYSYNC_POOL_TAG 'cnyH'

// Kernel C++: allocation without exceptions, zeroed, from non-paged pool unless asked otherwise.
void* __cdecl operator new(size_t size, POOL_FLAGS flags, ULONG tag);
void __cdecl operator delete(void* p, size_t);
void __cdecl operator delete(void* p);

class CMiniportWaveRTStream;

struct Shared {
  KSPIN_LOCK lock;
  CMiniportWaveRTStream* stream;  // the render stream, while one exists; guarded by `lock`
  volatile LONG64 latency_100ns;  // read and written with Interlocked*
  PDEVICE_OBJECT control;         // \Device\HuygenSyncAudio, or null
};

// The adapter's device extension: PortCls's part first, as PcAddAdapterDevice requires.
struct AdapterExtension {
  UCHAR portcls[PORT_CLASS_DEVICE_EXTENSION_SIZE];
  Shared shared;
};

#define HUYSYNC_CONTROL_MAGIC 0x434E5948u  // "HYNC"
struct ControlExtension {
  ULONG magic;
  Shared* shared;
};

// Wave miniport and topology miniport factories (wavert.cpp, topology.cpp).
NTSTATUS CreateMiniportWaveRT(PUNKNOWN* out, Shared* shared);
NTSTATUS CreateMiniportTopology(PUNKNOWN* out);

// The control device (control.cpp).
NTSTATUS CreateControlDevice(PDRIVER_OBJECT driver, Shared* shared);
void DeleteControlDevice(Shared* shared);
BOOLEAN IsControlDevice(PDEVICE_OBJECT device);
NTSTATUS DispatchControl(PDEVICE_OBJECT device, PIRP irp);

// What the stream offers the control device (wavert.cpp). Called with Shared::lock held.
struct ReadResult {
  ULONG frames;
  ULONG64 first_frame;
  ULONG64 dropped;
  LONGLONG qpc_of_next;
  BOOLEAN running;
};
ReadResult StreamRead(CMiniportWaveRTStream* stream, float* out, ULONG max_frames);
BOOLEAN StreamRunning(CMiniportWaveRTStream* stream);
