/* Test harness: runs the real init.c storage code (data volume over device-mapper, runtimes, vendor) on the host.
 * Built for the host and run as root inside a private mount namespace by tests/test_loop_mount.sh. */
#define main init_main
#include "../src/init.c"
#undef main

int main(void)
{
    char dev[32];
    int lf, bad, r;
    mkdir("/run/sgo", 0755);
    r = mount_volume();
    printf("HARNESS mount_volume=%d\n", r);
    setup_runtimes();
    lf = loop_attach_ro("/sgo/sd/rhos/vendor.img", dev, sizeof dev);
    mkdir(VENDOR, 0755);
    bad = lf < 0 ? -1 : mount(dev, VENDOR, "ext4", MS_RDONLY | MS_NODEV | MS_NOSUID, "");
    if (lf >= 0) close(lf);
    printf("HARNESS vendor_mount=%d dev=%s\n", bad, dev);
    return 0;
}
