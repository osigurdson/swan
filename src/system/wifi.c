#include "swan-system.h"
#include <linux/genetlink.h>
#include <linux/netlink.h>
#include <linux/nl80211.h>
#include <net/if.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

/* The kernel's nl80211, over generic netlink. The older ioctls don't work with
 * Wi-Fi 7 cards. */

enum { WIFI_BUFFER = 16384 };

struct wifi_attributes {
    const char *at;
    size_t left;
};

/* The first one of this type, or an empty one. */
static struct wifi_attributes wifi_find(struct wifi_attributes in, int type) {
    struct nlattr a;
    while (in.left >= NLA_HDRLEN) {
        memcpy(&a, in.at, sizeof a);
        if (a.nla_len < NLA_HDRLEN || a.nla_len > in.left)
            break;
        if ((a.nla_type & NLA_TYPE_MASK) == type)
            return (struct wifi_attributes){ in.at + NLA_HDRLEN,
                                             a.nla_len - NLA_HDRLEN };
        size_t step = NLA_ALIGN(a.nla_len);
        if (step >= in.left)
            break;
        in.at += step;
        in.left -= step;
    }
    return (struct wifi_attributes){ NULL, 0 };
}

/* Ask with one attribute, and return those of the first answer. */
static struct wifi_attributes wifi_ask(int fd, int family, int command,
                                       int flags, int type, const void *value,
                                       size_t size, char *buffer) {
    const struct wifi_attributes none = { NULL, 0 };
    struct {
        struct nlmsghdr header;
        struct genlmsghdr command;
        struct nlattr attribute;
        char value[16];
    } ask = {
        .header = { .nlmsg_type = (unsigned short)family,
                    .nlmsg_flags = (unsigned short)(NLM_F_REQUEST | flags) },
        .command = { .cmd = (unsigned char)command, .version = 1 },
        .attribute = { .nla_len = (unsigned short)(NLA_HDRLEN + size),
                       .nla_type = (unsigned short)type },
    };
    memcpy(ask.value, value, size);
    ask.header.nlmsg_len =
        (unsigned)(offsetof(__typeof__(ask), value) + NLA_ALIGN(size));
    if (send(fd, &ask, ask.header.nlmsg_len, 0) < 0)
        return none;
    ssize_t got = recv(fd, buffer, WIFI_BUFFER, 0);
    struct nlmsghdr header;
    if (got < (ssize_t)(NLMSG_HDRLEN + GENL_HDRLEN))
        return none;
    memcpy(&header, buffer, sizeof header);
    /* Anything else is an error, or the end of an empty list. */
    if (header.nlmsg_type != family ||
        header.nlmsg_len < NLMSG_HDRLEN + GENL_HDRLEN ||
        header.nlmsg_len > (size_t)got)
        return none;
    return (struct wifi_attributes){ buffer + NLMSG_HDRLEN + GENL_HDRLEN,
                                     header.nlmsg_len - NLMSG_HDRLEN -
                                         GENL_HDRLEN };
}

bool swansys_read_wifi(struct swansys_wifi *wifi, const char *interface_name) {
    char buffer[WIFI_BUFFER];
    unsigned index = if_nametoindex(interface_name);
    unsigned short family;
    *wifi = (struct swansys_wifi){ 0 };
    if (!index)
        return false;
    int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC);
    if (fd < 0)
        return false;
    /* It answers at once. This is only so that a bug can't stop the app. */
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &(struct timeval){ .tv_sec = 1 },
               sizeof(struct timeval));

    struct wifi_attributes a = wifi_find(
        wifi_ask(fd, GENL_ID_CTRL, CTRL_CMD_GETFAMILY, 0, CTRL_ATTR_FAMILY_NAME,
                 NL80211_GENL_NAME, sizeof NL80211_GENL_NAME, buffer),
        CTRL_ATTR_FAMILY_ID);
    if (a.left < sizeof family)
        goto done; /* no Wi-Fi in this kernel */
    memcpy(&family, a.at, sizeof family);

    a = wifi_find(wifi_ask(fd, family, NL80211_CMD_GET_INTERFACE, 0,
                           NL80211_ATTR_IFINDEX, &index, sizeof index, buffer),
                  NL80211_ATTR_SSID);
    if (!a.left || a.left >= sizeof wifi->ssid)
        goto done; /* a cable, or not connected */
    memcpy(wifi->ssid, a.at, a.left);

    /* The only station that a client has is its access point. */
    a = wifi_find(
        wifi_find(wifi_ask(fd, family, NL80211_CMD_GET_STATION, NLM_F_DUMP,
                           NL80211_ATTR_IFINDEX, &index, sizeof index, buffer),
                  NL80211_ATTR_STA_INFO),
        NL80211_STA_INFO_SIGNAL);
    if (a.left)
        wifi->dbm = *(const signed char *)a.at;
done:
    close(fd);
    return wifi->ssid[0];
}
