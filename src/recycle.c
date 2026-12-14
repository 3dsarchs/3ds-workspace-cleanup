/* SPDX-License-Identifier: MIT
 * Windows acceptance build only. Shell deletion is path-based, never a
 * handle-atomic transaction. Do not ship action-enabled builds until the
 * target Windows versions and their recycle policies have been validated.
 */
#include "workspace.h"
#include <stdlib.h>
#include <string.h>

#if !WC_ENABLE_RECYCLE
ActionResult recycle_one(HWND parent,const Scan *s,size_t index){
    (void)parent;(void)s;(void)index;return BLOCKED;
}
#else
typedef IFileOperationProgressSink Sink;
typedef struct {
    Sink sink;
    LONG refs;
    Scope scope;
    Record target,keep;
    Guard tg,kg;
    bool pre,post;
} Observer;

static bool flag_clear(HKEY hive,const wchar_t *key,const wchar_t *value,bool optional){
    DWORD v=1,n=sizeof(v);
    LONG rc=RegGetValueW(hive,key,value,RRF_RT_REG_DWORD,NULL,&v,&n);
    return (rc==ERROR_SUCCESS && !v) || (optional && rc==ERROR_FILE_NOT_FOUND);
}
static bool bin_ready(const Scope *s,uint64_t bytes){
    /* SHQueryRecycleBin alone does not prove recycling is enabled.
       Reject unknown per-volume settings and require capacity headroom;
       never create or modify settings to make a drive eligible. */
    static const wchar_t policy[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer";
    wchar_t guid[WC_PATH],key[WC_PATH];
    DWORD quota=0,n=sizeof(quota);
    SHQUERYRBINFO q={.cbSize=sizeof(q)};
    if(!flag_clear(HKEY_CURRENT_USER,policy,L"NoRecycleFiles",true) ||
       !flag_clear(HKEY_LOCAL_MACHINE,policy,L"NoRecycleFiles",true) ||
       !GetVolumeNameForVolumeMountPointW(s->drive,guid,WC_PATH)) return false;
    wchar_t *start=wcschr(guid,L'{'),*end=wcschr(guid,L'}');
    if(!start||!end||end-start!=37) return false;
    end[1]=0;
    if(FAILED(StringCchPrintfW(key,WC_PATH,
       L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\BitBucket\\Volume\\%s",start)) ||
       !flag_clear(HKEY_CURRENT_USER,key,L"NukeOnDelete",false) ||
       RegGetValueW(HKEY_CURRENT_USER,key,L"MaxCapacity",RRF_RT_REG_DWORD,NULL,&quota,&n)!=ERROR_SUCCESS ||
       !quota || quota==MAXDWORD || SHQueryRecycleBinW(s->drive,&q)!=S_OK || q.i64Size<0) return false;
    uint64_t limit=(uint64_t)quota*1000000;
    return limit>bytes+1048576 && (uint64_t)q.i64Size<limit-bytes-1048576;
}
static ULONG STDMETHODCALLTYPE retain(Sink *p){return InterlockedIncrement(&((Observer*)p)->refs);}
static ULONG STDMETHODCALLTYPE drop(Sink *p){
    Observer *o=(Observer*)p;
    LONG n=InterlockedDecrement(&o->refs);
    if(!n){release_guard(&o->kg);release_guard(&o->tg);free(o);}
    return (ULONG)n;
}
static HRESULT STDMETHODCALLTYPE query(Sink *p,REFIID iid,void **out){
    if(!out) return E_POINTER;
    *out=NULL;
    if(!IsEqualIID(iid,&IID_IUnknown) && !IsEqualIID(iid,&IID_IFileOperationProgressSink))
        return E_NOINTERFACE;
    *out=p;retain(p);return S_OK;
}
static HRESULT STDMETHODCALLTYPE noop(Sink *p){(void)p;return S_OK;}
static HRESULT STDMETHODCALLTYPE finish(Sink *p,HRESULT h){(void)p;return h;}
static HRESULT STDMETHODCALLTYPE progress(Sink *p,UINT x,UINT y){(void)p;(void)x;(void)y;return S_OK;}
/* This sink will never authorize a copy, rename, folder operation or move. */
static HRESULT STDMETHODCALLTYPE reject_name(Sink *p,DWORD f,IShellItem *a,LPCWSTR n){
    (void)p;(void)f;(void)a;(void)n;return E_ABORT;
}
static HRESULT STDMETHODCALLTYPE reject_post(Sink *p,DWORD f,IShellItem *a,LPCWSTR n,HRESULT h,IShellItem *b){
    (void)h;(void)b;return reject_name(p,f,a,n);
}
static HRESULT STDMETHODCALLTYPE reject_transfer(Sink *p,DWORD f,IShellItem *a,IShellItem *b,LPCWSTR n){
    (void)b;return reject_name(p,f,a,n);
}
static HRESULT STDMETHODCALLTYPE reject_done(Sink *p,DWORD f,IShellItem *a,IShellItem *b,LPCWSTR n,HRESULT h,IShellItem *c){
    (void)h;(void)c;return reject_transfer(p,f,a,b,n);
}
static HRESULT STDMETHODCALLTYPE reject_new(Sink *p,DWORD f,IShellItem *a,LPCWSTR n,LPCWSTR t,DWORD attr,HRESULT h,IShellItem *b){
    (void)t;(void)attr;return reject_post(p,f,a,n,h,b);
}
static HRESULT STDMETHODCALLTYPE before(Sink *p,DWORD flags,IShellItem *item){
    Observer *o=(Observer*)p;
    PWSTR path=NULL;
    bool valid=!o->pre && item && (flags&TSF_DELETE_RECYCLE_IF_POSSIBLE) &&
        IShellItem_GetDisplayName(item,SIGDN_FILESYSPATH,&path)==S_OK && path &&
        !wcscmp(path,o->target.path);
    CoTaskMemFree(path);
    if(!valid || !bin_ready(&o->scope,o->target.bytes) ||
       (!o->scope.temp && !check_guard(&o->scope,&o->keep,&o->kg)) ||
       !check_guard(&o->scope,&o->target,&o->tg)) return E_ABORT;
    o->pre=true;return S_OK;
}
static HRESULT STDMETHODCALLTYPE after(Sink *p,DWORD flags,IShellItem *item,HRESULT hr,IShellItem *new_item){
    Observer *o=(Observer*)p;
    /* Per Microsoft, NULL new_item can mean permanent deletion. Never
       misreport that, an abort, or a successful queue operation as recycled. */
    o->post=o->pre && !o->post && hr==S_OK && item && new_item &&
            (flags&TSF_DELETE_RECYCLE_IF_POSSIBLE);
    return o->post?S_OK:E_ABORT;
}
static IFileOperationProgressSinkVtbl methods={
    query,retain,drop,noop,finish,reject_name,reject_post,reject_transfer,reject_done,
    reject_transfer,reject_done,before,after,reject_name,reject_new,progress,noop,noop,noop
};
static bool moved_identity(Observer *o){
    /* Retained handle must resolve to the same volume and now be inside the
       Recycle Bin. A missing original alone is not proof of safe disposal. */
    wchar_t actual[WC_PATH+8],prefix[WC_PATH];
    DWORD n=GetFinalPathNameByHandleW(o->tg.file,actual,ARRAYSIZE(actual),0);
    BY_HANDLE_FILE_INFORMATION i;
    if(!n || n>=ARRAYSIZE(actual) ||
       FAILED(StringCchPrintfW(prefix,WC_PATH,L"\\\\?\\%s$Recycle.Bin\\",o->scope.drive)) ||
       _wcsnicmp(actual,prefix,wcslen(prefix)) ||
       !GetFileInformationByHandle(o->tg.file,&i) || i.dwVolumeSerialNumber!=o->target.volume ||
       (((uint64_t)i.nFileIndexHigh<<32)|i.nFileIndexLow)!=o->target.id) return false;
    return GetFileAttributesW(o->target.path)==INVALID_FILE_ATTRIBUTES && GetLastError()==ERROR_FILE_NOT_FOUND;
}
ActionResult recycle_one(HWND parent,const Scan *s,size_t index){
    if(!parent || !IsWindow(parent) || s->errors || s->stopped || s->refused || s->cancel ||
       index>=s->count || !s->files[index].candidate) return BLOCKED;
    const Record *r=&s->files[index];
    if(r->keeper || r->protected_copy || !r->hashed) return BLOCKED;
    Observer *o=calloc(1,sizeof(*o)); if(!o)return BLOCKED;
    o->sink.lpVtbl=&methods; o->refs=1;o->target=*r;
    ActionResult result=BLOCKED;
    IFileOperation *op=NULL; IShellItem *item=NULL;
    BOOL aborted=TRUE;
    if(!init_scope(&o->scope,s->scope.temp?NULL:s->scope.root) ||
       wcscmp(o->scope.root,s->scope.root) || o->scope.root_id!=s->scope.root_id ||
       o->scope.serial!=s->scope.serial || !bin_ready(&o->scope,r->bytes)) goto done;
    if(!s->scope.temp){
        if(r->survivor>=s->count || r->survivor==index) goto done;
        o->keep=s->files[r->survivor];
        if(!o->keep.keeper || o->keep.candidate || o->keep.id==r->id ||
           o->keep.bytes!=r->bytes || memcmp(o->keep.sha,r->sha,32) ||
           !begin_guard(&o->scope,&o->keep,&o->kg,false)) goto done;
    }
    if(!begin_guard(&o->scope,r,&o->tg,true)) goto done;
    const DWORD flags=FOFX_RECYCLEONDELETE|FOFX_ADDUNDORECORD|FOF_WANTNUKEWARNING|
                      FOF_NO_CONNECTED_ELEMENTS|FOF_NORECURSION|FOF_NOERRORUI|FOFX_EARLYFAILURE;
    if(CoCreateInstance(&CLSID_FileOperation,NULL,CLSCTX_INPROC_SERVER,
                        &IID_IFileOperation,(void**)&op)!=S_OK ||
       IFileOperation_SetOwnerWindow(op,parent)!=S_OK ||
       IFileOperation_SetOperationFlags(op,flags)!=S_OK ||
       SHCreateItemFromParsingName(r->path,NULL,&IID_IShellItem,(void**)&item)!=S_OK ||
       IFileOperation_DeleteItem(op,item,&o->sink)!=S_OK) goto done;
    result=UNCERTAIN;
    if(IFileOperation_PerformOperations(op)==S_OK &&
       IFileOperation_GetAnyOperationsAborted(op,&aborted)==S_OK && !aborted &&
       o->pre && o->post && moved_identity(o) &&
       (o->scope.temp || check_guard(&o->scope,&o->keep,&o->kg))) result=RECYCLED;
done:
    if(item) IShellItem_Release(item);
    if(op) IFileOperation_Release(op);
    drop(&o->sink);return result;
}
#endif
