// The upper nibble selects the APIC priority class. The local timer
// outranks devices. Device handlers cannot preempt each other.
#ifndef NATIVE_VECTORS_H
#define NATIVE_VECTORS_H
#define VECTOR_CLOCK 0xf0
// Only the boot CPU uses the wait state. Nonzero states mark an idle IRQ.
#define IRQ_SLEEP 1
#define IRQ_MEASURE 2
#define IRQ_STAMPED 3
#define VECTOR_WORKER 0xe6
// The AP timer counter shares the monitored command line. A timer landing
// between the final mailbox check and MWAIT also changes this line.
#define AP_TIMER_COUNT 0x288
#define VECTOR_WIFI 0xe5
#define VECTOR_AUDIO 0xe4
#define VECTOR_USB 0xe3
#define VECTOR_NV 0xe2
#define VECTOR_ETHER 0xe1
#define VECTOR_SPURIOUS 0xff
#endif
