# Isolated module DMA

This backend supports QEMU Q35 with one emulated Intel remapping unit, direct root-bus endpoints and an EDU function. Use `-machine q35 -device intel-iommu,intremap=off,caching-mode=off -device edu`. See the [QEMU Intel IOMMU options](https://www.qemu.org/docs/master/system/invocation.html) and [Intel VT-d specification](https://cdrdv2-public.intel.com/774206/vt-directed-io-spec%20.pdf), sections 3, 6, 8 and 10.

Installed drivers run at ring 0. This backend isolates the DMA of the mediated NRD1 EDU transfer path: the driver submits a value through its mailbox and the host owns the bus-master setup and mapping.

Native captures the DMAR scope during ACPI discovery. After firmware handoff it checks the platform, device coverage, register state and capabilities before publishing translation tables. An absent or unsupported unit, a machine without EDU, or an existing translation owner leaves hardware configuration unchanged. A mailbox request requiring a grant cannot run without confirmed translation.

Each EDU requester has its own domain ID and three levels of translation tables. Only IOVA `0x1000` maps to one dedicated 4 KiB page. The driver receives values, never an address. Other enumerated devices retain their original addressing. This profile does not isolate those trusted devices, remap interrupts or support physical PCI topologies.

The table allocation costs 8 KiB per active remapper plus 16 KiB per EDU function. It stays reserved until reset. Before grant and revoke the transport disables bus mastering. Context-cache and IOTLB invalidation must complete in order and acknowledge the requested scope. Only a successful revoke permits scrubbing the page and a later grant to that same requester. An uncertain release leaves the binding quarantined.

The [host tests](../../tests/memory/iommu_test.c) check table contents, duplicate ACPI units, missing scope, bus-master state, individual domain ownership, failed invalidations and successful retry. The [VM checks](../../tests/vm/modules.h) exercise DMA round trips through two non-identity mappings.
