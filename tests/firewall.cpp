#include "../src/firewall.h"
#include <cstdlib>

static void check(bool result) {
    if (!result)
        std::abort();
}
int main() {
    const QString host = "192.0.2.3";
    const QStringList expected{"/usr/bin/ufw", "allow", "in",   "on",    "wlan0", "from", host,
                               "to",           "any",   "port", "32147", "proto", "tcp"};
    check(Firewall::arguments("wlan0", host, 32147, "tcp", false) == expected);
    auto remove = expected;
    remove.insert(1, "delete");
    check(Firewall::arguments("wlan0", host, 32147, "tcp", true) == remove);
    for (auto invalid : {"any", "0.0.0.0", "0.0.0.0/0", "192.0.2.3/24", "127.0.0.1", "224.0.0.1",
                         "::1", "192.0.2.3 extra"})
        check(Firewall::arguments("wlan0", invalid, 24831, "udp", false).isEmpty());
    check(Firewall::arguments("wlan0", host, 24831, "udp", false).last() == "udp");
    check(Firewall::arguments("wlan0", host, 22, "tcp", false).isEmpty());
    check(Firewall::arguments("wlan0", host, 65536, "tcp", false).isEmpty());
    check(Firewall::arguments("wlan0", host, 24830, "any", false).isEmpty());
    check(Firewall::arguments("--help", host, 24830, "tcp", false).isEmpty());
}
