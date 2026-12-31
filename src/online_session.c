/** Only a revocable, origin-bound session lives on disk when Remember login
 * is enabled. Use the Windows user's data protection keys, or a private file
 * on platforms with Unix permissions. No password or password-derived key. */
#include "pre_inc.h"
#include "online_client.h"
#include "config.h"
#include <SDL3/SDL.h>
#include <string.h>
#include <stdio.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "post_inc.h"

struct Remembered {
    char origin[192];
    char token[65];
};

static TbBool store(const char *path, const char *temp, const struct Remembered *session)
{
    TbBool ok = false;
#ifdef _WIN32
    DATA_BLOB raw = {sizeof(*session),(BYTE *)session}, sealed = {0};
    if (CryptProtectData(&raw,NULL,NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&sealed)) {
        ok = SDL_SaveFile(temp,sealed.pbData,sealed.cbData);
        LocalFree(sealed.pbData);
    }
#else
    int fd = open(temp,O_WRONLY|O_CREAT|O_EXCL,0600);
    if (fd < 0) return false;
    ok = write(fd,session,sizeof(*session)) == (ssize_t)sizeof(*session);
    if (close(fd)) ok = false;
#endif
    if (ok && SDL_RenamePath(temp,path)) return true;
    SDL_RemovePath(temp);
    return false;
}

static TbBool restore(const char *path, struct Remembered *session)
{
    TbBool ok = false;
#ifdef _WIN32
    BYTE buf[4096];
    SDL_IOStream *file = SDL_IOFromFile(path,"rb");
    if (!file) return false;
    size_t len = SDL_ReadIO(file,buf,sizeof(buf));
    SDL_CloseIO(file);
    DATA_BLOB sealed = {(DWORD)len,buf}, raw = {0};
    if (len && len < sizeof(buf) &&
        CryptUnprotectData(&sealed,NULL,NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&raw)) {
        ok = raw.cbData == sizeof(*session);
        if (ok) memcpy(session,raw.pbData,sizeof(*session));
        online_wipe(raw.pbData,raw.cbData);
        LocalFree(raw.pbData);
    }
#else
    int fd = open(path,O_RDONLY|O_NOFOLLOW);
    if (fd < 0) return false;
    struct stat st;
    ok = fstat(fd,&st) == 0 && S_ISREG(st.st_mode) && st.st_uid == geteuid() && !(st.st_mode & 0077) &&
        st.st_size == (off_t)sizeof(*session) && read(fd,session,sizeof(*session)) == (ssize_t)sizeof(*session);
    close(fd);
#endif
    return ok;
}

TbBool online_session_file(const char *origin, char *token, TbBool save)
{
    char path[DISKPATH_SIZE], temp[DISKPATH_SIZE];
    save_folder_file("online-session.dat",path,sizeof(path));
    save_folder_file("online-session.tmp",temp,sizeof(temp));
    if (!token) {
        if (!SDL_GetPathInfo(path,NULL)) return true;
        return SDL_RemovePath(path);
    }
    struct Remembered session = {0};
    TbBool ok;
    if (save) {
        SDL_strlcpy(session.origin,origin,sizeof(session.origin));
        SDL_strlcpy(session.token,token,sizeof(session.token));
        ok = store(path,temp,&session);
    } else {
        ok = restore(path,&session) && !session.origin[sizeof(session.origin)-1] &&
            !strcmp(session.origin,origin) && !session.token[64] && strspn(session.token,"0123456789abcdef") == 64;
        if (ok) memcpy(token,session.token,sizeof(session.token));
    }
    online_wipe(&session,sizeof(session));
    return ok;
}

/* This plain-text export is made only on the player's explicit request.
 * Never overwrite an existing file or include a password or session key. */
TbBool online_save_recovery(const char *path, const char *text)
{
    const size_t len = strlen(text);
#ifdef _WIN32
    SDL_IOStream *file = SDL_IOFromFile(path,"wbx");
    if (!file) return false;
    TbBool ok = SDL_WriteIO(file,text,len) == len;
    if (!SDL_CloseIO(file)) ok = false;
#else
#ifdef KFX_ANDROID
    /* The Android document picker creates the file and grants access by URI. */
    if (!strncmp(path,"content://",10)) return SDL_SaveFile(path,text,len);
#endif
    int fd = open(path,O_WRONLY|O_CREAT|O_EXCL,0600);
    if (fd < 0) return false;
    TbBool ok = write(fd,text,len) == (ssize_t)len;
    if (close(fd)) ok = false;
#endif
    if (!ok) SDL_RemovePath(path);
    return ok;
}
