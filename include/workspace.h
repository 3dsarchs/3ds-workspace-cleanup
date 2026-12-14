/* SPDX-License-Identifier: MIT */
#ifndef WC_WORKSPACE_H
#define WC_WORKSPACE_H
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define COBJMACROS
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <strsafe.h>
#include "policy.h"
#ifndef WC_ENABLE_RECYCLE
#define WC_ENABLE_RECYCLE 0
#endif
typedef struct {
    wchar_t root[WC_PATH], downloads[WC_PATH], drive[4];
    uint64_t serial, root_id;
    bool temp;
} Scope;
typedef struct {
    Scope scope;
    Record *files;
    size_t count, capacity, candidates, omitted, errors;
    uint64_t logical, potential;
    volatile LONG cancel, visited;
    bool stopped, refused;
} Scan;
typedef struct {
    HANDLE dirs[WC_DEPTH], file;
    size_t n;
    uint64_t parent;
} Guard;
typedef enum { BLOCKED, RECYCLED, UNCERTAIN } ActionResult;
bool init_scope(Scope *s,const wchar_t *project);
void scan_files(Scan *s);
void free_scan(Scan *s);
bool hash_test(void);
void hex_sha(const Record *r,wchar_t out[65]);
bool begin_guard(const Scope *s,const Record *r,Guard *g,bool candidate);
bool check_guard(const Scope *s,const Record *r,Guard *g);
void release_guard(Guard *g);
ActionResult recycle_one(HWND parent,const Scan *s,size_t index);
int launch_gui(HINSTANCE instance,int show);
#endif
