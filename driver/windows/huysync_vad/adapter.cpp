// UNTESTED: written on Linux, never compiled locally.
// The HuygenSync virtual audio driver's adapter: one root-enumerated device (ROOT\HuygenSync) carrying a
// WaveRT render filter ("Wave") and a topology filter ("Topology") joined by a physical connection, which
// Windows shows as one output named "HuygenSync". Written from the WDK documentation, not from Microsoft's
// samples (their licence, MS-PL, is not on this project's list).
#include "common.h"

extern "C" DRIVER_INITIALIZE DriverEntry;

namespace {

DRIVER_ADD_DEVICE AddDevice;
DRIVER_DISPATCH Dispatch;

NTSTATUS StartDevice(PDEVICE_OBJECT device, PIRP irp, PRESOURCELIST resources) {
  auto* ext = static_cast<AdapterExtension*>(device->DeviceExtension);
  Shared* shared = &ext->shared;
  KeInitializeSpinLock(&shared->lock);
  shared->stream = nullptr;
  shared->latency_100ns = 0;

  PPORT wave_port = nullptr;
  PPORT topo_port = nullptr;
  PUNKNOWN wave_miniport = nullptr;
  PUNKNOWN topo_miniport = nullptr;
  NTSTATUS status = PcNewPort(&wave_port, CLSID_PortWaveRT);
  if (NT_SUCCESS(status)) status = CreateMiniportWaveRT(&wave_miniport, shared);
  if (NT_SUCCESS(status)) status = wave_port->Init(device, irp, wave_miniport, nullptr, resources);
  if (NT_SUCCESS(status)) status = PcRegisterSubdevice(device, L"Wave", wave_port);

  if (NT_SUCCESS(status)) status = PcNewPort(&topo_port, CLSID_PortTopology);
  if (NT_SUCCESS(status)) status = CreateMiniportTopology(&topo_miniport);
  if (NT_SUCCESS(status)) status = topo_port->Init(device, irp, topo_miniport, nullptr, resources);
  if (NT_SUCCESS(status)) status = PcRegisterSubdevice(device, L"Topology", topo_port);

  // The wave filter's bridge pin (1) feeds the topology filter's bridge pin (0): one endpoint.
  if (NT_SUCCESS(status)) status = PcRegisterPhysicalConnection(device, wave_port, 1, topo_port, 0);

  if (wave_miniport) wave_miniport->Release();
  if (topo_miniport) topo_miniport->Release();
  if (wave_port) wave_port->Release();
  if (topo_port) topo_port->Release();
  if (!NT_SUCCESS(status)) return status;

  // huysyncd's way in. A failure here leaves the output working, just without HuygenSync reading it.
  (void)CreateControlDevice(device->DriverObject, shared);
  return STATUS_SUCCESS;
}

NTSTATUS AddDevice(PDRIVER_OBJECT driver, PDEVICE_OBJECT physical) {
  // Two subdevices (wave and topology).
  return PcAddAdapterDevice(driver, physical, StartDevice, 2, sizeof(AdapterExtension));
}

NTSTATUS Dispatch(PDEVICE_OBJECT device, PIRP irp) {
  if (IsControlDevice(device)) return DispatchControl(device, irp);
  PIO_STACK_LOCATION stack = IoGetCurrentIrpStackLocation(irp);
  if (stack->MajorFunction == IRP_MJ_PNP && stack->MinorFunction == IRP_MN_REMOVE_DEVICE) {
    auto* ext = static_cast<AdapterExtension*>(device->DeviceExtension);
    DeleteControlDevice(&ext->shared);
  }
  return PcDispatchIrp(device, irp);
}

}  // namespace

void* __cdecl operator new(size_t size, POOL_FLAGS flags, ULONG tag) {
  return ExAllocatePool2(flags, size, tag);  // zeroed
}
void __cdecl operator delete(void* p, size_t) {
  if (p) ExFreePoolWithTag(p, HUYSYNC_POOL_TAG);
}
void __cdecl operator delete(void* p) {
  if (p) ExFreePoolWithTag(p, HUYSYNC_POOL_TAG);
}

extern "C" NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registry_path) {
  NTSTATUS status = PcInitializeAdapterDriver(driver, registry_path, AddDevice);
  if (!NT_SUCCESS(status)) return status;
  // PortCls set the dispatch table; the control device's requests are taken before they reach it.
  driver->MajorFunction[IRP_MJ_CREATE] = Dispatch;
  driver->MajorFunction[IRP_MJ_CLOSE] = Dispatch;
  driver->MajorFunction[IRP_MJ_CLEANUP] = Dispatch;
  driver->MajorFunction[IRP_MJ_DEVICE_CONTROL] = Dispatch;
  driver->MajorFunction[IRP_MJ_PNP] = Dispatch;
  return STATUS_SUCCESS;
}
