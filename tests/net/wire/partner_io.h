/* partner_io.h -- the POSIX side of tcp_partner (kept in its own file because lwIP's arch.h and <sys/types.h> disagree about ssize_t).
 * ONE socket family in this file: AF_UNIX datagrams (check_source.sh checks it). Test code, Linux only. */
#ifndef PARTNER_IO_H
#define PARTNER_IO_H
#include <stdint.h>
int      pio_open(const char *path);                                   /* bind an AF_UNIX datagram socket at path (an old file is removed); fd or -1 */
int      pio_recv(int fd, uint8_t *buf, unsigned cap, int timeout_ms); /* frame length; 0 timeout; -1 error */
int      pio_send(int fd, const char *to_path, const uint8_t *f, unsigned n);   /* 0 sent, -1 nobody there */
void     pio_close(int fd, const char *unlink_path);
uint64_t pio_now_ms(void);                                             /* monotonic wall clock */
void     pio_sleep_ms(unsigned ms);
int      pio_fork(void);                                               /* fork(); flushes stdout first */
int      pio_wait(int pid);                                            /* exit code of the child, -1 on a signal */
void     pio_kill(int pid);
void     pio_exit(int code);
#endif
