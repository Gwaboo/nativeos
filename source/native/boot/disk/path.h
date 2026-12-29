#pragma once
// UEFI namespace and terminal HD() checks shared by boot and the installer.
static int storage_namespace(EFI_DEVICE_PATH *node,UINT32 *ns){
    if(node->Type!=MESSAGING_DEVICE_PATH||node->SubType!=0x17||DevicePathNodeLength(node)!=16)return 0;
    *ns=u32le((UINT8 *)node+4);
    return *ns&&*ns!=UINT32_MAX;
}
static int storage_partition(EFI_DEVICE_PATH *node,BootDisk *disk){
    if(!node||node->Type!=MEDIA_DEVICE_PATH||node->SubType!=MEDIA_HARDDRIVE_DP||
       DevicePathNodeLength(node)!=42||!IsDevicePathEnd(NextDevicePathNode(node)))return 0;
    if(!disk)return 1; // Windows discovery only checks the path and ESP protocol.
    const UINT8 *hd=(const UINT8 *)node;
    if(hd[40]!=2||hd[41]!=2)return 0;
    disk->part=u32le(hd+4);
    disk->first=u64le(hd+8);
    disk->count=u64le(hd+16);
    cp(disk->guid,hd+24,16);
    return 1;
}
