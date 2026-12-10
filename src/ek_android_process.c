/******************************************************************************/
// Free implementation of Bullfrog's Dungeon Keeper strategy game.
/******************************************************************************/
/** @file ek_android_process.c
 *     Endless Keeper on Android: the game's second process (see ek_android_process.h).
 * @par How:
 *     posix_spawn of the app's libkfxhost.so (an Android app may run programs only from its native library folder),
 *     the arguments and environment from SDL's process properties, the standard streams to /dev/null. The engine's
 *     own path (dladdr) goes with it as KFX_ANDROID_ENGINE, and the folder SDL gives the game for its settings as
 *     KFX_ANDROID_PREFDIR: the child has no Java to ask (PlatformLinux.cpp).
 */
/******************************************************************************/
#include "pre_inc.h"
#include "ek_android_process.h"

#ifdef __ANDROID__
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "bflib_basics.h"
#include "post_inc.h"

struct EkAndroidProcess {
    pid_t pid;
    SDL_PropertiesID props;
    bool done;
    int code;
};

static bool engine_path(char *buf, size_t len)
{
    Dl_info info;
    memset(&info, 0, sizeof(info));
    if ((dladdr((const void *)&ek_android_host_exe, &info) == 0) || (info.dli_fname == NULL))
        return false;
    snprintf(buf, len, "%s", info.dli_fname);
    return (buf[0] == '/');
}

bool ek_android_host_exe(char *buf, size_t len)
{
    char engine[1024];
    if (engine_path(engine, sizeof(engine)))
    {
        char *slash = strrchr(engine, '/');
        if (slash != NULL)
        {
            *slash = '\0';
            snprintf(buf, len, "%s/libkfxhost.so", engine);
            if (access(buf, X_OK) == 0)
                return true;
        }
    }
    /* (an engine loaded from elsewhere, a test's: the host beside SDL, which is always the app's own) */
    FILE *maps = fopen("/proc/self/maps", "r");
    if (maps == NULL)
        return false;
    char line[1400];
    bool found = false;
    while (!found && (fgets(line, sizeof(line), maps) != NULL))
    {
        char *at = strstr(line, "/libSDL3.so");
        char *path = strchr(line, '/');
        if ((at == NULL) || (path == NULL) || (path > at))
            continue;
        *at = '\0';
        snprintf(buf, len, "%s/libkfxhost.so", path);
        found = (access(buf, X_OK) == 0);
    }
    fclose(maps);
    return found;
}

/** The child's environment: the one given (or this process's), with the game's folders added. */
static char **child_environment(SDL_Environment *env, char ***to_free)
{
    char **vars = SDL_GetEnvironmentVariables((env != NULL) ? env : SDL_GetEnvironment());
    *to_free = vars;
    if (vars == NULL)
        return NULL;
    int n = 0;
    while (vars[n] != NULL)
        n++;
    char **out = (char **)SDL_calloc((size_t)n + 3, sizeof(char *));
    if (out == NULL)
        return vars;
    int k = 0;
    for (int i = 0; i < n; i++)
        if ((strncmp(vars[i], "KFX_ANDROID_PREFDIR=", 20) != 0) && (strncmp(vars[i], "KFX_ANDROID_ENGINE=", 19) != 0))
            out[k++] = vars[i];
    static char prefdir[1100], engine[1100];
    char *pref = SDL_GetPrefPath("keeperfx", "keeperfx");
    if (pref != NULL)
    {
        snprintf(prefdir, sizeof(prefdir), "KFX_ANDROID_PREFDIR=%s", pref);
        SDL_free(pref);
        out[k++] = prefdir;
    }
    char path[1024];
    if (engine_path(path, sizeof(path)))
    {
        snprintf(engine, sizeof(engine), "KFX_ANDROID_ENGINE=%s", path);
        out[k++] = engine;
    }
    out[k] = NULL;
    return out;
}

SDL_Process *ek_android_create_process(SDL_PropertiesID props)
{
    const char *const *args = (const char *const *)SDL_GetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, NULL);
    if ((args == NULL) || (args[0] == NULL))
    {
        SDL_SetError("no program");
        return NULL;
    }
    SDL_Environment *env = (SDL_Environment *)SDL_GetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, NULL);
    char **vars = NULL;
    char **envp = child_environment(env, &vars);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    pid_t pid = 0;
    const int err = posix_spawn(&pid, args[0], &fa, NULL, (char *const *)args, (envp != NULL) ? envp : environ);
    posix_spawn_file_actions_destroy(&fa);
    if ((envp != NULL) && (envp != vars))
        SDL_free(envp);
    if (vars != NULL)
        SDL_free(vars);
    if (err != 0)
    {
        SDL_SetError("posix_spawn %s: %s", args[0], strerror(err));
        return NULL;
    }
    struct EkAndroidProcess *p = (struct EkAndroidProcess *)SDL_calloc(1, sizeof(*p));
    if (p == NULL)
    {
        kill(pid, SIGKILL);
        waitpid(pid, NULL, 0);
        return NULL;
    }
    p->pid = pid;
    p->props = SDL_CreateProperties();
    SDL_SetNumberProperty(p->props, SDL_PROP_PROCESS_PID_NUMBER, (Sint64)pid);
    return (SDL_Process *)p;
}

bool ek_android_wait_process(SDL_Process *process, bool block, int *exitcode)
{
    struct EkAndroidProcess *p = (struct EkAndroidProcess *)process;
    if (p == NULL)
        return false;
    if (!p->done)
    {
        int status = 0;
        pid_t r;
        do
            r = waitpid(p->pid, &status, block ? 0 : WNOHANG);
        while ((r < 0) && (errno == EINTR));
        if (r == 0)
            return false;
        p->done = true;
        if (r < 0)
            p->code = -1;
        else if (WIFEXITED(status))
            p->code = WEXITSTATUS(status);
        else if (WIFSIGNALED(status))
            p->code = -WTERMSIG(status);
        else
            p->code = -255;
    }
    if (exitcode != NULL)
        *exitcode = p->code;
    return true;
}

bool ek_android_kill_process(SDL_Process *process, bool force)
{
    struct EkAndroidProcess *p = (struct EkAndroidProcess *)process;
    if ((p == NULL) || p->done)
        return false;
    return (kill(p->pid, force ? SIGKILL : SIGTERM) == 0);
}

void ek_android_destroy_process(SDL_Process *process)
{
    struct EkAndroidProcess *p = (struct EkAndroidProcess *)process;
    if (p == NULL)
        return;
    if (p->props != 0)
        SDL_DestroyProperties(p->props);
    SDL_free(p);
}

SDL_PropertiesID ek_android_process_properties(SDL_Process *process)
{
    struct EkAndroidProcess *p = (struct EkAndroidProcess *)process;
    return (p != NULL) ? p->props : 0;
}

#else
typedef int ek_android_process_unused; /* (Windows, Linux: SDL starts the processes) */
#endif
