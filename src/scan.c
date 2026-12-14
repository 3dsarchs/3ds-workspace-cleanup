/* SPDX-License-Identifier: MIT
 * Deliberately rejects unsupported paths rather than normalizing them into a
 * different scope. Scans have no file creation or write privileges.
 */
#include "workspace.h"
#include <bcrypt.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>

#define BAD_ATTR (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_DEVICE | \
                  FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_ENCRYPTED | FILE_ATTRIBUTE_SPARSE_FILE | \
                  FILE_ATTRIBUTE_COMPRESSED | 0x00040000UL | 0x00400000UL)
#define BAD_FILE (BAD_ATTR | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_READONLY)
static const wchar_t *leaf(const wchar_t *path){
    const wchar_t *p=wcsrchr(path,L'\\'); return p?p+1:path;
}
static bool equal(const wchar_t *a,const wchar_t *b){
    return CompareStringOrdinal(a,-1,b,-1,TRUE)==CSTR_EQUAL;
}
static bool under(const wchar_t *p,const wchar_t *base){
    int n=(int)wcslen(base);
    return n>0 && wcslen(p)>=(size_t)n && (!p[n]||p[n]==L'\\') &&
        CompareStringOrdinal(p,n,base,n,TRUE)==CSTR_EQUAL;
}
static uint64_t pair(DWORD hi,DWORD lo){return ((uint64_t)hi<<32)|lo;}
static uint64_t ticks(FILETIME t){return pair(t.dwHighDateTime,t.dwLowDateTime);}
static uint64_t now(void){FILETIME t; GetSystemTimeAsFileTime(&t); return ticks(t);}
static bool known(REFKNOWNFOLDERID id,wchar_t *dest){
    PWSTR p=NULL;
    HRESULT hr=SHGetKnownFolderPath(id,KF_FLAG_DONT_VERIFY,NULL,&p);
    bool ok=SUCCEEDED(hr)&&p&&*p&&SUCCEEDED(StringCchCopyW(dest,WC_PATH,p));
    CoTaskMemFree(p); return ok;
}
static bool temp_path(wchar_t *path){
    wchar_t local[WC_PATH],env[WC_PATH];
    DWORD n=GetTempPathW(WC_PATH,env);
    if(!n||n>=WC_PATH||!known(&FOLDERID_LocalAppData,local)) return false;
    if(env[n-1]==L'\\') env[n-1]=0;
    return SUCCEEDED(StringCchPrintfW(path,WC_PATH,L"%s\\Temp",local)) && equal(path,env);
}
static bool normalized(HANDLE h,const wchar_t *path){
    wchar_t actual[WC_PATH+8];
    DWORD n=GetFinalPathNameByHandleW(h,actual,ARRAYSIZE(actual),FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
    return n>4 && n<ARRAYSIZE(actual) && !wcsncmp(actual,L"\\\\?\\",4) && equal(actual+4,path);
}
static bool is_project_dir(const Scope *s,const wchar_t *p){
    return !under(p,s->downloads) && (s->temp?valid_component(leaf(p)):project_folder(leaf(p)));
}
static bool open_dir(const Scope *s,const wchar_t *p,HANDLE *out,uint64_t *id){
    if(!is_project_dir(s,p)) return false;
    HANDLE h=CreateFileW(p,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,
        OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(h==INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION info;
    /* FileCaseSensitiveInfo = 23 on Windows 10 1803+. Deny per-directory
       case sensitivity; comparisons and Shell names must agree. */
    DWORD cs=0;
    if(!GetFileInformationByHandle(h,&info) || info.dwVolumeSerialNumber!=s->serial ||
       !(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) || (info.dwFileAttributes&BAD_ATTR) ||
       (!s->temp && (info.dwFileAttributes&FILE_ATTRIBUTE_HIDDEN)) ||
       !GetFileInformationByHandleEx(h,(FILE_INFO_BY_HANDLE_CLASS)23,&cs,sizeof(cs)) || cs ||
       !normalized(h,p) || !(*id=pair(info.nFileIndexHigh,info.nFileIndexLow))){
        CloseHandle(h);return false;
    }
    *out=h;return true;
}
void release_guard(Guard *g){
    if(g->file && g->file!=INVALID_HANDLE_VALUE) CloseHandle(g->file);
    while(g->n) CloseHandle(g->dirs[--g->n]);
    g->file=NULL;
}
static bool chain(const Scope *s,const wchar_t *folder,Guard *g){
    wchar_t p[WC_PATH];
    ZeroMemory(g,sizeof(*g));
    if(FAILED(StringCchCopyW(p,WC_PATH,folder)) || !under(p,s->root)) return false;
    for(wchar_t *it=p+3;;it++){
        if(*it && *it!=L'\\') continue;
        wchar_t save=*it; *it=0;
        if(g->n>=WC_DEPTH || !open_dir(s,p,&g->dirs[g->n],&g->parent)) goto failed;
        g->n++;
        if(equal(s->root,p) && s->root_id && s->root_id!=g->parent) goto failed;
        if(!save) return true;
        *it=save;
    }
failed: release_guard(g);return false;
}
bool init_scope(Scope *s,const wchar_t *project){
    wchar_t profile[WC_PATH],fs[32],mount[WC_PATH],volume[WC_PATH],system[WC_PATH];
    DWORD serial=0;
    ZeroMemory(s,sizeof(*s));
    s->temp=!project;
    if(s->temp){if(!temp_path(s->root)) return false;}
    else if(FAILED(StringCchCopyW(s->root,WC_PATH,project))) return false;
    wchar_t *p=s->root;
    size_t n=wcslen(p);
    if(n<4 || !((p[0]>=L'a'&&p[0]<=L'z')||(p[0]>=L'A'&&p[0]<=L'Z')) ||
       p[1]!=L':' || p[2]!=L'\\' || wcspbrk(p+3,L":/")) return false;
    if(p[n-1]==L'\\') p[--n]=0;
    if(n<4 || n>WC_PATH-5 || !known(&FOLDERID_Downloads,s->downloads) ||
       !known(&FOLDERID_Profile,profile) || under(profile,p) || under(p,s->downloads)) return false;
    DWORD w=GetWindowsDirectoryW(system,WC_PATH);
    if(!w || w>=WC_PATH || under(p,system)) return false;
    /* Reject device components before any API resolves the user path. */
    for(wchar_t *a=p+3,*q=a;;q++){
        if(*q && *q!=L'\\') continue;
        wchar_t save=*q; *q=0;
        if(!(s->temp?valid_component(a):project_folder(a))) return false;
        if(!save) break;
        *q=save; a=q+1;
    }
    StringCchCopyNW(s->drive,4,p,3);
    if(GetDriveTypeW(s->drive)!=DRIVE_FIXED ||
       !GetVolumeNameForVolumeMountPointW(s->drive,volume,WC_PATH) ||
       !GetVolumeInformationW(s->drive,NULL,0,&serial,NULL,NULL,fs,ARRAYSIZE(fs)) ||
       !serial || !equal(fs,L"NTFS")) return false;
    s->serial=serial;
    Guard g;
    if(!chain(s,p,&g)) return false;
    s->root_id=g.parent;
    bool ok=GetVolumePathNameW(p,mount,WC_PATH) && equal(mount,s->drive);
    release_guard(&g); return ok;
}
static bool meta(const Scope *s,HANDLE h,const wchar_t *path,uint64_t parent,Record *r){
    BY_HANDLE_FILE_INFORMATION i;
    FILE_BASIC_INFO b;
    if(h==INVALID_HANDLE_VALUE || GetFileType(h)!=FILE_TYPE_DISK ||
       !GetFileInformationByHandle(h,&i) || i.dwVolumeSerialNumber!=s->serial ||
       (i.dwFileAttributes&(BAD_FILE|FILE_ATTRIBUTE_DIRECTORY)) || i.nNumberOfLinks!=1 ||
       !GetFileInformationByHandleEx(h,FileBasicInfo,&b,sizeof(b)) ||
       !normalized(h,path)) return false;
    r->volume=s->serial; r->parent=parent;
    r->bytes=pair(i.nFileSizeHigh,i.nFileSizeLow);
    r->id=pair(i.nFileIndexHigh,i.nFileIndexLow);
    r->attr=i.dwFileAttributes;
    r->modified=ticks(i.ftLastWriteTime);
    r->created=ticks(i.ftCreationTime);
    r->changed=(uint64_t)b.ChangeTime.QuadPart;
    return r->id && r->created && r->modified && r->changed;
}
static bool one_stream(const wchar_t *p){
    WIN32_FIND_STREAM_DATA info;
    HANDLE h=FindFirstStreamW(p,FindStreamInfoStandard,&info,0);
    if(h==INVALID_HANDLE_VALUE) return false;
    bool only=equal(info.cStreamName,L"::$DATA") &&
              !FindNextStreamW(h,&info) && GetLastError()==ERROR_HANDLE_EOF;
    FindClose(h); return only;
}
static bool hash_data(HANDLE h,unsigned char digest[32],volatile LONG *stop){
    BCRYPT_ALG_HANDLE algo=NULL; BCRYPT_HASH_HANDLE hash=NULL;
    UCHAR *buf=NULL;
    bool ok=false;
    if(BCryptOpenAlgorithmProvider(&algo,BCRYPT_SHA256_ALGORITHM,NULL,0)<0 ||
       BCryptCreateHash(algo,&hash,NULL,0,NULL,0,0)<0) goto end;
    if(!h){
        if(BCryptHashData(hash,(PUCHAR)"abc",3,0)<0) goto end;
    }else{
        LARGE_INTEGER start={.QuadPart=0};
        if(!SetFilePointerEx(h,start,NULL,FILE_BEGIN)) goto end;
        buf=malloc(262144); if(!buf) goto end;
        for(;;){
            DWORD got;
            if((stop && InterlockedCompareExchange(stop,0,0)) ||
               !ReadFile(h,buf,262144,&got,NULL)) goto end;
            if(!got) break;
            if(BCryptHashData(hash,buf,got,0)<0) goto end;
        }
    }
    ok=BCryptFinishHash(hash,digest,32,0)>=0;
end:
    free(buf);
    if(hash) BCryptDestroyHash(hash);
    if(algo) BCryptCloseAlgorithmProvider(algo,0);
    return ok;
}
void hex_sha(const Record *r,wchar_t out[65]){
    static const wchar_t hex[]=L"0123456789abcdef";
    for(int i=0;i<32;i++){out[2*i]=hex[r->sha[i]>>4];out[2*i+1]=hex[r->sha[i]&15];}
    out[64]=0;
}
bool hash_test(void){
    Record r={0}; wchar_t sum[65];
    if(!hash_data(NULL,r.sha,NULL)) return false;
    hex_sha(&r,sum);
    return !wcscmp(sum,L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}
static bool allowed(const Scope *s,const Record *r){
    if(!r->bytes || r->bytes>WC_MAX_FILE || !under(r->path,s->root)) return false;
    if(!s->temp) return document_name(leaf(r->path));
    return leaf(r->path)==r->path+wcslen(s->root)+1 &&
           temp_ok(leaf(r->path),r->created,r->modified,r->changed,now());
}
static HANDLE open_file(const wchar_t *p,DWORD sharing){
    return CreateFileW(p,GENERIC_READ,sharing,NULL,OPEN_EXISTING,
                       FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,NULL);
}
static bool open_parents(const Scope *s,const Record *r,Guard *g){
    wchar_t dir[WC_PATH];
    if(!allowed(s,r) || FAILED(StringCchCopyW(dir,WC_PATH,r->path))) return false;
    *wcsrchr(dir,L'\\')=0;
    return chain(s,dir,g);
}
static bool verify(const Scope *s,const Record *r,Guard *g){
    Record actual={0};
    return meta(s,g->file,r->path,g->parent,&actual) && same_record(r,&actual);
}
static bool locked_file(const Scope *s,const Record *r,Guard *g,bool candidate){
    if(!open_parents(s,r,g)) return false;
    /* First reject a busy file, then pin it against writes while hashing.
       Only the action target ever grants share-delete to the Shell. */
    HANDLE exclusive=open_file(r->path,0);
    if(exclusive==INVALID_HANDLE_VALUE) goto bad;
    CloseHandle(exclusive);
    g->file=open_file(r->path,FILE_SHARE_READ|(candidate?FILE_SHARE_DELETE:0));
    if(!verify(s,r,g) || !one_stream(r->path)) goto bad;
    return true;
bad: release_guard(g); return false;
}
bool check_guard(const Scope *s,const Record *r,Guard *g){
    /* Resolve again: share-delete pins an object, not its path. */
    HANDLE probe=open_file(r->path,FILE_SHARE_READ|FILE_SHARE_DELETE);
    Record current={0};
    if(probe==INVALID_HANDLE_VALUE) return false;
    bool ok=allowed(s,r) && meta(s,probe,r->path,g->parent,&current) &&
            same_record(r,&current) && one_stream(r->path) && verify(s,r,g);
    CloseHandle(probe); return ok;
}
bool begin_guard(const Scope *s,const Record *r,Guard *g,bool candidate){
    unsigned char sum[32];
    if(!r->hashed || !locked_file(s,r,g,candidate)) return false;
    if(hash_data(g->file,sum,NULL) && !memcmp(sum,r->sha,32) && check_guard(s,r,g)) return true;
    release_guard(g); return false;
}

static bool stop(Scan *s){return s->stopped || InterlockedCompareExchange(&s->cancel,0,0)!=0;}
static void inventory(Scan *s,const wchar_t *dir,uint64_t parent,size_t depth,bool keep){
    WIN32_FIND_DATAW item; wchar_t p[WC_PATH];
    if(FAILED(StringCchPrintfW(p,WC_PATH,L"%s\\*",dir))){s->errors++;return;}
    HANDLE it=FindFirstFileW(p,&item);
    if(it==INVALID_HANDLE_VALUE){if(GetLastError()!=ERROR_FILE_NOT_FOUND)s->errors++;return;}
    do{
        if(stop(s)) break;
        const wchar_t *name=item.cFileName;
        if(!wcscmp(name,L".") || !wcscmp(name,L"..")) continue;
        if(InterlockedIncrement(&s->visited)>WC_LIMIT){s->errors++;s->stopped=true;break;}
        if(!valid_component(name) || (item.dwFileAttributes&BAD_ATTR)){s->omitted++;continue;}
        if(FAILED(StringCchPrintfW(p,WC_PATH,L"%s\\%s",dir,name))){s->errors++;continue;}
        if(item.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY){
            if(s->scope.temp || !is_project_dir(&s->scope,p) ||
               (item.dwFileAttributes&FILE_ATTRIBUTE_HIDDEN)){s->omitted++;continue;}
            HANDLE h;uint64_t id;
            if(depth>=WC_DEPTH || !open_dir(&s->scope,p,&h,&id)){s->errors++;continue;}
            inventory(s,p,id,depth+1,keep||protected_folder(name));
            CloseHandle(h);
            continue;
        }
        if((item.dwFileAttributes&BAD_FILE) ||
           (s->scope.temp && !temp_ok(name,1,1,1,WC_AGE+1))){s->omitted++;continue;}
        HANDLE h=CreateFileW(p,FILE_READ_ATTRIBUTES,FILE_SHARE_READ,NULL,
                             OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
        if(h==INVALID_HANDLE_VALUE){s->errors++; continue;}
        Record r={0};
        bool ok=meta(&s->scope,h,p,parent,&r);
        CloseHandle(h);
        if(!ok){s->omitted++;continue;}
        StringCchCopyW(r.path,WC_PATH,p);
        if(s->scope.temp&&!allowed(&s->scope,&r)){s->omitted++;continue;}
        r.protected_copy=keep;
        if(s->count>=s->capacity){
            size_t next=s->capacity?s->capacity*2:128;
            Record *more=realloc(s->files,next*sizeof(*more));
            if(!more){s->errors++;s->stopped=true;break;}
            s->files=more;s->capacity=next;
        }
        s->files[s->count++]=r;
        s->logical+=r.bytes;
    }while(FindNextFileW(it,&item));
    if(!stop(s)&&GetLastError()!=ERROR_NO_MORE_FILES)s->errors++;
    FindClose(it);
}
void scan_files(Scan *s){
    Guard g;
    if(!chain(&s->scope,s->scope.root,&g)){s->refused=true;return;}
    bool keep=false;
    wchar_t copy[WC_PATH];
    StringCchCopyW(copy,WC_PATH,s->scope.root);
    for(wchar_t *p=copy+3,*q=p;;q++){
        if(*q && *q!=L'\\') continue;
        wchar_t prev=*q; *q=0;
        if(protected_folder(p)) keep=true;
        if(!prev) break;
        p=q+1;
    }
    inventory(s,s->scope.root,g.parent,g.n,keep);
    release_guard(&g);
    if(stop(s)) return;
    Record *r=s->files;
    if(s->count>1) qsort(r,s->count,sizeof(*r),by_size);
    for(size_t i=0;i<s->count;i++){
        if(stop(s)) return;
        if(!allowed(&s->scope,r+i)) continue;
        if(!s->scope.temp && (!i||r[i-1].bytes!=r[i].bytes) &&
           (i+1==s->count||r[i+1].bytes!=r[i].bytes)) continue;
        if(!locked_file(&s->scope,r+i,&g,false)){s->omitted++;continue;}
        r[i].hashed=hash_data(g.file,r[i].sha,&s->cancel) && verify(&s->scope,r+i,&g);
        if(!r[i].hashed) s->errors++;
        release_guard(&g);
    }
    classify(s->files,s->count,s->scope.temp);
    for(size_t i=0;i<s->count;i++) if(r[i].candidate){
        s->candidates++;s->potential+=r[i].bytes;
    }
}
void free_scan(Scan *s){free(s->files);ZeroMemory(s,sizeof(*s));}
