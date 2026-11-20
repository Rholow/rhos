/* Root switch for the Android container (shared by sgo-android and init's boot self-test).
 * Android 15's init setns()-es into its own mount namespace; setns lands on the namespace root, following the
 * mounts stacked on top of it (LOOKUP_DOWN). So the container root must be stacked on "/" itself:
 *  - a chroot into a sub-directory is lost by setns (2.0.1: "Failed to bind mount /bootstrap-apex", code 129)
 *  - pivot_root is refused when the current root is the initramfs rootfs, as in RhOS (2.0.2: code 126)
 *  - MS_MOVE of the container root onto "/" + chroot(".") - what switch_root does - works in both cases.
 * Call in a process that already has its own (private) mount namespace. Returns 0 or -errno-ish -1. */
#ifndef SGO_CONTAINER_H
#define SGO_CONTAINER_H
#include <sys/mount.h>
#include <unistd.h>
static inline int sgo_container_enter(const char *root)
{
    if (chdir(root)) return -1;
    if (mount(".", "/", 0, MS_MOVE, 0)) return -2;
    if (chroot(".") || chdir("/")) return -3;
    return 0;
}
#endif
