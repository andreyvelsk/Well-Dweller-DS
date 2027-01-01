#ifndef WD_PROTOCOL_COMMANDS_H
#define WD_PROTOCOL_COMMANDS_H

typedef struct {
    char type[32];
    char room[80];
    char key[80];
    int has_type;
    int has_room;
    int has_key;
} wd_cmd;

/* Parse one command line (JSON object). Returns 1 for valid JSON, 0 otherwise. */
int wd_cmd_parse(const char *line, wd_cmd *out);

/* Handle one incoming line from the page and send a result line when needed.
 * game_ready is the backend readiness flag (anchor + loaded save). */
void wd_cmd_dispatch(const char *line, int game_ready);

#endif
