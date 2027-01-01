#ifndef WD_PLATFORM_LINEBUF_H
#define WD_PLATFORM_LINEBUF_H

#include <stddef.h>

/* Fixed-size line reassembly buffer for newline-delimited input.
 * Handles multiple lines per chunk and a line split across chunks; an
 * overlong line (no '\n' within the buffer) is discarded up to the next
 * newline so framing recovers. */
#define WD_LINEBUF_CAP 4096

typedef struct {
    char buf[WD_LINEBUF_CAP];
    size_t len;
    int discarding;
} wd_linebuf;

void wd_linebuf_init(wd_linebuf *lb);
void wd_linebuf_push(wd_linebuf *lb, const char *data, size_t n);

/* Returns 1 and stores the next complete line (CR/LF stripped) in out,
 * 0 when no complete line is buffered, -1 when an overlong line was
 * discarded (try again for the next line). */
int wd_linebuf_take(wd_linebuf *lb, char *out, size_t cap);

#endif
