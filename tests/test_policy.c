/* SPDX-License-Identifier: MIT */
#include "policy.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void){
    assert(policy_test());
    const wchar_t *bad[]={L"../scope",L".",L"..",L"\u202ehide.txt",L"...",L"con.txt",
        L"aux",L"nul",L"COM1.pdf",L"lpt2",L"file.txt:stream",L"file. ",L"\\host",L"x/y",
        L"foo\\bar",L"foo\t",L"foo\n",L"*",L"~$draft.docx",L"$Recycle.Bin",NULL};
    for(size_t i=0;bad[i];i++) assert(!valid_component(bad[i]));
    const wchar_t *dirs[]={L"AutoSave",L"AppData",L"CACHE",L"installer",L"Downloads",
        L"Descargas",L"OneDrive - x",L"System32",L".git",L"node_modules",L"Temp",NULL};
    for(size_t i=0;dirs[i];i++) assert(!project_folder(dirs[i]));
    assert(project_folder(L"Obra 2026"));
    assert(protected_folder(L"Maestros") && protected_folder(L"Master"));
    assert(document_name(L"Planta alta.pdf") && document_name(L"Project.DWG"));
    assert(!document_name(L"p.dll") && !document_name(L"p.pdf.exe") && !document_name(L"p.msi"));
    uint64_t t=WC_AGE+20;
    assert(temp_ok(L"TMPabcD.TMP",1,1,20,t));
    const wchar_t *tmp[]={L"tmp.tmp",L"TMPzz.tmp",L"tmp12345.tmp",L"tmp1234.tmp.exe",
        L"tmp1234.bak",L"sub\\tmp1.tmp",L"setup.tmp",L"tmp1.tmp:ads",NULL};
    for(size_t i=0;tmp[i];i++) assert(!temp_ok(tmp[i],1,1,1,t));
    assert(!temp_ok(L"tmpa.tmp",21,1,1,t) && !temp_ok(L"tmpa.tmp",1,t+1,1,t));
    assert(!temp_ok(L"tmpa.tmp",1,1,0,t));
    Record a={.parent=11,.id=33,.volume=3,.hashed=true,.bytes=100,.modified=12};
    Record b=a;
    assert(same_record(&a,&b));
    b.parent++; assert(!same_record(&a,&b));
    b=a; b.changed++; assert(!same_record(&a,&b));
    b=a; b.attr++; assert(!same_record(&a,&b));
    Record r[5]={a,a,a,a,a};
    for(size_t i=0;i<5;i++) r[i].id+=i;
    r[1].modified=2;
    r[2].bytes++; r[3].hashed=false; r[4].sha[2]=0xff;
    classify(r,5,false);
    size_t count=0;
    for(size_t i=0;i<5;i++) if(r[i].candidate){
        count++; assert(r[i].id==33 && r[r[i].survivor].id==34);
    }
    assert(count==1);
    Record p[2]={a,a};
    classify(p,2,false); assert(!p[0].candidate && !p[1].candidate);
    p[1].id++; p[1].protected_copy=p[0].protected_copy=true;
    classify(p,2,false); assert(!p[0].candidate && !p[1].candidate);
    p[1].protected_copy=p[0].protected_copy=false;
    p[0].bytes=p[1].bytes=WC_MAX_FILE+1;
    classify(p,2,false); assert(!p[0].candidate && !p[1].candidate);
    puts("OK: names, age and boundary checks, changed identity, SHA grouping, protected survivor");
    return 0;
}
