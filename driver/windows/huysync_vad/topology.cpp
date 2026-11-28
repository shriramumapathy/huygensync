// UNTESTED: written on Linux, never compiled locally.
// The topology filter: a bridge pin from the wave filter and a line out that Windows shows as speakers.
// No volume or mute nodes: Windows' audio engine applies the endpoint volume in software.
#include "common.h"

namespace {

KSDATARANGE g_analog_range = {sizeof(KSDATARANGE),
                              0,
                              0,
                              0,
                              STATICGUIDOF(KSDATAFORMAT_TYPE_AUDIO),
                              STATICGUIDOF(KSDATAFORMAT_SUBTYPE_ANALOG),
                              STATICGUIDOF(KSDATAFORMAT_SPECIFIER_NONE)};
PKSDATARANGE g_analog_ranges[] = {&g_analog_range};

PCPIN_DESCRIPTOR g_topo_pins[] = {
    // 0: from the wave filter.
    {0,
     0,
     0,
     nullptr,
     {0, nullptr, 0, nullptr, SIZEOF_ARRAY(g_analog_ranges), g_analog_ranges, KSPIN_DATAFLOW_IN,
      KSPIN_COMMUNICATION_NONE, &KSCATEGORY_AUDIO, nullptr, 0}},
    // 1: the "speakers" the endpoint is named after.
    {0,
     0,
     0,
     nullptr,
     {0, nullptr, 0, nullptr, SIZEOF_ARRAY(g_analog_ranges), g_analog_ranges, KSPIN_DATAFLOW_OUT,
      KSPIN_COMMUNICATION_NONE, &KSNODETYPE_SPEAKER, nullptr, 0}},
};

PCCONNECTION_DESCRIPTOR g_topo_connections[] = {{PCFILTER_NODE, 0, PCFILTER_NODE, 1}};

PCFILTER_DESCRIPTOR g_topo_filter = {0,
                                     nullptr,
                                     sizeof(PCPIN_DESCRIPTOR),
                                     SIZEOF_ARRAY(g_topo_pins),
                                     g_topo_pins,
                                     sizeof(PCNODE_DESCRIPTOR),
                                     0,
                                     nullptr,
                                     SIZEOF_ARRAY(g_topo_connections),
                                     g_topo_connections,
                                     0,
                                     nullptr};

class CMiniportTopology : public IMiniportTopology, public CUnknown {
 public:
  DECLARE_STD_UNKNOWN();
  explicit CMiniportTopology(PUNKNOWN outer) : CUnknown(outer) {}
  IMP_IMiniportTopology;
};

STDMETHODIMP_(NTSTATUS) CMiniportTopology::NonDelegatingQueryInterface(REFIID iid, PVOID* out) {
  if (IsEqualGUIDAligned(iid, IID_IUnknown) || IsEqualGUIDAligned(iid, IID_IMiniport) ||
      IsEqualGUIDAligned(iid, IID_IMiniportTopology)) {
    *out = PVOID(PMINIPORTTOPOLOGY(this));
    PUNKNOWN(*out)->AddRef();
    return STATUS_SUCCESS;
  }
  *out = nullptr;
  return STATUS_INVALID_PARAMETER;
}

STDMETHODIMP_(NTSTATUS) CMiniportTopology::GetDescription(PPCFILTER_DESCRIPTOR* description) {
  *description = &g_topo_filter;
  return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CMiniportTopology::DataRangeIntersection(ULONG, PKSDATARANGE, PKSDATARANGE, ULONG, PVOID, PULONG) {
  return STATUS_NOT_IMPLEMENTED;
}

STDMETHODIMP_(NTSTATUS) CMiniportTopology::Init(PUNKNOWN, PRESOURCELIST, PPORTTOPOLOGY) {
  return STATUS_SUCCESS;
}

}  // namespace

NTSTATUS CreateMiniportTopology(PUNKNOWN* out) {
  auto* m = new (POOL_FLAG_NON_PAGED, HUYSYNC_POOL_TAG) CMiniportTopology(nullptr);
  if (m == nullptr) return STATUS_INSUFFICIENT_RESOURCES;
  *out = PUNKNOWN(PMINIPORTTOPOLOGY(m));
  (*out)->AddRef();
  return STATUS_SUCCESS;
}
