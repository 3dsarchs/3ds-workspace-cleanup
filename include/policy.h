/* SPDX-License-Identifier: MIT */
#ifndef WC_POLICY_H
#define WC_POLICY_H
#include <stdbool.h>
#include <stdint.h>
#include <wchar.h>
#define WC_DAY (UINT64_C(86400)*10000000)
#define WC_MAX_FILE (UINT64_C(512)*1024*1024)
#define WC_AGE (14*WC_DAY)
#define WC_PATH 260
#define WC_LIMIT 100000
#define WC_DEPTH 48
typedef struct {
    wchar_t path[WC_PATH];
    uint64_t bytes, created, modified, changed, id, parent, volume;
    uint32_t attr;
    unsigned char sha[32];
    bool hashed, protected_copy, keeper, candidate;
    size_t survivor;
} Record;
bool valid_component(const wchar_t *name);
bool project_folder(const wchar_t *name);
bool protected_folder(const wchar_t *name);
bool document_name(const wchar_t *name);
bool temp_ok(const wchar_t *name, uint64_t created, uint64_t modified,
             uint64_t changed, uint64_t now);
bool same_record(const Record *a,const Record *b);
int by_size(const void *a,const void *b);
void classify(Record *records, size_t n, bool temp);
bool policy_test(void);
#endif
