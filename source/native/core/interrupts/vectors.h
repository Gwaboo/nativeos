// The upper nibble selects the APIC priority class. The local timer
// outranks devices. Device handlers cannot preempt each other.
#ifndef NATIVE_VECTORS_H
#define NATIVE_VECTORS_H
#define VECTOR_CLOCK 0xf0
#define VECTOR_WIFI 0xe5
#define VECTOR_AUDIO 0xe4
#define VECTOR_USB 0xe3
#define VECTOR_NV 0xe2
#define VECTOR_ETHER 0xe1
#define VECTOR_SPURIOUS 0xff
#endif
