#define _POSIX_C_SOURCE 200809L
#include "headless_ipc.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static void ensure_runtime_dir(HeadlessIpcContext *ctx) {
    const char *xdg = getenv("XDG_RUNTIME_DIR");
    if (xdg && xdg[0] != '\0') {
        snprintf(ctx->runtime_dir, sizeof(ctx->runtime_dir), "%s/audioPlayer", xdg);
    } else {
        snprintf(ctx->runtime_dir, sizeof(ctx->runtime_dir), "/tmp/audioPlayer-%d", (int)getuid());
    }
    mkdir(ctx->runtime_dir, 0700);

    snprintf(ctx->fifo_path, sizeof(ctx->fifo_path), "%s/ctrl.fifo", ctx->runtime_dir);
    snprintf(ctx->state_path, sizeof(ctx->state_path), "%s/state.json", ctx->runtime_dir);
    snprintf(ctx->tmp_state_path, sizeof(ctx->tmp_state_path), "%s/state.json.tmp.%d",
             ctx->runtime_dir, (int)getpid());
}

bool ipc_init(HeadlessIpcContext *ctx, AppSessionMode initial_mode) {
    memset(ctx, 0, sizeof(*ctx));
    ctx->mode = initial_mode;
    ctx->handoff_phase = HANDOFF_IDLE;
    ctx->fifo_fd = -1;
    ctx->ramp.current_factor = 1.0f;
    ctx->ramp.target_factor = 1.0f;

    ensure_runtime_dir(ctx);

    if (mkfifo(ctx->fifo_path, 0600) < 0 && errno != EEXIST) {
        perror("mkfifo ctrl.fifo");
        return false;
    }

    if (initial_mode == APP_MODE_HEADLESS) {
        /* Open O_RDWR | O_NONBLOCK so the daemon never receives EOF when clients close */
        ctx->fifo_fd = open(ctx->fifo_path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (ctx->fifo_fd < 0) {
            perror("open ctrl.fifo");
            return false;
        }
    }
    return true;
}

void ipc_shutdown(HeadlessIpcContext *ctx) {
    if (ctx->fifo_fd >= 0) {
        close(ctx->fifo_fd);
        ctx->fifo_fd = -1;
    }
    if (ctx->mode == APP_MODE_HEADLESS) {
        unlink(ctx->tmp_state_path);
    }
}

bool ipc_is_headless_running(const HeadlessIpcContext *ctx, pid_t *out_pid) {
    PlayerIpcState st;
    if (!ipc_read_state((HeadlessIpcContext *)ctx, &st)) {
        return false;
    }
    if (st.pid <= 1) {
        return false;
    }
    if (kill(st.pid, 0) == 0) {
        if (out_pid) *out_pid = st.pid;
        return true;
    }
    return false;
}

pid_t ipc_spawn_headless_daemon(const char *executable_path) {
    pid_t pid = fork();
    if (pid < 0) {
        return -1;
    }
    if (pid == 0) {
        /* Detach from controlling terminal and session */
        if (setsid() < 0) {
            _exit(127);
        }
        pid_t second = fork();
        if (second < 0) {
            _exit(127);
        }
        if (second > 0) {
            _exit(0);
        }

        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > 2) close(devnull);
        }

        execl(executable_path, executable_path, "--headless", (char *)NULL);
        _exit(127);
    }

    /* Reap intermediate child immediately */
    int status = 0;
    waitpid(pid, &status, 0);
    return pid;
}

bool ipc_send_command(const HeadlessIpcContext *ctx, const char *fmt, ...) {
    char msg[IPC_MAX_PATH + 128];
    va_list args;
    va_start(args, fmt);
    int len = vsnprintf(msg, sizeof(msg) - 2, fmt, args);
    va_end(args);

    if (len <= 0) return false;
    if (msg[len - 1] != '\n') {
        msg[len++] = '\n';
        msg[len] = '\0';
    }

    int fd = open(ctx->fifo_path, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    ssize_t written = write(fd, msg, (size_t)len);
    close(fd);
    return written == len;
}

static void parse_command_line(const char *line, IpcCommand *cmd) {
    memset(cmd, 0, sizeof(*cmd));

    if (strcmp(line, "play_pause") == 0) {
        cmd->type = IPC_CMD_PLAY_PAUSE;
    } else if (strcmp(line, "next") == 0) {
        cmd->type = IPC_CMD_NEXT;
    } else if (strcmp(line, "prev") == 0) {
        cmd->type = IPC_CMD_PREV;
    } else if (strncmp(line, "seek_abs ", 9) == 0) {
        cmd->type = IPC_CMD_SEEK_ABS;
        cmd->arg_double = strtod(line + 9, NULL);
    } else if (strncmp(line, "seek ", 5) == 0) {
        cmd->type = IPC_CMD_SEEK;
        cmd->arg_double = strtod(line + 5, NULL);
    } else if (strcmp(line, "toggle_shuffle") == 0) {
        cmd->type = IPC_CMD_TOGGLE_SHUFFLE;
    } else if (strncmp(line, "set_volume ", 11) == 0) {
        cmd->type = IPC_CMD_SET_VOLUME;
        cmd->arg_double = strtod(line + 11, NULL);
    } else if (strncmp(line, "play_file ", 10) == 0) {
        /* Format: play_file <posSec>|<filepath> or play_file <filepath> */
        cmd->type = IPC_CMD_PLAY_FILE;
        const char *payload = line + 10;
        const char *sep = strchr(payload, '|');
        if (sep) {
            cmd->arg_double = strtod(payload, NULL);
            snprintf(cmd->arg_str, sizeof(cmd->arg_str), "%s", sep + 1);
        } else {
            cmd->arg_double = 0.0;
            snprintf(cmd->arg_str, sizeof(cmd->arg_str), "%s", payload);
        }
    } else if (strcmp(line, "fade_in") == 0) {
        cmd->type = IPC_CMD_FADE_IN;
    } else if (strcmp(line, "fade_out_pause") == 0) {
        cmd->type = IPC_CMD_FADE_OUT_PAUSE;
    } else if (strcmp(line, "claim_mpris") == 0) {
        cmd->type = IPC_CMD_CLAIM_MPRIS;
    } else if (strcmp(line, "release_mpris") == 0) {
        cmd->type = IPC_CMD_RELEASE_MPRIS;
    } else if (strcmp(line, "quit") == 0) {
        cmd->type = IPC_CMD_QUIT;
    }
}

int ipc_poll_commands(HeadlessIpcContext *ctx, IpcCommand *out_cmds, int max_cmds) {
    if (ctx->fifo_fd < 0 || max_cmds <= 0) return 0;

    int count = 0;
    while (count < max_cmds) {
        size_t avail = sizeof(ctx->read_buf) - 1 - ctx->read_buf_len;
        if (avail > 0) {
            ssize_t n = read(ctx->fifo_fd, ctx->read_buf + ctx->read_buf_len, avail);
            if (n > 0) {
                ctx->read_buf_len += (size_t)n;
                ctx->read_buf[ctx->read_buf_len] = '\0';
            }
        }

        char *newline = memchr(ctx->read_buf, '\n', ctx->read_buf_len);
        if (!newline) break;

        *newline = '\0';
        if (newline > ctx->read_buf && *(newline - 1) == '\r') {
            *(newline - 1) = '\0';
        }

        if (ctx->read_buf[0] != '\0') {
            parse_command_line(ctx->read_buf, &out_cmds[count]);
            if (out_cmds[count].type != IPC_CMD_NONE) {
                count++;
            }
        }

        size_t consumed = (size_t)(newline - ctx->read_buf) + 1;
        memmove(ctx->read_buf, newline + 1, ctx->read_buf_len - consumed);
        ctx->read_buf_len -= consumed;
        ctx->read_buf[ctx->read_buf_len] = '\0';
    }
    return count;
}

static void json_escape_string(const char *src, char *dst, size_t dst_size) {
    size_t j = 0;
    for (size_t i = 0; src[i] != '\0' && j + 6 < dst_size; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '"' || c == '\\') {
            dst[j++] = '\\';
            dst[j++] = (char)c;
        } else if (c == '\n') {
            dst[j++] = '\\';
            dst[j++] = 'n';
        } else if (c == '\r') {
            dst[j++] = '\\';
            dst[j++] = 'r';
        } else if (c == '\t') {
            dst[j++] = '\\';
            dst[j++] = 't';
        } else if (c >= 0x20) {
            dst[j++] = (char)c;
        }
    }
    dst[j] = '\0';
}

bool ipc_write_state_atomic(HeadlessIpcContext *ctx, const PlayerIpcState *state) {
    char esc_status[64];
    char esc_title[IPC_MAX_STR * 2];
    char esc_artist[IPC_MAX_STR * 2];
    char esc_path[IPC_MAX_PATH * 2];

    json_escape_string(state->status, esc_status, sizeof(esc_status));
    json_escape_string(state->title, esc_title, sizeof(esc_title));
    json_escape_string(state->artist, esc_artist, sizeof(esc_artist));
    json_escape_string(state->path, esc_path, sizeof(esc_path));

    FILE *fp = fopen(ctx->tmp_state_path, "w");
    if (!fp) return false;

    fprintf(fp,
            "{\n"
            "  \"status\": \"%s\",\n"
            "  \"title\": \"%s\",\n"
            "  \"artist\": \"%s\",\n"
            "  \"path\": \"%s\",\n"
            "  \"posSec\": %.3f,\n"
            "  \"lenSec\": %.3f,\n"
            "  \"shuffle\": %s,\n"
            "  \"volume\": %.4f,\n"
            "  \"pid\": %d,\n"
            "  \"pcmReady\": %s\n"
            "}\n",
            esc_status,
            esc_title,
            esc_artist,
            esc_path,
            state->posSec,
            state->lenSec,
            state->shuffle ? "true" : "false",
            state->volume,
            (int)state->pid,
            state->pcm_ready ? "true" : "false");

    fflush(fp);
    fclose(fp);

    if (rename(ctx->tmp_state_path, ctx->state_path) != 0) {
        unlink(ctx->tmp_state_path);
        return false;
    }
    return true;
}

static bool extract_json_string(const char *json, const char *key, char *out, size_t out_sz) {
    char pattern[64];
    snprintf(pattern, sizeof(pattern), "\"%s\":", key);
    const char *p = strstr(json, pattern);
    if (!p) return false;
    p = strchr(p + strlen(pattern), '"');
    if (!p) return false;
    p++;

    size_t j = 0;
    while (*p && *p != '"' && j + 1 < out_sz) {
        if (*p == '\\' && *(p + 1) != '\0') {
            p++;
            if (*p == 'n') out[j++] = '\n';
            else if (*p == 'r') out[j++] = '\r';
            else if (*p == 't') out[j++] = '\t';
            else out[j++] = *p;
        } else {
            out[j++] = *p;
        }
        p++;
    }
    out[j] = '\0';
    return true;
}

static bool extract_json_number(const char *json, const char *key, double *out) {
    char pattern[64];
    snprintf(pattern, sizeof(pattern), "\"%s\":", key);
    const char *p = strstr(json, pattern);
    if (!p) return false;
    p += strlen(pattern);
    while (*p == ' ' || *p == '\t') p++;
    *out = strtod(p, NULL);
    return true;
}

static bool extract_json_bool(const char *json, const char *key, bool *out) {
    char pattern[64];
    snprintf(pattern, sizeof(pattern), "\"%s\":", key);
    const char *p = strstr(json, pattern);
    if (!p) return false;
    p += strlen(pattern);
    while (*p == ' ' || *p == '\t') p++;
    *out = (strncmp(p, "true", 4) == 0);
    return true;
}

bool ipc_read_state(HeadlessIpcContext *ctx, PlayerIpcState *out_state) {
    FILE *fp = fopen(ctx->state_path, "r");
    if (!fp) return false;

    char buf[4096];
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    if (n == 0) return false;
    buf[n] = '\0';

    memset(out_state, 0, sizeof(*out_state));
    extract_json_string(buf, "status", out_state->status, sizeof(out_state->status));
    extract_json_string(buf, "title", out_state->title, sizeof(out_state->title));
    extract_json_string(buf, "artist", out_state->artist, sizeof(out_state->artist));
    extract_json_string(buf, "path", out_state->path, sizeof(out_state->path));
    extract_json_number(buf, "posSec", &out_state->posSec);
    extract_json_number(buf, "lenSec", &out_state->lenSec);
    extract_json_bool(buf, "shuffle", &out_state->shuffle);
    extract_json_number(buf, "volume", &out_state->volume);

    double pid_d = 0.0;
    if (extract_json_number(buf, "pid", &pid_d)) {
        out_state->pid = (pid_t)pid_d;
    }
    extract_json_bool(buf, "pcmReady", &out_state->pcm_ready);
    return true;
}

void ipc_ramp_start(GainRampController *ramp, float target_factor, double duration_ms, bool pause_on_complete) {
    ramp->active = true;
    ramp->start_factor = ramp->current_factor;
    ramp->target_factor = target_factor;
    ramp->start_ns = SDL_GetTicksNS();
    ramp->duration_ms = duration_ms > 0.0 ? duration_ms : HANDOFF_FADE_DURATION_MS;
    ramp->pause_on_complete = pause_on_complete;
}

bool ipc_ramp_update(GainRampController *ramp, SDL_AudioStream *stream, float base_volume, bool *out_should_pause) {
    if (out_should_pause) *out_should_pause = false;
    if (!ramp->active) {
        if (stream) {
            SDL_SetAudioStreamGain(stream, base_volume * ramp->current_factor);
        }
        return false;
    }

    uint64_t now_ns = SDL_GetTicksNS();
    double elapsed_ms = (double)(now_ns - ramp->start_ns) / 1000000.0;
    double t = elapsed_ms / ramp->duration_ms;

    if (t >= 1.0) {
        t = 1.0;
        ramp->current_factor = ramp->target_factor;
        ramp->active = false;
        if (out_should_pause && ramp->pause_on_complete) {
            *out_should_pause = true;
        }
    } else {
        /* Equal-power / smoothstep curve to prevent audible volume dip at midpoint */
        double smooth = t * t * (3.0 - 2.0 * t);
        ramp->current_factor = ramp->start_factor + (float)((ramp->target_factor - ramp->start_factor) * smooth);
    }

    if (stream) {
        SDL_SetAudioStreamGain(stream, base_volume * ramp->current_factor);
    }
    return ramp->active;
}

bool ipc_mpris_claim(HeadlessIpcContext *ctx, sd_bus *bus) {
    if (!bus) return false;
    uint64_t flags = SD_BUS_NAME_ALLOW_REPLACEMENT | SD_BUS_NAME_REPLACE_EXISTING;
    int r = sd_bus_request_name(bus, AUDIOPLAYER_MPRIS_BUS_NAME, flags);
    if (r >= 0) {
        ctx->owns_mpris = true;
        return true;
    }
    return false;
}

void ipc_mpris_release(HeadlessIpcContext *ctx, sd_bus *bus) {
    if (!bus || !ctx->owns_mpris) return;
    sd_bus_release_name(bus, AUDIOPLAYER_MPRIS_BUS_NAME);
    ctx->owns_mpris = false;
}

int ipc_mpris_handle_name_lost(sd_bus_message *m, void *userdata, sd_bus_error *ret_error) {
    (void)ret_error;
    HeadlessIpcContext *ctx = (HeadlessIpcContext *)userdata;
    const char *name = NULL;
    if (sd_bus_message_read(m, "s", &name) >= 0 && name) {
        if (strcmp(name, AUDIOPLAYER_MPRIS_BUS_NAME) == 0) {
            ctx->owns_mpris = false;
        }
    }
    return 0;
}

void ipc_begin_handoff_to_bound(HeadlessIpcContext *ctx, const char *exe_path, const PlayerIpcState *local_state) {
    pid_t daemon_pid = 0;
    if (!ipc_is_headless_running(ctx, &daemon_pid)) {
        ipc_spawn_headless_daemon(exe_path);
        /* Brief wait for ctrl.fifo creation on initial cold start */
        for (int i = 0; i < 40; i++) {
            if (ipc_is_headless_running(ctx, &daemon_pid)) break;
            SDL_Delay(10);
        }
    }

    ctx->mode = APP_MODE_BOUND;
    ctx->handoff_phase = HANDOFF_TO_HEADLESS_WAIT_PCM;
    ctx->handoff_start_ns = SDL_GetTicksNS();

    /* Instruct headless daemon to load the exact track & position at 0 gain, then fade in */
    ipc_send_command(ctx, "set_volume %.4f", local_state->volume);
    if (local_state->path[0] != '\0') {
        ipc_send_command(ctx, "play_file %.3f|%s", local_state->posSec, local_state->path);
    }
    if (strcmp(local_state->status, "Playing") == 0) {
        ipc_send_command(ctx, "fade_in");
    }
}

void ipc_begin_handoff_to_unify(HeadlessIpcContext *ctx) {
    ctx->mode = APP_MODE_UNIFY;
    ctx->handoff_phase = HANDOFF_TO_UNIFY_WAIT_PCM;
    ctx->handoff_start_ns = SDL_GetTicksNS();
}
