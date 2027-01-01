#include "common.h"
#include "protocol/commands.h"
#include "game/fast_travel.h"
#include "platform/log.h"
#include "protocol/json.h"
#include "protocol/messages.h"

int wd_cmd_parse(const char *line, wd_cmd *out) {
    if (!line || !out) return 0;
    memset(out, 0, sizeof(*out));
    int r = wd_json_top_string(line, "type", out->type, sizeof(out->type));
    if (r < 0) return 0;
    out->has_type = (r == 1);
    r = wd_json_top_string(line, "room", out->room, sizeof(out->room));
    if (r < 0) return 0;
    out->has_room = (r == 1);
    r = wd_json_top_string(line, "key", out->key, sizeof(out->key));
    if (r < 0) return 0;
    out->has_key = (r == 1);
    return 1;
}

void wd_cmd_dispatch(const char *line, int game_ready) {
    if (!line) return;
    wd_cmd cmd;
    if (!wd_cmd_parse(line, &cmd)) {
        wd_log_line("command ignored: malformed line");
        return;
    }
    if (!cmd.has_type || strcmp(cmd.type, "travel") != 0) {
        wd_log_line("command ignored: unsupported type");
        wd_msg_send_travel_result(0, cmd.has_room ? cmd.room : "", "unknown_command");
        return;
    }
    if (!cmd.has_room || !cmd.room[0]) {
        wd_msg_send_travel_result(0, cmd.has_room ? cmd.room : "", "missing_room");
        return;
    }
    if (!game_ready) {
        wd_msg_send_travel_result(0, cmd.room, "not_ready");
        return;
    }
    char used_room[80];
    char err[32];
    const char *key = (cmd.has_key && cmd.key[0]) ? cmd.key : NULL;
    if (!wd_fast_travel(cmd.room, key, used_room, sizeof(used_room), err, sizeof(err))) {
        wd_log_line("command: travel room=%s key=%s failed: %s",
                    cmd.room, key ? key : "", err);
        wd_msg_send_travel_result(0, cmd.room, err);
        return;
    }
    wd_log_line("command: travel ok room=%s key=%s",
                used_room, key ? key : "");
    wd_msg_send_travel_result(1, used_room, NULL);
}
