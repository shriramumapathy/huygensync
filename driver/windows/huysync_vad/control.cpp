// UNTESTED: written on Linux, never compiled locally.
// \\.\HuygenSyncAudio: how huysyncd reads what applications play into HuygenSync and tells the driver the
// speakers' delay. Open to the interactive user (and SYSTEM and administrators), nobody else; every
// request is checked for size before anything is read or written.
// clang-format off
#include "common.h"
#include <wdmsec.h>  // after wdm.h, which common.h brings in
// clang-format on

namespace {

// SYSTEM and administrators: all; the interactive user: read and write.
DECLARE_CONST_UNICODE_STRING(kSddl, L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;IU)");
// {6B1A5F7E-3C2D-4E8A-9B47-2F1D0C9E8A31}
const GUID kControlClass = {0x6b1a5f7e, 0x3c2d, 0x4e8a, {0x9b, 0x47, 0x2f, 0x1d, 0x0c, 0x9e, 0x8a, 0x31}};

NTSTATUS complete(PIRP irp, NTSTATUS status, ULONG_PTR information) {
  irp->IoStatus.Status = status;
  irp->IoStatus.Information = information;
  IoCompleteRequest(irp, IO_NO_INCREMENT);
  return status;
}

NTSTATUS read(Shared* shared, PIRP irp, ULONG out_length) {
  if (out_length < sizeof(HUYSYNC_READ_HEADER) || irp->MdlAddress == nullptr)
    return complete(irp, STATUS_BUFFER_TOO_SMALL, 0);
  auto* out = static_cast<UCHAR*>(
      MmGetSystemAddressForMdlSafe(irp->MdlAddress, NormalPagePriority | MdlMappingNoExecute));
  if (out == nullptr) return complete(irp, STATUS_INSUFFICIENT_RESOURCES, 0);
  const ULONG max_frames =
      (out_length - sizeof(HUYSYNC_READ_HEADER)) / (HUYSYNC_VAD_CHANNELS * sizeof(float));
  HUYSYNC_READ_HEADER h = {};
  h.version = HUYSYNC_VAD_VERSION;
  KIRQL irql;
  KeAcquireSpinLock(&shared->lock, &irql);
  if (shared->stream != nullptr) {
    const ReadResult r =
        StreamRead(shared->stream, reinterpret_cast<float*>(out + sizeof(HUYSYNC_READ_HEADER)), max_frames);
    h.frames = r.frames;
    h.first_frame = r.first_frame;
    h.dropped = r.dropped;
    h.qpc_of_next = r.qpc_of_next;
    h.running = r.running ? 1 : 0;
  }
  KeReleaseSpinLock(&shared->lock, irql);
  RtlCopyMemory(out, &h, sizeof(h));
  return complete(irp, STATUS_SUCCESS, sizeof(h) + h.frames * HUYSYNC_VAD_CHANNELS * sizeof(float));
}

NTSTATUS set_latency(Shared* shared, PIRP irp, ULONG in_length) {
  if (in_length < sizeof(HUYSYNC_LATENCY)) return complete(irp, STATUS_BUFFER_TOO_SMALL, 0);
  const auto* in = static_cast<const HUYSYNC_LATENCY*>(irp->AssociatedIrp.SystemBuffer);
  if (in->version != HUYSYNC_VAD_VERSION) return complete(irp, STATUS_REVISION_MISMATCH, 0);
  LONGLONG l = in->latency_100ns;
  if (l < 0) l = 0;
  if (l > 5LL * 10'000'000) l = 5LL * 10'000'000;
  InterlockedExchange64(&shared->latency_100ns, l);
  return complete(irp, STATUS_SUCCESS, 0);
}

NTSTATUS info(Shared* shared, PIRP irp, ULONG out_length) {
  if (out_length < sizeof(HUYSYNC_INFO)) return complete(irp, STATUS_BUFFER_TOO_SMALL, 0);
  HUYSYNC_INFO i = {};
  i.version = HUYSYNC_VAD_VERSION;
  i.rate = HUYSYNC_VAD_RATE;
  i.channels = HUYSYNC_VAD_CHANNELS;
  i.latency_100ns = InterlockedCompareExchange64(&shared->latency_100ns, 0, 0);
  KIRQL irql;
  KeAcquireSpinLock(&shared->lock, &irql);
  i.running = shared->stream != nullptr && StreamRunning(shared->stream) ? 1 : 0;
  KeReleaseSpinLock(&shared->lock, irql);
  RtlCopyMemory(irp->AssociatedIrp.SystemBuffer, &i, sizeof(i));
  return complete(irp, STATUS_SUCCESS, sizeof(i));
}

}  // namespace

NTSTATUS CreateControlDevice(PDRIVER_OBJECT driver, Shared* shared) {
  if (shared->control != nullptr) return STATUS_SUCCESS;
  UNICODE_STRING name = RTL_CONSTANT_STRING(HUYSYNC_VAD_DEVICE_NAME);
  UNICODE_STRING link = RTL_CONSTANT_STRING(HUYSYNC_VAD_SYMLINK_NAME);
  PDEVICE_OBJECT device = nullptr;
  NTSTATUS status = IoCreateDeviceSecure(driver, sizeof(ControlExtension), &name, FILE_DEVICE_UNKNOWN,
                                         FILE_DEVICE_SECURE_OPEN, FALSE, &kSddl, &kControlClass, &device);
  if (!NT_SUCCESS(status)) return status;
  auto* ext = static_cast<ControlExtension*>(device->DeviceExtension);
  ext->magic = HUYSYNC_CONTROL_MAGIC;
  ext->shared = shared;
  status = IoCreateSymbolicLink(&link, &name);
  if (!NT_SUCCESS(status)) {
    IoDeleteDevice(device);
    return status;
  }
  device->Flags &= ~DO_DEVICE_INITIALIZING;
  shared->control = device;
  return STATUS_SUCCESS;
}

void DeleteControlDevice(Shared* shared) {
  if (shared->control == nullptr) return;
  UNICODE_STRING link = RTL_CONSTANT_STRING(HUYSYNC_VAD_SYMLINK_NAME);
  IoDeleteSymbolicLink(&link);
  IoDeleteDevice(shared->control);
  shared->control = nullptr;
}

BOOLEAN IsControlDevice(PDEVICE_OBJECT device) {
  if (device->DeviceType != FILE_DEVICE_UNKNOWN || device->DeviceExtension == nullptr) return FALSE;
  return static_cast<ControlExtension*>(device->DeviceExtension)->magic == HUYSYNC_CONTROL_MAGIC;
}

NTSTATUS DispatchControl(PDEVICE_OBJECT device, PIRP irp) {
  auto* ext = static_cast<ControlExtension*>(device->DeviceExtension);
  PIO_STACK_LOCATION stack = IoGetCurrentIrpStackLocation(irp);
  switch (stack->MajorFunction) {
    case IRP_MJ_CREATE:
    case IRP_MJ_CLOSE:
    case IRP_MJ_CLEANUP:
      return complete(irp, STATUS_SUCCESS, 0);
    case IRP_MJ_DEVICE_CONTROL: {
      const auto& p = stack->Parameters.DeviceIoControl;
      switch (p.IoControlCode) {
        case IOCTL_HUYSYNC_READ:
          return read(ext->shared, irp, p.OutputBufferLength);
        case IOCTL_HUYSYNC_SET_LATENCY:
          return set_latency(ext->shared, irp, p.InputBufferLength);
        case IOCTL_HUYSYNC_INFO:
          return info(ext->shared, irp, p.OutputBufferLength);
        default:
          return complete(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
      }
    }
    default:
      return complete(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
  }
}
