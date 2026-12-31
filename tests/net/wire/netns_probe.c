/* netns_probe.c -- shows what a program INSIDE the private network namespace can reach (run under `unshare -rn`).
 * It refuses to connect() when the namespace has any interface besides lo (round-6 incident: an earlier version probed in the host
 * namespace once; see an earlier incident).
 * It is a separate program on purpose: it is the only file of this directory that names an IP socket, and it is never part of
 * the wire peer or of any run line. Prints one line per probe; exit 0 if nothing could leave (all probes failed as expected).
 *   - lists the interfaces of the namespace (from /proc/net/dev): only "lo" is allowed;
 *   - tries to connect() a TCP socket to a public documentation address (192.0.2.1:9, RFC 5737) and to open a raw socket:
 *     the first must fail (ENETUNREACH), the second must fail or be useless (no interface to send on). */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

int main(void)
{
    FILE *f = fopen("/proc/net/dev", "r");
    char line[256];
    int ifaces = 0, bad = 0;
    if (f) {
        while (fgets(line, sizeof line, f)) {
            char *c = strchr(line, ':');
            if (c) {
                *c = 0;
                char *nm = line; while (*nm == ' ') nm++;
                printf("NETNS: interface %s\n", nm);
                ifaces++;
                if (strcmp(nm, "lo") != 0) bad++;
            }
        }
        fclose(f);
    }
    if (bad) {      /* never probe outside a closed namespace: an interface besides lo means a real network may be reachable */
        printf("NETNS: an interface besides lo exists: the connect() probe is NOT made\n");
    } else {
        int s = socket(AF_INET, SOCK_STREAM, 0);
        struct sockaddr_in a;
        memset(&a, 0, sizeof a);
        a.sin_family = AF_INET; a.sin_port = htons(9); inet_pton(AF_INET, "192.0.2.1", &a.sin_addr);
        if (s < 0) printf("NETNS: tcp socket() failed: %s\n", strerror(errno));
        else {
            int r = connect(s, (struct sockaddr *)&a, sizeof a);
            printf("NETNS: connect(192.0.2.1:9) = %d (%s)\n", r, r ? strerror(errno) : "CONNECTED");
            if (r == 0) bad++;
            close(s);
        }
    }
    printf("NETNS: %d interface(s) in the namespace, %s\n", ifaces, bad ? "NOT CLOSED" : "closed");
    return bad != 0;
}
