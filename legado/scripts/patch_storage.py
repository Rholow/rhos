"""One-off source patch: persistent data through an ext4 image file on the FAT32 card (loop device)."""
import io
p = "/mnt/c/SGO_Work/sgo-os/src/init.c"
s = io.open(p, encoding="utf-8").read()
a = s.index("static void setup_storage(void)")
b = s.index("/* Optional compressed RAM swap.")
new = r'''static int loop_fd = -1;

/* Attaches an image file to /dev/loop0 and mounts it as the data volume. */
static int mount_image(const char *image)
{
    int img = open(image, O_RDWR | O_CLOEXEC);
    if (img < 0) { say("imagem de dados %s: %s", image, strerror(errno)); return -1; }
    if (access("/dev/loop0", F_OK)) mknod("/dev/loop0", S_IFBLK | 0600, makedev(7, 0));
    loop_fd = open("/dev/loop0", O_RDWR | O_CLOEXEC);
    if (loop_fd < 0 || ioctl(loop_fd, LOOP_SET_FD, img)) {
        say("dispositivo de loop indisponível: %s", strerror(errno));
        if (loop_fd >= 0) { close(loop_fd); loop_fd = -1; }
        close(img);
        return -1;
    }
    close(img);
    if (mount("/dev/loop0", DATA, "ext4", MS_NOATIME | MS_NODEV | MS_NOSUID, "errors=remount-ro")) {
        say("imagem de dados não montou como ext4: %s", strerror(errno));
        ioctl(loop_fd, LOOP_CLR_FD, 0); close(loop_fd); loop_fd = -1;
        return -1;
    }
    return 0;
}

static void setup_storage(void)
{
    char dev[96], sd[96] = "/dev/mmcblk0p1", image[160] = "/sgo/sd/sgo/data.img";
    static const char *types[] = { "ext4", "f2fs", 0 }, *sdtypes[] = { "vfat", "exfat", "ext4", "ntfs", 0 };
    int persistent = 0, sd_ok = 0;
    mkdir("/sgo", 0755); mkdir(DATA, 0755); mkdir("/sgo/sd", 0755);
    /* The removable card is mounted read-only unless it carries the SGO data image. */
    arg("sgo.sd", sd, sizeof sd);
    if (!wait_for(sd, 30)) {
        for (int i = 0; sdtypes[i] && !sd_ok; ++i)
            if (!mount(sd, "/sgo/sd", sdtypes[i], MS_RDONLY | MS_NODEV | MS_NOSUID | MS_NOEXEC, "")) { sd_ok = 1; say("cartão %s montado (%s)", sd, sdtypes[i]); status("sd_fs", sdtypes[i]); }
        if (!sd_ok) { say("cartão %s: sistema de arquivos não suportado por este kernel", sd); status("sd_fs", "nao-suportado"); }
    } else status("sd_fs", "ausente");
    if (arg("sgo.data", dev, sizeof dev)) {
        if (wait_for(dev, 50)) say("dispositivo de dados %s não apareceu", dev);
        else for (int i = 0; types[i] && !persistent; ++i)
            if (!mount(dev, DATA, types[i], MS_NOATIME | MS_NODEV | MS_NOSUID, "")) { persistent = 1; say("dados persistentes: %s (%s)", dev, types[i]); status("data_dev", dev); status("data_fs", types[i]); }
        if (!persistent) say("não foi possível montar %s", dev);
    }
    if (!persistent && sd_ok && !access(image, F_OK)) {
        if (mount(sd, "/sgo/sd", 0, MS_REMOUNT | MS_NOATIME | MS_NODEV | MS_NOSUID | MS_NOEXEC, "")) say("cartão não pôde ser remontado para escrita: %s", strerror(errno));
        else if (!mount_image(image)) { persistent = 1; say("dados persistentes: imagem ext4 no cartão (sgo/data.img)"); status("data_dev", "cartao sgo/data.img"); status("data_fs", "ext4"); }
        else mount(sd, "/sgo/sd", 0, MS_REMOUNT | MS_RDONLY | MS_NODEV | MS_NOSUID | MS_NOEXEC, "");
    }
    if (!persistent) { say("sem volume de dados; usando memória (volátil)"); mnt("tmpfs", DATA, "tmpfs", MS_NODEV | MS_NOSUID, "size=256m,mode=0755"); }
    status("storage", persistent ? "persistente" : "volatil");
}

'''
s = s[:a] + new + s[b:]
pairs = [
 ("#include <sys/mount.h>", "#include <linux/loop.h>\n#include <sys/ioctl.h>\n#include <sys/mount.h>\n#include <sys/sysmacros.h>"),
 ('    umount2("/sgo/sd", MNT_DETACH);\n    if (umount("/sgo/data")) umount2("/sgo/data", MNT_DETACH);\n    sync();',
  '    if (umount("/sgo/data")) { mount(0, "/sgo/data", 0, MS_REMOUNT | MS_RDONLY, ""); umount2("/sgo/data", MNT_DETACH); }\n    if (loop_fd >= 0) { ioctl(loop_fd, LOOP_CLR_FD, 0); close(loop_fd); }\n    sync();\n    if (umount("/sgo/sd")) { mount(0, "/sgo/sd", 0, MS_REMOUNT | MS_RDONLY, ""); umount2("/sgo/sd", MNT_DETACH); }\n    sync();'),
]
for x, y in pairs:
    assert s.count(x) == 1, x
    s = s.replace(x, y)
io.open(p, "w", encoding="utf-8", newline="\n").write(s)
u = "/mnt/c/SGO_Work/sgo-os/src/ui.c"
t = io.open(u, encoding="utf-8").read()
for x, y in [('"Cartão microSD (somente leitura)"', '"Cartão microSD"'), ('snprintf(v, sizeof v, "persistente em %s"', 'snprintf(v, sizeof v, "persistente: %s"')]:
    assert t.count(x) == 1, x
    t = t.replace(x, y)
io.open(u, "w", encoding="utf-8", newline="\n").write(t)
print("patch storage ok")
