/* SPDX-License-Identifier: MIT */
#include "policy.h"
#include <stdlib.h>
#include <string.h>
#include <wctype.h>

static bool starts(const wchar_t *p,const wchar_t *q){
    while(*q) if(towlower(*p++)!=towlower(*q++)) return false;
    return true;
}
static bool contains(const wchar_t *p,const wchar_t *q){
    for(;*p;p++) if(starts(p,q)) return true;
    return false;
}
static bool listed(const wchar_t *p,const wchar_t *const *names){
    for(;*names;names++) if(starts(p,*names) && !p[wcslen(*names)]) return true;
    return false;
}

bool valid_component(const wchar_t *name){
    size_t n=wcslen(name);
    if(!n || n>255 || name[0]==L'.' || name[0]==L' ' || name[0]==L'~' ||
       name[0]==L'$' || name[n-1]==L'.' || name[n-1]==L' ') return false;
    for(const wchar_t *p=name;*p;p++)
        if(*p<32 || wcschr(L"<>:\"/\\|?*",*p) ||
           (*p>=0x200b && *p<=0x200f) || (*p>=0x202a && *p<=0x202e) ||
           (*p>=0x2066 && *p<=0x2069) || *p==0xfeff) return false;
    static const wchar_t *const devices[]={L"con",L"nul",L"prn",L"aux",L"conin$",L"conout$",NULL};
    for(size_t i=0;devices[i];i++)
        if(starts(name,devices[i]) && wcschr(L". ",name[wcslen(devices[i])])) return false;
    if(n>=4 && (starts(name,L"com") || starts(name,L"lpt")) &&
       wcschr(L"0123456789¹²³",name[3]) && wcschr(L". ",name[4])) return false;
    return true;
}

bool project_folder(const wchar_t *name){
    static const wchar_t *const exclude[]={
        L"windows",L"winnt",L"program files",L"program files (x86)",L"programdata",
        L"archivos de programa",L"archivos de programa (x86)",L"system volume information",
        L"appdata",L"application data",L"datos de programa",L"public",L"default",L"recovery",
        L"system32",L"syswow64",L"perflogs",L"temp",L"tmp",L"packages",L"node_modules",
        L"vendor",L"build",L"bin",L"obj",L"target",L"dist",L"autodesk",L"msocache",
        L"backup",L"backups",L"respaldo",L"respaldos",L"autosave",L"__pycache__",NULL
    };
    return valid_component(name) && !listed(name,exclude) &&
           !contains(name,L"cache") && !contains(name,L"download") &&
           !contains(name,L"descarga") && !contains(name,L"instal") &&
           !contains(name,L"setup") && !contains(name,L"onedrive") &&
           !contains(name,L"dropbox") && !contains(name,L"google drive") &&
           !contains(name,L"icloud") && !contains(name,L"_backup");
}
bool protected_folder(const wchar_t *name){
    static const wchar_t *const names[]={
        L"master",L"masters",L"original",L"originales",L"originals",L"maestro",L"maestros",NULL
    };
    return listed(name,names);
}
bool document_name(const wchar_t *name){
    /* Only opt known document formats into duplicate review. No executables,
       installers, archives, recovery files, databases or live application data. */
    static const wchar_t *const exts[]={
        L".pdf",L".docx",L".xlsx",L".pptx",L".txt",L".csv",L".rtf",L".md",
        L".jpg",L".jpeg",L".png",L".tiff",L".tif",L".webp",L".bmp",L".gif",
        L".wav",L".mp3",L".mp4",L".mov",L".mkv",L".dxf",L".dwg",L".ifc",
        L".rvt",L".rfa",L".rte",L".skp",L".fbx",L".psd",L".svg",NULL
    };
    const wchar_t *dot=wcsrchr(name,L'.');
    return dot && valid_component(name) && listed(dot,exts) &&
           !contains(name,L"cache") && !contains(name,L"setup") && !contains(name,L"instal");
}
static bool old(uint64_t t,uint64_t now){return t>0 && now>=t && now-t>=WC_AGE;}
bool temp_ok(const wchar_t *name,uint64_t c,uint64_t m,uint64_t ch,uint64_t now){
    size_t n=wcslen(name);
    if(n<8 || n>11 || !starts(name,L"tmp") || !starts(name+n-4,L".tmp")) return false;
    for(size_t i=3;i<n-4;i++) if(!wcschr(L"0123456789abcdefABCDEF",name[i])) return false;
    return old(c,now)&&old(m,now)&&old(ch,now);
}
bool same_record(const Record *a,const Record *b){
    return a->id && a->volume && a->parent && a->id==b->id && a->parent==b->parent &&
           a->volume==b->volume && a->bytes==b->bytes && a->created==b->created &&
           a->modified==b->modified && a->changed==b->changed && a->attr==b->attr;
}
int by_size(const void *a,const void *b){
    const Record *x=a,*y=b;
    return (x->bytes<y->bytes)-(x->bytes>y->bytes);
}
static int by_hash(const void *a,const void *b){
    const Record *x=a,*y=b;
    int d=by_size(a,b); if(d) return d;
    if(x->hashed!=y->hashed) return y->hashed-x->hashed;
    d=memcmp(x->sha,y->sha,32); if(d) return d;
    if(x->protected_copy!=y->protected_copy) return y->protected_copy-x->protected_copy;
    if(x->modified!=y->modified) return x->modified<y->modified?-1:1;
    return wcscmp(x->path,y->path);
}
void classify(Record *r,size_t n,bool temp){
    if(n>1) qsort(r,n,sizeof(*r),by_hash);
    for(size_t i=0;i<n;i++){
        r[i].keeper=r[i].candidate=false;
        r[i].survivor=SIZE_MAX;
    }
    for(size_t i=0,j;i<n;i=j){
        j=i+1;
        if(!r[i].hashed || !r[i].bytes || r[i].bytes>WC_MAX_FILE || !r[i].id) continue;
        if(temp){r[i].candidate=true;continue;}
        while(j<n && r[j].hashed && r[i].bytes==r[j].bytes && !memcmp(r[i].sha,r[j].sha,32)) j++;
        if(j-i<2) continue;
        r[i].keeper=true;
        for(size_t k=i+1;k<j;k++){
            if(!r[k].id || r[k].id==r[i].id || r[k].volume!=r[i].volume ||
               r[k].protected_copy){r[k].keeper=true; continue;}
            r[k].candidate=true;
            r[k].survivor=i;
        }
    }
}
bool policy_test(void){
    Record r[3]={{.bytes=7,.id=1,.hashed=true,.volume=2},
                 {.bytes=7,.id=2,.hashed=true,.volume=2,.protected_copy=true},
                 {.bytes=7,.id=3,.hashed=true,.volume=2,.sha={1}}};
    classify(r,3,false);
    return !project_folder(L"Downloads") && !document_name(L"app.exe") &&
        temp_ok(L"tmp1F.tmp",1,1,1,WC_AGE+1) && !temp_ok(L"a.tmp",1,1,1,WC_AGE+1) &&
        !temp_ok(L"tmp1F.tmp",1,1,2,WC_AGE+1) && r[0].id==2 && r[0].keeper &&
        r[1].candidate && r[1].survivor==0 && !r[2].candidate;
}
