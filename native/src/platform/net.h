#ifndef WD_PLATFORM_NET_H
#define WD_PLATFORM_NET_H

#include <stdint.h>
#include <stddef.h>

int wd_net_startup(void);
int wd_net_active(void);
int wd_net_connect(uint16_t port);
int wd_net_send(const char *data, size_t len);
int wd_net_alive(void);
int wd_net_take_line(char *out, size_t cap);
void wd_net_close(void);

#endif
