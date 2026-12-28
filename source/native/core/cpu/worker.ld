OUTPUT_FORMAT(binary)
ENTRY(worker_step)
SECTIONS {
    . = 0;
    .code : { *(.entry) *(.text*) }
    .other : { *(.rodata*) *(.data*) *(.bss*) *(COMMON) }
    /DISCARD/ : { *(.comment*) *(.note*) *(.eh_frame*) }
    ASSERT(worker_step == 0, "Bad worker entry")
    ASSERT(SIZEOF(.other) == 0, "Worker uses absolute storage")
    ASSERT(SIZEOF(.code) <= 1024, "Worker overlaps AP interrupt code")
}
