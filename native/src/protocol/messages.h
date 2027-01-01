#ifndef WD_PROTOCOL_MESSAGES_H
#define WD_PROTOCOL_MESSAGES_H

#include <stdint.h>
#include "app/backend.h"

void wd_msg_on_connected(void);
void wd_msg_force_hello(void);
void wd_msg_mark_markers_unsent(void);
int wd_msg_maybe_hello(const wd_backend *b);
int wd_msg_send_map(void);
int wd_msg_send_state(uint64_t anchor);
int wd_msg_poll_markers(void);
int wd_msg_send_travel_result(int ok, const char *room, const char *error);

#endif
