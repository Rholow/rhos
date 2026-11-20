/* RhOS: LD_PRELOAD for X programs in the software-video fallback (x11-app, fbdev mode).
 * The runtime's libX11 (L4T-patched) does not turn on thread safety by itself, and Mesa 25 then refuses GLX
 * ("Xlib is not thread-safe ... couldn't find RGB GLX visual"). Calling XInitThreads() before the program opens
 * its display fixes it. libX11 is looked up at run time, so programs that do not use X are not affected. */
#include <dlfcn.h>

__attribute__((constructor)) static void rhos_xthreads(void)
{
    void *x = dlopen("libX11.so.6", RTLD_NOW | RTLD_GLOBAL | RTLD_NOLOAD);
    if (!x) x = dlopen("libX11.so.6", RTLD_NOW | RTLD_GLOBAL);
    if (x) {
        int (*init)(void) = (int (*)(void))dlsym(x, "XInitThreads");
        if (init) init();
    }
}
