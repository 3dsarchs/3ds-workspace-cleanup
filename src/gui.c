/* SPDX-License-Identifier: MIT */
#include "workspace.h"
#include <commctrl.h>
#include <stdlib.h>

#define TITLE L"3DS Workspace Cleanup"
#define NAVY RGB(13,31,51)
#define JADE RGB(32,220,195)
#define BLUE RGB(14,94,193)
#define INK RGB(25,49,73)
#define MUTED RGB(71,95,116)
#define PAPER RGB(241,245,249)
#define RULE RGB(211,224,234)
#define WHITE RGB(255,255,255)
enum { PICK=11,TEMP,VIEW,ACT,STOP,LIST,DETAIL };
typedef struct {
    HWND win,pick,temp,view,act,stop,list,detail;
    HFONT body,bold,title,small;
    HBRUSH paper;
    HANDLE worker;
    Scan scan;
    size_t *map;
    int rows;
    bool all,has,acting,closing;
    wchar_t status[320];
} Ui;
static Ui u;

static void fill(HDC dc,RECT r,COLORREF color){
    SetDCBrushColor(dc,color);
    FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
}
static void label(HDC dc,HFONT font,COLORREF color,RECT r,const wchar_t *s,UINT flags){
    SelectObject(dc,font);
    SetTextColor(dc,color);SetBkMode(dc,TRANSPARENT);
    DrawTextW(dc,s,-1,&r,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|flags);
}
static void number(wchar_t *out,uint64_t x){
    static const wchar_t *suffix[]={L"B",L"KiB",L"MiB",L"GiB",L"TiB",L"PiB"};
    double n=(double)x;int unit=0;
    while(n>=1024 && unit<5){unit++;n/=1024;}
    if(unit) StringCchPrintfW(out,40,L"%.2f %s",n,suffix[unit]);
    else StringCchPrintfW(out,40,L"%llu B",x);
}
static void date_text(wchar_t *out,uint64_t value){
    FILETIME utc={(DWORD)value,(DWORD)(value>>32)},local;SYSTEMTIME st;
    if(FileTimeToLocalFileTime(&utc,&local)&&FileTimeToSystemTime(&local,&st))
        StringCchPrintfW(out,40,L"%02u/%02u/%04u",st.wDay,st.wMonth,st.wYear);
    else StringCchCopyW(out,40,L"—");
}
static void draw_header(HDC dc,int w){
    fill(dc,(RECT){0,0,w,89},NAVY);
    HPEN grid=CreatePen(PS_SOLID,1,RGB(27,54,81));
    HGDIOBJ old=SelectObject(dc,grid);
    for(int x=w-440;x<w;x+=22){MoveToEx(dc,x,0,NULL);LineTo(dc,x,89);}
    for(int y=0;y<89;y+=22){MoveToEx(dc,w-440,y,NULL);LineTo(dc,w,y);}
    SelectObject(dc,old);DeleteObject(grid);
    fill(dc,(RECT){24,21,28,68},JADE);
    label(dc,u.small,JADE,(RECT){42,14,460,37},L"3DS ARCHITECTS     /     UTILIDADES",DT_LEFT);
    label(dc,u.title,WHITE,(RECT){40,34,520,76},L"Workspace Cleanup",DT_LEFT);
    const wchar_t *mode=WC_ENABLE_RECYCLE?L"VALIDACIÓN MANUAL":L"SOLO LECTURA";
    fill(dc,(RECT){w-212,24,w-24,65},RGB(20,63,79));
    label(dc,u.bold,JADE,(RECT){w-212,24,w-24,65},mode,DT_CENTER);
}
static void draw(HWND hwnd){
    PAINTSTRUCT ps; HDC dc=BeginPaint(hwnd,&ps);
    RECT rect; GetClientRect(hwnd,&rect); int w=rect.right,h=rect.bottom;
    fill(dc,rect,PAPER);draw_header(dc,w);
    label(dc,u.body,MUTED,(RECT){420,102,w-24,145},
        L"Proyecto: copias SHA-256   /   Temp: 14 días o más",DT_RIGHT|DT_END_ELLIPSIS);
    label(dc,u.bold,INK,(RECT){24,149,w-24,177},
        u.scan.scope.root[0]?u.scan.scope.root:L"Elegí una carpeta de proyecto local o revisá los temporales de tu usuario.",
        DT_PATH_ELLIPSIS);
    wchar_t values[4][40]={{0}};
    const wchar_t *headers[]={L"Archivos",L"Tamaño lógico",L"Para revisar",L"Tamaño en revisión"};
    if(u.has){
        StringCchPrintfW(values[0],40,L"%llu",u.scan.count);
        number(values[1],u.scan.logical);
        StringCchPrintfW(values[2],40,L"%llu",u.scan.candidates);
        number(values[3],u.scan.potential);
    }
    int span=(w-48)/4;
    fill(dc,(RECT){24,188,w-24,254},WHITE);
    for(int i=0;i<4;i++){
        int x=24+i*span;
        fill(dc,(RECT){x,188,x+(i==2?3:1),254},i==2?BLUE:RULE);
        label(dc,u.small,MUTED,(RECT){x+16,194,x+span-2,216},headers[i],DT_LEFT);
        label(dc,u.bold,i==2?BLUE:INK,(RECT){x+16,217,x+span-2,248},u.has?values[i]:L"—",DT_LEFT);
    }
    label(dc,u.body,INK,(RECT){24,261,w-205,300},u.status,DT_END_ELLIPSIS);
    label(dc,u.small,MUTED,(RECT){24,h-151,w-24,h-129},
          L"DETALLE DE LA SELECCIÓN",DT_LEFT);
    label(dc,u.body,MUTED,(RECT){24,h-52,w-260,h-13},
          WC_ENABLE_RECYCLE?L"Confirmá solo si la copia no es un vínculo de otro proyecto.":
          L"Vista previa local. No se mueve ningún archivo ni se libera espacio.",DT_END_ELLIPSIS);
    EndPaint(hwnd,&ps);
}
static void draw_button(DRAWITEMSTRUCT *d){
    bool disabled=d->itemState&ODS_DISABLED, down=d->itemState&ODS_SELECTED;
    bool primary=d->CtlID==PICK || d->CtlID==ACT;
    wchar_t caption[64];
    GetWindowTextW(d->hwndItem,caption,ARRAYSIZE(caption));
    RECT r=d->rcItem;
    fill(d->hDC,r,disabled?RULE:down?NAVY:primary?BLUE:WHITE);
    label(d->hDC,u.bold,disabled?MUTED:(down||primary)?WHITE:INK,r,caption,DT_CENTER);
    if(d->itemState&ODS_FOCUS){InflateRect(&r,-4,-4);DrawFocusRect(d->hDC,&r);}
}
static void layout(int w,int h){
    if(!u.list)return;
    MoveWindow(u.pick,24,104,197,39,TRUE);
    MoveWindow(u.temp,231,104,180,39,TRUE);
    MoveWindow(u.view,w-200,265,176,31,TRUE);
    MoveWindow(u.stop,w-200,265,176,31,TRUE);
    MoveWindow(u.list,24,304,w-48,h-461,TRUE);
    ListView_SetColumnWidth(u.list,1,w-443);
    MoveWindow(u.detail,24,h-126,w-48,67,TRUE);
    MoveWindow(u.act,w-246,h-51,222,38,TRUE);
}
static void controls(void){
    bool idle=!u.worker&&!u.acting;
    EnableWindow(u.pick,idle);EnableWindow(u.temp,idle);
    EnableWindow(u.view,idle&&u.has&&!u.scan.scope.temp);
    ShowWindow(u.view,u.worker?SW_HIDE:SW_SHOW);
    ShowWindow(u.stop,u.worker?SW_SHOW:SW_HIDE);
    EnableWindow(u.stop,u.worker!=NULL);
    EnableWindow(u.act,FALSE);
    InvalidateRect(u.win,NULL,FALSE);
}
static size_t selected(void){
    int i=ListView_GetNextItem(u.list,-1,LVNI_SELECTED);
    return u.has&&u.map&&i>=0&&i<u.rows?u.map[i]:SIZE_MAX;
}
static const wchar_t *role(const Record *r){
    if(r->candidate) return u.scan.scope.temp?L"Temporal":L"Duplicado";
    if(r->keeper||r->protected_copy) return L"Protegido";
    return L"Inventario";
}
static void details(void){
    size_t i=selected();
    if(i==SIZE_MAX){
        SetWindowTextW(u.detail,u.has?(u.rows?L"Elegí una fila para revisar las rutas completas y el SHA-256.":
            L"No hay candidatos en esta vista."):L"Los resultados se revisan de forma individual. Una copia idéntica puede estar vinculada a otro archivo.");
        EnableWindow(u.act,FALSE);
        return;
    }
    Record *r=u.scan.files+i;
    wchar_t text[1050],sha[65]=L"No calculado";
    if(r->hashed) hex_sha(r,sha);
    const wchar_t *info=r->candidate?(u.scan.scope.temp?
        L"Temporal directo del usuario. Creación, cambio y escritura de hace al menos 14 días.":
        u.scan.files[r->survivor].path):
        r->keeper||r->protected_copy?L"Esta copia se conserva.":L"Solo inventario.";
    StringCchPrintfW(text,ARRAYSIZE(text),L"%s: %s\r\n%s%s\r\nSHA-256: %s",
                     role(r),r->path,r->candidate&&!u.scan.scope.temp?L"Se conserva: ":L"",info,sha);
    SetWindowTextW(u.detail,text);
    EnableWindow(u.act,WC_ENABLE_RECYCLE&&r->candidate&&!u.acting&&!u.worker&&!u.scan.errors);
}
static void refresh(void){
    ListView_SetItemState(u.list,-1,0,LVIS_SELECTED|LVIS_FOCUSED);
    ListView_SetItemCount(u.list,0);
    u.rows=0;
    if(u.has && u.map){
        for(size_t i=0;i<u.scan.count;i++){
            Record *r=u.scan.files+i;
            if(u.all||r->keeper||r->candidate) u.map[u.rows++]=i;
        }
    }
    SetWindowTextW(u.view,u.all?L"Ver coincidencias":L"Ver inventario");
    ListView_SetItemCount(u.list,u.rows);
    InvalidateRect(u.list,NULL,TRUE);
    controls();details();
}
static void notify(NMHDR *nm){
    if(nm->hwndFrom!=u.list)return;
    if(nm->code==LVN_ITEMCHANGED){details();return;}
    if(nm->code!=LVN_GETDISPINFOW || !u.has || !u.map)return;
    LVITEMW *cell=&((NMLVDISPINFOW*)nm)->item;
    if(!(cell->mask&LVIF_TEXT) || cell->iItem<0 || cell->iItem>=u.rows)return;
    Record *r=u.scan.files+u.map[cell->iItem];
    wchar_t text[40]; const wchar_t *s=text;
    switch(cell->iSubItem){
        case 0:s=role(r);break;
        case 1:s=r->path+wcslen(u.scan.scope.root)+1;break;
        case 2:number(text,r->bytes);break;
        case 3:date_text(text,r->modified);break;
        default:return;
    }
    if(cell->pszText && cell->cchTextMax>0) StringCchCopyW(cell->pszText,cell->cchTextMax,s);
}
static bool pick(wchar_t *path){
    IFileOpenDialog *dialog=NULL; IShellItem *folder=NULL; PWSTR p=NULL; bool ok=false;
    if(CoCreateInstance(&CLSID_FileOpenDialog,NULL,CLSCTX_INPROC_SERVER,&IID_IFileOpenDialog,(void**)&dialog)!=S_OK)return false;
    if(IFileOpenDialog_SetOptions(dialog,FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|
        FOS_DONTADDTORECENT|FOS_NOCHANGEDIR|FOS_NODEREFERENCELINKS)==S_OK &&
       IFileOpenDialog_SetTitle(dialog,L"Elegí una carpeta de proyecto en un disco local NTFS")==S_OK &&
       IFileOpenDialog_Show(dialog,u.win)==S_OK && IFileOpenDialog_GetResult(dialog,&folder)==S_OK &&
       IShellItem_GetDisplayName(folder,SIGDN_FILESYSPATH,&p)==S_OK && p){
        ok=SUCCEEDED(StringCchCopyW(path,WC_PATH,p));
        if(!ok)MessageBoxW(u.win,L"Ruta demasiado larga para la verificación segura.",TITLE,MB_ICONWARNING);
    }
    CoTaskMemFree(p);
    if(folder) IShellItem_Release(folder);
    IFileOpenDialog_Release(dialog);return ok;
}
static DWORD WINAPI background(void *p){scan_files((Scan*)p);return 0;}
static void clear_results(void){
    u.has=false;u.all=false;
    free(u.map);u.map=NULL;
    free_scan(&u.scan);refresh();
}
static void start(bool temp){
    wchar_t path[WC_PATH]={0};
    if(u.acting||u.worker||(!temp&&!pick(path)))return;
    Scope s;
    if(!init_scope(&s,temp?NULL:path)){
        MessageBoxW(u.win,temp?
            L"No se pudo verificar que la carpeta temporal coincida con LocalAppData\\Temp en un volumen NTFS local.":
            L"Elegí una subcarpeta de proyecto local NTFS. No se admiten raíces, descargas, enlaces, nube, carpetas del sistema ni rutas que no se puedan verificar.",
            TITLE,MB_ICONWARNING);return;
    }
    clear_results();u.scan.scope=s;
    StringCchCopyW(u.status,ARRAYSIZE(u.status),L"Analizando archivos locales…");
    if(SetTimer(u.win,1,200,NULL)) u.worker=CreateThread(NULL,0,background,&u.scan,0,NULL);
    if(!u.worker){
        KillTimer(u.win,1);
        StringCchCopyW(u.status,ARRAYSIZE(u.status),L"No se pudo iniciar el análisis.");
    }
    controls();
}
static void tick(void){
    if(!u.worker)return;
    if(WaitForSingleObject(u.worker,0)!=WAIT_OBJECT_0){
        StringCchPrintfW(u.status,ARRAYSIZE(u.status),L"Analizando y verificando SHA-256   /   %ld entradas",
                         InterlockedCompareExchange(&u.scan.visited,0,0));
        RECT r={24,261,720,301};InvalidateRect(u.win,&r,FALSE);return;
    }
    CloseHandle(u.worker);u.worker=NULL;KillTimer(u.win,1);
    if(u.closing){DestroyWindow(u.win);return;}
    if(u.scan.cancel || u.scan.refused){
        StringCchCopyW(u.status,ARRAYSIZE(u.status),u.scan.cancel?L"Análisis cancelado.":L"La carpeta cambió o no se pudo comprobar.");
        clear_results();return;
    }
    if(u.scan.count && !(u.map=malloc(u.scan.count*sizeof(*u.map)))){
        StringCchCopyW(u.status,ARRAYSIZE(u.status),L"Memoria insuficiente. Elegí una carpeta más pequeña.");
        clear_results();return;
    }
    u.has=true;
    u.all=!u.scan.candidates&&!u.scan.scope.temp;
    StringCchPrintfW(u.status,ARRAYSIZE(u.status),L"%s   /   %llu exclusiones   /   %llu errores",
        u.scan.stopped?L"Límite de 100 000 entradas":u.scan.errors?L"Informe parcial":
        u.scan.scope.temp?L"Temporales verificados":L"Inventario local",
        u.scan.omitted,u.scan.errors);
    refresh();
}
static void act(void){
    size_t i=selected();
    if(!WC_ENABLE_RECYCLE || u.acting || u.worker || i==SIZE_MAX || u.scan.errors)return;
    Record *r=u.scan.files+i;
    if(!r->candidate)return;
    wchar_t msg[1110],size[40];
    number(size,r->bytes);
    StringCchPrintfW(msg,ARRAYSIZE(msg),
        L"¿Enviar únicamente este archivo (%s) a la Papelera?\n\n%s\n\n%s%s\n\nRevisá posibles vínculos. Si Windows ofrece eliminar definitivamente, cancelá.",
        size,r->path,u.scan.scope.temp?L"Temporal de al menos 14 días.":L"Se conserva:\n",
        u.scan.scope.temp?L"":u.scan.files[r->survivor].path);
    u.acting=true;controls();
    if(MessageBoxW(u.win,msg,TITLE,MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)==IDYES){
        ActionResult result=recycle_one(u.win,&u.scan,i);
        const wchar_t *status=result==RECYCLED?L"Envío a la Papelera verificado.":
            result==BLOCKED?L"Acción bloqueada. No se pudo garantizar la identidad o la capacidad de la Papelera.":
            L"Resultado no verificado. Revisá la ruta original y la Papelera antes de continuar.";
        StringCchCopyW(u.status,ARRAYSIZE(u.status),status);
        MessageBoxW(u.win,status,TITLE,result==RECYCLED?MB_ICONINFORMATION:MB_ICONWARNING);
        clear_results();
    }
    u.acting=false;controls();details();
}
static HFONT font(int size,int weight){
    return CreateFontW(-size,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
}
static HWND add(const wchar_t *type,const wchar_t *caption,DWORD style,int id){
    HWND c=CreateWindowExW(0,type,caption,WS_VISIBLE|WS_CHILD|WS_TABSTOP|style,0,0,0,0,
                           u.win,(HMENU)(INT_PTR)id,GetModuleHandleW(NULL),NULL);
    SendMessageW(c,WM_SETFONT,(WPARAM)u.body,FALSE);return c;
}
static bool init(HWND w){
    u.win=w;
    u.paper=CreateSolidBrush(PAPER);
    u.body=font(15,FW_NORMAL);u.bold=font(16,FW_SEMIBOLD);
    u.small=font(13,FW_SEMIBOLD);u.title=font(29,FW_SEMIBOLD);
    u.pick=add(L"BUTTON",L"Elegir proyecto",BS_OWNERDRAW,PICK);
    u.temp=add(L"BUTTON",L"Revisar Temp",BS_OWNERDRAW,TEMP);
    u.view=add(L"BUTTON",L"Ver inventario",BS_OWNERDRAW,VIEW);
    u.stop=add(L"BUTTON",L"Cancelar",BS_OWNERDRAW,STOP);
    u.list=add(WC_LISTVIEWW,L"",LVS_REPORT|LVS_OWNERDATA|LVS_SINGLESEL|LVS_SHOWSELALWAYS|LVS_NOSORTHEADER,LIST);
    u.detail=add(L"EDIT",L"",ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL,DETAIL);
    u.act=add(L"BUTTON",WC_ENABLE_RECYCLE?L"Enviar a Papelera…":L"Papelera desactivada",BS_OWNERDRAW,ACT);
    if(!u.list||!u.detail||!u.pick||!u.temp||!u.act||!u.view||!u.stop)return false;
    ListView_SetExtendedListViewStyle(u.list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_LABELTIP);
    ListView_SetTextColor(u.list,INK);
    wchar_t *titles[]={L"Estado",L"Ruta relativa",L"Tamaño",L"Modificado"};
    int widths[]={122,460,134,116};
    for(int i=0;i<4;i++){
        LVCOLUMNW col={.mask=LVCF_WIDTH|LVCF_TEXT|LVCF_FMT,.fmt=i==2?LVCFMT_RIGHT:LVCFMT_LEFT,
                       .cx=widths[i],.pszText=titles[i]};
        if(ListView_InsertColumn(u.list,i,&col)<0)return false;
    }
    StringCchCopyW(u.status,ARRAYSIZE(u.status),L"Sin análisis   /   No se escanea el disco completo.");
    refresh();return true;
}
static LRESULT CALLBACK window_proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
    switch(msg){
    case WM_CREATE:return init(hwnd)?0:-1;
    case WM_GETMINMAXINFO:((MINMAXINFO*)lp)->ptMinTrackSize=(POINT){880,630};return 0;
    case WM_SIZE:if(wp!=SIZE_MINIMIZED)layout(LOWORD(lp),HIWORD(lp));return 0;
    case WM_PAINT:draw(hwnd);return 0;
    case WM_ERASEBKGND:return 1;
    case WM_DRAWITEM:draw_button((DRAWITEMSTRUCT*)lp);return TRUE;
    case WM_CTLCOLORSTATIC:
        SetTextColor((HDC)wp,INK);SetBkColor((HDC)wp,PAPER);return (LRESULT)u.paper;
    case WM_NOTIFY:notify((NMHDR*)lp);return 0;
    case WM_TIMER:tick();return 0;
    case WM_COMMAND:
        if(HIWORD(wp)!=BN_CLICKED || !lp || u.acting)return 0;
        switch(LOWORD(wp)){
        case PICK:start(false);break;
        case TEMP:start(true);break;
        case VIEW:if(u.has&&!u.worker){u.all=!u.all;refresh();}break;
        case STOP:InterlockedExchange(&u.scan.cancel,1);EnableWindow(u.stop,FALSE);break;
        case ACT:act();break;
        }
        return 0;
    case WM_CLOSE:
        if(u.acting)return 0;
        if(u.worker){u.closing=true;InterlockedExchange(&u.scan.cancel,1);return 0;}
        DestroyWindow(hwnd);return 0;
    case WM_DESTROY:
        if(u.worker){InterlockedExchange(&u.scan.cancel,1);WaitForSingleObject(u.worker,INFINITE);CloseHandle(u.worker);}
        free(u.map); free_scan(&u.scan);
        DeleteObject(u.body);DeleteObject(u.bold);DeleteObject(u.title);DeleteObject(u.small);DeleteObject(u.paper);
        PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
int launch_gui(HINSTANCE instance,int show){
    HICON icon=LoadIconW(instance,MAKEINTRESOURCEW(101));if(!icon)icon=LoadIconW(NULL,IDI_APPLICATION);
    WNDCLASSW c={.style=CS_HREDRAW|CS_VREDRAW,.lpfnWndProc=window_proc,.hInstance=instance,
        .hIcon=icon,.hCursor=LoadCursorW(NULL,IDC_ARROW),.lpszClassName=L"ThreeDS.WorkspaceCleanup"};
    if(!RegisterClassW(&c))return 1;
    RECT area;
    if(!SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0)) area=(RECT){0,0,1100,768};
    int w=min(1120,area.right-area.left),h=min(800,area.bottom-area.top);
    HWND hwnd=CreateWindowExW(0,c.lpszClassName,TITLE L"  /  0.2.0-alpha.1",
        WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,area.left+(area.right-area.left-w)/2,
        area.top+(area.bottom-area.top-h)/2,w,h,NULL,NULL,instance,NULL);
    if(!hwnd)return 1;
    ShowWindow(hwnd,show);UpdateWindow(hwnd);
    MSG msg;
    while(GetMessageW(&msg,NULL,0,0)>0){
        if(!IsDialogMessageW(hwnd,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}
    }
    return 0;
}
