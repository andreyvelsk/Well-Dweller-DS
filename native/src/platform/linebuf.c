#include "common.h"
#include "platform/linebuf.h"

void wd_linebuf_init(wd_linebuf *lb) {
    if (!lb) return;
    lb->len = 0;
    lb->discarding = 0;
}

void wd_linebuf_push(wd_linebuf *lb, const char *data, size_t n) {
    if (!lb || !data) return;
    for (size_t i = 0; i < n; i++) {
        char c = data[i];
        if (c == '\n') {
            if (lb->discarding) {
                lb->discarding = 0;
                lb->len = 0;
            } else if (lb->len < WD_LINEBUF_CAP) {
                lb->buf[lb->len++] = '\n';
            } else {
                /* Buffer filled without newline: drop the partial line. */
                lb->len = 0;
            }
            continue;
        }
        if (lb->discarding) continue;
        if (lb->len < WD_LINEBUF_CAP) {
            lb->buf[lb->len++] = c;
        } else {
            lb->len = 0;
            lb->discarding = 1;
        }
    }
}

int wd_linebuf_take(wd_linebuf *lb, char *out, size_t cap) {
    if (!lb || !out || cap == 0) return 0;
    size_t line_len = 0;
    int found = 0;
    while (line_len < lb->len) {
        if (lb->buf[line_len] == '\n') {
            found = 1;
            break;
        }
        line_len++;
    }
    if (!found) return 0;
    size_t consume = line_len + 1;
    size_t copy = line_len;
    if (copy > 0 && lb->buf[copy - 1] == '\r') copy--;
    int rc;
    if (copy + 1 > cap) {
        copy = cap - 1;
        rc = -1;
    } else {
        rc = 1;
    }
    memcpy(out, lb->buf, copy);
    out[copy] = 0;
    memmove(lb->buf, lb->buf + consume, lb->len - consume);
    lb->len -= consume;
    return rc;
}
