// UEFI file fixture. Count payload allocations independently of file metadata.
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <efi.h>
#include <efilib.h>
#define eq(a,b,n) (!memcmp((a),(b),(n)))
#include "boot/provision.h"

static EFI_FILE_PROTOCOL root,file;
static EFI_FILE_INFO info;
static UINTN available,requested;
static int missing,no_memory,opened,owned;
EFI_FILE_HANDLE LibOpenRoot(EFI_HANDLE dev){(void)dev;opened++;return &root;}
EFI_FILE_INFO *LibFileInfo(EFI_FILE_HANDLE f){assert(f==&file);return &info;}
void *AllocatePool(UINTN n){
    assert(!owned);requested=n;
    if(no_memory)return NULL;
    owned=1;return malloc(n);
}
void FreePool(void *p){if(p!=&info){assert(owned);owned=0;free(p);}}
static EFI_STATUS EFIAPI close_file(EFI_FILE_HANDLE f){
    assert(f&&opened);opened--;return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI open_file(EFI_FILE_HANDLE dir,EFI_FILE_HANDLE *out,CHAR16 *path,UINT64 mode,UINT64 attrs){
    assert(dir==&root&&path&&mode==EFI_FILE_MODE_READ&&!attrs);
    if(missing)return EFI_NOT_FOUND;
    *out=&file;opened++;return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI read_file(EFI_FILE_HANDLE f,UINTN *n,void *buf){
    assert(f==&file);
    if(*n>available)*n=available;
    memset(buf,1,*n);available-=*n;
    return EFI_SUCCESS;
}
int main(void){
    EFI_LOADED_IMAGE image={0};
    root.Open=open_file;root.Close=file.Close=close_file;file.Read=read_file;
    UINT8 *buf=NULL;
    UINTN n=0;
    missing=1;
    assert(!read_bounded(&image,L"wall",&buf,2048,2048,&n));
    missing=0;info.FileSize=1024;
    assert(!read_bounded(&image,L"wall",&buf,2048,2048,&n));
    assert(!read_bounded(&image,L"app",&buf,512,1023,&n));
    assert(!requested&&!opened&&!owned&&!buf);
    no_memory=1;
    assert(read_bounded(&image,L"app",&buf,512,4096,&n)==-1&&requested==1024);
    no_memory=0;
    for(int d=-1;d<=1;d+=2){
        available=1024+d;
        assert(!read_bounded(&image,L"app",&buf,512,4096,&n)&&!owned&&!buf&&!n);
    }
    available=1024;
    assert(read_bounded(&image,L"app",&buf,512,4096,&n)==1&&requested==n&&n==1024);
    FreePool(buf);
    available=info.FileSize=64;
    assert(read_keys(&image)&&!opened&&!owned&&requested==1024);
    return 0;
}
