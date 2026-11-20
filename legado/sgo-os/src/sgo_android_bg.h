/* RhOS "Parte 2" building blocks for Android in the background (header-only, used by sgo_android.c and tests):
 *  - rhos_veth(pid): veth pair "rhos-and0" (RhOS side, 10.77.0.1/30, up) <-> "eth0" inside the network namespace of
 *    <pid> (the Android container). Android then sees a wired network (EthernetService + DHCP from RhOS' dnsmasq,
 *    NAT through whatever uplink RhOS uses: runtime script android-net), and RhOS keeps its own Wi-Fi.
 *  - rhos_freezer(pid, frozen): cgroup v1 freezer group "sgo-android" (CONFIG_CGROUP_FREEZER=y on the Switch kernel).
 * Plain netlink, no libraries. */
#ifndef SGO_ANDROID_BG_H
#define SGO_ANDROID_BG_H
#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <arpa/inet.h>
#include <linux/if_link.h>
#include <linux/if_addr.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <linux/veth.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define RHOS_VETH_HOST "rhos-and0"
#define RHOS_VETH_PEER "eth0"
#define RHOS_NET_HOST_IP "10.77.0.1"

struct rhos_nlreq { struct nlmsghdr h; union { struct ifinfomsg i; struct ifaddrmsg a; } u; char buf[512]; };

static struct rtattr *rhos_rta(struct nlmsghdr *h, int type, const void *data, int len)
{
    struct rtattr *a = (struct rtattr *)((char *)h + NLMSG_ALIGN(h->nlmsg_len));
    a->rta_type = type; a->rta_len = RTA_LENGTH(len);
    if (len) memcpy(RTA_DATA(a), data, len);
    h->nlmsg_len = NLMSG_ALIGN(h->nlmsg_len) + RTA_ALIGN(a->rta_len);
    return a;
}
static void rhos_rta_end(struct nlmsghdr *h, struct rtattr *a) { a->rta_len = (char *)h + h->nlmsg_len - (char *)a; }

static int rhos_nl_talk(struct nlmsghdr *h)
{
    int s = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_ROUTE), rc = -1;
    struct sockaddr_nl sa = { .nl_family = AF_NETLINK };
    char ans[1024];
    if (s < 0) return -1;
    h->nlmsg_flags |= NLM_F_REQUEST | NLM_F_ACK;
    if (sendto(s, h, h->nlmsg_len, 0, (struct sockaddr *)&sa, sizeof sa) >= 0) {
        ssize_t n = recv(s, ans, sizeof ans, 0);
        struct nlmsghdr *r = (struct nlmsghdr *)ans;
        if (n >= (ssize_t)sizeof *r && r->nlmsg_type == NLMSG_ERROR) {
            int e = ((struct nlmsgerr *)NLMSG_DATA(r))->error;
            if (!e) rc = 0; else errno = -e;
        }
    }
    close(s);
    return rc;
}

/* veth pair, peer moved into the netns of pid; host side gets 10.77.0.1/30 and is brought up */
static int rhos_veth(pid_t pid)
{
    struct rhos_nlreq q;
    struct rtattr *li, *data, *peer;
    struct ifinfomsg pi = { .ifi_family = AF_UNSPEC };
    unsigned int nspid = (unsigned int)pid;
    int idx;
    memset(&q, 0, sizeof q);
    q.h.nlmsg_len = NLMSG_LENGTH(sizeof(struct ifinfomsg));
    q.h.nlmsg_type = RTM_NEWLINK; q.h.nlmsg_flags = NLM_F_CREATE | NLM_F_EXCL;
    q.u.i.ifi_family = AF_UNSPEC;
    rhos_rta(&q.h, IFLA_IFNAME, RHOS_VETH_HOST, sizeof RHOS_VETH_HOST);
    li = rhos_rta(&q.h, IFLA_LINKINFO, 0, 0);
    rhos_rta(&q.h, IFLA_INFO_KIND, "veth", 4);
    data = rhos_rta(&q.h, IFLA_INFO_DATA, 0, 0);
    peer = rhos_rta(&q.h, VETH_INFO_PEER, 0, 0);
    memcpy((char *)&q.h + q.h.nlmsg_len, &pi, sizeof pi); q.h.nlmsg_len += NLMSG_ALIGN(sizeof pi);
    rhos_rta(&q.h, IFLA_IFNAME, RHOS_VETH_PEER, sizeof RHOS_VETH_PEER);
    rhos_rta(&q.h, IFLA_NET_NS_PID, &nspid, sizeof nspid);
    rhos_rta_end(&q.h, peer); rhos_rta_end(&q.h, data); rhos_rta_end(&q.h, li);
    if (rhos_nl_talk(&q.h) && errno != EEXIST) return -1;
    if (!(idx = (int)if_nametoindex(RHOS_VETH_HOST))) return -1;
    /* address 10.77.0.1/30 */
    memset(&q, 0, sizeof q);
    q.h.nlmsg_len = NLMSG_LENGTH(sizeof(struct ifaddrmsg));
    q.h.nlmsg_type = RTM_NEWADDR; q.h.nlmsg_flags = NLM_F_CREATE | NLM_F_REPLACE;
    q.u.a.ifa_family = AF_INET; q.u.a.ifa_prefixlen = 30; q.u.a.ifa_index = idx;
    { struct in_addr a; inet_pton(AF_INET, RHOS_NET_HOST_IP, &a); rhos_rta(&q.h, IFA_LOCAL, &a, 4); rhos_rta(&q.h, IFA_ADDRESS, &a, 4); }
    if (rhos_nl_talk(&q.h)) return -1;
    /* up */
    memset(&q, 0, sizeof q);
    q.h.nlmsg_len = NLMSG_LENGTH(sizeof(struct ifinfomsg));
    q.h.nlmsg_type = RTM_NEWLINK;
    q.u.i.ifi_family = AF_UNSPEC; q.u.i.ifi_index = idx; q.u.i.ifi_flags = IFF_UP; q.u.i.ifi_change = IFF_UP;
    return rhos_nl_talk(&q.h);
}

static int rhos_put(const char *p, const char *v)
{
    int fd = open(p, O_WRONLY | O_CLOEXEC), ok;
    if (fd < 0) return -1;
    ok = write(fd, v, strlen(v)) == (ssize_t)strlen(v);
    close(fd);
    return ok ? 0 : -1;
}

/* cgroup v1 freezer: base dir (default /sys/fs/cgroup/freezer), group sgo-android */
static const char *rhos_freezer_base = "/sys/fs/cgroup/freezer";
__attribute__((unused)) static int rhos_freezer_join(pid_t pid)
{
    char p[300], b[24];
    if (access(rhos_freezer_base, F_OK)) mkdir(rhos_freezer_base, 0755);
    snprintf(p, sizeof p, "%s/tasks", rhos_freezer_base);
    if (access(p, F_OK) && mount("cgroup", rhos_freezer_base, "cgroup", 0, "freezer")) return -1;
    snprintf(p, sizeof p, "%s/sgo-android", rhos_freezer_base); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/sgo-android/cgroup.procs", rhos_freezer_base);
    snprintf(b, sizeof b, "%d", (int)pid);
    return rhos_put(p, b);
}
/* frozen=1: FROZEN (waits up to 3 s for the kernel to stop every task), 0: THAWED. Returns 0 when reached. */
__attribute__((unused)) static int rhos_freezer(int frozen)
{
    char p[300], st[32] = "";
    snprintf(p, sizeof p, "%s/sgo-android/freezer.state", rhos_freezer_base);
    if (rhos_put(p, frozen ? "FROZEN" : "THAWED")) return -1;
    for (int i = 0; i < 300; ++i) {
        int fd = open(p, O_RDONLY | O_CLOEXEC);
        ssize_t n = fd >= 0 ? read(fd, st, sizeof st - 1) : -1;
        if (fd >= 0) close(fd);
        st[n > 0 ? n : 0] = 0;
        if (!strncmp(st, frozen ? "FROZEN" : "THAWED", 6)) return 0;
        { struct timespec t = { 0, 10000000 }; nanosleep(&t, 0); }
    }
    return -1;
}
#endif
