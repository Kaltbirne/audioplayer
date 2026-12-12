#ifndef HEADLESS_IPC_H
#define HEADLESS_IPC_H

#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>
#include <SDL3/SDL.h>
#include <systemd/sd-bus.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AUDIOPLAYER_MPRIS_BUS_NAME "org.mpris.MediaPlayer2.audioPlayer"
#define HANDOFF_FADE_DURATION_MS   140.0
#define IPC_MAX_PATH               1024
#define IPC_MAX_STR                512

typedef enum {
    APP_MODE_UNIFY = 0,   /* Local GUI owns audio stream and MPRIS */
    APP_MODE_BOUND = 1,   /* Headless daemon owns audio stream; GUI mirrors state.json */
    APP_MODE_HEADLESS = 2 /* Detached background daemon process */
} AppSessionMode;

typedef enum {
    HANDOFF_IDLE = 0,
    HANDOFF_TO_HEADLESS_WAIT_PCM,
    HANDOFF_TO_HEADLESS_CROSSFADING,
    HANDOFF_TO_UNIFY_WAIT_PCM,
    HANDOFF_TO_UNIFY_CROSSFADING
} HandoffPhase;

typedef enum {
    IPC_CMD_NONE = 0,
    IPC_CMD_PLAY_PAUSE,
    IPC_CMD_NEXT,
    IPC_CMD_PREV,
    IPC_CMD_SEEK,           /* arg_double: relative offset in seconds */
    IPC_CMD_SEEK_ABS,       /* arg_double: absolute position in seconds */
    IPC_CMD_TOGGLE_SHUFFLE,
    IPC_CMD_SET_VOLUME,     /* arg_double: normalized 0.0 - 1.0 */
    IPC_CMD_PLAY_FILE,      /* arg_str: file path, arg_double: start posSec (optional) */
    IPC_CMD_FADE_IN,
    IPC_CMD_FADE_OUT_PAUSE,
    IPC_CMD_CLAIM_MPRIS,
    IPC_CMD_RELEASE_MPRIS,
    IPC_CMD_QUIT
} IpcCommandType;

typedef struct {
    IpcCommandType type;
    double arg_double;
    char arg_str[IPC_MAX_PATH];
} IpcCommand;

typedef struct {
    char status[32];        /* "Playing", "Paused", "Stopped" */
    char title[IPC_MAX_STR];
    char artist[IPC_MAX_STR];
    char path[IPC_MAX_PATH];
    double posSec;
    double lenSec;
    bool shuffle;
    double volume;          /* 0.0 to 1.0 */
    pid_t pid;
    bool pcm_ready;         /* True once SDL_AudioStream has queued PCM frames */
} PlayerIpcState;

typedef struct {
    bool active;
    float start_factor;
    float target_factor;
    float current_factor;
    uint64_t start_ns;
    double duration_ms;
    bool pause_on_complete;
} GainRampController;

typedef struct {
    AppSessionMode mode;
    HandoffPhase handoff_phase;
    uint64_t handoff_start_ns;

    char runtime_dir[IPC_MAX_PATH];
    char fifo_path[IPC_MAX_PATH];
    char state_path[IPC_MAX_PATH];
    char tmp_state_path[IPC_MAX_PATH];

    int fifo_fd;
    char read_buf[4096];
    size_t read_buf_len;

    bool owns_mpris;
    GainRampController ramp;
    PlayerIpcState remote_state;
    uint64_t last_state_poll_ns;
} HeadlessIpcContext;

/* Lifecycle & Paths */
bool ipc_init(HeadlessIpcContext *ctx, AppSessionMode initial_mode);
void ipc_shutdown(HeadlessIpcContext *ctx);
bool ipc_is_headless_running(const HeadlessIpcContext *ctx, pid_t *out_pid);
pid_t ipc_spawn_headless_daemon(const char *executable_path);

/* FIFO Command Dispatch (GUI -> Headless) & Ingestion (Headless <- GUI) */
bool ipc_send_command(const HeadlessIpcContext *ctx, const char *fmt, ...);
int  ipc_poll_commands(HeadlessIpcContext *ctx, IpcCommand *out_cmds, int max_cmds);

/* Atomic state.json Persistence */
bool ipc_write_state_atomic(HeadlessIpcContext *ctx, const PlayerIpcState *state);
bool ipc_read_state(HeadlessIpcContext *ctx, PlayerIpcState *out_state);

/* Smooth 140 ms Gain Ramp */
void ipc_ramp_start(GainRampController *ramp, float target_factor, double duration_ms, bool pause_on_complete);
bool ipc_ramp_update(GainRampController *ramp, SDL_AudioStream *stream, float base_volume, bool *out_should_pause);

/* Dynamic MPRIS D-Bus Ownership */
bool ipc_mpris_claim(HeadlessIpcContext *ctx, sd_bus *bus);
void ipc_mpris_release(HeadlessIpcContext *ctx, sd_bus *bus);
int  ipc_mpris_handle_name_lost(sd_bus_message *m, void *userdata, sd_bus_error *ret_error);

/* High-Level Bound / Unify Handoff Orchestration */
void ipc_begin_handoff_to_bound(HeadlessIpcContext *ctx, const char *exe_path, const PlayerIpcState *local_state);
void ipc_begin_handoff_to_unify(HeadlessIpcContext *ctx);

#ifdef __cplusplus
}
#endif

#endif /* HEADLESS_IPC_H */
