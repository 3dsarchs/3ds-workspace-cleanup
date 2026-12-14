/* SPDX-License-Identifier: MIT */
#include "workspace.h"
#include <commctrl.h>

/* UTF-8, no created files or implicit destination. Require a real stdout
 * handle: Windows GUI processes do not always inherit one. */
static bool emit(const wchar_t *line){
    char buf[8192];
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,line,-1,buf,sizeof(buf),NULL,NULL);
    if(n<=0) return false;
    DWORD wrote=0;
    return WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),buf,(DWORD)n-1,&wrote,NULL) &&
           wrote==(DWORD)n-1;
}
static bool report(const Scan *s){
    wchar_t line[1200],digest[65];
    if(!emit(L"role\tlogical_bytes\tmodified_filetime_utc\tsha256\trelative_path\tprotected_survivor\r\n")) return false;
    size_t prefix=wcslen(s->scope.root)+1;
    for(size_t i=0;i<s->count;i++){
        const Record *r=s->files+i;
        const wchar_t *tag=r->candidate?(s->scope.temp?L"review-temp":L"review-duplicate"):
                           r->keeper?L"keep":r->protected_copy?L"protected":L"inventory";
        const wchar_t *survivor=r->survivor<s->count && !s->scope.temp && r->candidate?
                                s->files[r->survivor].path+prefix:NULL;
        digest[0]=0;
        if(r->hashed)hex_sha(r,digest);
        /* Prefix even names like =1+1.txt to keep TSV cells inert. */
        if(FAILED(StringCchPrintfW(line,ARRAYSIZE(line),L"%s\t%llu\t%llu\t%s\t.\\%s\t%s%s\r\n",
            tag,r->bytes,r->modified,digest,r->path+prefix,survivor?L".\\":L"",
            survivor?survivor:L"")) || !emit(line)) return false;
    }
    if(FAILED(StringCchPrintfW(line,ARRAYSIZE(line),
       L"# files=%llu; logical_bytes=%llu; candidates=%llu; review_bytes=%llu; exclusions=%llu; errors=%llu\r\n",
       s->count,s->logical,s->candidates,s->potential,s->omitted,s->errors))) return false;
    return emit(line);
}
static int cli(int argc,wchar_t **argv){
    if(argc==2 && !wcscmp(argv[1],L"--self-test")) return (policy_test() && hash_test())?0:1;
    bool temp=argc==2 && !wcscmp(argv[1],L"--report-temp");
    if(!temp && !(argc==3 && !wcscmp(argv[1],L"--report") && *argv[2])) return 2;
    Scan s={0};
    if(!init_scope(&s.scope,temp?NULL:argv[2])) return 1;
    scan_files(&s);
    int rc=(s.refused || !report(&s))?1:s.errors?3:0;
    free_scan(&s);
    return rc;
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE prev,PWSTR cmd,int show){
    (void)prev;(void)cmd;
    int argc=0;
    wchar_t **argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(!argv) return 1;
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOOPENFILEERRORBOX);
    int rc=1;
    if(SUCCEEDED(CoInitializeEx(NULL,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE))){
        if(argc==1){
            INITCOMMONCONTROLSEX controls={.dwSize=sizeof(controls),.dwICC=ICC_LISTVIEW_CLASSES|ICC_STANDARD_CLASSES};
            if(InitCommonControlsEx(&controls)) rc=launch_gui(instance,show);
        }else rc=cli(argc,argv);
        CoUninitialize();
    }
    LocalFree(argv);
    return rc;
}
