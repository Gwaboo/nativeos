#pragma once
typedef struct {
    UINT32 key,id,class_rev,bar[6];
    UINT8 msi,msix,assigned;
    UINT64 length[6];
} Device;
