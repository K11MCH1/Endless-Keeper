/******************************************************************************/
// Endless Keeper for Android: the game's second process (2026-12-10).
/******************************************************************************/
/** @file kfxhost.c
 *     A small program, packed into the APK as libkfxhost.so (the native library folder is the one place an app may run
 *     its own programs from), that runs the game's engine without a window: the built-in server of single player
 *     (`-dedicated -builtin`, builtin_server.c) and the main menu's live background (`-attract`, front_scenery.c). On
 *     Windows and Linux both are the game's own exe started again; an Android app has no exe, so this stands in for
 *     it: it loads the libraries beside it (the engine is the one the game runs: KFX_ANDROID_ENGINE) and calls the
 *     engine's main with the arguments it was given. The working folder is the game's (the child keeps its parent's).
 *
 *     Built with the NDK's clang (android/build_kfxhost.sh): an executable, position independent, named lib*.so so
 *     the APK packer and the installer treat it as a library.
 */
/******************************************************************************/
#include <dlfcn.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <android/log.h>

#define TAG "KeeperHost"

typedef int (*KfxMain)(int argc, char **argv);

/******************************************************************************/
/* Test: KFX_HOST_STACK=<seconds>[,<times>] - the main thread's stack written to kfxhost_stack.txt (in the game's
   folder) after that many seconds, that many times a second apart (the phone gives an app no debugger of its own:
   where a windowless process hangs). Offsets are into each library: llvm-symbolizer --obj=<lib> 0x<offset>. */
#include <pthread.h>
#include <signal.h>
#include <unwind.h>

static pthread_t host_main;

static _Unwind_Reason_Code host_frame(struct _Unwind_Context *ctx, void *arg)
{
    FILE *f = (FILE *)arg;
    const uintptr_t pc = _Unwind_GetIP(ctx);
    if (pc == 0)
        return _URC_END_OF_STACK;
    Dl_info info;
    if ((dladdr((void *)pc, &info) != 0) && (info.dli_fname != NULL))
    {
        const char *name = strrchr(info.dli_fname, '/');
        fprintf(f, "  %s 0x%lx %s\n", (name != NULL) ? name + 1 : info.dli_fname, (unsigned long)(pc - (uintptr_t)info.dli_fbase),
            (info.dli_sname != NULL) ? info.dli_sname : "");
    } else
        fprintf(f, "  ? 0x%lx\n", (unsigned long)pc);
    return _URC_NO_REASON;
}

static void host_stack_signal(int sig)
{
    (void)sig;
    FILE *f = fopen("kfxhost_stack.txt", "a");
    if (f == NULL)
        return;
    fprintf(f, "stack:\n");
    _Unwind_Backtrace(host_frame, f);
    fclose(f);
}

static void *host_stack_thread(void *arg)
{
    const char *spec = (const char *)arg;
    const int secs = atoi(spec);
    const char *comma = strchr(spec, ',');
    const int times = (comma != NULL) ? atoi(comma + 1) : 1;
    sleep((unsigned)((secs > 0) ? secs : 10));
    for (int i = 0; i < ((times > 0) ? times : 1); i++)
    {
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = host_stack_signal;
        sigaction(SIGUSR2, &sa, NULL);
        pthread_kill(host_main, SIGUSR2);
        sleep(1);
    }
    return NULL;
}

static void *load(const char *dir, const char *name, int flags)
{
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    void *h = dlopen(path, flags);
    if (h == NULL)
        __android_log_print(ANDROID_LOG_ERROR, TAG, "can't load %s: %s", path, dlerror());
    return h;
}

int main(int argc, char **argv)
{
    char dir[PATH_MAX];
    const ssize_t n = readlink("/proc/self/exe", dir, sizeof(dir) - 1);
    if (n <= 0)
        return 120;
    dir[n] = '\0';
    char *slash = strrchr(dir, '/');
    if (slash == NULL)
        return 121;
    *slash = '\0';
    const char *libdir = getenv("KFX_ANDROID_LIBDIR"); /* (tests: a copy of this program run from elsewhere) */
    if ((libdir != NULL) && (libdir[0] != '\0'))
        snprintf(dir, sizeof(dir), "%s", libdir);
    setenv("KFX_ANDROID_HOST", "1", 1); /* (the engine knows it runs here: no Java, no gamepads) */
    /* the engine's libraries, by their full paths (an Android program has no library path of its own) */
    load(dir, "libc++_shared.so", RTLD_NOW | RTLD_GLOBAL);
    void *sdl = load(dir, "libSDL3.so", RTLD_NOW | RTLD_GLOBAL);
    if (sdl == NULL)
        return 122;
    /* (SDL's own main would say so; this program is that main) */
    void (*ready)(void) = (void (*)(void))dlsym(sdl, "SDL_SetMainReady");
    if (ready != NULL)
        ready();
    /* SDL on Android asks Java for whatever app metadata is not set (the package's name...), and this program has no
       Java: every value given here first */
    bool (*meta)(const char *, const char *) = (bool (*)(const char *, const char *))dlsym(sdl, "SDL_SetAppMetadataProperty");
    if (meta != NULL)
    {
        static const char *const kv[][2] = {
            {"SDL.app.metadata.name", "Endless Keeper"}, {"SDL.app.metadata.version", "1.4.0"},
            {"SDL.app.metadata.identifier", "org.keeperrecomped.endlesskeeper"}, {"SDL.app.metadata.creator", "Endless Keeper"},
            {"SDL.app.metadata.copyright", "GPL-2.0"}, {"SDL.app.metadata.url", "https://github.com/K11MCH1/Endless-Keeper"},
            {"SDL.app.metadata.type", "game"},
        };
        for (size_t i = 0; i < sizeof(kv) / sizeof(kv[0]); i++)
            meta(kv[i][0], kv[i][1]);
    }
    load(dir, "libkrdeps.so", RTLD_NOW | RTLD_GLOBAL);
    const char *engine = getenv("KFX_ANDROID_ENGINE");
    void *h = (engine != NULL) && (engine[0] != '\0') ? dlopen(engine, RTLD_NOW | RTLD_GLOBAL) : NULL;
    if (h == NULL)
        h = load(dir, "libkeeperfx.so", RTLD_NOW | RTLD_GLOBAL);
    if (h == NULL)
        return 123;
    KfxMain kfxmain = (KfxMain)dlsym(h, "kfxmain");
    if (kfxmain == NULL)
        return 124;
    /* argv[0] tells the engine where its folder is (as the app's own start does: the game folder + "/keeperfx") */
    char cwd[PATH_MAX], self[PATH_MAX + 16];
    if (getcwd(cwd, sizeof(cwd)) == NULL)
        return 125;
    snprintf(self, sizeof(self), "%s/keeperfx", cwd);
    char **args = (char **)calloc((size_t)argc + 1, sizeof(char *));
    if (args == NULL)
        return 126;
    args[0] = self;
    for (int i = 1; i < argc; i++)
        args[i] = argv[i];
    __android_log_print(ANDROID_LOG_INFO, TAG, "starting the engine in %s (%d arguments)", cwd, argc - 1);
    const char *stack = getenv("KFX_HOST_STACK");
    if ((stack != NULL) && (stack[0] != '\0'))
    {
        host_main = pthread_self();
        pthread_t t;
        if (pthread_create(&t, NULL, host_stack_thread, (void *)stack) == 0)
            pthread_detach(t);
    }
    return kfxmain(argc, args);
}
