// The upper nibble selects the APIC priority class. The local timer
// outranks devices. Device handlers cannot preempt each other.
#ifndef NATIVE_VECTORS_H
#define NATIVE_VECTORS_H
#define VECTOR_CLOCK 0xf0
// Only the boot CPU uses the wait state. Nonzero states mark an idle IRQ.
#define IRQ_IDLE 1
#define IRQ_MEASURE 2
#define IRQ_STAMPED 3
#define VECTOR_WORKER 0xe6
#define VECTOR_QUEUE 0xe7
#define VECTOR_MODULE 0xe8
// Paired 32-bit IRQ counters share an aligned load and the monitored
// request line. A separate AP-owned line carries acceptance and completion.
#define AP_QUEUE_PTR 0x270
#define AP_TIMER_COUNT 0x288
#define AP_QUEUE_IRQ 0x28c
#define AP_QUEUE_REQ 0x290
#define AP_QUEUE_ACK 0x310
#define AP_QUEUE_DONE 0x314
#define AP_QUEUE_SEEN 0x318
// SIPI-page vector entry points shared by the assembly and AP IDT setup.
#define AP_CLOCK_STUB 0x800
#define AP_EOI_STUB 0x810
#define AP_SPURIOUS_STUB 0x850
#define AP_QUEUE_STUB 0x860
#define VECTOR_WIFI 0xe5
#define VECTOR_AUDIO 0xe4
#define VECTOR_USB 0xe3
#define VECTOR_NV 0xe2
#define VECTOR_ETHER 0xe1
#define VECTOR_SPURIOUS 0xff
#endif
