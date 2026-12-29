/** @file world_archive.c
 * Disk-backed immutable records for inactive keepers. Map only after a
 * successful write. Refcounts are managed by the world's main thread, the
 * same way it owns heap-backed records read concurrently by freeze jobs. */
#include "world_archive.h"
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

struct WorldArchive {
    uint8_t *view;
    uint32_t size, refs;
};

static void *map_copy(const uint8_t *data, uint32_t size)
{
#ifdef _WIN32
    WCHAR path[MAX_PATH+1], file[MAX_PATH+1];
    DWORD n = GetTempPathW(MAX_PATH+1,path);
    if (!n || n >= MAX_PATH-14 || !GetTempFileNameW(path,L"ekc",0,file)) return NULL;
    HANDLE f = CreateFileW(file,GENERIC_READ|GENERIC_WRITE,0,NULL,TRUNCATE_EXISTING,
        FILE_ATTRIBUTE_NORMAL|FILE_FLAG_DELETE_ON_CLOSE,NULL);
    if (f == INVALID_HANDLE_VALUE) { DeleteFileW(file); return NULL; }
    void *view = NULL;
    DWORD written = 0;
    if (WriteFile(f,data,size,&written,NULL) && written == size && FlushFileBuffers(f))
    {
        HANDLE map = CreateFileMappingW(f,NULL,PAGE_READONLY,0,0,NULL);
        if (map)
        {
            view = MapViewOfFile(map,FILE_MAP_READ,0,0,size);
            CloseHandle(map);
        }
    }
    CloseHandle(f);
    return view;
#else
    FILE *f = tmpfile();
    if (!f) return NULL;
    void *view = MAP_FAILED;
    if (fwrite(data,1,size,f) == size && fflush(f) == 0)
        view = mmap(NULL,size,PROT_READ,MAP_PRIVATE,fileno(f),0);
    fclose(f);
    return view == MAP_FAILED ? NULL : view;
#endif
}

struct WorldArchive *world_archive_create(const uint8_t *data, uint32_t size)
{
    struct WorldArchive *a = calloc(1,sizeof(*a));
    if (!a) return NULL;
    a->view = map_copy(data,size);
    if (!a->view) { free(a); return NULL; }
    a->size = size;
    a->refs = 1;
    return a;
}

uint8_t *world_archive_retain(struct WorldArchive *a, uint32_t offset)
{
    a->refs++;
    return a->view + offset;
}

void world_archive_release(struct WorldArchive *a)
{
    if (--a->refs) return;
#ifdef _WIN32
    UnmapViewOfFile(a->view);
#else
    munmap(a->view,a->size);
#endif
    free(a);
}
