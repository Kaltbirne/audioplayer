#define _POSIX_C_SOURCE 200809L

#include <time.h>
#include <limits.h>
#include <strings.h>
#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <signal.h>
#include <systemd/sd-bus.h>
#include <poll.h>
#include <unistd.h>

#define SAMPLE_RATE 48000
#define CHANNELS 2
#define BYTES_PER_SAMPLE (CHANNELS * (int)sizeof(int16_t))
#define SKIP_SECONDS 10.0
#define RESCAN_INTERVAL_MS 10000

#define MPRIS_BUS_NAME "org.mpris.MediaPlayer2.audioplayer"

#define FOCUS_COUNT 9

#define PREFERRED_FONT_PATH "/usr/share/fonts/TTF/JetBrainsMonoNerdFontMono-Bold.ttf"

#define CHOOSER_W            680
#define CHOOSER_PAD          16.0f
#define CHOOSER_HEADER_H     40.0f
#define CHOOSER_LIST_TOP     (CHOOSER_PAD + CHOOSER_HEADER_H)
#define CHOOSER_ROW_H        34.0f
#define CHOOSER_VISIBLE_ROWS 10
#define CHOOSER_H            ((int)(CHOOSER_LIST_TOP + (CHOOSER_VISIBLE_ROWS * CHOOSER_ROW_H) + CHOOSER_PAD))

#define WIN_W CHOOSER_W
#define WIN_H CHOOSER_H
#define WIN_H_NERD (CHOOSER_H + 156)

typedef enum {
    SORT_TITLE_AZ = 0,
    SORT_TITLE_ZA,
    SORT_FIRST_ADDED,
    SORT_LAST_ADDED,
    SORT_RECENT_LISTENED,
    SORT_OLDEST_LISTENED,
    SORT_ARTIST_AZ,
    SORT_ARTIST_ZA,
    SORT_LANGUAGE_AZ,
    SORT_LANGUAGE_ZA,
    SORT_MODE_COUNT
} ChooserSortMode;

typedef struct {
    char status[32];
    char title[512];
    char artist[512];
    char nextTitle[256];
    char nextArtist[256];
    char nextPath[1024];
    char path[1024];
    double posSec;
    double lenSec;
    bool shuffle;
    double volume;
    pid_t pid;
} PlayerIpcState;


typedef struct {
    char *path;
    char title[256];
    char artist[256];
    char language[4];   /* ISO 639-2 code, or "" when unknown */
    char source_key[256]; /* url_key() of the page it was downloaded from, or "" */
    char duration_str[16];
    time_t added_at;
    time_t last_listened;
} MusicLibraryItem;

typedef struct {
    bool is_light;
    SDL_Color bg;
    SDL_Color surface;
    SDL_Color border;
    SDL_Color text_primary;
    SDL_Color text_secondary;
    SDL_Color track_line;
    SDL_Color accent;
    SDL_Color knob;
    SDL_Color active_btn;
} ThemePalette;

typedef struct {
    char **items;
    size_t count;
    size_t cap;
} Playlist;

typedef struct {
    bool valid;
    char codec[128];
    char container[128];
    char sample_rate[64];
    char bitrate[64];
    char title[256];
    char artist[256];
    char language[4];   /* ISO 639-2 code, or "" when unknown */
    char source_key[256];
    double duration_sec;
    int64_t file_size;
} TrackMeta;

typedef struct {
    bool chooser_open;
    uint64_t playlist_gen;
    uint64_t lib_synced_gen;
    MusicLibraryItem *lib_items;
    size_t lib_count;
    size_t lib_cap;
    int lib_scroll_offset;
    int lib_hover_idx;
    int *lib_filtered;
    size_t lib_filtered_count;
    size_t lib_filtered_cap;
    bool chooser_search_active;
    char chooser_search_query[128];
    int chooser_search_cursor;

    bool headless;
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_AudioStream *stream;
    SDL_AudioDeviceID audio_dev;
    SDL_Cursor *cursor_default;
    SDL_Cursor *cursor_hand;
    bool using_hand_cursor;

    Playlist playlist;
    char **watch_roots;
    size_t watch_root_count;
    size_t watch_root_cap;
    uint64_t last_scan_ms;

    int track_idx;
    TrackMeta meta;

    pid_t decode_pid;
    int pcm_fd;
    bool decode_eof;
    bool paused;
    bool show_nerd_info;
    bool show_shortcuts;
    int shortcut_hover_idx;

    double track_start_pos_sec;
    uint64_t bytes_fed_from_seek;
    double current_pos_sec;

		bool shuffle_enabled;
    int *shuffle_order;
    size_t shuffle_count;
    int shuffle_pos;
		int volume;
    uint64_t volume_hold_until_ns; /* ignore stale daemon volume until then */
    TTF_Font *font;
    bool focus_visible;

		int focus_idx;

		int lib_offset;
    int lib_selected_idx;
    bool chooser_focus_visible;
    bool chooser_show_shortcuts;
    int chooser_shortcut_hover_idx;

    pid_t download_pid;
    bool download_modal_open;
    char download_url[1024];
    int download_cursor;
    char download_status[160];

		ChooserSortMode sort_mode;
    bool sort_menu_open;
    int sort_menu_hover;

		bool bound_mode;
    pid_t headless_pid;

		bool chooser_edit_mode;      /* Toggled by top-right "Edit" button */
    bool meta_editor_open;       /* Active inline modal for Title, Artist & Language */
    int meta_edit_item_idx;      /* Index in p->lib_items being edited */
    int meta_edit_field;         /* 0 = Title, 1 = Artist, 2 = Language */
    char meta_edit_title[256];
    char meta_edit_artist[256];
    char meta_edit_lang[4];
    const char *meta_edit_error; /* Why the last save was refused, or NULL */
    float meta_edit_scroll;      /* Pixels the focused field's text is shifted left */
    int meta_edit_cursor;        /* Byte offset in active meta_edit_* buffer */
    char artist_suggestion[256]; /* Known artist offered while editing */
    uint64_t suggest_checked_ms; /* Last time the Artist box was checked */

    char next_cached_path[PATH_MAX];
    char next_cached_title[256];
    char next_cached_artist[256];
    char ipc_next_title[256];
    char ipc_next_artist[256];

    sd_bus *bus;
    bool mpris_ok;
} Player;

// Declarations
static volatile sig_atomic_t g_signal_quit = 0;

static void handle_termination_signal(int sig) {
    (void)sig;
    g_signal_quit = 1;
}

static void install_headless_signal_handlers(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_termination_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
}

static void get_volume_buttons(int win_w, SDL_FRect out_btns[10]);
static bool playlist_add(Playlist *pl, const char *path);
static bool playlist_add_path(Playlist *pl, const char *path);
static void playlist_free(Playlist *pl);
static const char *basename_ptr(const char *path);
static TrackMeta fetch_track_meta(const char *path);
static void mpris_notify_state(Player *p);
static void headless_send_cmd(const char *fmt, ...);
static void session_defer_state_sync(uint64_t delay_ns);
static void flush_text_cache_for_renderer(SDL_Renderer *ren);
static void free_shuffle_order(Player *p);
static void rebuild_shuffle_order(Player *p, int keep_track_idx);
static void sync_shuffle_pos_to_track(Player *p);
static void pin_next_track_in_shuffle(Player *p, const char *next_path);
static void stop_decoder(Player *p);
static void start_track_at(Player *p, int idx, double start_sec);
static void start_track(Player *p, int idx);
static bool is_supported_audio_file(const char *path);
static bool play_external_file_if_supported(Player *p, const char *path);
static SDL_FRect get_music_folder_btn(int win_w);
static SDL_FRect get_unify_btn(int win_w);
static void format_clock(double sec, char *out, size_t out_sz);
static ThemePalette resolve_theme_palette(void);
static void draw_rounded_rect(SDL_Renderer *renderer, const SDL_FRect *rect,
                              float radius, SDL_Color fill, SDL_Color border,
                              bool draw_fill, bool draw_outline);

/* Every ISO 639-2 language code, both the /B and /T forms, sorted. The second column is the
 * ISO 639-1 code, listed only once per language (on the /T form). */
static const struct { char code[4]; char code1[3]; } ISO639_2[] = {
    {"aar","aa"}, {"abk","ab"}, {"ace",""}, {"ach",""}, {"ada",""}, {"ady",""},
    {"afa",""}, {"afh",""}, {"afr","af"}, {"ain",""}, {"aka","ak"}, {"akk",""},
    {"alb",""}, {"ale",""}, {"alg",""}, {"alt",""}, {"amh","am"}, {"ang",""},
    {"anp",""}, {"apa",""}, {"ara","ar"}, {"arc",""}, {"arg","an"}, {"arm",""},
    {"arn",""}, {"arp",""}, {"art",""}, {"arw",""}, {"asm","as"}, {"ast",""},
    {"ath",""}, {"aus",""}, {"ava","av"}, {"ave","ae"}, {"awa",""}, {"aym","ay"},
    {"aze","az"}, {"bad",""}, {"bai",""}, {"bak","ba"}, {"bal",""}, {"bam","bm"},
    {"ban",""}, {"baq",""}, {"bas",""}, {"bat",""}, {"bej",""}, {"bel","be"},
    {"bem",""}, {"ben","bn"}, {"ber",""}, {"bho",""}, {"bih","bh"}, {"bik",""},
    {"bin",""}, {"bis","bi"}, {"bla",""}, {"bnt",""}, {"bod","bo"}, {"bos","bs"},
    {"bra",""}, {"bre","br"}, {"btk",""}, {"bua",""}, {"bug",""}, {"bul","bg"},
    {"bur",""}, {"byn",""}, {"cad",""}, {"cai",""}, {"car",""}, {"cat","ca"},
    {"cau",""}, {"ceb",""}, {"cel",""}, {"ces","cs"}, {"cha","ch"}, {"chb",""},
    {"che","ce"}, {"chg",""}, {"chi",""}, {"chk",""}, {"chm",""}, {"chn",""},
    {"cho",""}, {"chp",""}, {"chr",""}, {"chu","cu"}, {"chv","cv"}, {"chy",""},
    {"cmc",""}, {"cnr",""}, {"cop",""}, {"cor","kw"}, {"cos","co"}, {"cpe",""},
    {"cpf",""}, {"cpp",""}, {"cre","cr"}, {"crh",""}, {"crp",""}, {"csb",""},
    {"cus",""}, {"cym","cy"}, {"cze",""}, {"dak",""}, {"dan","da"}, {"dar",""},
    {"day",""}, {"del",""}, {"den",""}, {"deu","de"}, {"dgr",""}, {"din",""},
    {"div","dv"}, {"doi",""}, {"dra",""}, {"dsb",""}, {"dua",""}, {"dum",""},
    {"dut",""}, {"dyu",""}, {"dzo","dz"}, {"efi",""}, {"egy",""}, {"eka",""},
    {"ell","el"}, {"elx",""}, {"eng","en"}, {"enm",""}, {"epo","eo"}, {"est","et"},
    {"eus","eu"}, {"ewe","ee"}, {"ewo",""}, {"fan",""}, {"fao","fo"}, {"fas","fa"},
    {"fat",""}, {"fij","fj"}, {"fil",""}, {"fin","fi"}, {"fiu",""}, {"fon",""},
    {"fra","fr"}, {"fre",""}, {"frm",""}, {"fro",""}, {"frr",""}, {"frs",""},
    {"fry","fy"}, {"ful","ff"}, {"fur",""}, {"gaa",""}, {"gay",""}, {"gba",""},
    {"gem",""}, {"geo",""}, {"ger",""}, {"gez",""}, {"gil",""}, {"gla","gd"},
    {"gle","ga"}, {"glg","gl"}, {"glv","gv"}, {"gmh",""}, {"goh",""}, {"gon",""},
    {"gor",""}, {"got",""}, {"grb",""}, {"grc",""}, {"gre",""}, {"grn","gn"},
    {"gsw",""}, {"guj","gu"}, {"gwi",""}, {"hai",""}, {"hat","ht"}, {"hau","ha"},
    {"haw",""}, {"heb","he"}, {"her","hz"}, {"hil",""}, {"him",""}, {"hin","hi"},
    {"hit",""}, {"hmn",""}, {"hmo","ho"}, {"hrv","hr"}, {"hsb",""}, {"hun","hu"},
    {"hup",""}, {"hye","hy"}, {"iba",""}, {"ibo","ig"}, {"ice",""}, {"ido","io"},
    {"iii","ii"}, {"ijo",""}, {"iku","iu"}, {"ile","ie"}, {"ilo",""}, {"ina","ia"},
    {"inc",""}, {"ind","id"}, {"ine",""}, {"inh",""}, {"ipk","ik"}, {"ira",""},
    {"iro",""}, {"isl","is"}, {"ita","it"}, {"jav","jv"}, {"jbo",""}, {"jpn","ja"},
    {"jpr",""}, {"jrb",""}, {"kaa",""}, {"kab",""}, {"kac",""}, {"kal","kl"},
    {"kam",""}, {"kan","kn"}, {"kar",""}, {"kas","ks"}, {"kat","ka"}, {"kau","kr"},
    {"kaw",""}, {"kaz","kk"}, {"kbd",""}, {"kha",""}, {"khi",""}, {"khm","km"},
    {"kho",""}, {"kik","ki"}, {"kin","rw"}, {"kir","ky"}, {"kmb",""}, {"kok",""},
    {"kom","kv"}, {"kon","kg"}, {"kor","ko"}, {"kos",""}, {"kpe",""}, {"krc",""},
    {"krl",""}, {"kro",""}, {"kru",""}, {"kua","kj"}, {"kum",""}, {"kur","ku"},
    {"kut",""}, {"lad",""}, {"lah",""}, {"lam",""}, {"lao","lo"}, {"lat","la"},
    {"lav","lv"}, {"lez",""}, {"lim","li"}, {"lin","ln"}, {"lit","lt"}, {"lol",""},
    {"loz",""}, {"ltz","lb"}, {"lua",""}, {"lub","lu"}, {"lug","lg"}, {"lui",""},
    {"lun",""}, {"luo",""}, {"lus",""}, {"mac",""}, {"mad",""}, {"mag",""},
    {"mah","mh"}, {"mai",""}, {"mak",""}, {"mal","ml"}, {"man",""}, {"mao",""},
    {"map",""}, {"mar","mr"}, {"mas",""}, {"may",""}, {"mdf",""}, {"mdr",""},
    {"men",""}, {"mga",""}, {"mic",""}, {"min",""}, {"mis",""}, {"mkd","mk"},
    {"mkh",""}, {"mlg","mg"}, {"mlt","mt"}, {"mnc",""}, {"mni",""}, {"mno",""},
    {"moh",""}, {"mon","mn"}, {"mos",""}, {"mri","mi"}, {"msa","ms"}, {"mul",""},
    {"mun",""}, {"mus",""}, {"mwl",""}, {"mwr",""}, {"mya","my"}, {"myn",""},
    {"myv",""}, {"nah",""}, {"nai",""}, {"nap",""}, {"nau","na"}, {"nav","nv"},
    {"nbl","nr"}, {"nde","nd"}, {"ndo","ng"}, {"nds",""}, {"nep","ne"}, {"new",""},
    {"nia",""}, {"nic",""}, {"niu",""}, {"nld","nl"}, {"nno","nn"}, {"nob","nb"},
    {"nog",""}, {"non",""}, {"nor","no"}, {"nqo",""}, {"nso",""}, {"nub",""},
    {"nwc",""}, {"nya","ny"}, {"nym",""}, {"nyn",""}, {"nyo",""}, {"nzi",""},
    {"oci","oc"}, {"oji","oj"}, {"ori","or"}, {"orm","om"}, {"osa",""}, {"oss","os"},
    {"ota",""}, {"oto",""}, {"paa",""}, {"pag",""}, {"pal",""}, {"pam",""},
    {"pan","pa"}, {"pap",""}, {"pau",""}, {"peo",""}, {"per",""}, {"phi",""},
    {"phn",""}, {"pli","pi"}, {"pol","pl"}, {"pon",""}, {"por","pt"}, {"pra",""},
    {"pro",""}, {"pus","ps"}, {"que","qu"}, {"raj",""}, {"rap",""}, {"rar",""},
    {"roa",""}, {"roh","rm"}, {"rom",""}, {"ron","ro"}, {"rum",""}, {"run","rn"},
    {"rup",""}, {"rus","ru"}, {"sad",""}, {"sag","sg"}, {"sah",""}, {"sai",""},
    {"sal",""}, {"sam",""}, {"san","sa"}, {"sas",""}, {"sat",""}, {"scn",""},
    {"sco",""}, {"sel",""}, {"sem",""}, {"sga",""}, {"sgn",""}, {"shn",""},
    {"sid",""}, {"sin","si"}, {"sio",""}, {"sit",""}, {"sla",""}, {"slk","sk"},
    {"slo",""}, {"slv","sl"}, {"sma",""}, {"sme","se"}, {"smi",""}, {"smj",""},
    {"smn",""}, {"smo","sm"}, {"sms",""}, {"sna","sn"}, {"snd","sd"}, {"snk",""},
    {"sog",""}, {"som","so"}, {"son",""}, {"sot","st"}, {"spa","es"}, {"sqi","sq"},
    {"srd","sc"}, {"srn",""}, {"srp","sr"}, {"srr",""}, {"ssa",""}, {"ssw","ss"},
    {"suk",""}, {"sun","su"}, {"sus",""}, {"sux",""}, {"swa","sw"}, {"swe","sv"},
    {"syc",""}, {"syr",""}, {"tah","ty"}, {"tai",""}, {"tam","ta"}, {"tat","tt"},
    {"tel","te"}, {"tem",""}, {"ter",""}, {"tet",""}, {"tgk","tg"}, {"tgl","tl"},
    {"tha","th"}, {"tib",""}, {"tig",""}, {"tir","ti"}, {"tiv",""}, {"tkl",""},
    {"tlh",""}, {"tli",""}, {"tmh",""}, {"tog",""}, {"ton","to"}, {"tpi",""},
    {"tsi",""}, {"tsn","tn"}, {"tso","ts"}, {"tuk","tk"}, {"tum",""}, {"tup",""},
    {"tur","tr"}, {"tut",""}, {"tvl",""}, {"twi","tw"}, {"tyv",""}, {"udm",""},
    {"uga",""}, {"uig","ug"}, {"ukr","uk"}, {"umb",""}, {"und",""}, {"urd","ur"},
    {"uzb","uz"}, {"vai",""}, {"ven","ve"}, {"vie","vi"}, {"vol","vo"}, {"vot",""},
    {"wak",""}, {"wal",""}, {"war",""}, {"was",""}, {"wel",""}, {"wen",""},
    {"wln","wa"}, {"wol","wo"}, {"xal",""}, {"xho","xh"}, {"yao",""}, {"yap",""},
    {"yid","yi"}, {"yor","yo"}, {"ypk",""}, {"zap",""}, {"zbl",""}, {"zen",""},
    {"zgh",""}, {"zha","za"}, {"zho","zh"}, {"znd",""}, {"zul","zu"}, {"zun",""},
    {"zxx",""}, {"zza",""},
};

/* Strict: `in` must be exactly a three-letter ISO 639-2 code (any case). */
static bool iso639_2_lookup(const char *in, char out[4]) {
    if (strlen(in) != 3) return false;
    for (size_t i = 0; i < sizeof(ISO639_2) / sizeof(ISO639_2[0]); i++) {
        if (strcasecmp(in, ISO639_2[i].code) == 0) {
            memcpy(out, ISO639_2[i].code, 4);
            return true;
        }
    }
    return false;
}

/* Lenient, for tags written by other programs: accepts "por", "POR", "pt" and "pt-BR".
 * Anything unrecognised, and "und" (undetermined), comes out empty. */
static void normalize_language_tag(const char *raw, char out[4]) {
    out[0] = '\0';
    size_t len = strcspn(raw, "-_;,/ ");
    if (len == 3) {
        char primary[4] = {raw[0], raw[1], raw[2], '\0'};
        if (!iso639_2_lookup(primary, out) || strcmp(out, "und") == 0) out[0] = '\0';
    } else if (len == 2) {
        for (size_t i = 0; i < sizeof(ISO639_2) / sizeof(ISO639_2[0]); i++) {
            if (ISO639_2[i].code1[0] && strncasecmp(raw, ISO639_2[i].code1, 2) == 0) {
                memcpy(out, ISO639_2[i].code, 4);
                return;
            }
        }
    }
}

/* Reduces a URL to something comparable, so different links to one video match:
 * YouTube links become "yt:<video id>"; others lose the scheme, "www.", fragment and last "/".
 * Leaves `out` empty when `url` is not an http(s) link. */
static void url_key(const char *url, char *out, size_t out_sz) {
    out[0] = '\0';
    while (*url == ' ') url++;
    if (strncasecmp(url, "https://", 8) == 0) url += 8;
    else if (strncasecmp(url, "http://", 7) == 0) url += 7;
    else return;
    if (strncasecmp(url, "www.", 4) == 0) url += 4;
    else if (strncasecmp(url, "m.", 2) == 0) url += 2;
    else if (strncasecmp(url, "music.youtube.", 14) == 0) url += 6;

    const char *id = NULL;
    if (strncasecmp(url, "youtu.be/", 9) == 0) {
        id = url + 9;
    } else if (strncasecmp(url, "youtube.com/", 12) == 0) {
        const char *path = url + 12;
        if (strncmp(path, "shorts/", 7) == 0) id = path + 7;
        else if (strncmp(path, "embed/", 6) == 0 || strncmp(path, "live/", 5) == 0) id = strchr(path, '/') + 1;
        else if (strncmp(path, "watch?", 6) == 0) {
            const char *v = strstr(path, "?v=");
            if (!v) v = strstr(path, "&v=");
            if (v) id = v + 3;
        }
    }
    if (id) {
        int len = (int)strcspn(id, "?&#/ ");
        if (len > 0) snprintf(out, out_sz, "yt:%.*s", len, id);
        return;
    }

    size_t len = strcspn(url, "# ");
    while (len > 0 && url[len - 1] == '/') len--;
    /* A link too long to store whole would match its neighbours, so it gets no key */
    if (len < out_sz) snprintf(out, out_sz, "%.*s", (int)len, url);
}

static void get_history_file_path(char *out, size_t out_sz) {
    const char *state_home = getenv("XDG_STATE_HOME");
    if (state_home && state_home[0]) {
        snprintf(out, out_sz, "%s/audioPlayer/history.tsv", state_home);
        return;
    }
    const char *home = getenv("HOME");
    if (home && home[0]) {
        snprintf(out, out_sz, "%s/.local/state/audioPlayer/history.tsv", home);
    } else {
        out[0] = '\0';
    }
}


static void headless_get_state_path(char *out, size_t out_sz) {
    const char *xdg = getenv("XDG_RUNTIME_DIR");
    if (xdg && xdg[0] != '\0') {
        snprintf(out, out_sz, "%s/audioPlayer/state.json", xdg);
    } else {
        snprintf(out, out_sz, "/tmp/audioPlayer-%d/audioPlayer/state.json", (int)getuid());
    }
}

static void headless_ipc_init_paths(Player *p) {
    (void)p;
    char dir[1024];
    const char *xdg = getenv("XDG_RUNTIME_DIR");
    if (xdg && xdg[0] != '\0') {
        snprintf(dir, sizeof(dir), "%s/audioPlayer", xdg);
    } else {
        snprintf(dir, sizeof(dir), "/tmp/audioPlayer-%d/audioPlayer", (int)getuid());
    }
    mkdir(dir, 0700);
}

static const char *json_find_key_val(const char *json, const char *key) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return NULL;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == ':') p++;
    return p;
}

static bool headless_read_state(Player *p, PlayerIpcState *out) {
    (void)p;
    char state_path[1024];
    headless_get_state_path(state_path, sizeof(state_path));

    FILE *fp = fopen(state_path, "r");
    if (!fp) return false;

    char buf[4096];
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    if (n == 0) return false;
    buf[n] = '\0';

    memset(out, 0, sizeof(*out));
    const char *val = NULL;

    if ((val = json_find_key_val(buf, "pid"))) {
        out->pid = (pid_t)strtol(val, NULL, 10);
    }
    if ((val = json_find_key_val(buf, "posSec"))) {
        out->posSec = strtod(val, NULL);
    }
    if ((val = json_find_key_val(buf, "lenSec"))) {
        out->lenSec = strtod(val, NULL);
    }
    if ((val = json_find_key_val(buf, "volume"))) {
        out->volume = strtod(val, NULL);
    }
    if ((val = json_find_key_val(buf, "shuffle"))) {
        out->shuffle = (strncmp(val, "true", 4) == 0);
    }
    if ((val = json_find_key_val(buf, "status")) && *val == '"') {
        sscanf(val + 1, "%31[^\"]", out->status);
    }
    if ((val = json_find_key_val(buf, "title")) && *val == '"') {
        sscanf(val + 1, "%511[^\"]", out->title);
    }
    if ((val = json_find_key_val(buf, "artist")) && *val == '"') {
        sscanf(val + 1, "%511[^\"]", out->artist);
    }
    if ((val = json_find_key_val(buf, "nextTitle")) && *val == '"') {
        sscanf(val + 1, "%255[^\"]", out->nextTitle);
    }
    if ((val = json_find_key_val(buf, "nextArtist")) && *val == '"') {
        sscanf(val + 1, "%255[^\"]", out->nextArtist);
    }
    if ((val = json_find_key_val(buf, "nextPath")) && *val == '"') {
        sscanf(val + 1, "%1023[^\"]", out->nextPath);
    }
    if ((val = json_find_key_val(buf, "path")) && *val == '"') {
        sscanf(val + 1, "%1023[^\"]", out->path);
    }

    return true;
}

static void apply_ipc_state_to_player(Player *p, const PlayerIpcState *st) {
    p->paused = (strcmp(st->status, "Playing") != 0);
    p->current_pos_sec = st->posSec;
    p->shuffle_enabled = st->shuffle;
    if (st->volume > 0.0 && SDL_GetTicksNS() >= p->volume_hold_until_ns) {
        p->volume = (int)(st->volume * 100.0 + 0.5);
    }

    int next_idx = p->track_idx;
    if (strcmp(st->status, "Stopped") == 0 && st->path[0] == 0) {
        if (next_idx < 0 && p->playlist.count > 0) {
            next_idx = 0;
        }
    } else if (st->path[0]) {
        int found = -1;
        for (size_t i = 0; i < p->playlist.count; i++) {
            if (strcmp(p->playlist.items[i], st->path) == 0) {
                found = (int)i;
                break;
            }
        }
        if (found < 0 && playlist_add_path(&p->playlist, st->path) && p->playlist.count > 0) {
            found = (int)p->playlist.count - 1;
        }
        if (found >= 0) {
            next_idx = found;
        }
    }

    if (next_idx < 0 && p->playlist.count > 0) {
        next_idx = 0;
    }

    if (next_idx >= 0 && next_idx < (int)p->playlist.count) {
        if (p->track_idx != next_idx || !p->meta.valid) {
            p->track_idx = next_idx;
            p->meta = fetch_track_meta(p->playlist.items[next_idx]);
            sync_shuffle_pos_to_track(p);
        }
    } else {
        p->track_idx = -1;
        memset(&p->meta, 0, sizeof(p->meta));
    }

    if (st->lenSec > 0.0) {
        p->meta.duration_sec = st->lenSec;
    }
    if (st->title[0]) {
        snprintf(p->meta.title, sizeof(p->meta.title), "%.*s",
                 (int)(sizeof(p->meta.title) - 1), st->title);
    }
    if (st->artist[0]) {
        snprintf(p->meta.artist, sizeof(p->meta.artist), "%.*s",
                 (int)(sizeof(p->meta.artist) - 1), st->artist);
    }
    snprintf(p->ipc_next_title, sizeof(p->ipc_next_title), "%s", st->nextTitle);
    snprintf(p->ipc_next_artist, sizeof(p->ipc_next_artist), "%s", st->nextArtist);
}

static void record_track_listened(const char *track_path) {
    if (!track_path || !track_path[0]) {
        return;
    }
    char hist_path[PATH_MAX];
    get_history_file_path(hist_path, sizeof(hist_path));
    if (!hist_path[0]) {
        return;
    }

    /* Ensure ~/.local/state and ~/.local/state/audioPlayer exist */
    char dir_buf[PATH_MAX];
    snprintf(dir_buf, sizeof(dir_buf), "%s", hist_path);
    char *slash = strrchr(dir_buf, '/');
    if (slash) {
        *slash = '\0';
        char *parent_slash = strrchr(dir_buf, '/');
        if (parent_slash) {
            *parent_slash = '\0';
            mkdir(dir_buf, 0755);
            *parent_slash = '/';
        }
        mkdir(dir_buf, 0755);
    }

    char tmp_path[PATH_MAX + 16];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", hist_path);

    FILE *out = fopen(tmp_path, "w");
    if (!out) {
        return;
    }

    FILE *in = fopen(hist_path, "r");
    if (in) {
        char line[PATH_MAX + 64];
        while (fgets(line, sizeof(line), in)) {
            char *tab = strchr(line, '\t');
            if (!tab) {
                continue;
            }
            size_t path_len = (size_t)(tab - line);
            if (strlen(track_path) == path_len && strncmp(line, track_path, path_len) == 0) {
                continue; /* Replace existing entry with updated timestamp */
            }
            fputs(line, out);
        }
        fclose(in);
    }

    fprintf(out, "%s\t%lld\n", track_path, (long long)time(NULL));
    fclose(out);
    rename(tmp_path, hist_path);
}

static void load_listen_timestamps(Player *p) {
    if (!p->lib_items || p->lib_count == 0) {
        return;
    }
    for (size_t i = 0; i < p->lib_count; i++) {
        p->lib_items[i].last_listened = 0;
    }

    char hist_path[PATH_MAX];
    get_history_file_path(hist_path, sizeof(hist_path));
    FILE *f = hist_path[0] ? fopen(hist_path, "r") : NULL;
    if (!f) {
        return;
    }

    char line[PATH_MAX + 64];
    while (fgets(line, sizeof(line), f)) {
        char *tab = strchr(line, '\t');
        if (!tab) {
            continue;
        }
        *tab = '\0';
        time_t ts = (time_t)strtoll(tab + 1, NULL, 10);
        for (size_t i = 0; i < p->lib_count; i++) {
            if (strcmp(p->lib_items[i].path, line) == 0) {
                p->lib_items[i].last_listened = ts;
                break;
            }
        }
    }
    fclose(f);
}

static int cmp_lib_title_az(const void *a, const void *b) {
    const MusicLibraryItem *ia = (const MusicLibraryItem *)a;
    const MusicLibraryItem *ib = (const MusicLibraryItem *)b;
    return strcasecmp(ia->title, ib->title);
}

static int cmp_lib_title_za(const void *a, const void *b) {
    return -cmp_lib_title_az(a, b);
}

static int cmp_lib_recent(const void *a, const void *b) {
    const MusicLibraryItem *ia = (const MusicLibraryItem *)a;
    const MusicLibraryItem *ib = (const MusicLibraryItem *)b;
    if (ia->last_listened != ib->last_listened) {
        return (ib->last_listened > ia->last_listened) ? 1 : -1;
    }
    return strcasecmp(ia->title, ib->title);
}

static int cmp_lib_oldest(const void *a, const void *b) {
    const MusicLibraryItem *ia = (const MusicLibraryItem *)a;
    const MusicLibraryItem *ib = (const MusicLibraryItem *)b;
    /* Place unlistened tracks (0) after listened tracks, then oldest timestamp first */
    if (ia->last_listened == 0 && ib->last_listened != 0) return 1;
    if (ib->last_listened == 0 && ia->last_listened != 0) return -1;
    if (ia->last_listened != ib->last_listened) {
        return (ia->last_listened < ib->last_listened) ? -1 : 1;
    }
    return strcasecmp(ia->title, ib->title);
}

static int cmp_lib_first_added(const void *a, const void *b) {
    const MusicLibraryItem *ia = (const MusicLibraryItem *)a;
    const MusicLibraryItem *ib = (const MusicLibraryItem *)b;
    if (ia->added_at != ib->added_at) {
        return (ia->added_at < ib->added_at) ? -1 : 1;
    }
    return cmp_lib_title_az(a, b);
}

static int cmp_lib_last_added(const void *a, const void *b) {
    const MusicLibraryItem *ia = (const MusicLibraryItem *)a;
    const MusicLibraryItem *ib = (const MusicLibraryItem *)b;
    if (ia->added_at != ib->added_at) {
        return (ia->added_at > ib->added_at) ? -1 : 1;
    }
    return cmp_lib_title_az(a, b);
}

/* Songs without an artist go last in both directions; each artist's songs run A-Z by title. */
static int cmp_lib_artist(const void *a, const void *b, int direction) {
    const MusicLibraryItem *ia = (const MusicLibraryItem *)a;
    const MusicLibraryItem *ib = (const MusicLibraryItem *)b;
    if (!ia->artist[0] != !ib->artist[0]) {
        return ia->artist[0] ? -1 : 1;
    }
    int by_artist = strcasecmp(ia->artist, ib->artist);
    if (by_artist != 0) {
        return (by_artist < 0) ? -direction : direction;
    }
    return cmp_lib_title_az(a, b);
}

static int cmp_lib_artist_az(const void *a, const void *b) {
    return cmp_lib_artist(a, b, 1);
}

static int cmp_lib_artist_za(const void *a, const void *b) {
    return cmp_lib_artist(a, b, -1);
}

/* Ordered by code. Songs without a language go last in A-Z and first in Z-A; ties run A-Z by title. */
static int cmp_lib_language(const void *a, const void *b, int direction) {
    const MusicLibraryItem *ia = (const MusicLibraryItem *)a;
    const MusicLibraryItem *ib = (const MusicLibraryItem *)b;
    if (!ia->language[0] != !ib->language[0]) {
        return ia->language[0] ? -direction : direction;
    }
    int by_language = strcmp(ia->language, ib->language);
    if (by_language != 0) {
        return (by_language < 0) ? -direction : direction;
    }
    return cmp_lib_title_az(a, b);
}

static int cmp_lib_language_az(const void *a, const void *b) {
    return cmp_lib_language(a, b, 1);
}

static int cmp_lib_language_za(const void *a, const void *b) {
    return cmp_lib_language(a, b, -1);
}

/* The chooser's sort order is a user preference, so it lives in the config dir, not the cache. */
static bool get_sort_mode_path(char *out, size_t out_sz) {
    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    int n;
    if (xdg && xdg[0]) {
        n = snprintf(out, out_sz, "%s/audioPlayer/sort_mode", xdg);
    } else if (home && home[0]) {
        n = snprintf(out, out_sz, "%s/.config/audioPlayer/sort_mode", home);
    } else {
        return false;
    }
    return n > 0 && (size_t)n < out_sz;
}

static void save_sort_mode(ChooserSortMode mode) {
    char path[PATH_MAX];
    if (!get_sort_mode_path(path, sizeof(path))) return;

    /* Create each missing parent directory */
    for (char *slash = strchr(path + 1, '/'); slash; slash = strchr(slash + 1, '/')) {
        *slash = '\0';
        mkdir(path, 0700);
        *slash = '/';
    }

    FILE *fp = fopen(path, "w");
    if (!fp) return;
    fprintf(fp, "%d\n", (int)mode);
    fclose(fp);
}

static ChooserSortMode load_sort_mode(void) {
    char path[PATH_MAX];
    int mode = SORT_TITLE_AZ;
    if (get_sort_mode_path(path, sizeof(path))) {
        FILE *fp = fopen(path, "r");
        if (fp) {
            if (fscanf(fp, "%d", &mode) != 1 || mode < 0 || mode >= SORT_MODE_COUNT) {
                mode = SORT_TITLE_AZ;
            }
            fclose(fp);
        }
    }
    return (ChooserSortMode)mode;
}

static bool ci_contains(const char *haystack, const char *needle) {
    if (!needle || !needle[0]) return true;
    if (!haystack || !haystack[0]) return false;
    size_t nlen = strlen(needle);
    for (const char *h = haystack; *h; h++) {
        size_t i = 0;
        while (i < nlen && h[i] &&
               tolower((unsigned char)h[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return true;
    }
    return false;
}

static void chooser_rebuild_filter(Player *p) {
    if (!p) return;
    p->lib_filtered_count = 0;
    if (p->lib_count == 0) {
        p->lib_offset = 0;
        p->lib_selected_idx = -1;
        return;
    }
    if (p->lib_filtered_cap < p->lib_count) {
        int *next = realloc(p->lib_filtered, p->lib_count * sizeof(int));
        if (!next) return;
        p->lib_filtered = next;
        p->lib_filtered_cap = p->lib_count;
    }
    const char *q = p->chooser_search_query;
    for (size_t i = 0; i < p->lib_count; i++) {
        const MusicLibraryItem *it = &p->lib_items[i];
        if (!q[0] || ci_contains(it->title, q) || ci_contains(it->artist, q) ||
            ci_contains(basename_ptr(it->path), q)) {
            p->lib_filtered[p->lib_filtered_count++] = (int)i;
        }
    }
    p->lib_offset = 0;
    if (p->lib_filtered_count == 0) {
        if (p->lib_selected_idx >= 0) p->lib_selected_idx = -1;
    } else if (p->lib_selected_idx >= (int)p->lib_filtered_count) {
        p->lib_selected_idx = 0;
    } else if (p->lib_selected_idx < 0 && q[0]) {
        p->lib_selected_idx = 0;
    }
}

static void apply_chooser_sort(Player *p) {
    if (p->lib_count <= 1) {
        chooser_rebuild_filter(p);
        return;
    }
    int (*cmp_fn)(const void *, const void *) = cmp_lib_title_az;
    switch (p->sort_mode) {
        case SORT_TITLE_ZA:        cmp_fn = cmp_lib_title_za; break;
        case SORT_FIRST_ADDED:     cmp_fn = cmp_lib_first_added; break;
        case SORT_LAST_ADDED:      cmp_fn = cmp_lib_last_added;  break;
        case SORT_RECENT_LISTENED: cmp_fn = cmp_lib_recent;   break;
        case SORT_OLDEST_LISTENED: cmp_fn = cmp_lib_oldest;   break;
        case SORT_ARTIST_AZ:       cmp_fn = cmp_lib_artist_az; break;
        case SORT_ARTIST_ZA:       cmp_fn = cmp_lib_artist_za; break;
        case SORT_LANGUAGE_AZ:     cmp_fn = cmp_lib_language_az; break;
        case SORT_LANGUAGE_ZA:     cmp_fn = cmp_lib_language_za; break;
        case SORT_TITLE_AZ:
        default:                   cmp_fn = cmp_lib_title_az; break;
    }
    qsort(p->lib_items, p->lib_count, sizeof(MusicLibraryItem), cmp_fn);
    chooser_rebuild_filter(p);
}

static const char *sort_mode_label(ChooserSortMode mode) {
    switch (mode) {
        case SORT_TITLE_AZ:        return "Title (A-Z)";
        case SORT_TITLE_ZA:        return "Title (Z-A)";
        case SORT_FIRST_ADDED:    return "First Added";
        case SORT_LAST_ADDED:     return "Last Added";
        case SORT_RECENT_LISTENED: return "Recently Listened";
        case SORT_OLDEST_LISTENED: return "Oldest Listened";
        case SORT_ARTIST_AZ:       return "Artist (A-Z)";
        case SORT_ARTIST_ZA:       return "Artist (Z-A)";
        case SORT_LANGUAGE_AZ:     return "Language (A-Z)";
        case SORT_LANGUAGE_ZA:     return "Language (Z-A)";
        default:                   return "Title (A-Z)";
    }
}

static SDL_FRect get_chooser_download_btn_rect(int win_w) {
    (void)win_w;
    float btn_h = 28.0f;
    return (SDL_FRect){CHOOSER_PAD, CHOOSER_PAD, btn_h, btn_h};
}

static SDL_FRect get_chooser_search_box_rect(int win_w) {
    SDL_FRect dl_btn = get_chooser_download_btn_rect(win_w);
    float w = (float)win_w >= 640.0f ? 190.0f : 130.0f;
    return (SDL_FRect){dl_btn.x + dl_btn.w + 8.0f, dl_btn.y, w, dl_btn.h};
}

static SDL_FRect get_chooser_edit_toggle_rect(int win_w) {
    SDL_FRect search_box = get_chooser_search_box_rect(win_w);
    return (SDL_FRect){search_box.x + search_box.w + 8.0f, search_box.y, 72.0f, search_box.h};
}

static SDL_FRect get_chooser_sort_btn_rect(int win_w) {
    SDL_FRect edit_btn = get_chooser_edit_toggle_rect(win_w);
    return (SDL_FRect){edit_btn.x + edit_btn.w + 8.0f, edit_btn.y, 216.0f, edit_btn.h};
}

static SDL_FRect get_chooser_sort_item_rect(int win_w, int opt_idx) {
    SDL_FRect btn = get_chooser_sort_btn_rect(win_w);
    SDL_FRect r = {
        btn.x,
        btn.y + btn.h + 4.0f + (float)opt_idx * 30.0f,
        btn.w,
        28.0f
    };
    return r;
}

static void start_background_download(Player *p, const char *url) {
    if (!p || !url || !url[0] || p->download_pid > 0) {
        return;
    }

    /* Compares against the already loaded library: no network, no extra processes */
    char key[256];
    url_key(url, key, sizeof(key));
    for (size_t i = 0; key[0] && i < p->lib_count; i++) {
        if (strcmp(p->lib_items[i].source_key, key) != 0) continue;
        snprintf(p->download_status, sizeof(p->download_status), "Already downloaded");
        /* Point at the song */
        p->lib_selected_idx = (int)i;
        if ((int)i < p->lib_offset || (int)i >= p->lib_offset + CHOOSER_VISIBLE_ROWS) {
            p->lib_offset = (int)i;
            int max_offset = (int)p->lib_count - CHOOSER_VISIBLE_ROWS;
            if (p->lib_offset > max_offset) p->lib_offset = max_offset > 0 ? max_offset : 0;
        }
        return;
    }

    const char *base = getenv("XDG_MUSIC_DIR");
    char music_dir[PATH_MAX];
    if (base && base[0]) {
        snprintf(music_dir, sizeof(music_dir), "%s", base);
    } else {
        const char *home = getenv("HOME");
        if (!home || !home[0]) return;
        snprintf(music_dir, sizeof(music_dir), "%s/Music", home);
    }
    mkdir(music_dir, 0755);

    char out_tmpl[PATH_MAX + 32];
    int tmpl_n = snprintf(out_tmpl, sizeof(out_tmpl), "%s/%%(title)s.%%(ext)s", music_dir);
    if (tmpl_n < 0 || (size_t)tmpl_n >= sizeof(out_tmpl)) {
        return;
    }

    pid_t pid = fork();
    if (pid < 0) {
        snprintf(p->download_status, sizeof(p->download_status), "Download failed");
        return;
    }
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO) close(devnull);
        }
        /* --embed-metadata also writes the audio language whenever the site reports one */
        execlp("yt-dlp", "yt-dlp",
               "--no-playlist",
               "-x",
               "--audio-format", "opus",
               "--embed-metadata",
               "-o", out_tmpl,
               url, (char *)NULL);
        _exit(127);
    }

    p->download_pid = pid;
    snprintf(p->download_status, sizeof(p->download_status), "Downloading...");
}

static SDL_FRect get_chooser_row_edit_rect(SDL_FRect row_rect) {
    SDL_FRect r = {
        row_rect.x + 8.0f,
        row_rect.y + 4.0f,
        24.0f,
        row_rect.h - 8.0f
    };
    return r;
}

static void draw_pencil_icon(SDL_Renderer *ren, SDL_FRect box, SDL_Color color) {
    float cx = box.x + box.w * 0.5f;
    float cy = box.y + box.h * 0.5f;
    SDL_SetRenderDrawColor(ren, color.r, color.g, color.b, color.a);
    SDL_RenderLine(ren, cx - 5.0f, cy + 5.0f, cx + 4.0f, cy - 4.0f);
    SDL_RenderLine(ren, cx - 4.0f, cy + 5.0f, cx + 5.0f, cy - 4.0f);
    SDL_RenderLine(ren, cx - 5.0f, cy + 5.0f, cx - 6.0f, cy + 6.0f);
    SDL_RenderLine(ren, cx + 3.0f, cy - 5.0f, cx + 6.0f, cy - 2.0f);
}

static bool save_track_metadata_ffmpeg(Player *p, int lib_idx, const char *new_title, const char *new_artist,
                                       const char *new_lang) {
    if (!p || lib_idx < 0 || (size_t)lib_idx >= p->lib_count) {
        return false;
    }

    MusicLibraryItem *item = &p->lib_items[lib_idx];
    const char *src_path = item->path;
    const char *ext = strrchr(src_path, '.');
    if (!ext) {
        ext = ".opus";
    }

    char tmp_path[PATH_MAX + 16];
    int n = snprintf(tmp_path, sizeof(tmp_path), "%s.meta_tmp%s", src_path, ext);
    if (n < 0 || (size_t)n >= sizeof(tmp_path)) {
        return false;
    }

    /* Leave the language tag alone unless it was edited, so a tag we don't recognise survives */
    bool lang_changed = strcmp(new_lang, item->language) != 0;

    char title_arg[300];
    char artist_arg[300];
    char lang_arg[16];
    snprintf(title_arg, sizeof(title_arg), "title=%s", new_title ? new_title : "");
    snprintf(artist_arg, sizeof(artist_arg), "artist=%s", new_artist ? new_artist : "");
    snprintf(lang_arg, sizeof(lang_arg), "language=%s", new_lang);

    pid_t pid = fork();
    if (pid < 0) {
        return false;
    }
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO) close(devnull);
        }
        const char *argv[32] = {
            "ffmpeg", "-y", "-v", "error",
            "-i", src_path,
            "-vn", "-c:a", "copy",
            "-map_metadata", "0",
            "-map_metadata:s:a", "0:s:a",
            "-metadata", title_arg,
            "-metadata", artist_arg,
            "-metadata:s:a:0", title_arg,
            "-metadata:s:a:0", artist_arg,
        };
        int argc = 0;
        while (argv[argc]) argc++;
        if (lang_changed) {
            argv[argc++] = "-metadata";
            argv[argc++] = lang_arg;
            argv[argc++] = "-metadata:s:a:0";
            argv[argc++] = lang_arg;
        }
        argv[argc++] = tmp_path;
        argv[argc] = NULL;
        execvp("ffmpeg", (char *const *)argv);
        _exit(127);
    }

    int status = 0;
    if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        unlink(tmp_path);
        return false;
    }

    if (rename(tmp_path, src_path) != 0) {
        unlink(tmp_path);
        return false;
    }

    /* Update in-memory chooser item */
    if (new_title && new_title[0]) {
        snprintf(item->title, sizeof(item->title), "%.*s", (int)(sizeof(item->title) - 1), new_title);
    } else {
        snprintf(item->title, sizeof(item->title), "%.*s", (int)(sizeof(item->title) - 1), basename_ptr(src_path));
    }
    snprintf(item->artist, sizeof(item->artist), "%.*s", (int)(sizeof(item->artist) - 1), new_artist ? new_artist : "");
    snprintf(item->language, sizeof(item->language), "%s", new_lang);
    struct stat st_after;
    if (stat(item->path, &st_after) == 0) {
        item->added_at = st_after.st_mtime;
    }

    /* Update active track metadata in main player if currently loaded */
    if (p->track_idx >= 0 && p->track_idx < (int)p->playlist.count &&
        strcmp(p->playlist.items[p->track_idx], src_path) == 0) {
        snprintf(p->meta.title, sizeof(p->meta.title), "%.*s", (int)(sizeof(p->meta.title) - 1), item->title);
        snprintf(p->meta.artist, sizeof(p->meta.artist), "%.*s", (int)(sizeof(p->meta.artist) - 1), item->artist);
        memcpy(p->meta.language, item->language, sizeof(p->meta.language));
        mpris_notify_state(p);
    }

    if (strcmp(p->next_cached_path, src_path) == 0) {
        p->next_cached_path[0] = '\0';
    }
    apply_chooser_sort(p);
    return true;
}


static SDL_FRect get_focus_rect(int win_w, int idx) {
    if (idx == 0) {
        return get_unify_btn(win_w);
    }
    if (idx == 1) {
        return get_music_folder_btn(win_w);
    }

    static const SDL_FRect bottom_btns[7] = {
        {24.0f,  310.0f, 72.0f, 40.0f}, /* 2: << */
        {104.0f, 310.0f, 72.0f, 40.0f}, /* 3: <- */
        {184.0f, 310.0f, 96.0f, 40.0f}, /* 4: Play/Pause */
        {288.0f, 310.0f, 72.0f, 40.0f}, /* 5: -> */
        {368.0f, 310.0f, 72.0f, 40.0f}, /* 6: >> */
        {448.0f, 310.0f, 100.0f, 40.0f}, /* 7: Shuf */
        {556.0f, 310.0f, 100.0f, 40.0f}  /* 8: Nerd */
    };
    if (idx >= 2 && idx < FOCUS_COUNT) {
        return bottom_btns[idx - 2];
    }

    SDL_FRect empty = {0.0f, 0.0f, 0.0f, 0.0f};
    return empty;
}

typedef struct {
    char *path;
    time_t mtime;
    int64_t size;
    char title[256];
    char artist[256];
    char duration_str[16];
    char language[4];
    char source_key[256];
} MetaCacheEntry;

typedef struct {
    MetaCacheEntry *items;
    size_t count;
    size_t cap;
    bool dirty;
} MetaCache;

static void get_meta_cache_path(char *out, size_t out_sz) {
    const char *cache_home = getenv("XDG_CACHE_HOME");
    if (cache_home && cache_home[0]) {
        snprintf(out, out_sz, "%s/audioPlayer/lib_meta.tsv", cache_home);
        return;
    }
    const char *home = getenv("HOME");
    if (home && home[0]) {
        snprintf(out, out_sz, "%s/.cache/audioPlayer/lib_meta.tsv", home);
    } else if (out_sz > 0) {
        out[0] = '\0';
    }
}

static void sanitize_tsv_field(const char *in, char *out, size_t out_sz) {
    size_t j = 0;
    for (size_t i = 0; in && in[i] != '\0' && j + 1 < out_sz; i++) {
        char c = in[i];
        if (c == '\t' || c == '\n' || c == '\r') {
            c = ' ';
        }
        out[j++] = c;
    }
    out[j] = '\0';
}

static int cmp_meta_cache_entry(const void *a, const void *b) {
    const MetaCacheEntry *ea = (const MetaCacheEntry *)a;
    const MetaCacheEntry *eb = (const MetaCacheEntry *)b;
    return strcmp(ea->path, eb->path);
}

static void load_meta_cache(MetaCache *mc) {
    memset(mc, 0, sizeof(*mc));
    char cache_path[PATH_MAX];
    get_meta_cache_path(cache_path, sizeof(cache_path));
    if (!cache_path[0]) return;

    FILE *f = fopen(cache_path, "r");
    if (!f) return;

    char line[PATH_MAX + 900];
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }
        char *t1 = strchr(line, '\t');
        if (!t1) continue;
        *t1 = '\0';

        char *t2 = strchr(t1 + 1, '\t');
        if (!t2) continue;
        *t2 = '\0';

        char *t3 = strchr(t2 + 1, '\t');
        if (!t3) continue;
        *t3 = '\0';

        char *t4 = strchr(t3 + 1, '\t');
        if (!t4) continue;
        *t4 = '\0';

        char *t5 = strchr(t4 + 1, '\t');
        if (!t5) continue;
        *t5 = '\0';

        /* Lines from before the language column are skipped, so those files get probed again */
        char *t6 = strchr(t5 + 1, '\t');
        if (!t6) continue;
        *t6 = '\0';

        char *t7 = strchr(t6 + 1, '\t');
        if (!t7) continue;
        *t7 = '\0';

        if (mc->count == mc->cap) {
            size_t next_cap = (mc->cap == 0) ? 128 : mc->cap * 2;
            MetaCacheEntry *grown = realloc(mc->items, next_cap * sizeof(MetaCacheEntry));
            if (!grown) break;
            mc->items = grown;
            mc->cap = next_cap;
        }

        MetaCacheEntry *e = &mc->items[mc->count];
        memset(e, 0, sizeof(*e));
        e->path = strdup(line);
        if (!e->path) continue;
        e->mtime = (time_t)strtoll(t1 + 1, NULL, 10);
        e->size = (int64_t)strtoll(t2 + 1, NULL, 10);
        snprintf(e->title, sizeof(e->title), "%s", t3 + 1);
        snprintf(e->artist, sizeof(e->artist), "%s", t4 + 1);
        snprintf(e->duration_str, sizeof(e->duration_str), "%s", t5 + 1);
        snprintf(e->language, sizeof(e->language), "%s", t6 + 1);
        snprintf(e->source_key, sizeof(e->source_key), "%s", t7 + 1);
        mc->count++;
    }
    fclose(f);

    if (mc->count > 1) {
        qsort(mc->items, mc->count, sizeof(MetaCacheEntry), cmp_meta_cache_entry);
    }
}

static const MetaCacheEntry *lookup_meta_cache(const MetaCache *mc, const char *path, time_t mtime, int64_t size) {
    if (!mc || mc->count == 0) return NULL;
    MetaCacheEntry key;
    key.path = (char *)path;
    MetaCacheEntry *found = bsearch(&key, mc->items, mc->count, sizeof(MetaCacheEntry), cmp_meta_cache_entry);
    if (found && found->mtime == mtime && found->size == size) {
        return found;
    }
    return NULL;
}

static void save_meta_cache_from_library(const Player *p) {
    char cache_path[PATH_MAX];
    get_meta_cache_path(cache_path, sizeof(cache_path));
    if (!cache_path[0]) return;

    char dir_path[PATH_MAX];
    snprintf(dir_path, sizeof(dir_path), "%s", cache_path);
    char *slash = strrchr(dir_path, '/');
    if (slash) {
        *slash = '\0';
        mkdir(dir_path, 0755);
    }

    char tmp_path[PATH_MAX];
    int n = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", cache_path);
    if (n < 0 || (size_t)n >= sizeof(tmp_path)) return;

    FILE *out = fopen(tmp_path, "w");
    if (!out) return;

    char clean_path[PATH_MAX], clean_title[256], clean_artist[256], clean_dur[32], clean_key[256];
    for (size_t i = 0; i < p->lib_count; i++) {
        struct stat st;
        if (stat(p->lib_items[i].path, &st) != 0) continue;
        sanitize_tsv_field(p->lib_items[i].path, clean_path, sizeof(clean_path));
        sanitize_tsv_field(p->lib_items[i].title, clean_title, sizeof(clean_title));
        sanitize_tsv_field(p->lib_items[i].artist, clean_artist, sizeof(clean_artist));
        sanitize_tsv_field(p->lib_items[i].duration_str, clean_dur, sizeof(clean_dur));
        sanitize_tsv_field(p->lib_items[i].source_key, clean_key, sizeof(clean_key));
        fprintf(out, "%s\t%lld\t%lld\t%s\t%s\t%s\t%s\t%s\n",
                clean_path, (long long)st.st_mtime, (long long)st.st_size,
                clean_title, clean_artist, clean_dur, p->lib_items[i].language, clean_key);
    }
    fclose(out);
    rename(tmp_path, cache_path);
}

static void free_meta_cache(MetaCache *mc) {
    for (size_t i = 0; i < mc->count; i++) {
        free(mc->items[i].path);
    }
    free(mc->items);
    mc->items = NULL;
    mc->count = 0;
    mc->cap = 0;
}

static void free_music_library(Player *p) {
    for (size_t i = 0; i < p->lib_count; i++) {
        free(p->lib_items[i].path);
    }
    free(p->lib_items);
    p->lib_items = NULL;
    p->lib_count = 0;
    p->lib_cap = 0;
    free(p->lib_filtered);
    p->lib_filtered = NULL;
    p->lib_filtered_count = 0;
    p->lib_filtered_cap = 0;
    p->lib_scroll_offset = 0;
    p->lib_hover_idx = -1;
}

static int cmp_lib_item(const void *a, const void *b) {
    const MusicLibraryItem *ia = (const MusicLibraryItem *)a;
    const MusicLibraryItem *ib = (const MusicLibraryItem *)b;
    return strcasecmp(ia->title, ib->title);
}

static void scan_music_dir_recursive(Player *p, const char *dir_path, MetaCache *mc) {
    DIR *dir = opendir(dir_path);
    if (!dir) {
        return;
    }

    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }

        char full[PATH_MAX];
        int n = snprintf(full, sizeof(full), "%s/%s", dir_path, ent->d_name);
        if (n < 0 || (size_t)n >= sizeof(full)) {
            continue;
        }

        struct stat st;
        if (stat(full, &st) != 0) {
            continue;
        }

        if (S_ISDIR(st.st_mode)) {
            scan_music_dir_recursive(p, full, mc);
        } else if (S_ISREG(st.st_mode) && is_supported_audio_file(ent->d_name)) {
            if (p->lib_count == p->lib_cap) {
                size_t next_cap = (p->lib_cap == 0) ? 64 : p->lib_cap * 2;
                MusicLibraryItem *grown = realloc(p->lib_items, next_cap * sizeof(MusicLibraryItem));
                if (!grown) {
                    continue;
                }
                p->lib_items = grown;
                p->lib_cap = next_cap;
            }

            MusicLibraryItem *item = &p->lib_items[p->lib_count];
            memset(item, 0, sizeof(*item));
            item->path = strdup(full);
            if (!item->path) {
                continue;
            }
            item->added_at = st.st_mtime;

            const MetaCacheEntry *cached = lookup_meta_cache(mc, full, st.st_mtime, (int64_t)st.st_size);
            if (cached) {
                snprintf(item->title, sizeof(item->title), "%s", cached->title);
                snprintf(item->artist, sizeof(item->artist), "%s", cached->artist);
                snprintf(item->duration_str, sizeof(item->duration_str), "%s", cached->duration_str);
                memcpy(item->language, cached->language, sizeof(item->language));
                memcpy(item->source_key, cached->source_key, sizeof(item->source_key));
            } else {
                TrackMeta meta = fetch_track_meta(full);
                if (meta.title[0] != '\0') {
                    snprintf(item->title, sizeof(item->title), "%s", meta.title);
                } else {
                    snprintf(item->title, sizeof(item->title), "%.*s", (int)(sizeof(item->title) - 1), basename_ptr(full));
                }
                snprintf(item->artist, sizeof(item->artist), "%s", meta.artist);
                memcpy(item->language, meta.language, sizeof(item->language));
                memcpy(item->source_key, meta.source_key, sizeof(item->source_key));
                format_clock(meta.duration_sec, item->duration_str, sizeof(item->duration_str));
                if (mc) mc->dirty = true;
            }

            p->lib_count++;
        }
    }

    closedir(dir);
}

static void refresh_music_library(Player *p) {
    free_music_library(p);

    const char *base = getenv("XDG_MUSIC_DIR");
    char fallback[PATH_MAX];
    if (!base || !base[0]) {
        const char *home = getenv("HOME");
        if (!home || !home[0]) {
            return;
        }
        snprintf(fallback, sizeof(fallback), "%s/Music", home);
        base = fallback;
    }

    MetaCache mc;
    load_meta_cache(&mc);
    scan_music_dir_recursive(p, base, &mc);
    if (mc.dirty || p->lib_count != mc.count) {
        save_meta_cache_from_library(p);
    }
    free_meta_cache(&mc);

    if (p->lib_count > 1) {
        qsort(p->lib_items, p->lib_count, sizeof(MusicLibraryItem), cmp_lib_item);
    }

    load_listen_timestamps(p);
    apply_chooser_sort(p);
}

static void apply_window_height(Player *p);

static void close_music_chooser(Player *p) {
    if (p->window && (p->chooser_search_active || p->download_modal_open || p->meta_editor_open)) {
        SDL_StopTextInput(p->window);
    }
    p->chooser_search_active = false;
    p->chooser_search_query[0] = '\0';
    p->chooser_search_cursor = 0;
    p->sort_menu_open = false;
    p->sort_menu_hover = -1;
    p->download_modal_open = false;
    p->meta_editor_open = false;
    p->chooser_show_shortcuts = false;
    p->chooser_shortcut_hover_idx = -1;
    p->chooser_open = false;
    if (p->window) {
        apply_window_height(p);
    }
}

static void open_music_chooser(Player *p) {
    if (p->chooser_open) {
        return;
    }

    if (p->lib_count == 0 || p->lib_synced_gen != p->playlist_gen) {
        refresh_music_library(p);
        p->lib_synced_gen = p->playlist_gen;
    }

    p->chooser_open = true;
    p->chooser_focus_visible = false;
    p->chooser_show_shortcuts = false;
    p->chooser_shortcut_hover_idx = -1;
    p->sort_menu_open = false;
    p->sort_menu_hover = -1;
    p->lib_offset = 0;
    p->lib_selected_idx = (p->lib_count > 0) ? 0 : -1;

    if (p->lib_count > 0 && p->track_idx >= 0 && p->track_idx < (int)p->playlist.count) {
        for (size_t i = 0; i < p->lib_count; i++) {
            if (strcmp(p->lib_items[i].path, p->playlist.items[p->track_idx]) == 0) {
                p->lib_selected_idx = (int)i;
                break;
            }
        }
        if (p->lib_selected_idx >= CHOOSER_VISIBLE_ROWS) {
            p->lib_offset = p->lib_selected_idx - CHOOSER_VISIBLE_ROWS + 1;
        }
    }
    if (p->window) {
        apply_window_height(p);
    }
}

#define TEXT_CACHE_CAP 64

typedef struct {
    SDL_Renderer *ren;
    TTF_Font *font;
    uint32_t rgba;
    char text[280];
    SDL_Texture *tex;
    float w;
    float h;
    uint64_t last_used;
} TextCacheSlot;

static TextCacheSlot g_text_cache[TEXT_CACHE_CAP];
static uint64_t g_text_cache_clock = 0;

static void flush_text_cache_for_renderer(SDL_Renderer *ren) {
    for (int i = 0; i < TEXT_CACHE_CAP; i++) {
        if (g_text_cache[i].tex && (!ren || g_text_cache[i].ren == ren)) {
            SDL_DestroyTexture(g_text_cache[i].tex);
            memset(&g_text_cache[i], 0, sizeof(g_text_cache[i]));
        }
    }
}

static void draw_text_on_renderer(SDL_Renderer *ren, TTF_Font *font,
                                  float x, float y, const char *text, SDL_Color color) {
    if (!ren || !text || !text[0]) {
        return;
    }
    if (font) {
        uint32_t rgba = ((uint32_t)color.r << 24) | ((uint32_t)color.g << 16) |
                        ((uint32_t)color.b << 8)  | (uint32_t)color.a;
        g_text_cache_clock++;

        if (strlen(text) < sizeof(g_text_cache[0].text)) {
            int empty_idx = -1;
            int lru_idx = 0;
            uint64_t oldest_tick = UINT64_MAX;

            for (int i = 0; i < TEXT_CACHE_CAP; i++) {
                if (g_text_cache[i].tex) {
                    if (g_text_cache[i].ren == ren &&
                        g_text_cache[i].font == font &&
                        g_text_cache[i].rgba == rgba &&
                        strcmp(g_text_cache[i].text, text) == 0) {
                        g_text_cache[i].last_used = g_text_cache_clock;
                        SDL_FRect dst = {x, y, g_text_cache[i].w, g_text_cache[i].h};
                        SDL_RenderTexture(ren, g_text_cache[i].tex, NULL, &dst);
                        return;
                    }
                    if (g_text_cache[i].last_used < oldest_tick) {
                        oldest_tick = g_text_cache[i].last_used;
                        lru_idx = i;
                    }
                } else if (empty_idx < 0) {
                    empty_idx = i;
                }
            }

            SDL_Surface *surf = TTF_RenderText_Blended(font, text, 0, color);
            if (surf) {
                SDL_Texture *tex = SDL_CreateTextureFromSurface(ren, surf);
                SDL_DestroySurface(surf);
                if (tex) {
                    int slot = (empty_idx >= 0) ? empty_idx : lru_idx;
                    if (g_text_cache[slot].tex) {
                        SDL_DestroyTexture(g_text_cache[slot].tex);
                    }
                    float w = 0.0f, h = 0.0f;
                    SDL_GetTextureSize(tex, &w, &h);
                    g_text_cache[slot].ren = ren;
                    g_text_cache[slot].font = font;
                    g_text_cache[slot].rgba = rgba;
                    snprintf(g_text_cache[slot].text, sizeof(g_text_cache[slot].text), "%s", text);
                    g_text_cache[slot].tex = tex;
                    g_text_cache[slot].w = w;
                    g_text_cache[slot].h = h;
                    g_text_cache[slot].last_used = g_text_cache_clock;

                    SDL_FRect dst = {x, y, w, h};
                    SDL_RenderTexture(ren, tex, NULL, &dst);
                    return;
                }
            }
        } else {
            SDL_Surface *surf = TTF_RenderText_Blended(font, text, 0, color);
            if (surf) {
                SDL_Texture *tex = SDL_CreateTextureFromSurface(ren, surf);
                SDL_DestroySurface(surf);
                if (tex) {
                    float w = 0.0f, h = 0.0f;
                    SDL_GetTextureSize(tex, &w, &h);
                    SDL_FRect dst = {x, y, w, h};
                    SDL_RenderTexture(ren, tex, NULL, &dst);
                    SDL_DestroyTexture(tex);
                    return;
                }
            }
        }
    }
    SDL_SetRenderDrawColor(ren, color.r, color.g, color.b, color.a);
    SDL_RenderDebugText(ren, x, y, text);
}

typedef struct {
    const char *key_label;
    const char *desc;
} ShortcutItem;

static const ShortcutItem MAIN_SHORTCUTS[] = {
    {"Space / .",   "Play / Pause"},
    {"- / =",       "Volume down / up by 10%"},
    {"S",           "Toggle shuffle"},
    {"U",           "Toggle Bound / Unify mode"},
    {"Right Shift", "Toggle keyboard focus outline"},
    {"Tab",         "Cycle focus (Shift reverses)"},
    {"Enter",       "Activate focused control"},
    {"Left/Right",  "Seek -10s / +10s"},
    {"Up/Down",     "Next / Previous track"},
    {"I",           "Toggle audio codec & file info"},
    {"/",           "Toggle this keybindings panel"},
    {"Q / Esc",     "Close window (music keeps playing)"}
};

#define MAIN_SHORTCUT_COUNT ((int)(sizeof(MAIN_SHORTCUTS) / sizeof(MAIN_SHORTCUTS[0])))

static const ShortcutItem CHOOSER_SHORTCUTS[] = {
    {"Space",        "Toggle keyboard focus outline"},
    {"Tab",          "Cycle focus (Shift reverses)"},
    {"Up/Down, W/S", "Move selection up / down"},
    {"Enter",        "Play selected track"},
    {"F",            "Search by title or artist"},
    {"D",            "Toggle download URL box"},
    {"E",            "Toggle edit metadata mode"},
    {"/",            "Toggle this keybindings panel"},
    {"Q / Esc",      "Close menu or chooser"}
};
#define CHOOSER_SHORTCUT_COUNT ((int)(sizeof(CHOOSER_SHORTCUTS) / sizeof(CHOOSER_SHORTCUTS[0])))

static void get_shortcut_btn_rects(int win_w, float panel_top_y, int count, SDL_FRect out_rects[16]) {
    int cols = 4;
    float side_pad = 24.0f;
    float gap_x = 10.0f;
    float gap_y = 10.0f;
    float btn_h = 32.0f;
    float start_y = panel_top_y + 38.0f;
    float btn_w = ((float)win_w - 2.0f * side_pad - (float)(cols - 1) * gap_x) / (float)cols;

    for (int i = 0; i < count && i < 16; i++) {
        int row = i / cols;
        int col = i % cols;
        out_rects[i].x = side_pad + (float)col * (btn_w + gap_x);
        out_rects[i].y = start_y + (float)row * (btn_h + gap_y);
        out_rects[i].w = btn_w;
        out_rects[i].h = btn_h;
    }
}

static void render_shortcuts_panel(SDL_Renderer *ren, TTF_Font *font, ThemePalette th,
                                   int win_w, float panel_top_y,
                                   const ShortcutItem *items, int count, int hover_idx) {
    SDL_SetRenderDrawColor(ren, th.border.r, th.border.g, th.border.b, th.border.a);
    SDL_RenderLine(ren, 24.0f, panel_top_y + 4.0f, (float)win_w - 24.0f, panel_top_y + 4.0f);

    draw_text_on_renderer(ren, font, 24.0f, panel_top_y + 12.0f,
                          "Keyboard Shortcuts (Hover for Details | / to Close)", th.text_secondary);

    SDL_FRect rects[16];
    get_shortcut_btn_rects(win_w, panel_top_y, count, rects);

    for (int i = 0; i < count; i++) {
        bool is_active = (i == hover_idx);
        draw_rounded_rect(ren, &rects[i], 6.0f,
                          is_active ? th.active_btn : th.surface,
                          is_active ? th.knob : th.border, true, true);

        float tw = (float)(strlen(items[i].key_label) * 8);
        float th_px = 14.0f;
        if (font) {
            int w = 0, h = 0;
            if (TTF_GetStringSize(font, items[i].key_label, 0, &w, &h)) {
                tw = (float)w;
                th_px = (float)h;
            }
        }
        draw_text_on_renderer(ren, font,
                              rects[i].x + (rects[i].w - tw) * 0.5f,
                              rects[i].y + (rects[i].h - th_px) * 0.5f,
                              items[i].key_label, th.text_primary);
    }

    if (hover_idx >= 0 && hover_idx < count) {
        const char *desc = items[hover_idx].desc;
        float dw = (float)(strlen(desc) * 8);
        float dh = 14.0f;
        if (font) {
            int w = 0, h = 0;
            if (TTF_GetStringSize(font, desc, 0, &w, &h)) {
                dw = (float)w;
                dh = (float)h;
            }
        }
        float pop_w = dw + 20.0f;
        float pop_h = dh + 14.0f;
        float pop_x = rects[hover_idx].x + (rects[hover_idx].w - pop_w) * 0.5f;
        if (pop_x < 12.0f) pop_x = 12.0f;
        if (pop_x + pop_w > (float)win_w - 12.0f) pop_x = (float)win_w - 12.0f - pop_w;
        float pop_y = rects[hover_idx].y - pop_h - 6.0f;

        SDL_FRect pop_rect = {pop_x, pop_y, pop_w, pop_h};
        draw_rounded_rect(ren, &pop_rect, 7.0f, th.bg, th.knob, true, true);
        draw_text_on_renderer(ren, font,
                              pop_rect.x + (pop_rect.w - dw) * 0.5f,
                              pop_rect.y + (pop_rect.h - dh) * 0.5f,
                              desc, th.text_primary);
    }
}

#define ARTIST_SUGGEST_INTERVAL_MS 2000

/* Picks the library spelling that best completes `typed`. A whole-name match (ignoring case)
 * beats a longer name; within each group the artist used by the most other songs wins. */
static const char *find_artist_suggestion(const Player *p, const char *typed) {
    size_t len = strlen(typed);
    if (len == 0) return "";

    const char *best = "";
    bool best_whole = false;
    size_t best_count = 0;
    for (size_t i = 0; i < p->lib_count; i++) {
        const char *name = p->lib_items[i].artist;
        if ((int)i == p->meta_edit_item_idx || SDL_strncasecmp(name, typed, len) != 0) continue;

        bool whole = SDL_strcasecmp(name, typed) == 0;
        size_t count = 0;
        for (size_t j = 0; j < p->lib_count; j++) {
            if ((int)j != p->meta_edit_item_idx && strcmp(p->lib_items[j].artist, name) == 0) count++;
        }
        if ((whole && !best_whole) || (whole == best_whole && count > best_count)) {
            best = name;
            best_whole = whole;
            best_count = count;
        }
    }
    return strcmp(best, typed) == 0 ? "" : best;
}

/* True when the stored suggestion still fits what is in the Artist box right now. */
static bool artist_suggestion_visible(const Player *p) {
    size_t len = strlen(p->meta_edit_artist);
    return p->meta_editor_open && p->meta_edit_field == 1 && len > 0 &&
           p->meta_edit_cursor == (int)len && p->artist_suggestion[0] &&
           SDL_strncasecmp(p->artist_suggestion, p->meta_edit_artist, len) == 0 &&
           strcmp(p->artist_suggestion, p->meta_edit_artist) != 0;
}

/* Called every main loop pass; returns true when the screen needs a redraw. */
static bool artist_suggestion_tick(Player *p, uint64_t now_ms) {
    if (!p->meta_editor_open) {
        p->artist_suggestion[0] = '\0';
        p->suggest_checked_ms = 0;
        return false;
    }
    if (p->suggest_checked_ms != 0 && now_ms - p->suggest_checked_ms < ARTIST_SUGGEST_INTERVAL_MS) {
        return false;
    }
    p->suggest_checked_ms = now_ms;

    const char *found = find_artist_suggestion(p, p->meta_edit_artist);
    if (strcmp(found, p->artist_suggestion) == 0) return false;
    snprintf(p->artist_suggestion, sizeof(p->artist_suggestion), "%s", found);
    return true;
}

typedef struct {
    SDL_FRect modal, title, artist, language, save, cancel;
} MetaEditorLayout;

static MetaEditorLayout meta_editor_layout(int win_w) {
    MetaEditorLayout l;
    l.modal    = (SDL_FRect){70.0f, 80.0f, (float)win_w - 140.0f, 245.0f};
    l.title    = (SDL_FRect){l.modal.x + 18.0f, l.modal.y + 48.0f, l.modal.w - 36.0f, 34.0f};
    l.artist   = (SDL_FRect){l.title.x, l.modal.y + 98.0f, l.title.w, 34.0f};
    l.language = (SDL_FRect){l.title.x, l.modal.y + 148.0f, l.title.w, 34.0f};
    l.save     = (SDL_FRect){l.title.x, l.modal.y + 196.0f, 90.0f, 32.0f};
    l.cancel   = (SDL_FRect){l.save.x + l.save.w + 10.0f, l.save.y, 96.0f, 32.0f};
    return l;
}

/* The text buffer behind the focused editor field. */
static char *meta_edit_buffer(Player *p) {
    if (p->meta_edit_field == 2) return p->meta_edit_lang;
    return (p->meta_edit_field == 1) ? p->meta_edit_artist : p->meta_edit_title;
}

static void meta_editor_focus(Player *p, int field) {
    p->meta_edit_field = field;
    p->meta_edit_cursor = (int)strlen(meta_edit_buffer(p));
    p->meta_edit_scroll = 0.0f;
}

/* Letters, digits, apostrophes and any non-ASCII byte, so UTF-8 characters are never split. */
static bool is_word_byte(unsigned char c) {
    return c >= 128 || isalnum(c) || c == '\'';
}

/* Where Ctrl+Left lands: the start of this word, or of the one before. */
static int word_left(const char *s, int pos) {
    while (pos > 0 && !is_word_byte((unsigned char)s[pos - 1])) pos--;
    while (pos > 0 && is_word_byte((unsigned char)s[pos - 1])) pos--;
    return pos;
}

/* Where Ctrl+Right lands: the end of this word, or of the next one. */
static int word_right(const char *s, int pos) {
    while (s[pos] && !is_word_byte((unsigned char)s[pos])) pos++;
    while (s[pos] && is_word_byte((unsigned char)s[pos])) pos++;
    return pos;
}

static void meta_editor_open_item(Player *p, int idx) {
    const MusicLibraryItem *item = &p->lib_items[idx];
    p->meta_edit_item_idx = idx;
    snprintf(p->meta_edit_title, sizeof(p->meta_edit_title), "%s", item->title);
    snprintf(p->meta_edit_artist, sizeof(p->meta_edit_artist), "%s", item->artist);
    snprintf(p->meta_edit_lang, sizeof(p->meta_edit_lang), "%s", item->language);
    p->meta_edit_error = NULL;
    meta_editor_focus(p, 0);
    p->meta_editor_open = true;
    if (p->window) SDL_StartTextInput(p->window);
}

static void meta_editor_close(Player *p) {
    p->meta_editor_open = false;
    if (p->window) SDL_StopTextInput(p->window);
}

/* The language box takes up to three ASCII letters and nothing else. */
static void meta_editor_type_language(Player *p, const char *text) {
    for (; *text; text++) {
        unsigned char c = (unsigned char)*text;
        size_t len = strlen(p->meta_edit_lang);
        if (c >= 128 || !isalpha(c) || len + 1 >= sizeof(p->meta_edit_lang)) continue;
        char *at = p->meta_edit_lang + p->meta_edit_cursor;
        memmove(at + 1, at, len - (size_t)p->meta_edit_cursor + 1);
        *at = (char)tolower(c);
        p->meta_edit_cursor++;
    }
}

/* Saves and closes the editor. A bad language code keeps it open with the reason shown. */
static void meta_editor_save(Player *p) {
    if (p->meta_edit_item_idx < 0 || (size_t)p->meta_edit_item_idx >= p->lib_count) {
        meta_editor_close(p);
        return;
    }
    const MusicLibraryItem *item = &p->lib_items[p->meta_edit_item_idx];

    char lang[4] = "";
    if (p->meta_edit_lang[0] && !iso639_2_lookup(p->meta_edit_lang, lang)) {
        p->meta_edit_error = "Not an ISO 639-2 code";
        meta_editor_focus(p, 2);
        return;
    }
    if (strcmp(lang, "und") == 0) lang[0] = '\0';

    const char *ext = strrchr(item->path, '.');
    if (ext && strcasecmp(ext, ".aac") == 0 && strcmp(lang, item->language) != 0) {
        p->meta_edit_error = ".aac files can't store tags";
        meta_editor_focus(p, 2);
        return;
    }

    if (save_track_metadata_ffmpeg(p, p->meta_edit_item_idx, p->meta_edit_title,
                                   p->meta_edit_artist, lang)) {
        save_meta_cache_from_library(p);
    }
    meta_editor_close(p);
}

/* The download dialog spans the chooser, just under the "+" button. */
static SDL_FRect get_download_pop_rect(int win_w) {
    SDL_FRect btn = get_chooser_download_btn_rect(win_w);
    return (SDL_FRect){CHOOSER_PAD, btn.y + btn.h + 4.0f, (float)win_w - 2.0f * CHOOSER_PAD, 84.0f};
}

static float text_width(TTF_Font *font, const char *text, size_t len) {
    int w = 0, h = 0;
    if (len == 0) return 0.0f;
    if (font && TTF_GetStringSize(font, text, len, &w, &h)) return (float)w;
    return (float)len * 8.0f;
}

/* One editor field: a fixed label, then the value, scrolled so the cursor stays visible.
 * `ghost` is optional grey text shown after the value. */
static void draw_edit_field(Player *p, ThemePalette th, SDL_FRect box, const char *label,
                            const char *value, int field, const char *ghost) {
    bool focused = (p->meta_edit_field == field);
    draw_rounded_rect(p->renderer, &box, 6.0f, th.surface,
                      focused ? th.knob : th.border, true, true);
    draw_text_on_renderer(p->renderer, p->font, box.x + 10.0f, box.y + 9.0f,
                          label, th.text_primary);

    float x = box.x + 10.0f + text_width(p->font, label, strlen(label));
    float room = box.x + box.w - 10.0f - x;

    char shown[300];
    float scroll = 0.0f;
    if (focused) {
        int len = (int)strlen(value);
        int cur = p->meta_edit_cursor;
        if (cur < 0) cur = 0;
        if (cur > len) cur = len;
        snprintf(shown, sizeof(shown), "%.*s|%s", cur, value, value + cur);

        /* Move the view only when the cursor would leave it */
        float left = text_width(p->font, shown, (size_t)cur);
        float right = text_width(p->font, shown, (size_t)cur + 1);
        float total = text_width(p->font, shown, strlen(shown));
        scroll = p->meta_edit_scroll;
        if (right - scroll > room) scroll = right - room;
        if (left < scroll) scroll = left;
        /* Don't leave a gap at the end after deleting */
        float max_scroll = total > room ? total - room : 0.0f;
        if (scroll > max_scroll) scroll = max_scroll;
        p->meta_edit_scroll = scroll;
    } else {
        snprintf(shown, sizeof(shown), "%s", value);
    }

    SDL_Rect clip = {(int)x, (int)box.y, (int)room + 1, (int)box.h};
    SDL_SetRenderClipRect(p->renderer, &clip);
    draw_text_on_renderer(p->renderer, p->font, x - scroll, box.y + 9.0f,
                          shown, th.text_primary);
    if (ghost) {
        draw_text_on_renderer(p->renderer, p->font,
                              x - scroll + text_width(p->font, shown, strlen(shown)),
                              box.y + 9.0f, ghost, th.text_secondary);
    }
    SDL_SetRenderClipRect(p->renderer, NULL);
}

static void render_music_chooser(Player *p) {
    if (!p || !p->chooser_open || !p->window || !p->renderer) {
        return;
    }

    int win_w = CHOOSER_W;
    int win_h = CHOOSER_H;
    SDL_GetWindowSize(p->window, &win_w, &win_h);

    ThemePalette th = resolve_theme_palette();
    SDL_SetRenderDrawColor(p->renderer, th.bg.r, th.bg.g, th.bg.b, th.bg.a);
    SDL_RenderClear(p->renderer);

    /* Top bar: + / search / edit / sort / total of songs */
    SDL_FRect search_box = get_chooser_search_box_rect(win_w);
    SDL_FRect sort_btn_hdr = get_chooser_sort_btn_rect(win_w);

    char count_str[220];
    if (p->chooser_search_query[0] != '\0') {
        snprintf(count_str, sizeof(count_str), "%zu/%zu songs",
                 p->lib_filtered_count, p->lib_count);
    } else if (p->download_status[0] != 0) {
        snprintf(count_str, sizeof(count_str), "%zu %s | %s",
                 p->lib_count, (p->lib_count == 1) ? "song" : "songs", p->download_status);
    } else {
        snprintf(count_str, sizeof(count_str), "%zu %s",
                 p->lib_count, (p->lib_count == 1) ? "song" : "songs");
    }
    float count_left = sort_btn_hdr.x + sort_btn_hdr.w + 10.0f;
    float count_right = (float)win_w - CHOOSER_PAD;
    int count_clip_w = (int)(count_right - count_left);
    if (count_clip_w > 16) {
        float cw = text_width(p->font, count_str, strlen(count_str));
        float cx = count_right - cw;
        if (cx < count_left) cx = count_left;
        SDL_Rect c_clip = {(int)count_left, (int)CHOOSER_PAD, count_clip_w, 32};
        SDL_SetRenderClipRect(p->renderer, &c_clip);
        draw_text_on_renderer(p->renderer, p->font, cx, CHOOSER_PAD + 6.0f,
                              count_str, th.text_secondary);
        SDL_SetRenderClipRect(p->renderer, NULL);
    }

    /* Search box */
    bool search_focused = (p->chooser_focus_visible && p->lib_selected_idx == -5);
    draw_rounded_rect(p->renderer, &search_box, 6.0f, th.surface,
                      (p->chooser_search_active || search_focused) ? th.knob : th.border, true, true);
    if (search_focused && !p->chooser_search_active) {
        SDL_FRect r_out = {search_box.x - 2.0f, search_box.y - 2.0f, search_box.w + 4.0f, search_box.h + 4.0f};
        draw_rounded_rect(p->renderer, &r_out, 7.0f, th.surface, th.knob, false, true);
    }
    SDL_Rect s_clip = {(int)search_box.x + 8, (int)search_box.y, (int)search_box.w - 16, (int)search_box.h};
    SDL_SetRenderClipRect(p->renderer, &s_clip);
    if (p->chooser_search_active) {
        int slen = (int)strlen(p->chooser_search_query);
        int scur = p->chooser_search_cursor;
        if (scur < 0) scur = 0;
        if (scur > slen) scur = slen;
        char s_disp[140];
        snprintf(s_disp, sizeof(s_disp), "%.*s|%s", scur, p->chooser_search_query, p->chooser_search_query + scur);
        float scroll = 0.0f;
        int bw = 0, bh = 0;
        if (p->font && TTF_GetStringSize(p->font, s_disp, (size_t)scur + 1, &bw, &bh) &&
            (float)bw > search_box.w - 18.0f) {
            scroll = (float)bw - (search_box.w - 18.0f);
        }
        draw_text_on_renderer(p->renderer, p->font, search_box.x + 8.0f - scroll,
                              search_box.y + 6.0f, s_disp, th.text_primary);
    } else if (p->chooser_search_query[0] != '\0') {
        draw_text_on_renderer(p->renderer, p->font, search_box.x + 8.0f,
                              search_box.y + 6.0f, p->chooser_search_query, th.text_primary);
    } else {
        draw_text_on_renderer(p->renderer, p->font, search_box.x + 8.0f,
                              search_box.y + 6.0f, "Search ...", th.text_secondary);
    }
    SDL_SetRenderClipRect(p->renderer, NULL);

    /* Top-right: Download button */
    bool dl_focused = (p->chooser_focus_visible && p->lib_selected_idx == -4);
    SDL_FRect dl_btn = get_chooser_download_btn_rect(win_w);
    draw_rounded_rect(p->renderer, &dl_btn, 6.0f,
                      (p->download_pid > 0 || p->download_modal_open) ? th.active_btn : th.surface,
                      dl_focused ? th.knob : th.border, true, true);
    if (dl_focused) {
        SDL_FRect r_out = {dl_btn.x - 2.0f, dl_btn.y - 2.0f, dl_btn.w + 4.0f, dl_btn.h + 4.0f};
        draw_rounded_rect(p->renderer, &r_out, 7.0f, th.surface, th.knob, false, true);
    }
    const char *dl_label = (p->download_pid > 0) ? "..." : "+";
    int dl_w = (int)strlen(dl_label) * 8;
    int dl_h = 8;
    if (p->font) {
        TTF_GetStringSize(p->font, dl_label, 0, &dl_w, &dl_h);
    }
    draw_text_on_renderer(p->renderer, p->font,
                          dl_btn.x + floorf((dl_btn.w - (float)dl_w) * 0.5f),
                          dl_btn.y + floorf((dl_btn.h - (float)dl_h) * 0.5f),
                          dl_label, th.text_primary);

    /* Top-right: Edit toggle */
    bool edit_focused = (p->chooser_focus_visible && p->lib_selected_idx == -2);
    SDL_FRect edit_btn = get_chooser_edit_toggle_rect(win_w);
    draw_rounded_rect(p->renderer, &edit_btn, 6.0f,
                      p->chooser_edit_mode ? th.active_btn : th.surface,
                      edit_focused ? th.knob : th.border, true, true);
    if (edit_focused) {
        SDL_FRect r_out = {edit_btn.x - 2.0f, edit_btn.y - 2.0f, edit_btn.w + 2.0f, edit_btn.h + 4.0f};
        draw_rounded_rect(p->renderer, &r_out, 7.0f, th.surface, th.knob, false, true);
    }
    draw_text_on_renderer(p->renderer, p->font, edit_btn.x + 20.0f, edit_btn.y + 6.0f,
                          "Edit", th.text_primary);

    /* Top-right: Sort By button */
    bool sort_focused = (p->chooser_focus_visible && p->lib_selected_idx == -3);
    SDL_FRect sort_btn = get_chooser_sort_btn_rect(win_w);
    draw_rounded_rect(p->renderer, &sort_btn, 6.0f,
                      p->sort_menu_open ? th.active_btn : th.surface,
                      sort_focused ? th.knob : th.border, true, true);
    if (sort_focused) {
        SDL_FRect r_out = {sort_btn.x - 2.0f, sort_btn.y - 2.0f, sort_btn.w + 4.0f, sort_btn.h + 4.0f};
        draw_rounded_rect(p->renderer, &r_out, 7.0f, th.surface, th.knob, false, true);
    }

    char sort_btn_label[64];
    snprintf(sort_btn_label, sizeof(sort_btn_label), "Sort: %s %s",
             sort_mode_label(p->sort_mode), p->sort_menu_open ? "^" : "v");
    draw_text_on_renderer(p->renderer, p->font, sort_btn.x + 10.0f, sort_btn.y + 6.0f,
                          sort_btn_label, th.text_primary);

    if (p->lib_count == 0) {
        draw_text_on_renderer(p->renderer, p->font, CHOOSER_PAD, CHOOSER_LIST_TOP,
                              "No supported audio files found in ~/Music", th.text_secondary);
    } else if (p->lib_filtered_count == 0) {
        draw_text_on_renderer(p->renderer, p->font, CHOOSER_PAD, CHOOSER_LIST_TOP,
                              "No matching songs", th.text_secondary);
    } else {
        for (int slot = 0; slot < CHOOSER_VISIBLE_ROWS; slot++) {
            int idx = p->lib_offset + slot;
            if (idx < 0 || (size_t)idx >= p->lib_filtered_count) {
                break;
            }

            int lib_idx = p->lib_filtered[idx];
            const MusicLibraryItem *item = &p->lib_items[lib_idx];
            float ry = CHOOSER_LIST_TOP + (float)slot * CHOOSER_ROW_H;
            SDL_FRect row_rect = {CHOOSER_PAD, ry, (float)win_w - 2.0f * CHOOSER_PAD, CHOOSER_ROW_H - 4.0f};

            bool is_current = (p->track_idx >= 0 && p->track_idx < (int)p->playlist.count &&
                               strcmp(p->playlist.items[p->track_idx], item->path) == 0);
            bool is_selected = (idx == p->lib_selected_idx);

            if (is_current || is_selected) {
                SDL_Color fill = is_current ? th.active_btn : th.surface;
                draw_rounded_rect(p->renderer, &row_rect, 6.0f, fill, th.border, true, is_current);
            }

            if (is_selected && p->chooser_focus_visible) {
                SDL_FRect outer_ring = {row_rect.x - 2.0f, row_rect.y - 2.0f, row_rect.w + 4.0f, row_rect.h + 4.0f};
                SDL_FRect inner_ring = {row_rect.x - 1.0f, row_rect.y - 1.0f, row_rect.w + 2.0f, row_rect.h + 2.0f};
                draw_rounded_rect(p->renderer, &outer_ring, 7.0f, th.surface, th.knob, false, true);
                draw_rounded_rect(p->renderer, &inner_ring, 6.0f, th.surface, th.knob, false, true);
            }
            /* artist/language/duration, leaving out whatever is unknown */
            char right_str[300];
            snprintf(right_str, sizeof(right_str), "%s%s%s%s%s",
                     item->artist, item->artist[0] ? "/" : "",
                     item->language, item->language[0] ? "/" : "",
                     item->duration_str);

            float rw = 0.0f, rh = 0.0f;
            float lh = 14.0f;
            if (p->font) {
                int w = 0, h = 0;
                if (TTF_GetStringSize(p->font, right_str, 0, &w, &h)) {
                    rw = (float)w;
                    rh = (float)h;
                }
                if (TTF_GetStringSize(p->font, item->title, 0, &w, &h)) {
                    lh = (float)h;
                }
            }
            if (rw <= 0.0f) {
                rw = (float)(strlen(right_str) * 8);
                rh = 8.0f;
            }

            float right_x = row_rect.x + row_rect.w - 12.0f - rw;
            float left_x = row_rect.x + 12.0f;
            if (p->chooser_edit_mode) {
                SDL_FRect pencil_rect = get_chooser_row_edit_rect(row_rect);
                draw_rounded_rect(p->renderer, &pencil_rect, 5.0f, th.surface, th.border, true, true);
                draw_pencil_icon(p->renderer, pencil_rect, th.text_primary);
                left_x = pencil_rect.x + pencil_rect.w + 10.0f;
            }

            int max_title_w = (int)(right_x - left_x - 16.0f);
            if (max_title_w > 16) {
                SDL_Rect title_clip = {(int)left_x, (int)row_rect.y, max_title_w, (int)row_rect.h};
                SDL_SetRenderClipRect(p->renderer, &title_clip);
                draw_text_on_renderer(p->renderer, p->font, left_x,
                                      row_rect.y + (row_rect.h - lh) * 0.5f,
                                      item->title, th.text_primary);
                SDL_SetRenderClipRect(p->renderer, NULL);
            }

            draw_text_on_renderer(p->renderer, p->font, right_x,
                                  row_rect.y + (row_rect.h - rh) * 0.5f,
                                  right_str, th.text_secondary);
        }
		}
    if (p->sort_menu_open) {
        SDL_FRect menu_bg = {
            sort_btn.x - 4.0f,
            sort_btn.y + sort_btn.h + 1.0f,
            sort_btn.w + 8.0f,
            (float)SORT_MODE_COUNT * 30.0f + 4.0f
        };
        draw_rounded_rect(p->renderer, &menu_bg, 8.0f, th.bg, th.border, true, true);

        for (int i = 0; i < SORT_MODE_COUNT; i++) {
            SDL_FRect opt_r = get_chooser_sort_item_rect(win_w, i);
            bool active = ((int)p->sort_mode == i);
            bool hovered = (p->sort_menu_hover == i);
            if (active || hovered) {
                draw_rounded_rect(p->renderer, &opt_r, 6.0f,
                                  active ? th.active_btn : th.surface,
                                  th.border, true, active);
            }
            draw_text_on_renderer(p->renderer, p->font, opt_r.x + 10.0f, opt_r.y + 6.0f,
                                  sort_mode_label((ChooserSortMode)i),
                                  active ? th.text_primary : th.text_secondary);
        }
    }

    if (p->meta_editor_open) {
        SDL_FRect dim = {0.0f, 0.0f, (float)win_w, (float)win_h};
        SDL_SetRenderDrawBlendMode(p->renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(p->renderer, 0, 0, 0, 150);
        SDL_RenderFillRect(p->renderer, &dim);

        MetaEditorLayout ml = meta_editor_layout(win_w);
        SDL_FRect modal = ml.modal;
        draw_rounded_rect(p->renderer, &modal, 10.0f, th.bg, th.knob, true, true);

        draw_text_on_renderer(p->renderer, p->font, modal.x + 18.0f, modal.y + 14.0f,
                              artist_suggestion_visible(p)
                                  ? "Edit Metadata (Tab: Accept | Enter: Save | Esc: Cancel)"
                                  : "Edit Metadata (Tab: Field | Enter: Save | Esc: Cancel)",
                              th.text_secondary);

        /* Ghost the missing letters; if the capitalisation differs, show the whole name */
        char ghost[300];
        bool has_ghost = artist_suggestion_visible(p);
        if (has_ghost) {
            size_t typed_len = strlen(p->meta_edit_artist);
            if (strncmp(p->artist_suggestion, p->meta_edit_artist, typed_len) == 0) {
                snprintf(ghost, sizeof(ghost), "%s", p->artist_suggestion + typed_len);
            } else {
                snprintf(ghost, sizeof(ghost), "  -> %s", p->artist_suggestion);
            }
        }

        draw_edit_field(p, th, ml.title, "Title:    ", p->meta_edit_title, 0, NULL);
        draw_edit_field(p, th, ml.artist, "Artist:   ", p->meta_edit_artist, 1,
                        has_ghost ? ghost : NULL);
        draw_edit_field(p, th, ml.language, "Language: ", p->meta_edit_lang, 2, NULL);

        SDL_FRect save_btn   = ml.save;
        SDL_FRect cancel_btn = ml.cancel;
        draw_rounded_rect(p->renderer, &save_btn, 6.0f, th.active_btn, th.border, true, true);
        draw_rounded_rect(p->renderer, &cancel_btn, 6.0f, th.surface, th.border, true, true);
        draw_text_on_renderer(p->renderer, p->font, save_btn.x + 24.0f, save_btn.y + 8.0f, "Save", th.text_primary);
        draw_text_on_renderer(p->renderer, p->font, cancel_btn.x + 18.0f, cancel_btn.y + 8.0f, "Cancel", th.text_secondary);

        const char *note = p->meta_edit_error;
        if (!note && p->meta_edit_field == 2) note = "ISO 639-2: eng, por, jpn";
        if (note) {
            draw_text_on_renderer(p->renderer, p->font, cancel_btn.x + cancel_btn.w + 16.0f,
                                  cancel_btn.y + 8.0f, note,
                                  p->meta_edit_error ? th.text_primary : th.text_secondary);
        }
    }

    if (p->chooser_show_shortcuts) {
        render_shortcuts_panel(p->renderer, p->font, th, win_w, (float)CHOOSER_H - 4.0f,
                               CHOOSER_SHORTCUTS, CHOOSER_SHORTCUT_COUNT,
                               p->chooser_shortcut_hover_idx);
    }

    if (p->download_modal_open) {
        SDL_FRect pop = get_download_pop_rect(win_w);
        draw_rounded_rect(p->renderer, &pop, 8.0f, th.bg, th.knob, true, true);

        draw_text_on_renderer(p->renderer, p->font, pop.x + 12.0f, pop.y + 10.0f,
                              "Enter a URL to download: ", th.text_secondary);

        SDL_FRect url_box = {pop.x + 12.0f, pop.y + 34.0f, pop.w - 24.0f, 36.0f};
        draw_rounded_rect(p->renderer, &url_box, 6.0f, th.surface, th.knob, true, true);

        int u_len = (int)strlen(p->download_url);
        int cur = p->download_cursor;
        if (cur < 0) cur = 0;
        if (cur > u_len) cur = u_len;

        char u_disp[1100];
        snprintf(u_disp, sizeof(u_disp), "%.*s|%s", cur, p->download_url, p->download_url + cur);

        SDL_Rect u_clip = {(int)url_box.x + 8, (int)url_box.y, (int)url_box.w - 16, (int)url_box.h};
        SDL_SetRenderClipRect(p->renderer, &u_clip);
        /* Scroll long URLs left so the cursor stays in view */
        float scroll = 0.0f;
        int before_w = 0, before_h = 0;
        if (p->font && TTF_GetStringSize(p->font, u_disp, (size_t)cur + 1, &before_w, &before_h) &&
            (float)before_w > url_box.w - 20.0f) {
            scroll = (float)before_w - (url_box.w - 20.0f);
        }
        draw_text_on_renderer(p->renderer, p->font, url_box.x + 10.0f - scroll, url_box.y + 10.0f,
                              u_disp, th.text_primary);
        SDL_SetRenderClipRect(p->renderer, NULL);
    }

    SDL_RenderPresent(p->renderer);
}

static void get_volume_buttons(int win_w, SDL_FRect out_btns[10]) {
    SDL_FRect btn_unify = get_unify_btn(win_w);
    float seg_w = 18.0f;
    float seg_h = 14.0f;
    float total_w = 10.0f * seg_w;
    float start_x = (float)win_w - 24.0f - total_w;
    float start_y = btn_unify.y + (btn_unify.h - seg_h) * 0.5f;

    for (int i = 0; i < 10; i++) {
        out_btns[i].x = start_x + (float)i * seg_w;
        out_btns[i].y = start_y;
        out_btns[i].w = seg_w;
        out_btns[i].h = seg_h;
    }
}

static void set_player_volume(Player *p, int new_vol) {
    if (!p) {
        return;
    }
    if (new_vol < 0) new_vol = 0;
    if (new_vol > 100) new_vol = 100;
    new_vol = (new_vol / 10) * 10;

    int prev_vol = p->volume;
    p->volume = new_vol;

    if (p->stream) {
        SDL_SetAudioStreamGain(p->stream, (float)p->volume / 100.0f);
    }

    if (p->volume == 0 && !p->paused) {
        p->paused = true;
        if (p->audio_dev) {
            SDL_PauseAudioDevice(p->audio_dev);
        }
        mpris_notify_state(p);
    } else if (prev_vol == 0 && p->volume >= 10 && p->paused) {
        p->paused = false;
        if (p->audio_dev) {
            SDL_ResumeAudioDevice(p->audio_dev);
        }
        mpris_notify_state(p);
    }
}

/* Volume change made in this window: apply it here and forward it to the daemon. */
static void change_volume_from_ui(Player *p, int new_vol) {
    set_player_volume(p, new_vol);
    if (p->bound_mode) {
        headless_send_cmd("set_volume %.4f", (double)p->volume / 100.0);
        /* The daemon's state file lags by a few hundred ms */
        p->volume_hold_until_ns = SDL_GetTicksNS() + 600000000ULL;
    }
}

/* Pill-shaped bar built from whole-pixel rows, so fill, dividers and border line up exactly. */
static void draw_volume_bar(SDL_Renderer *ren, SDL_FRect bar, float fill_w, ThemePalette th) {
    int w = (int)bar.w;
    int h = (int)bar.h;
    float r = (float)h * 0.5f;

    for (int row = 0; row < h; row++) {
        float dy = (float)row + 0.5f - r;
        int inset = (int)(r - sqrtf(r * r - dy * dy) + 0.5f);
        SDL_FRect outer = {bar.x + (float)inset, bar.y + (float)row, (float)(w - 2 * inset), 1.0f};
        SDL_SetRenderDrawColor(ren, th.border.r, th.border.g, th.border.b, th.border.a);
        SDL_RenderFillRect(ren, &outer);

        if (row == 0 || row == h - 1) continue;

        /* Interior: the same pill shrunk by the 1px border */
        float ir = r - 1.0f;
        int in = 1 + (int)(ir - sqrtf(ir * ir - dy * dy) + 0.5f);
        SDL_FRect inner = {bar.x + (float)in, outer.y, (float)(w - 2 * in), 1.0f};
        SDL_SetRenderDrawColor(ren, th.surface.r, th.surface.g, th.surface.b, th.surface.a);
        SDL_RenderFillRect(ren, &inner);

        float filled = fminf(fill_w, (float)(w - in)) - (float)in;
        if (filled > 0.0f) {
            inner.w = filled;
            SDL_SetRenderDrawColor(ren, th.accent.r, th.accent.g, th.accent.b, th.accent.a);
            SDL_RenderFillRect(ren, &inner);
        }
    }

    /* Dividers between the 10 segments */
    SDL_SetRenderDrawColor(ren, th.bg.r, th.bg.g, th.bg.b, th.bg.a);
    for (int i = 1; i < 10; i++) {
        SDL_FRect tick = {bar.x + (float)i * (bar.w / 10.0f) - 1.0f, bar.y + 1.0f, 2.0f, bar.h - 2.0f};
        SDL_RenderFillRect(ren, &tick);
    }
}

static int mpris_open_file(sd_bus_message *m, void *userdata, sd_bus_error *ret_error) {
    (void)ret_error;
    Player *p = (Player *)userdata;
    const char *path = NULL;

    int r = sd_bus_message_read(m, "s", &path);
    if (r < 0) {
        return r;
    }

    if (path && path[0] && play_external_file_if_supported(p, path)) {
        mpris_notify_state(p);
    }

    return sd_bus_reply_method_return(m, "");
}

static bool forward_file_to_running_instance(const char *path) {
    if (!path || !path[0] || !is_supported_audio_file(path)) {
        return false;
    }

    sd_bus *bus = NULL;
    int r = sd_bus_open_user(&bus);
    if (r < 0 || !bus) {
        return false;
    }

    sd_bus_error error = SD_BUS_ERROR_NULL;
    sd_bus_message *msg = NULL;
    sd_bus_message *reply = NULL;

    r = sd_bus_message_new_method_call(bus,
                                       &msg,
                                       MPRIS_BUS_NAME,
                                       "/org/mpris/MediaPlayer2",
                                       "org.mpris.MediaPlayer2.Player",
                                       "OpenFile");
    if (r >= 0) {
        r = sd_bus_message_append(msg, "s", path);
    }
    if (r >= 0) {
        /* 500 ms timeout in microseconds */
        r = sd_bus_call(bus, msg, 500000, &error, &reply);
    }

    sd_bus_message_unref(msg);
    sd_bus_message_unref(reply);
    sd_bus_error_free(&error);
    sd_bus_unref(bus);

    return (r >= 0);
}

static SDL_FRect get_unify_btn(int win_w) {
    (void)win_w;
    float btn_w = 86.0f;
    float btn_h = 28.0f;
    SDL_FRect r = {24.0f, 74.0f, btn_w, btn_h};
    return r;
}

static SDL_FRect get_music_folder_btn(int win_w) {
    SDL_FRect btn_unify = get_unify_btn(win_w);
    float btn_w = 86.0f;
    float btn_h = btn_unify.h;
    SDL_FRect r = {btn_unify.x + btn_unify.w + 8.0f, btn_unify.y, btn_w, btn_h};
    return r;
}

static void open_music_folder_in_file_manager(void) {
    const char *home = getenv("HOME");
    if (!home || !home[0]) {
        return;
    }

    char music_dir[PATH_MAX];
    int n = snprintf(music_dir, sizeof(music_dir), "%s/Music", home);
    if (n < 0 || (size_t)n >= sizeof(music_dir)) {
        return;
    }

    pid_t pid = fork();
    if (pid < 0) {
        return;
    }
    if (pid == 0) {
        setsid();

        pid_t grand = fork();
        if (grand < 0) {
            _exit(127);
        }
        if (grand > 0) {
            /* Intermediate child exits immediately so parent never waits on file manager */
            _exit(0);
        }

        long max_fd = sysconf(_SC_OPEN_MAX);
        if (max_fd < 0 || max_fd > 4096) {
            max_fd = 4096;
        }
        for (int fd = 0; fd < (int)max_fd; fd++) {
            close(fd);
        }

        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO) {
                close(devnull);
            }
        }

        execlp("xdg-open", "xdg-open", music_dir, (char *)NULL);
        _exit(127);
    }

    /* Reap only the short-lived intermediate child */
    int status = 0;
    (void)waitpid(pid, &status, 0);
}

static bool is_supported_audio_file(const char *path) {
    if (!path || !path[0]) {
        return false;
    }
    const char *dot = strrchr(path, '.');
    if (!dot) {
        return false;
    }
    static const char *const exts[] = {
        ".mp3", ".ogg", ".opus", ".flac", ".wav", ".m4a", ".aac", ".wma"
    };
    size_t count = sizeof(exts) / sizeof(exts[0]);
    for (size_t i = 0; i < count; i++) {
        if (strcasecmp(dot, exts[i]) == 0) {
            return true;
        }
    }
    return false;
}

static bool play_external_file_if_supported(Player *p, const char *path) {
    if (!p || !path || !is_supported_audio_file(path)) {
        return false;
    }
    if (access(path, R_OK) != 0) {
        return false;
    }

    int target_idx = -1;
    for (size_t i = 0; i < p->playlist.count; i++) {
        if (strcmp(p->playlist.items[i], path) == 0) {
            target_idx = (int)i;
            break;
        }
    }

    if (target_idx < 0) {
        size_t next_count = p->playlist.count + 1;
        char **grown = realloc(p->playlist.items, next_count * sizeof(char *));
        if (!grown) {
            return false;
        }
        char *copy = strdup(path);
        if (!copy) {
            return false;
        }
        p->playlist.items = grown;
        p->playlist.items[p->playlist.count] = copy;
        p->playlist.count = next_count;
        target_idx = (int)(p->playlist.count - 1);

        if (p->shuffle_enabled) {
            rebuild_shuffle_order(p, target_idx);
        }
    }

    if (p->bound_mode) {
        p->track_idx = target_idx;
        p->meta = fetch_track_meta(p->playlist.items[target_idx]);
        p->current_pos_sec = 0.0;
        p->paused = false;
        record_track_listened(p->playlist.items[target_idx]);
        session_defer_state_sync(250000000ULL);
        headless_send_cmd("play_file 0.000|%s", p->playlist.items[target_idx]);
        headless_send_cmd("fade_in");
        return true;
    }

    start_track(p, target_idx);
    return true;
}

static TTF_Font *load_preferred_font(float pt_size) {
    if (access(PREFERRED_FONT_PATH, R_OK) != 0) {
        return NULL;
    }
    if (!TTF_WasInit() && !TTF_Init()) {
        return NULL;
    }
    TTF_Font *font = TTF_OpenFont(PREFERRED_FONT_PATH, pt_size);
    return font; /* NULL -> caller falls back to default SDL_RenderDebugText */
}

static void draw_ui_text(Player *p, float x, float y, const char *text, SDL_Color color) {
    if (!p || !p->renderer || !text || !text[0]) {
        return;
    }
    draw_text_on_renderer(p->renderer, p->font, x, y, text, color);
}

static void draw_rounded_rect(SDL_Renderer *renderer, const SDL_FRect *rect,
                              float radius, SDL_Color fill, SDL_Color border,
                              bool draw_fill, bool draw_outline) {
    if (!renderer || !rect || rect->w <= 0.0f || rect->h <= 0.0f) {
        return;
    }

    float max_r = 0.5f * (rect->w < rect->h ? rect->w : rect->h);
    float r = radius;
    if (r < 0.0f) r = 0.0f;
    if (r > max_r) r = max_r;

    if (r <= 0.5f) {
        if (draw_fill) {
            SDL_SetRenderDrawColor(renderer, fill.r, fill.g, fill.b, fill.a);
            SDL_RenderFillRect(renderer, rect);
        }
        if (draw_outline) {
            SDL_SetRenderDrawColor(renderer, border.r, border.g, border.b, border.a);
            SDL_RenderRect(renderer, rect);
        }
        return;
    }

    const int segs = 8; /* segments per 90-degree corner */
    const float pi = 3.14159265f;

		if (draw_fill) {
        SDL_FRect center_box = {rect->x + r, rect->y + r, rect->w - 2.0f * r, rect->h - 2.0f * r};
        SDL_FRect top_strip  = {rect->x + r, rect->y, rect->w - 2.0f * r, r};
        SDL_FRect bot_strip  = {rect->x + r, rect->y + rect->h - r, rect->w - 2.0f * r, r};
        SDL_FRect left_v     = {rect->x, rect->y + r, r, rect->h - 2.0f * r};
        SDL_FRect right_v    = {rect->x + rect->w - r, rect->y + r, r, rect->h - 2.0f * r};

        SDL_SetRenderDrawColor(renderer, fill.r, fill.g, fill.b, fill.a);
        if (center_box.w > 0.0f && center_box.h > 0.0f) SDL_RenderFillRect(renderer, &center_box);
        if (top_strip.w > 0.0f && top_strip.h > 0.0f)   SDL_RenderFillRect(renderer, &top_strip);
        if (bot_strip.w > 0.0f && bot_strip.h > 0.0f)   SDL_RenderFillRect(renderer, &bot_strip);
        if (left_v.w > 0.0f && left_v.h > 0.0f)         SDL_RenderFillRect(renderer, &left_v);
        if (right_v.w > 0.0f && right_v.h > 0.0f)       SDL_RenderFillRect(renderer, &right_v);

        /* Four corner fans */
        float cx[4] = {
            rect->x + rect->w - r, /* top-right */
            rect->x + r,          /* top-left */
            rect->x + r,          /* bottom-left */
            rect->x + rect->w - r  /* bottom-right */
        };
        float cy[4] = {
            rect->y + r,          /* top-right */
            rect->y + r,          /* top-left */
            rect->y + rect->h - r, /* bottom-left */
            rect->y + rect->h - r  /* bottom-right */
        };
        float start_ang[4] = {
            -pi * 0.5f,
            -pi,
            pi * 0.5f,
            0.0f
        };

        SDL_FColor fc = {
            fill.r / 255.0f,
            fill.g / 255.0f,
            fill.b / 255.0f,
            fill.a / 255.0f
        };

        for (int c = 0; c < 4; c++) {
            SDL_Vertex verts[10]; /* center + (segs + 1) arc points, max segs=8 -> 10 */
            int indices[24];    /* segs * 3 */

            verts[0].position.x = cx[c];
            verts[0].position.y = cy[c];
            verts[0].color = fc;
            verts[0].tex_coord = (SDL_FPoint){0.0f, 0.0f};

            for (int i = 0; i <= segs; i++) {
                float t = (float)i / (float)segs;
                float ang = start_ang[c] + t * (pi * 0.5f);
                verts[i + 1].position.x = cx[c] + cosf(ang) * r;
                verts[i + 1].position.y = cy[c] + sinf(ang) * r;
                verts[i + 1].color = fc;
                verts[i + 1].tex_coord = (SDL_FPoint){0.0f, 0.0f};
            }

            for (int i = 0; i < segs; i++) {
                indices[i * 3 + 0] = 0;
                indices[i * 3 + 1] = i + 1;
                indices[i * 3 + 2] = i + 2;
            }

            SDL_RenderGeometry(renderer, NULL, verts, segs + 2, indices, segs * 3);
        }
    }

    if (draw_outline) {
        SDL_SetRenderDrawColor(renderer, border.r, border.g, border.b, border.a);

        /* Top, bottom, left, right straight segments */
        SDL_RenderLine(renderer, rect->x + r, rect->y, rect->x + rect->w - r, rect->y);
        SDL_RenderLine(renderer, rect->x + r, rect->y + rect->h, rect->x + rect->w - r, rect->y + rect->h);
        SDL_RenderLine(renderer, rect->x, rect->y + r, rect->x, rect->y + rect->h - r);
        SDL_RenderLine(renderer, rect->x + rect->w, rect->y + r, rect->x + rect->w, rect->y + rect->h - r);

        /* Four corner arcs */
        float cx[4] = {
            rect->x + rect->w - r,
            rect->x + r,
            rect->x + r,
            rect->x + rect->w - r
        };
        float cy[4] = {
            rect->y + r,
            rect->y + r,
            rect->y + rect->h - r,
            rect->y + rect->h - r
        };
        float start_ang[4] = {
            -pi * 0.5f,
            -pi,
            pi * 0.5f,
            0.0f
        };

        for (int c = 0; c < 4; c++) {
            for (int i = 0; i < segs; i++) {
                float a0 = start_ang[c] + ((float)i / (float)segs) * (pi * 0.5f);
                float a1 = start_ang[c] + ((float)(i + 1) / (float)segs) * (pi * 0.5f);
                SDL_RenderLine(renderer,
                               cx[c] + cosf(a0) * r,
                               cy[c] + sinf(a0) * r,
                               cx[c] + cosf(a1) * r,
                               cy[c] + sinf(a1) * r);
            }
        }
    }
}

static bool g_theme_cached = false;
static ThemePalette g_cached_theme;

static void invalidate_theme_cache(void) {
    g_theme_cached = false;
}

static ThemePalette resolve_theme_palette(void) {
    if (g_theme_cached) {
        return g_cached_theme;
    }
    SDL_SystemTheme sys_theme = SDL_GetSystemTheme();
    bool light = (sys_theme == SDL_SYSTEM_THEME_LIGHT);

    if (sys_theme == SDL_SYSTEM_THEME_UNKNOWN) {
        const char *gtk_theme = getenv("GTK_THEME");
        if (gtk_theme && strstr(gtk_theme, "light") != NULL) {
            light = true;
        }
    }

		if (light) {
        ThemePalette p = {
            .is_light = true,
            .bg             = {248, 249, 251, 255},
            .surface        = {234, 236, 240, 255},
            .border         = {165, 172, 182, 255},
            .text_primary   = {18,  20,  24,  255},
            .text_secondary = {62,  68,  78,  255},
            .track_line     = {190, 195, 204, 255},
            .accent         = {75,  82,  92,  255},
            .knob           = {24,  27,  32,  255},
            .active_btn     = {204, 210, 218, 255}
        };
        g_cached_theme = p;
        g_theme_cached = true;
        return p;
    }

    ThemePalette p = {
        .is_light = false,
        .bg             = {16,  17,  20,  255}, /* near-black */
        .surface        = {36,  39,  45,  255}, /* dark gray */
        .border         = {92,  98,  110, 255}, /* mid gray */
        .text_primary   = {238, 240, 244, 255}, /* near-white */
        .text_secondary = {152, 158, 170, 255}, /* cool gray */
        .track_line     = {68,  73,  82,  255}, /* dark gray timeline */
        .accent         = {185, 192, 204, 255}, /* light gray */
        .knob           = {245, 246, 248, 255}, /* white */
        .active_btn     = {62,  68,  78,  255}  /* elevated gray */
    };
    g_cached_theme = p;
    g_theme_cached = true;
    return p;
}

__attribute__((unused)) static int mpris_get_shuffle(sd_bus *bus, const char *path, const char *interface,
                             const char *property, sd_bus_message *reply,
                             void *userdata, sd_bus_error *ret_error) {
    (void)bus; (void)path; (void)interface; (void)property; (void)ret_error;
    Player *p = (Player *)userdata;
    return sd_bus_message_append(reply, "b", p->shuffle_enabled ? 1 : 0);
}

__attribute__((unused)) static int mpris_set_shuffle(sd_bus *bus, const char *path, const char *interface,
                             const char *property, sd_bus_message *value,
                             void *userdata, sd_bus_error *ret_error) {
    (void)bus; (void)path; (void)interface; (void)property; (void)ret_error;
    Player *p = (Player *)userdata;
    int enabled = 0;
    int r = sd_bus_message_read(value, "b", &enabled);
    if (r < 0) {
        return r;
    }

    bool next_state = (enabled != 0);
    if (next_state != p->shuffle_enabled) {
        p->shuffle_enabled = next_state;
        if (p->shuffle_enabled) {
            rebuild_shuffle_order(p, p->track_idx);
        } else {
            free_shuffle_order(p);
        }
        mpris_notify_state(p);
    }
    return 0;
}

static void free_shuffle_order(Player *p) {
    free(p->shuffle_order);
    p->shuffle_order = NULL;
    p->shuffle_count = 0;
    p->shuffle_pos = -1;
}

static void rebuild_shuffle_order(Player *p, int keep_track_idx) {
    free_shuffle_order(p);
    if (p->playlist.count == 0) {
        return;
    }

    size_t n = p->playlist.count;
    int *order = malloc(n * sizeof(int));
    if (!order) {
        return;
    }

    for (size_t i = 0; i < n; i++) {
        order[i] = (int)i;
    }

    for (size_t i = n; i > 1; i--) {
        size_t j = (size_t)rand() % i;
        int tmp = order[i - 1];
        order[i - 1] = order[j];
        order[j] = tmp;
    }

    int found_pos = 0;
    if (keep_track_idx >= 0 && keep_track_idx < (int)n) {
        for (size_t i = 0; i < n; i++) {
            if (order[i] == keep_track_idx) {
                int tmp = order[0];
                order[0] = order[i];
                order[i] = tmp;
                found_pos = 0;
                break;
            }
        }
    }

    p->shuffle_order = order;
    p->shuffle_count = n;
    p->shuffle_pos = found_pos;
}

static void sync_shuffle_pos_to_track(Player *p) {
    if (!p || !p->shuffle_enabled || !p->shuffle_order ||
        p->shuffle_count != p->playlist.count || p->shuffle_count == 0 ||
        p->track_idx < 0) {
        return;
    }
    if (p->shuffle_pos >= 0 && p->shuffle_pos < (int)p->shuffle_count &&
        p->shuffle_order[p->shuffle_pos] == p->track_idx) {
        return;
    }
    for (size_t i = 0; i < p->shuffle_count; i++) {
        if (p->shuffle_order[i] == p->track_idx) {
            p->shuffle_pos = (int)i;
            return;
        }
    }
}

static void pin_next_track_in_shuffle(Player *p, const char *next_path) {
    if (!p || !p->shuffle_enabled || !next_path || !next_path[0] ||
        p->playlist.count <= 1 || p->track_idx < 0) {
        return;
    }
    int target_idx = -1;
    for (size_t i = 0; i < p->playlist.count; i++) {
        if (strcmp(p->playlist.items[i], next_path) == 0) {
            target_idx = (int)i;
            break;
        }
    }
    if (target_idx < 0 || target_idx == p->track_idx) {
        return;
    }
    if (!p->shuffle_order || p->shuffle_count != p->playlist.count) {
        rebuild_shuffle_order(p, p->track_idx);
    } else {
        sync_shuffle_pos_to_track(p);
    }
    if (!p->shuffle_order || p->shuffle_count <= 1) {
        return;
    }
    int count = (int)p->shuffle_count;
    int pos = p->shuffle_pos < 0 ? 0 : p->shuffle_pos;
    int next_slot = (pos + 1) % count;
    int target_pos = -1;
    for (int i = 0; i < count; i++) {
        if (p->shuffle_order[i] == target_idx) {
            target_pos = i;
            break;
        }
    }
    if (target_pos >= 0 && target_pos != next_slot && target_pos != pos) {
        int tmp = p->shuffle_order[next_slot];
        p->shuffle_order[next_slot] = p->shuffle_order[target_pos];
        p->shuffle_order[target_pos] = tmp;
        p->next_cached_path[0] = '\0';
    }
}

static int get_next_track_idx(const Player *p) {
    if (!p || p->playlist.count == 0) {
        return -1;
    }
    if (p->shuffle_enabled && p->shuffle_order &&
        p->shuffle_count == p->playlist.count && p->shuffle_count > 0) {
        int count = (int)p->shuffle_count;
        int pos = p->shuffle_pos < 0 ? 0 : p->shuffle_pos;
        if (p->track_idx >= 0 && (pos >= count || p->shuffle_order[pos] != p->track_idx)) {
            for (int i = 0; i < count; i++) {
                if (p->shuffle_order[i] == p->track_idx) {
                    pos = i;
                    break;
                }
            }
        }
        return p->shuffle_order[(pos + 1) % count];
    }
    int count = (int)p->playlist.count;
    return ((p->track_idx + 1) % count + count) % count;
}

static void ensure_next_track_cached(Player *p, const char **out_title, const char **out_artist) {
    *out_title = "";
    *out_artist = "";
    if (!p || p->playlist.count <= 1 || p->track_idx < 0) {
        return;
    }
    if (p->shuffle_enabled) {
        if (!p->shuffle_order || p->shuffle_count != p->playlist.count) {
            rebuild_shuffle_order(p, p->track_idx);
        } else {
            sync_shuffle_pos_to_track(p);
        }
    }
    int next_idx = get_next_track_idx(p);
    if (next_idx < 0 || next_idx >= (int)p->playlist.count) {
        return;
    }
    const char *next_path = p->playlist.items[next_idx];
    if (strcmp(p->next_cached_path, next_path) != 0) {
        TrackMeta nm = fetch_track_meta(next_path);
        snprintf(p->next_cached_path, sizeof(p->next_cached_path), "%s", next_path);
        snprintf(p->next_cached_title, sizeof(p->next_cached_title), "%s",
                 nm.title[0] ? nm.title : basename_ptr(next_path));
        snprintf(p->next_cached_artist, sizeof(p->next_cached_artist), "%s", nm.artist);
    }
    *out_title = p->next_cached_title;
    *out_artist = p->next_cached_artist;
}

static void step_track(Player *p, int delta) {
    if (p->playlist.count == 0) {
        return;
    }

    if (p->shuffle_enabled) {
        if (!p->shuffle_order || p->shuffle_count != p->playlist.count) {
            rebuild_shuffle_order(p, p->track_idx);
        }
        if (p->shuffle_order && p->shuffle_count > 0) {
            int count = (int)p->shuffle_count;
            int pos = p->shuffle_pos < 0 ? 0 : p->shuffle_pos;
            pos = ((pos + delta) % count + count) % count;
            p->shuffle_pos = pos;
            start_track(p, p->shuffle_order[pos]);
            return;
        }
    }

    start_track(p, p->track_idx + delta);
}

static void toggle_shuffle(Player *p) {
    p->shuffle_enabled = !p->shuffle_enabled;
    if (p->shuffle_enabled) {
        rebuild_shuffle_order(p, p->track_idx);
    } else {
        free_shuffle_order(p);
    }
    mpris_notify_state(p);
}

static void apply_window_height(Player *p) {
    int cur_w = 0;
    int cur_h = 0;
    int target_h = WIN_H;
    if (p->chooser_open) {
        target_h = CHOOSER_H + (p->chooser_show_shortcuts ? 172 : 0);
    } else {
        if (p->show_nerd_info) target_h += (WIN_H_NERD - WIN_H);
        if (p->show_shortcuts) target_h += 164;
    }

    SDL_SetWindowMinimumSize(p->window, WIN_W, target_h);
    SDL_SetWindowMaximumSize(p->window, WIN_W, target_h);

    SDL_GetWindowSize(p->window, &cur_w, &cur_h);
    if (cur_w != WIN_W || cur_h != target_h) {
        SDL_SetWindowSize(p->window, WIN_W, target_h);
    }
}

static const char *basename_ptr(const char *path) {
    if (!path) {
        return "";
    }
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

static bool has_audio_extension(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot || dot == name) {
        return false;
    }
    char ext[16];
    size_t i = 0;
    for (const char *c = dot + 1; *c && i < sizeof(ext) - 1; c++) {
        ext[i++] = (char)tolower((unsigned char)*c);
    }
    ext[i] = '\0';

    static const char *const exts[] = {
        "opus", "ogg", "mp3", "flac", "wav", "m4a", "aac", "webm", "mka", "wma"
    };
    for (size_t k = 0; k < sizeof(exts) / sizeof(exts[0]); k++) {
        if (strcmp(ext, exts[k]) == 0) {
            return true;
        }
    }
    return false;
}

static int cmp_str_ptr(const void *a, const void *b) {
    const char *const *sa = (const char *const *)a;
    const char *const *sb = (const char *const *)b;
    return strcmp(*sa, *sb);
}

static bool playlist_add(Playlist *pl, const char *path) {
    if (!path || !*path) {
        return false;
    }
    for (size_t i = 0; i < pl->count; i++) {
        if (strcmp(pl->items[i], path) == 0) {
            return true;
        }
    }
    if (pl->count == pl->cap) {
        size_t next_cap = pl->cap == 0 ? 32 : pl->cap * 2;
        char **next_items = realloc(pl->items, next_cap * sizeof(char *));
        if (!next_items) {
            return false;
        }
        pl->items = next_items;
        pl->cap = next_cap;
    }
    pl->items[pl->count] = strdup(path);
    if (!pl->items[pl->count]) {
        return false;
    }
    pl->count++;
    return true;
}

static bool playlist_add_path(Playlist *pl, const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) {
        return true;
    }
    if (S_ISREG(st.st_mode)) {
        if (has_audio_extension(path)) {
            return playlist_add(pl, path);
        }
        return true;
    }
    if (!S_ISDIR(st.st_mode)) {
        return true;
    }

    DIR *dir = opendir(path);
    if (!dir) {
        return true;
    }

    size_t before = pl->count;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        size_t nlen = strlen(path) + 1 + strlen(ent->d_name) + 1;
        char *full = malloc(nlen);
        if (!full) {
            closedir(dir);
            return false;
        }
        snprintf(full, nlen, "%s/%s", path, ent->d_name);

        struct stat child_st;
        if (stat(full, &child_st) == 0 && S_ISREG(child_st.st_mode) && has_audio_extension(ent->d_name)) {
            if (!playlist_add(pl, full)) {
                free(full);
                closedir(dir);
                return false;
            }
        }
        free(full);
    }
    closedir(dir);

    if (pl->count > before) {
        qsort(pl->items + before, pl->count - before, sizeof(char *), cmp_str_ptr);
    }
    return true;
}

static void playlist_free(Playlist *pl) {
    for (size_t i = 0; i < pl->count; i++) {
        free(pl->items[i]);
    }
    free(pl->items);
    pl->items = NULL;
    pl->count = 0;
    pl->cap = 0;
}

static bool player_add_watch_root(Player *p, const char *path) {
    if (!path || !*path) {
        return true;
    }
    for (size_t i = 0; i < p->watch_root_count; i++) {
        if (strcmp(p->watch_roots[i], path) == 0) {
            return true;
        }
    }
    if (p->watch_root_count == p->watch_root_cap) {
        size_t next_cap = p->watch_root_cap == 0 ? 8 : p->watch_root_cap * 2;
        char **next_roots = realloc(p->watch_roots, next_cap * sizeof(char *));
        if (!next_roots) {
            return false;
        }
        p->watch_roots = next_roots;
        p->watch_root_cap = next_cap;
    }
    p->watch_roots[p->watch_root_count] = strdup(path);
    if (!p->watch_roots[p->watch_root_count]) {
        return false;
    }
    p->watch_root_count++;
    return true;
}

static void player_free_watch_roots(Player *p) {
    for (size_t i = 0; i < p->watch_root_count; i++) {
        free(p->watch_roots[i]);
    }
    free(p->watch_roots);
    p->watch_roots = NULL;
    p->watch_root_count = 0;
    p->watch_root_cap = 0;
}

static void rescan_playlist(Player *p) {
    if (p->watch_root_count == 0) {
        return;
    }

    static uint64_t last_dir_sig = 0;
    uint64_t sig = 1469598103934665603ULL;
    for (size_t i = 0; i < p->watch_root_count; i++) {
        struct stat st;
        if (stat(p->watch_roots[i], &st) == 0) {
            sig ^= (uint64_t)st.st_mtime;
            sig *= 1099511628211ULL;
            sig ^= (uint64_t)st.st_size;
            sig *= 1099511628211ULL;
        }
    }
    if (sig == last_dir_sig && p->playlist.count > 0) {
        return;
    }
    last_dir_sig = sig;

    char *active_path = NULL;
    if (p->playlist.count > 0 && p->track_idx >= 0 && p->track_idx < (int)p->playlist.count) {
        active_path = strdup(p->playlist.items[p->track_idx]);
    }

    Playlist fresh = {0};
    for (size_t i = 0; i < p->watch_root_count; i++) {
        if (!playlist_add_path(&fresh, p->watch_roots[i])) {
            playlist_free(&fresh);
            free(active_path);
            return;
        }
    }

    int next_idx = -1;
    if (fresh.count > 0) {
        next_idx = 0;
        if (active_path) {
            next_idx = -1;
            for (size_t i = 0; i < fresh.count; i++) {
                if (strcmp(fresh.items[i], active_path) == 0) {
                    next_idx = (int)i;
                    break;
                }
            }
        }
    }
		playlist_free(&p->playlist);
    p->playlist = fresh;
    p->playlist_gen++;
    p->track_idx = next_idx;

    if (p->track_idx >= 0 && active_path != NULL &&
        strcmp(p->playlist.items[p->track_idx], active_path) != 0) {
        p->meta = fetch_track_meta(p->playlist.items[p->track_idx]);
    }

    free(active_path);
}

static void shell_escape_single_quotes(const char *src, char *dst, size_t dst_sz) {
    size_t j = 0;
    for (size_t i = 0; src[i] != '\0' && j + 1 < dst_sz; i++) {
        if (src[i] == '\'') {
            const char *rep = "'\\''";
            size_t rlen = strlen(rep);
            if (j + rlen >= dst_sz) {
                break;
            }
            memcpy(dst + j, rep, rlen);
            j += rlen;
        } else {
            dst[j++] = src[i];
        }
    }
    dst[j] = '\0';
}

static void format_bytes(int64_t bytes, char *out, size_t out_sz) {
    if (bytes < 0) {
        snprintf(out, out_sz, "Unknown");
        return;
    }
    const char *units[] = {"B", "KB", "MB", "GB"};
    double val = (double)bytes;
    int u = 0;
    while (val >= 1024.0 && u < 3) {
        val /= 1024.0;
        u++;
    }
    if (u == 0) {
        snprintf(out, out_sz, "%lld %s", (long long)bytes, units[u]);
    } else {
        snprintf(out, out_sz, "%.2f %s", val, units[u]);
    }
}

static void format_clock(double sec, char *out, size_t out_sz) {
    if (sec < 0.0 || isnan(sec) || isinf(sec)) {
        sec = 0.0;
    }
    int total = (int)floor(sec + 0.5);
    int mins = total / 60;
    int secs = total % 60;
    snprintf(out, out_sz, "%02d:%02d", mins, secs);
}

static TrackMeta fetch_track_meta(const char *path) {
    TrackMeta meta;
    memset(&meta, 0, sizeof(meta));
    snprintf(meta.codec, sizeof(meta.codec), "Unknown");
    snprintf(meta.container, sizeof(meta.container), "Unknown");
    snprintf(meta.sample_rate, sizeof(meta.sample_rate), "Unknown");
    snprintf(meta.bitrate, sizeof(meta.bitrate), "Unknown");
    meta.file_size = -1;

    struct stat st;
    if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
        meta.file_size = (int64_t)st.st_size;
    }

    char escaped[1400];
    shell_escape_single_quotes(path, escaped, sizeof(escaped));

    char cmd[2048];
    snprintf(
        cmd,
        sizeof(cmd),
        "ffprobe -v error -show_entries "
        "stream=codec_name,sample_rate,bit_rate:stream_tags=title,TITLE,artist,ARTIST,language,LANGUAGE,purl,PURL,comment,COMMENT:"
        "format=format_name,duration,bit_rate:format_tags=title,TITLE,artist,ARTIST,language,LANGUAGE,purl,PURL,comment,COMMENT "
        "-of default=noprint_wrappers=1 '%s' 2>/dev/null",
        escaped
    );

    FILE *fp = popen(cmd, "r");
    if (!fp) {
        return meta;
    }

    char line[1024];
    bool stream_br_set = false;
    while (fgets(line, sizeof(line), fp) != NULL) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }

        if (strncmp(line, "codec_name=", 11) == 0) {
            if (line[11] != '\0') {
                snprintf(meta.codec, sizeof(meta.codec), "%.127s", line + 11);
                meta.valid = true;
            }
        } else if (strncmp(line, "sample_rate=", 12) == 0) {
            if (line[12] != '\0') {
                long hz = strtol(line + 12, NULL, 10);
                if (hz > 0) {
                    snprintf(meta.sample_rate, sizeof(meta.sample_rate), "%.1f kHz", (double)hz / 1000.0);
                } else {
                    snprintf(meta.sample_rate, sizeof(meta.sample_rate), "%.55s Hz", line + 12);
                }
                meta.valid = true;
            }
        } else if (strncmp(line, "bit_rate=", 9) == 0) {
            if (line[9] != '\0' && strcmp(line + 9, "N/A") != 0) {
                long bps = strtol(line + 9, NULL, 10);
                if (bps > 0 && !stream_br_set) {
                    snprintf(meta.bitrate, sizeof(meta.bitrate), "%ld kbps", bps / 1000);
                    stream_br_set = true;
                }
            }
        } else if (strncmp(line, "format_name=", 12) == 0) {
            if (line[12] != '\0') {
                snprintf(meta.container, sizeof(meta.container), "%.127s", line + 12);
                meta.valid = true;
            }
        } else if (strncmp(line, "duration=", 9) == 0) {
            if (line[9] != '\0' && strcmp(line + 9, "N/A") != 0) {
                double d = strtod(line + 9, NULL);
                if (d > 0.0) {
                    meta.duration_sec = d;
                }
            }
        } else if (strncmp(line, "TAG:title=", 10) == 0 || strncmp(line, "TAG:TITLE=", 10) == 0) {
            if (meta.title[0] == '\0' && line[10] != '\0') {
                snprintf(meta.title, sizeof(meta.title), "%.255s", line + 10);
            }
        } else if (strncmp(line, "TAG:artist=", 11) == 0 || strncmp(line, "TAG:ARTIST=", 11) == 0) {
            if (meta.artist[0] == '\0' && line[11] != '\0') {
                snprintf(meta.artist, sizeof(meta.artist), "%.255s", line + 11);
            }
        } else if (strncasecmp(line, "TAG:language=", 13) == 0) {
            if (meta.language[0] == '\0') {
                normalize_language_tag(line + 13, meta.language);
            }
        } else if (strncasecmp(line, "TAG:purl=", 9) == 0) {
            url_key(line + 9, meta.source_key, sizeof(meta.source_key));
        } else if (strncasecmp(line, "TAG:comment=", 12) == 0) {
            if (meta.source_key[0] == '\0') {
                url_key(line + 12, meta.source_key, sizeof(meta.source_key));
            }
        }
    }

    pclose(fp);
    return meta;
}

static void stop_decoder(Player *p) {
    if (p->pcm_fd >= 0) {
        close(p->pcm_fd);
        p->pcm_fd = -1;
    }
    if (p->decode_pid > 0) {
        kill(p->decode_pid, SIGTERM);
        int status = 0;
        waitpid(p->decode_pid, &status, 0);
        p->decode_pid = -1;
    }
    p->decode_eof = false;
}

static bool spawn_decoder(Player *p, const char *path, double start_sec) {
    stop_decoder(p);

    int pipefd[2];
    if (pipe(pipefd) != 0) {
        return false;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return false;
    }

    if (pid == 0) {
        close(pipefd[0]);
        if (dup2(pipefd[1], STDOUT_FILENO) < 0) {
            _exit(127);
        }
        close(pipefd[1]);

        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO) {
                close(devnull);
            }
        }

        char seek_buf[64];
        char sr_buf[16];
        char ch_buf[8];
        snprintf(sr_buf, sizeof(sr_buf), "%d", SAMPLE_RATE);
        snprintf(ch_buf, sizeof(ch_buf), "%d", CHANNELS);

        if (start_sec > 0.05) {
            snprintf(seek_buf, sizeof(seek_buf), "%.3f", start_sec);
            execlp(
                "ffmpeg",
                "ffmpeg",
                "-nostdin",
                "-v", "error",
                "-threads", "1",
                "-ss", seek_buf,
                "-i", path,
                "-vn",
                "-f", "s16le",
                "-acodec", "pcm_s16le",
                "-ac", ch_buf,
                "-ar", sr_buf,
                "pipe:1",
                (char *)NULL
            );
        } else {
            execlp(
                "ffmpeg",
                "ffmpeg",
                "-nostdin",
                "-v", "error",
                "-threads", "1",
                "-i", path,
                "-vn",
                "-f", "s16le",
                "-acodec", "pcm_s16le",
                "-ac", ch_buf,
                "-ar", sr_buf,
                "pipe:1",
                (char *)NULL
            );
        }
        _exit(127);
    }

    close(pipefd[1]);
    int flags = fcntl(pipefd[0], F_GETFL, 0);
    if (flags >= 0) {
        fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK);
    }

    p->decode_pid = pid;
    p->pcm_fd = pipefd[0];
    p->decode_eof = false;
    p->track_start_pos_sec = start_sec > 0.0 ? start_sec : 0.0;
    p->bytes_fed_from_seek = 0;
    p->current_pos_sec = p->track_start_pos_sec;
    return true;
}

static void close_audio_device_stream(Player *p) {
    if (!p) return;
    if (p->stream) {
        SDL_ClearAudioStream(p->stream);
    }
    if (p->audio_dev) {
        SDL_CloseAudioDevice(p->audio_dev);
        p->audio_dev = 0;
    }
}

static bool ensure_audio_device_open(Player *p) {
    if (!p) return false;
    if (p->audio_dev != 0) return true;
    SDL_AudioSpec spec;
    SDL_zero(spec);
    spec.format = SDL_AUDIO_S16;
    spec.channels = CHANNELS;
    spec.freq = SAMPLE_RATE;
    p->audio_dev = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec);
    if (p->audio_dev == 0) {
        return false;
    }
    if (p->stream && !SDL_BindAudioStream(p->audio_dev, p->stream)) {
        SDL_CloseAudioDevice(p->audio_dev);
        p->audio_dev = 0;
        return false;
    }
    return true;
}

static void start_track_at(Player *p, int idx, double start_sec) {
    if (p->playlist.count == 0) {
        stop_decoder(p);
        SDL_ClearAudioStream(p->stream);
        p->track_idx = -1;
        memset(&p->meta, 0, sizeof(p->meta));
        p->current_pos_sec = 0.0;
        mpris_notify_state(p);
        return;
    }

    int count = (int)p->playlist.count;
    idx = ((idx % count) + count) % count;

    bool same_track = (idx == p->track_idx && p->meta.valid);
    p->track_idx = idx;
    sync_shuffle_pos_to_track(p);
    if (!same_track) {
        p->meta = fetch_track_meta(p->playlist.items[p->track_idx]);
        record_track_listened(p->playlist.items[p->track_idx]);
    }

    if (p->meta.duration_sec > 0.0 && start_sec >= p->meta.duration_sec) {
        start_sec = fmax(0.0, p->meta.duration_sec - 1.0);
    }
    if (start_sec < 0.0) {
        start_sec = 0.0;
    }

    ensure_audio_device_open(p);
    if (p->stream) {
        SDL_ClearAudioStream(p->stream);
    }
    if (!spawn_decoder(p, p->playlist.items[p->track_idx], start_sec)) {
        p->decode_eof = true;
    }

    p->paused = false;
    if (p->audio_dev) {
        SDL_ResumeAudioDevice(p->audio_dev);
    }
    mpris_notify_state(p);
}

static void start_track(Player *p, int idx) {
    start_track_at(p, idx, 0.0);
}

static int mpris_play(sd_bus_message *m, void *userdata, sd_bus_error *ret_error) {
    (void)ret_error;
    Player *p = (Player *)userdata;
    if (p->pcm_fd < 0) {
        if (p->track_idx < 0 && p->playlist.count > 0) {
            srand((unsigned int)(time(NULL) ^ (uintptr_t)getpid()));
            int next_idx = rand() % (int)p->playlist.count;
            if (p->shuffle_enabled) rebuild_shuffle_order(p, next_idx);
            start_track(p, next_idx);
        } else {
            start_track(p, p->track_idx >= 0 ? p->track_idx : 0);
        }
    } else if (p->paused) {
        p->paused = false;
        SDL_ResumeAudioDevice(p->audio_dev);
        mpris_notify_state(p);
    }
    return sd_bus_reply_method_return(m, NULL);
}

static int mpris_pause(sd_bus_message *m, void *userdata, sd_bus_error *ret_error) {
    (void)ret_error;
    Player *p = (Player *)userdata;
    if (!p->paused && (p->pcm_fd >= 0 || !p->decode_eof)) {
        p->paused = true;
        SDL_PauseAudioDevice(p->audio_dev);
        mpris_notify_state(p);
    }
    return sd_bus_reply_method_return(m, NULL);
}

static int mpris_play_pause(sd_bus_message *m, void *userdata, sd_bus_error *ret_error) {
    (void)ret_error;
    Player *p = (Player *)userdata;
    if (p->pcm_fd < 0) {
        if (p->track_idx < 0 && p->playlist.count > 0) {
            srand((unsigned int)(time(NULL) ^ (uintptr_t)getpid()));
            int next_idx = rand() % (int)p->playlist.count;
            if (p->shuffle_enabled) rebuild_shuffle_order(p, next_idx);
            start_track(p, next_idx);
        } else {
            start_track(p, p->track_idx >= 0 ? p->track_idx : 0);
        }
    } else {
        p->paused = !p->paused;
        if (p->paused) {
            SDL_PauseAudioDevice(p->audio_dev);
        } else {
            SDL_ResumeAudioDevice(p->audio_dev);
        }
        mpris_notify_state(p);
    }
    return sd_bus_reply_method_return(m, NULL);
}

static int mpris_next(sd_bus_message *m, void *userdata, sd_bus_error *ret_error) {
    (void)ret_error;
    Player *p = (Player *)userdata;
    step_track(p, 1);
    return sd_bus_reply_method_return(m, NULL);
}

static int mpris_previous(sd_bus_message *m, void *userdata, sd_bus_error *ret_error) {
    (void)ret_error;
    Player *p = (Player *)userdata;
    step_track(p, -1);
    return sd_bus_reply_method_return(m, NULL);
}

static int mpris_get_playback_status(sd_bus *bus, const char *path, const char *interface,
                                     const char *property, sd_bus_message *reply,
                                     void *userdata, sd_bus_error *ret_error) {
    (void)bus; (void)path; (void)interface; (void)property; (void)ret_error;
    Player *p = (Player *)userdata;
    const char *status = "Stopped";
    if (p->track_idx >= 0 && (p->pcm_fd >= 0 || !p->decode_eof)) {
        status = p->paused ? "Paused" : "Playing";
    }
    return sd_bus_message_append(reply, "s", status);
}

static int mpris_get_metadata(sd_bus *bus, const char *path, const char *interface,
                              const char *property, sd_bus_message *reply,
                              void *userdata, sd_bus_error *ret_error) {
    (void)bus; (void)path; (void)interface; (void)property; (void)ret_error;
    Player *p = (Player *)userdata;

    const char *title = "";
    const char *artist = "";
    char track_id[128] = "/org/mpris/MediaPlayer2/TrackList/NoTrack";

    bool is_stopped = (p->track_idx < 0 || (p->pcm_fd < 0 && p->decode_eof));
    if (!is_stopped && p->playlist.count > 0 && p->track_idx >= 0 && p->track_idx < (int)p->playlist.count) {
        title = p->meta.title[0] ? p->meta.title : basename_ptr(p->playlist.items[p->track_idx]);
        artist = p->meta.artist[0] ? p->meta.artist : "";
        snprintf(track_id, sizeof(track_id), "/org/mpris/MediaPlayer2/Track/%d", p->track_idx);
    }

    int r = sd_bus_message_open_container(reply, 'a', "{sv}");
    if (r < 0) return r;

    r = sd_bus_message_append(reply, "{sv}", "mpris:trackid", "o", track_id);
    if (r < 0) return r;

    r = sd_bus_message_append(reply, "{sv}", "xesam:title", "s", title);
    if (r < 0) return r;

    r = sd_bus_message_append(reply, "{sv}", "xesam:artist", "as", 1, artist);
    if (r < 0) return r;

    const char *next_title = "";
    const char *next_artist = "";
    if (!is_stopped) {
        ensure_next_track_cached(p, &next_title, &next_artist);
    }

    r = sd_bus_message_append(reply, "{sv}", "audioplayer:nextTitle", "s", next_title);
    if (r < 0) return r;

    r = sd_bus_message_append(reply, "{sv}", "audioplayer:nextArtist", "s", next_artist);
    if (r < 0) return r;

    return sd_bus_message_close_container(reply);
}

static int mpris_get_position(sd_bus *bus, const char *path, const char *interface,
                              const char *property, sd_bus_message *reply,
                              void *userdata, sd_bus_error *ret_error) {
    (void)bus; (void)path; (void)interface; (void)property; (void)ret_error;
    Player *p = (Player *)userdata;
    int64_t pos_us = (p->track_idx >= 0 && p->current_pos_sec > 0.0)
                     ? (int64_t)(p->current_pos_sec * 1000000.0)
                     : 0;
    return sd_bus_message_append(reply, "x", pos_us);
}

static int mpris_set_position(sd_bus_message *m, void *userdata, sd_bus_error *ret_error) {
    (void)ret_error;
    Player *p = (Player *)userdata;
    const char *track_id = NULL;
    int64_t pos_us = 0;
    int r = sd_bus_message_read(m, "ox", &track_id, &pos_us);
    if (r < 0) return r;
    if (p->playlist.count > 0 && p->track_idx >= 0) {
        char expected_id[128];
        snprintf(expected_id, sizeof(expected_id), "/org/mpris/MediaPlayer2/Track/%d", p->track_idx);
        if (!track_id || strcmp(track_id, expected_id) == 0) {
            double sec = (pos_us > 0) ? ((double)pos_us / 1000000.0) : 0.0;
            start_track_at(p, p->track_idx, sec);
        }
    }
    return sd_bus_reply_method_return(m, NULL);
}

static int mpris_get_can_control(sd_bus *bus, const char *path, const char *interface,
                                 const char *property, sd_bus_message *reply,
                                 void *userdata, sd_bus_error *ret_error) {
    (void)bus; (void)path; (void)interface; (void)property; (void)userdata; (void)ret_error;
    return sd_bus_message_append(reply, "b", 1);
}

static int mpris_get_identity(sd_bus *bus, const char *path, const char *interface,
                              const char *property, sd_bus_message *reply,
                              void *userdata, sd_bus_error *ret_error) {
    (void)bus; (void)path; (void)interface; (void)property; (void)userdata; (void)ret_error;
    return sd_bus_message_append(reply, "s", "Audio Player");
}

static const sd_bus_vtable mpris_root_vtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("Identity", "s", mpris_get_identity, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_VTABLE_END
};

static const sd_bus_vtable mpris_player_vtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("Next", "", "", mpris_next, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("Previous", "", "", mpris_previous, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("Pause", "", "", mpris_pause, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("PlayPause", "", "", mpris_play_pause, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("Play", "", "", mpris_play, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("OpenFile", "s", "", mpris_open_file, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_PROPERTY("PlaybackStatus", "s", mpris_get_playback_status, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_PROPERTY("Metadata", "a{sv}", mpris_get_metadata, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_PROPERTY("CanControl", "b", mpris_get_can_control, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("CanPlay", "b", mpris_get_can_control, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("CanPause", "b", mpris_get_can_control, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("CanGoNext", "b", mpris_get_can_control, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("CanGoPrevious", "b", mpris_get_can_control, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("CanSeek", "b", mpris_get_can_control, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("Position", "x", mpris_get_position, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_METHOD("SetPosition", "ox", "", mpris_set_position, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_VTABLE_END
};

#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>

static void seek_relative(Player *p, double delta_sec);

static void headless_ipc_dir(char *out, size_t out_sz) {
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt && rt[0]) snprintf(out, out_sz, "%s/audioPlayer", rt);
    else snprintf(out, out_sz, "/tmp/audioPlayer-%d", (int)getuid());
}

static void json_escape_str(const char *in, char *out, size_t out_sz) {
    size_t j = 0;
    if (!out || out_sz == 0) return;
    for (size_t i = 0; in && in[i] && j + 2 < out_sz; i++) {
        unsigned char c = (unsigned char)in[i];
        if (c == '"' || c == '\\') {
            if (j + 3 >= out_sz) break;
            out[j++] = '\\';
            out[j++] = (char)c;
        } else if (c >= 0x20) {
            out[j++] = (char)c;
        }
    }
    out[j] = '\0';
}

typedef struct {
    int handoff_phase; /* 0=idle, 1=to_bound_wait_pcm, 2=to_bound_fade, 3=to_unify_wait_pcm, 4=to_unify_fade */
    uint64_t handoff_start_ns;
    bool ramp_active;
    uint64_t ramp_start_ns;
    float ramp_from;
    float ramp_to;
    float ramp_factor;
    bool ramp_pause_on_done;
    bool quit_gui_after_handoff;
    bool owns_mpris;
    uint64_t last_state_sync_ns;
} SessionHandoffState;

static SessionHandoffState g_handoff = { .ramp_factor = 1.0f };

static void session_defer_state_sync(uint64_t delay_ns) {
    g_handoff.last_state_sync_ns = SDL_GetTicksNS() + delay_ns;
}

static void session_ramp_start(float target_factor, bool pause_on_done) {
    g_handoff.ramp_active = true;
    g_handoff.ramp_start_ns = SDL_GetTicksNS();
    g_handoff.ramp_from = g_handoff.ramp_factor;
    g_handoff.ramp_to = target_factor;
    g_handoff.ramp_pause_on_done = pause_on_done;
}

static void session_ramp_tick(Player *p) {
    if (g_handoff.ramp_active) {
        double elapsed_ms = (double)(SDL_GetTicksNS() - g_handoff.ramp_start_ns) / 1000000.0;
        double t = elapsed_ms / 140.0;
        if (t >= 1.0) {
            t = 1.0;
            g_handoff.ramp_factor = g_handoff.ramp_to;
            g_handoff.ramp_active = false;
            if (g_handoff.ramp_pause_on_done) {
                p->paused = true;
                if (p->audio_dev) SDL_PauseAudioDevice(p->audio_dev);
            }
        } else {
            double smooth = t * t * (3.0 - 2.0 * t);
            g_handoff.ramp_factor = g_handoff.ramp_from + (float)((g_handoff.ramp_to - g_handoff.ramp_from) * smooth);
        }
    }
    if (!g_handoff.ramp_active && !p->paused && g_handoff.handoff_phase == 0 && g_handoff.ramp_factor < 1.0f) {
        g_handoff.ramp_factor = 1.0f;
    }
    if (p->stream) {
        SDL_SetAudioStreamGain(p->stream, ((float)p->volume / 100.0f) * g_handoff.ramp_factor);
    }
}

static void session_mpris_claim(Player *p) {
    if (!p->bus) return;
    uint64_t flags = SD_BUS_NAME_ALLOW_REPLACEMENT | SD_BUS_NAME_REPLACE_EXISTING;
    if (sd_bus_request_name(p->bus, MPRIS_BUS_NAME, flags) >= 0) {
        sd_bus_flush(p->bus);
        p->mpris_ok = true;
        g_handoff.owns_mpris = true;
    }
}

static void session_mpris_release(Player *p) {
    if (!p->bus || !g_handoff.owns_mpris) return;
    sd_bus_release_name(p->bus, MPRIS_BUS_NAME);
    sd_bus_flush(p->bus);
    g_handoff.owns_mpris = false;
}

static void headless_send_cmd(const char *fmt, ...) {
    char dir[256], fifo_path[300];
    headless_ipc_dir(dir, sizeof(dir));
    snprintf(fifo_path, sizeof(fifo_path), "%s/ctrl.fifo", dir);

    char msg[1400];
    va_list args;
    va_start(args, fmt);
    int len = vsnprintf(msg, sizeof(msg) - 2, fmt, args);
    va_end(args);
    if (len <= 0) return;
    if (msg[len - 1] != '\n') {
        msg[len++] = '\n';
        msg[len] = '\0';
    }

    int fd = open(fifo_path, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd >= 0) {
        ssize_t wr = write(fd, msg, (size_t)len);
        (void)wr;
        close(fd);
    }
}

static void headless_write_state(Player *p) {
    if (!p->headless) return;
    char dir[256], tmp_path[300], final_path[300];
    headless_ipc_dir(dir, sizeof(dir));
    snprintf(tmp_path, sizeof(tmp_path), "%s/state.json.tmp", dir);
    snprintf(final_path, sizeof(final_path), "%s/state.json", dir);
    const char *status = "Stopped";
    if (p->track_idx >= 0 && (p->pcm_fd >= 0 || !p->decode_eof)) status = p->paused ? "Paused" : "Playing";
    const char *raw_title = "";
    const char *raw_artist = "";
    const char *raw_path = "";
    if (strcmp(status, "Stopped") != 0 && p->playlist.count > 0 && p->track_idx >= 0 && p->track_idx < (int)p->playlist.count) {
        raw_path = p->playlist.items[p->track_idx];
        raw_title = p->meta.title[0] ? p->meta.title : basename_ptr(raw_path);
        raw_artist = p->meta.artist[0] ? p->meta.artist : "";
    }
    const char *raw_next_title = "";
    const char *raw_next_artist = "";
    ensure_next_track_cached(p, &raw_next_title, &raw_next_artist);
    const char *raw_next_path = (p->next_cached_path[0] && raw_next_title[0]) ? p->next_cached_path : "";
    char title_esc[512], artist_esc[512], next_title_esc[512], next_artist_esc[512], next_path_esc[1024], path_esc[1024];
    json_escape_str(raw_title, title_esc, sizeof(title_esc));
    json_escape_str(raw_artist, artist_esc, sizeof(artist_esc));
    json_escape_str(raw_next_title, next_title_esc, sizeof(next_title_esc));
    json_escape_str(raw_next_artist, next_artist_esc, sizeof(next_artist_esc));
    json_escape_str(raw_next_path, next_path_esc, sizeof(next_path_esc));
    json_escape_str(raw_path, path_esc, sizeof(path_esc));
    bool pcm_ready = (p->stream && SDL_GetAudioStreamQueued(p->stream) > 0);
    static char last_json[4608];
    char json[sizeof(last_json)];
    snprintf(json, sizeof(json), "{\"status\":\"%s\",\"title\":\"%s\",\"artist\":\"%s\",\"nextTitle\":\"%s\",\"nextArtist\":\"%s\",\"nextPath\":\"%s\",\"path\":\"%s\",\"posSec\":%.3f,\"lenSec\":%.3f,\"shuffle\":%s,\"volume\":%.2f,\"pid\":%d,\"pcmReady\":%s}\n",
            status, title_esc, artist_esc, next_title_esc, next_artist_esc, next_path_esc, path_esc,
            p->current_pos_sec, p->meta.duration_sec,
            p->shuffle_enabled ? "true" : "false",
            (double)p->volume / 100.0,
            (int)getpid(),
            pcm_ready ? "true" : "false");
    if (strcmp(json, last_json) == 0) return; /* unchanged: skip the disk I/O */
    FILE *f = fopen(tmp_path, "w");
    if (!f) return;
    fputs(json, f);
    if (fclose(f) != 0) return;
    if (rename(tmp_path, final_path) == 0) memcpy(last_json, json, sizeof(json));
}

static int g_daemon_lock_fd = -1;
static int g_gui_lock_fd = -1;

static bool headless_gui_is_locked(void) {
    char dir[256], lock_path[300];
    headless_ipc_dir(dir, sizeof(dir));
    snprintf(lock_path, sizeof(lock_path), "%s/gui.lock", dir);
    int fd = open(lock_path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    bool locked = (flock(fd, LOCK_EX | LOCK_NB) < 0);
    if (!locked) flock(fd, LOCK_UN);
    close(fd);
    return locked;
}

static bool headless_daemon_is_locked(void) {
    char dir[256], lock_path[300];
    headless_ipc_dir(dir, sizeof(dir));
    mkdir(dir, 0700);
    snprintf(lock_path, sizeof(lock_path), "%s/daemon.lock", dir);
    int fd = open(lock_path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    if (flock(fd, LOCK_EX | LOCK_NB) < 0) {
        close(fd);
        return true;
    }
    flock(fd, LOCK_UN);
    close(fd);
    return false;
}

static int headless_ipc_init(Player *p) {
    if (!p->headless) return -1;
    char dir[256], fifo_path[300], lock_path[300];
    headless_ipc_dir(dir, sizeof(dir));
    mkdir(dir, 0700);

    snprintf(lock_path, sizeof(lock_path), "%s/daemon.lock", dir);
    g_daemon_lock_fd = open(lock_path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (g_daemon_lock_fd < 0 || flock(g_daemon_lock_fd, LOCK_EX | LOCK_NB) < 0) {
        if (g_daemon_lock_fd >= 0) {
            close(g_daemon_lock_fd);
            g_daemon_lock_fd = -1;
        }
        return -2; /* Another --headless instance already owns the session */
    }

    snprintf(fifo_path, sizeof(fifo_path), "%s/ctrl.fifo", dir);
    unlink(fifo_path);
    if (mkfifo(fifo_path, 0600) < 0 && errno != EEXIST) return -1;
    int fd = open(fifo_path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    headless_write_state(p);
    return fd;
}

static void headless_ipc_cleanup(Player *p) {
    if (!p->headless || g_daemon_lock_fd < 0) return;
    char dir[256], fifo_path[300], state_path[300], lock_path[300];
    headless_ipc_dir(dir, sizeof(dir));
    snprintf(fifo_path, sizeof(fifo_path), "%s/ctrl.fifo", dir);
    snprintf(state_path, sizeof(state_path), "%s/state.json", dir);
    snprintf(lock_path, sizeof(lock_path), "%s/daemon.lock", dir);
    unlink(fifo_path);
    unlink(state_path);
    unlink(lock_path);
    flock(g_daemon_lock_fd, LOCK_UN);
    close(g_daemon_lock_fd);
    g_daemon_lock_fd = -1;
    rmdir(dir);
}

static void headless_ipc_poll(Player *p, int fifo_fd) {
    if (!p->headless || fifo_fd < 0) return;
    char buf[2048];
    ssize_t n = read(fifo_fd, buf, sizeof(buf) - 1);
    if (n <= 0) return;
    buf[n] = '\0';
    char *saveptr = NULL;
    for (char *line = strtok_r(buf, "\r\n", &saveptr); line; line = strtok_r(NULL, "\r\n", &saveptr)) {
        if (strcmp(line, "play_pause") == 0) {
            if (p->pcm_fd < 0) {
        if (p->track_idx < 0 && p->playlist.count > 0) {
            srand((unsigned int)(time(NULL) ^ (uintptr_t)getpid()));
            int next_idx = rand() % (int)p->playlist.count;
            if (p->shuffle_enabled) rebuild_shuffle_order(p, next_idx);
            start_track(p, next_idx);
        } else {
            start_track(p, p->track_idx >= 0 ? p->track_idx : 0);
        }
            }
            else {
                p->paused = !p->paused;
                if (p->paused) SDL_PauseAudioDevice(p->audio_dev);
                else SDL_ResumeAudioDevice(p->audio_dev);
                mpris_notify_state(p);
            }
        } else if (strcmp(line, "next") == 0) step_track(p, 1);
        else if (strcmp(line, "prev") == 0) step_track(p, -1);
        else if (strncmp(line, "seek_abs ", 9) == 0) {
            if (p->track_idx >= 0) start_track_at(p, p->track_idx, atof(line + 9));
        } else if (strncmp(line, "seek ", 5) == 0) seek_relative(p, atof(line + 5));
        else if (strcmp(line, "toggle_shuffle") == 0) toggle_shuffle(p);
        else if (strncmp(line, "set_shuffle ", 12) == 0) {
            bool want = (atoi(line + 12) != 0);
            if (p->shuffle_enabled != want) toggle_shuffle(p);
        }
        else if (strncmp(line, "set_next ", 9) == 0) pin_next_track_in_shuffle(p, line + 9);
        else if (strncmp(line, "set_volume ", 11) == 0) {
            double v = atof(line + 11);
            int iv = (v <= 1.001) ? (int)(v * 100.0 + 0.5) : (int)(v + 0.5);
            set_player_volume(p, iv);
        } else if (strcmp(line, "stop") == 0 || strncmp(line, "stop_file ", 10) == 0) {
            stop_decoder(p);
            p->decode_eof = true;
            close_audio_device_stream(p);
            g_handoff.ramp_factor = 1.0f;
            p->track_idx = -1;
            memset(&p->meta, 0, sizeof(p->meta));
            p->current_pos_sec = 0.0;
            p->paused = true;
            mpris_notify_state(p);
        } else if (strncmp(line, "play_file ", 10) == 0) {
            const char *payload = line + 10;
            const char *sep = strchr(payload, '|');
            double start_sec = 0.0;
            const char *fpath = payload;
            if (sep) {
                start_sec = atof(payload);
                fpath = sep + 1;
            }
            g_handoff.ramp_factor = 0.0f;
            if (p->stream) SDL_SetAudioStreamGain(p->stream, 0.0f);
            int idx = -1;
            for (size_t i = 0; i < p->playlist.count; i++) {
                if (strcmp(p->playlist.items[i], fpath) == 0) { idx = (int)i; break; }
            }
            if (idx < 0 && playlist_add_path(&p->playlist, fpath) && p->playlist.count > 0) {
                idx = (int)p->playlist.count - 1;
            }
            if (idx >= 0) {
                start_track_at(p, idx, start_sec);
                p->paused = true;
                if (p->audio_dev) SDL_PauseAudioDevice(p->audio_dev);
                g_handoff.ramp_factor = 1.0f;
                if (p->stream) SDL_SetAudioStreamGain(p->stream, (float)p->volume / 100.0f);
                mpris_notify_state(p);
            }
        } else if (strcmp(line, "fade_in") == 0) {
            p->paused = false;
            if (p->audio_dev) SDL_ResumeAudioDevice(p->audio_dev);
            session_ramp_start(1.0f, false);
            mpris_notify_state(p);
        } else if (strcmp(line, "fade_out_pause") == 0) {
            session_ramp_start(0.0f, true);
            mpris_notify_state(p);
        } else if (strcmp(line, "claim_mpris") == 0) {
            session_mpris_claim(p);
            mpris_notify_state(p);
        } else if (strcmp(line, "release_mpris") == 0) {
            session_mpris_release(p);
        } else if (strcmp(line, "quit") == 0) raise(SIGTERM);
    }
}

static void mpris_notify_state(Player *p) {
    if (p->headless) {
        headless_write_state(p);
    }
    if (p->mpris_ok && p->bus) {
        sd_bus_emit_properties_changed(p->bus, "/org/mpris/MediaPlayer2",
                                       "org.mpris.MediaPlayer2.Player",
                                       "PlaybackStatus", "Metadata", NULL);
    }
}

static void seek_relative(Player *p, double delta_sec) {
    if (p->playlist.count == 0 || p->track_idx < 0) {
        return;
    }
    double target = p->current_pos_sec + delta_sec;
    if (target < 0.0) {
        target = 0.0;
    }
    if (p->meta.duration_sec > 0.0 && target > p->meta.duration_sec) {
        target = fmax(0.0, p->meta.duration_sec - 0.5);
    }
    if (p->bound_mode) {
        p->current_pos_sec = target;
        headless_send_cmd("seek %.1f", delta_sec);
        return;
    }
    start_track_at(p, p->track_idx, target);
}

static void feed_audio(Player *p) {
    if (p->bound_mode) return;
    if (p->pcm_fd >= 0 && !p->decode_eof) {
        int queued = SDL_GetAudioStreamQueued(p->stream);
        if (queued <= SAMPLE_RATE * BYTES_PER_SAMPLE * 2) {
            uint8_t buf[16384];
            for (int iter = 0; iter < 8; iter++) {
                ssize_t n = read(p->pcm_fd, buf, sizeof(buf));
                if (n > 0) {
                    size_t usable = (size_t)n - ((size_t)n % (size_t)BYTES_PER_SAMPLE);
                    if (usable > 0) {
                        SDL_PutAudioStreamData(p->stream, buf, (int)usable);
                        p->bytes_fed_from_seek += usable;
                    }
                    if ((size_t)n < sizeof(buf)) {
                        break;
                    }
                } else if (n == 0) {
                    p->decode_eof = true;
                    SDL_FlushAudioStream(p->stream);
                    close(p->pcm_fd);
                    p->pcm_fd = -1;
                    if (p->decode_pid > 0) {
                        int status = 0;
                        waitpid(p->decode_pid, &status, WNOHANG);
                        p->decode_pid = -1;
                    }
                    break;
                } else {
                    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
                        break;
                    }
                    p->decode_eof = true;
                    SDL_FlushAudioStream(p->stream);
                    close(p->pcm_fd);
                    p->pcm_fd = -1;
                    break;
                }
            }
        }
    }

    if (p->track_idx < 0 || p->playlist.count == 0) {
        return;
    }

    int still_queued = SDL_GetAudioStreamQueued(p->stream);
    double fed_sec = (double)p->bytes_fed_from_seek / (double)(SAMPLE_RATE * BYTES_PER_SAMPLE);
    double queued_sec = (double)still_queued / (double)(SAMPLE_RATE * BYTES_PER_SAMPLE);
    double played_sec = fed_sec - queued_sec;
    if (played_sec < 0.0) {
        played_sec = 0.0;
    }
    p->current_pos_sec = p->track_start_pos_sec + played_sec;
    if (p->meta.duration_sec > 0.0 && p->current_pos_sec > p->meta.duration_sec) {
        p->current_pos_sec = p->meta.duration_sec;
    }

    if (p->decode_eof && still_queued == 0 && !p->paused) {
        step_track(p, 1);
    }
}

static void toggle_nerd_info(Player *p) {
    p->show_nerd_info = !p->show_nerd_info;
    apply_window_height(p);
}

static bool point_in_rect(float x, float y, const SDL_FRect *r) {
    return x >= r->x && x <= (r->x + r->w) && y >= r->y && y <= (r->y + r->h);
}

static bool point_over_interactive(const Player *p, float x, float y) {
    int win_w = WIN_W;
    SDL_GetWindowSize(p->window, &win_w, NULL);

    float line_x = 74.0f;
    float right_label_x = (float)win_w - 68.0f;
    float line_w = right_label_x - line_x - 12.0f;
    if (line_w < 40.0f) {
        line_w = 40.0f;
    }

    SDL_FRect seek_zone = {line_x, 370.0f, line_w, 16.0f};
    SDL_FRect btn_prev  = {24.0f,  310.0f, 72.0f, 40.0f};
    SDL_FRect btn_rew10 = {104.0f, 310.0f, 72.0f, 40.0f};
    SDL_FRect btn_play  = {184.0f, 310.0f, 96.0f, 40.0f};
    SDL_FRect btn_fwd10 = {288.0f, 310.0f, 72.0f, 40.0f};
    SDL_FRect btn_next  = {368.0f, 310.0f, 72.0f, 40.0f};
    SDL_FRect btn_shf   = {448.0f, 310.0f, 100.0f, 40.0f};
    SDL_FRect btn_nerd  = {556.0f, 310.0f, 100.0f, 40.0f};
    SDL_FRect btn_music = get_music_folder_btn(win_w);

    SDL_FRect vol_btns[10];
    get_volume_buttons(win_w, vol_btns);
    for (int i = 0; i < 10; i++) {
        if (point_in_rect(x, y, &vol_btns[i])) {
            return true;
        }
    }

    SDL_FRect btn_unify = get_unify_btn(win_w);

    return point_in_rect(x, y, &seek_zone) ||
           point_in_rect(x, y, &btn_prev)  ||
           point_in_rect(x, y, &btn_rew10) ||
           point_in_rect(x, y, &btn_play)  ||
           point_in_rect(x, y, &btn_fwd10) ||
           point_in_rect(x, y, &btn_next)  ||
           point_in_rect(x, y, &btn_shf)   ||
           point_in_rect(x, y, &btn_music) ||
           point_in_rect(x, y, &btn_unify) ||
           point_in_rect(x, y, &btn_nerd)  ||
           point_in_rect(x, y, &btn_music);
}

static void set_hand_cursor(Player *p, bool over) {
    if (!p || over == p->using_hand_cursor) {
        return;
    }
    p->using_hand_cursor = over;
    if (over && p->cursor_hand) {
        SDL_SetCursor(p->cursor_hand);
    } else if (!over && p->cursor_default) {
        SDL_SetCursor(p->cursor_default);
    }
}

static void update_hover_cursor(Player *p, float x, float y) {
    set_hand_cursor(p, point_over_interactive(p, x, y));
}

static bool headless_fifo_ready(void) {
    char dir[256], fifo_path[300];
    headless_ipc_dir(dir, sizeof(dir));
    snprintf(fifo_path, sizeof(fifo_path), "%s/ctrl.fifo", dir);
    int fd = open(fifo_path, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd >= 0) {
        close(fd);
        return true;
    }
    return false;
}

static void begin_handoff_to_bound(Player *p, bool quit_after) {
    if (quit_after) {
        stop_decoder(p);
        p->decode_eof = true;
        close_audio_device_stream(p);
        p->track_idx = -1;
        memset(&p->meta, 0, sizeof(p->meta));
        p->current_pos_sec = 0.0;
        p->paused = true;
    }
    PlayerIpcState st = {0};
    bool running = headless_daemon_is_locked() ||
                   (headless_read_state(p, &st) && st.pid > 1 && kill(st.pid, 0) == 0);
    if (!running) {
        pid_t pid = fork();
        if (pid == 0) {
            if (setsid() >= 0 && fork() == 0) {
                int null_fd = open("/dev/null", O_RDWR);
                if (null_fd >= 0) {
                    dup2(null_fd, STDIN_FILENO);
                    dup2(null_fd, STDOUT_FILENO);
                    dup2(null_fd, STDERR_FILENO);
                }
                for (int fd = 3; fd < 1024; fd++) {
                    close(fd);
                }
                execl("/proc/self/exe", "audioplayer", "--headless", (char *)NULL);
            }
            _exit(0);
        } else if (pid > 0) {
            waitpid(pid, NULL, 0);
        }
    } else {
        p->headless_pid = st.pid;
    }

    p->bound_mode = true;
    g_handoff.quit_gui_after_handoff = quit_after;
    /* Phase 1: non-blocking wait until daemon opens ctrl.fifo */
    g_handoff.handoff_phase = 1;
    g_handoff.handoff_start_ns = SDL_GetTicksNS();
}

static void toggle_session_bound_unify(Player *p) {
    if (g_handoff.handoff_phase != 0) return;

    if (p->bound_mode) {
        /* Unify: restore local playback at exact remote path & timestamp with 140 ms crossfade */
        PlayerIpcState st = {0};
        if (headless_read_state(p, &st) && st.path[0] != '\0') {
            g_handoff.ramp_factor = 0.0f;
            if (p->stream) SDL_SetAudioStreamGain(p->stream, 0.0f);

            int idx = -1;
            for (size_t i = 0; i < p->playlist.count; i++) {
                if (strcmp(p->playlist.items[i], st.path) == 0) { idx = (int)i; break; }
            }
            if (idx < 0 && playlist_add_path(&p->playlist, st.path) && p->playlist.count > 0) {
                idx = (int)p->playlist.count - 1;
            }
            p->shuffle_enabled = st.shuffle;
            if (idx >= 0) {
                start_track_at(p, idx, st.posSec);
                if (p->shuffle_enabled && st.nextPath[0]) {
                    pin_next_track_in_shuffle(p, st.nextPath);
                } else if (p->shuffle_enabled && st.nextTitle[0]) {
                    const char *matched_path = NULL;
                    for (size_t i = 0; i < p->lib_count; i++) {
                        const char *lt = p->lib_items[i].title[0] ? p->lib_items[i].title : basename_ptr(p->lib_items[i].path);
                        if (strcmp(lt, st.nextTitle) == 0 &&
                            (!st.nextArtist[0] || strcmp(p->lib_items[i].artist, st.nextArtist) == 0)) {
                            matched_path = p->lib_items[i].path;
                            break;
                        }
                    }
                    if (matched_path) {
                        pin_next_track_in_shuffle(p, matched_path);
                    } else if (!p->shuffle_order || p->shuffle_count != p->playlist.count) {
                        rebuild_shuffle_order(p, idx);
                    }
                } else if (p->shuffle_enabled) {
                    if (!p->shuffle_order || p->shuffle_count != p->playlist.count) {
                        rebuild_shuffle_order(p, idx);
                    }
                }
                if (strcmp(st.status, "Playing") == 0) {
                    p->paused = false;
                    if (p->audio_dev) SDL_ResumeAudioDevice(p->audio_dev);
                } else {
                    p->paused = true;
                    if (p->audio_dev) SDL_PauseAudioDevice(p->audio_dev);
                }
            }
            p->next_cached_path[0] = '\0';
            p->volume = (int)(st.volume * 100.0 + 0.5);
        }
        p->bound_mode = false;
        g_handoff.quit_gui_after_handoff = false;
        g_handoff.handoff_phase = 4; /* to_unify_wait_pcm */
        g_handoff.handoff_start_ns = SDL_GetTicksNS();
    } else {
        begin_handoff_to_bound(p, false);
    }
}

static void session_tick(Player *p, bool *running) {
    session_ramp_tick(p);
    if (g_handoff.quit_gui_after_handoff && !g_handoff.ramp_active && g_handoff.handoff_phase == 0) {
        *running = false;
        return;
    }

    uint64_t now_ns = SDL_GetTicksNS();
    double wait_ms = (double)(now_ns - g_handoff.handoff_start_ns) / 1000000.0;

    if (g_handoff.handoff_phase == 1) {
        /* Phase 1: wait non-blockingly for daemon's ctrl.fifo & state.json to come online */
        PlayerIpcState st = {0};
        bool daemon_up = headless_fifo_ready() && headless_read_state(p, &st) && st.pid > 1 && kill(st.pid, 0) == 0;
        if (daemon_up) {
            p->headless_pid = st.pid;
            headless_send_cmd("set_volume %.4f", (double)p->volume / 100.0);
            if (g_handoff.quit_gui_after_handoff) {
                headless_send_cmd("stop");
                session_mpris_release(p);
                headless_send_cmd("claim_mpris");
                g_handoff.handoff_phase = 0;
                *running = false;
                return;
            }
            headless_send_cmd("set_shuffle %d", p->shuffle_enabled ? 1 : 0);
            if (p->playlist.count > 0 && p->track_idx >= 0 && p->track_idx < (int)p->playlist.count) {
                const char *nt = "", *na = "";
                ensure_next_track_cached(p, &nt, &na);
                const char *next_path = (p->next_cached_path[0] && nt[0]) ? p->next_cached_path : NULL;
                snprintf(p->ipc_next_title, sizeof(p->ipc_next_title), "%s", nt);
                snprintf(p->ipc_next_artist, sizeof(p->ipc_next_artist), "%s", na);
                headless_send_cmd("play_file %.3f|%s", p->current_pos_sec, p->playlist.items[p->track_idx]);
                if (p->shuffle_enabled && next_path) {
                    headless_send_cmd("set_next %s", next_path);
                }
                if (!p->paused) {
                    headless_send_cmd("fade_in");
                }
            }
            g_handoff.handoff_phase = 2;
            g_handoff.handoff_start_ns = now_ns;
        } else if (wait_ms > 1500.0) {
            /* Daemon failed to start; revert cleanly to local Unify mode */
            p->bound_mode = false;
            g_handoff.handoff_phase = 0;
            if (g_handoff.quit_gui_after_handoff) *running = false;
        }
    } else if (g_handoff.handoff_phase == 2) {
        /* Phase 2: wait until daemon has queued PCM frames before fading local audio out */
        char dir[256], state_path[300];
        headless_ipc_dir(dir, sizeof(dir));
        snprintf(state_path, sizeof(state_path), "%s/state.json", dir);
        bool ready = p->paused;
        if (!ready) {
            FILE *fp = fopen(state_path, "r");
            if (fp) {
                char b[2048];
                size_t n = fread(b, 1, sizeof(b) - 1, fp);
                fclose(fp);
                b[n] = '\0';
                if (strstr(b, "\"pcmReady\":true")) ready = true;
            }
        }
        if (ready || wait_ms > 500.0) {
            session_ramp_start(0.0f, true);
            session_mpris_release(p);
            headless_send_cmd("claim_mpris");
            g_handoff.handoff_phase = 3;
        }
    } else if (g_handoff.handoff_phase == 3) {
        /* Phase 3: 140 ms fade-out of local GUI stream */
        if (!g_handoff.ramp_active) {
            g_handoff.handoff_phase = 0;
            if (g_handoff.quit_gui_after_handoff) *running = false;
        }
    } else if (g_handoff.handoff_phase == 4) {
        /* Phase 4: Unify handoff — wait for local PCM buffer before fading local up */
        int queued = p->stream ? SDL_GetAudioStreamQueued(p->stream) : 0;
        if (p->paused || queued > 0 || wait_ms > 500.0) {
            session_ramp_start(1.0f, false);
            headless_send_cmd("fade_out_pause");
            headless_send_cmd("release_mpris");
            session_mpris_claim(p);
            g_handoff.handoff_phase = 5;
        }
    } else if (g_handoff.handoff_phase == 5) {
        if (!g_handoff.ramp_active) {
            g_handoff.handoff_phase = 0;
        }
    }

    /* Periodically write state.json in headless or sync UI in bound mode (~200 ms playing, ~1 s paused) */
    uint64_t sync_interval_ns = (p->paused && g_handoff.handoff_phase == 0) ? 1000000000ULL : 190000000ULL;
    if ((now_ns - g_handoff.last_state_sync_ns) >= sync_interval_ns) {
        g_handoff.last_state_sync_ns = now_ns;
        if (p->headless) {
            headless_write_state(p);
        } else if (p->bound_mode && g_handoff.handoff_phase == 0) {
            PlayerIpcState st = {0};
            if (headless_read_state(p, &st) && st.pid > 1 && kill(st.pid, 0) == 0) {
                apply_ipc_state_to_player(p, &st);
            } else if (st.pid <= 1 || kill(st.pid, 0) != 0) {
                p->bound_mode = false;
                p->headless_pid = 0;
            }
        }
    }
}

static void handle_click(Player *p, float x, float y) {
    int win_w = WIN_W;
    SDL_GetWindowSize(p->window, &win_w, NULL);

    float line_x = 74.0f;
    float right_label_x = (float)win_w - 68.0f;
    float line_w = right_label_x - line_x - 12.0f;
    if (line_w < 40.0f) {
        line_w = 40.0f;
    }

    SDL_FRect seek_zone = {line_x, 370.0f, line_w, 16.0f};
    SDL_FRect btn_prev  = {24.0f,  310.0f, 72.0f, 40.0f};
    SDL_FRect btn_rew10 = {104.0f, 310.0f, 72.0f, 40.0f};
    SDL_FRect btn_play  = {184.0f, 310.0f, 96.0f, 40.0f};
    SDL_FRect btn_fwd10 = {288.0f, 310.0f, 72.0f, 40.0f};
    SDL_FRect btn_next  = {368.0f, 310.0f, 72.0f, 40.0f};
    SDL_FRect btn_shf   = {448.0f, 310.0f, 100.0f, 40.0f};
    SDL_FRect btn_nerd  = {556.0f, 310.0f, 100.0f, 40.0f};
		SDL_FRect btn_music = get_music_folder_btn(win_w);

    SDL_FRect vol_btns[10];
    get_volume_buttons(win_w, vol_btns);
    for (int i = 0; i < 10; i++) {
        if (point_in_rect(x, y, &vol_btns[i])) {
            int target_vol = (i + 1) * 10;
            int applied = (p->volume == target_vol) ? (i * 10) : target_vol;
            change_volume_from_ui(p, applied);
            return;
        }
    }

    SDL_FRect btn_unify = get_unify_btn(win_w);
    if (point_in_rect(x, y, &btn_unify)) {
        toggle_session_bound_unify(p);
        return;
    } else if (point_in_rect(x, y, &btn_music)) {
        if (p->chooser_open) {
            close_music_chooser(p);
        } else {
            open_music_chooser(p);
        }
        return;
    } else if (p->bound_mode) {
        if (point_in_rect(x, y, &seek_zone) && p->meta.duration_sec > 0.0) {
            float ratio = (x - seek_zone.x) / seek_zone.w;
            if (ratio < 0.0f) ratio = 0.0f;
            if (ratio > 1.0f) ratio = 1.0f;
            headless_send_cmd("seek_abs %.3f", (double)ratio * p->meta.duration_sec);
        } else if (point_in_rect(x, y, &btn_prev)) {
            headless_send_cmd("prev");
        } else if (point_in_rect(x, y, &btn_rew10)) {
            headless_send_cmd("seek %.1f", -(double)SKIP_SECONDS);
        } else if (point_in_rect(x, y, &btn_play)) {
            PlayerIpcState st = {0};
            if (headless_read_state(p, &st) && strcmp(st.status, "Stopped") == 0 &&
                p->track_idx >= 0 && p->track_idx < (int)p->playlist.count) {
                g_handoff.last_state_sync_ns = SDL_GetTicksNS() + 250000000ULL;
                p->paused = false;
                headless_send_cmd("play_file 0.000|%s", p->playlist.items[p->track_idx]);
                headless_send_cmd("fade_in");
            } else {
                headless_send_cmd("play_pause");
            }
        } else if (point_in_rect(x, y, &btn_fwd10)) {
            headless_send_cmd("seek %.1f", (double)SKIP_SECONDS);
        } else if (point_in_rect(x, y, &btn_next)) {
            headless_send_cmd("next");
        } else if (point_in_rect(x, y, &btn_shf)) {
            headless_send_cmd("toggle_shuffle");
        } else if (point_in_rect(x, y, &btn_nerd)) {
            toggle_nerd_info(p);
        }
        return;
    }

    if (point_in_rect(x, y, &seek_zone)) {
        if (p->playlist.count > 0 && p->track_idx >= 0 && p->meta.duration_sec > 0.0) {
            float ratio = (x - seek_zone.x) / seek_zone.w;
            if (ratio < 0.0f) ratio = 0.0f;
            if (ratio > 1.0f) ratio = 1.0f;
            start_track_at(p, p->track_idx, (double)ratio * p->meta.duration_sec);
        }
    } else if (point_in_rect(x, y, &btn_prev)) {
        step_track(p, -1);
    } else if (point_in_rect(x, y, &btn_rew10)) {
        seek_relative(p, -SKIP_SECONDS);
    } else if (point_in_rect(x, y, &btn_play)) {
        if (p->pcm_fd < 0) {
            start_track(p, p->track_idx >= 0 ? p->track_idx : 0);
        } else {
            p->paused = !p->paused;
            if (p->paused) {
                SDL_PauseAudioDevice(p->audio_dev);
            } else {
                SDL_ResumeAudioDevice(p->audio_dev);
            }
            mpris_notify_state(p);
        }
    } else if (point_in_rect(x, y, &btn_fwd10)) {
        seek_relative(p, SKIP_SECONDS);
    } else if (point_in_rect(x, y, &btn_next)) {
        step_track(p, 1);
    } else if (point_in_rect(x, y, &btn_shf)) {
        toggle_shuffle(p);
    } else if (point_in_rect(x, y, &btn_nerd)) {
        toggle_nerd_info(p);
    } else if (point_in_rect(x, y, &btn_music)) {
    open_music_folder_in_file_manager();
		}
}

static void render_ui(Player *p) {
    if (!p || !p->window || !p->renderer) {
        return;
    }
    if (p->chooser_open) {
        render_music_chooser(p);
        return;
    }
    int win_w = WIN_W;
    SDL_GetWindowSize(p->window, &win_w, NULL);

		ThemePalette th = resolve_theme_palette();

    SDL_SetRenderDrawColor(p->renderer, th.bg.r, th.bg.g, th.bg.b, th.bg.a);
    SDL_RenderClear(p->renderer);

    /* 1. Track Title (top) and Artist (below), plus centered arrow and Next-track on the right */
    const char *next_title = "";
    const char *next_artist = "";
    if (p->bound_mode && p->ipc_next_title[0]) {
        next_title = p->ipc_next_title;
        next_artist = p->ipc_next_artist;
    } else if (p->playlist.count > 1 && p->track_idx >= 0) {
        ensure_next_track_cached(p, &next_title, &next_artist);
    }
    bool show_next = (next_title[0] != '\0');

    float right_limit = (float)win_w - 24.0f;
    float center_x = (float)win_w * 0.5f;
    float arrow_w = text_width(p->font, "\xe2\x86\x92", 3);
    if (arrow_w <= 0.0f) arrow_w = 12.0f;
    float arrow_x = center_x - arrow_w * 0.5f;
    float next_text_x = center_x + 24.0f;

    if (p->playlist.count > 0 && p->track_idx >= 0 && p->track_idx < (int)p->playlist.count) {
        const char *path = p->playlist.items[p->track_idx];
        const char *fallback_name = basename_ptr(path);
        const char *title = p->meta.title[0] ? p->meta.title : fallback_name;

        float left_max_end = show_next ? (center_x - 24.0f) : right_limit;
        int left_clip_w = (int)(left_max_end - 24.0f);

        if (left_clip_w > 16) {
            SDL_Rect left_clip = {24, 16, left_clip_w, 48};
            SDL_SetRenderClipRect(p->renderer, &left_clip);
            draw_ui_text(p, 24.0f, 20.0f, title, th.text_primary);
            if (p->meta.artist[0]) {
                draw_ui_text(p, 24.0f, 40.0f, p->meta.artist, th.text_secondary);
            }
            SDL_SetRenderClipRect(p->renderer, NULL);
        }
    } else {
        draw_ui_text(p, 24.0f, 20.0f, "No audio files found", th.text_primary);
    }

    if (show_next) {
        int next_clip_w = (int)(right_limit - next_text_x);
        if (next_clip_w > 24) {
            draw_ui_text(p, arrow_x, 29.0f, "\xe2\x86\x92", th.text_secondary);

            SDL_Rect next_clip = {(int)next_text_x, 16, next_clip_w, 48};
            SDL_SetRenderClipRect(p->renderer, &next_clip);
            draw_ui_text(p, next_text_x, 20.0f, next_title, th.text_primary);
            if (next_artist[0]) {
                draw_ui_text(p, next_text_x, 40.0f, next_artist, th.text_secondary);
            }
            SDL_SetRenderClipRect(p->renderer, NULL);
        }
    }

    /* 2. Timeline */
		char cur_str[16];
    char dur_str[16];
    format_clock(p->current_pos_sec, cur_str, sizeof(cur_str));
    format_clock(p->meta.duration_sec, dur_str, sizeof(dur_str));

    float cur_w = 0.0f, cur_h = 0.0f;
    float dur_w = 0.0f, dur_h = 0.0f;
    if (p->font) {
        int w = 0, h = 0;
        if (TTF_GetStringSize(p->font, cur_str, 0, &w, &h)) {
            cur_w = (float)w;
            cur_h = (float)h;
        }
        if (TTF_GetStringSize(p->font, dur_str, 0, &w, &h)) {
            dur_w = (float)w;
            dur_h = (float)h;
        }
    }
    if (cur_w <= 0.0f || cur_h <= 0.0f) {
        cur_w = (float)(strlen(cur_str) * 8);
        cur_h = 8.0f;
    }
    if (dur_w <= 0.0f || dur_h <= 0.0f) {
        dur_w = (float)(strlen(dur_str) * 8);
        dur_h = 8.0f;
    }

    float line_y = 378.0f;
    float cur_x = 24.0f;
    float dur_x = (float)win_w - 24.0f - dur_w;

    draw_ui_text(p, cur_x, line_y - cur_h * 0.5f, cur_str, th.text_secondary);
    draw_ui_text(p, dur_x, line_y - dur_h * 0.5f, dur_str, th.text_secondary);

    float line_x = cur_x + cur_w + 12.0f;
    float line_end_x = dur_x - 12.0f;
    float line_w = line_end_x - line_x;
    if (line_w < 20.0f) {
        line_w = 20.0f;
    }

    /* Full timeline track */
    SDL_SetRenderDrawColor(p->renderer, th.track_line.r, th.track_line.g, th.track_line.b, th.track_line.a);
    SDL_RenderLine(p->renderer, line_x, line_y, line_x + line_w, line_y);

    /* Elapsed portion + scrub handle */
    double ratio = 0.0;
    if (p->meta.duration_sec > 0.0) {
        ratio = p->current_pos_sec / p->meta.duration_sec;
        if (ratio < 0.0) ratio = 0.0;
        if (ratio > 1.0) ratio = 1.0;
    }
    float handle_x = line_x + (float)(ratio * (double)line_w);

    SDL_SetRenderDrawColor(p->renderer, th.accent.r, th.accent.g, th.accent.b, th.accent.a);
    SDL_RenderLine(p->renderer, line_x, line_y, handle_x, line_y);

    SDL_FRect handle = {handle_x - 4.0f, line_y - 6.0f, 8.0f, 12.0f};
    SDL_SetRenderDrawColor(p->renderer, th.knob.r, th.knob.g, th.knob.b, th.knob.a);
    SDL_RenderFillRect(p->renderer, &handle);

		/* 3. Control buttons: [<<] [<] [:: / |>] [>] [>>] [Shf] [Nerd] */
    SDL_FRect btn_prev  = {24.0f,  310.0f, 72.0f, 40.0f};
    SDL_FRect btn_rew10 = {104.0f, 310.0f, 72.0f, 40.0f};
    SDL_FRect btn_play  = {184.0f, 310.0f, 96.0f, 40.0f};
    SDL_FRect btn_fwd10 = {288.0f, 310.0f, 72.0f, 40.0f};
    SDL_FRect btn_next  = {368.0f, 310.0f, 72.0f, 40.0f};
    SDL_FRect btn_shf   = {448.0f, 310.0f, 100.0f, 40.0f};
    SDL_FRect btn_nerd  = {556.0f, 310.0f, 100.0f, 40.0f};

    SDL_FRect buttons[7] = {btn_prev, btn_rew10, btn_play, btn_fwd10, btn_next, btn_shf, btn_nerd};
    const char *labels[7] = {
        "<<",
        "<-",
        p->paused ? "|>" : "||",
        "->",
        ">>",
        p->shuffle_enabled ? "≈=>" : "==>",
        p->show_nerd_info ? "Nerd: ON" : "Nerd: OFF"
    };

		for (int i = 0; i < 7; i++) {
        bool active_toggle = (i == 6 && p->show_nerd_info);
        SDL_Color fill = active_toggle ? th.active_btn : th.surface;

        draw_rounded_rect(p->renderer, &buttons[i], 7.0f, fill, th.border, true, true);

        float text_w = 0.0f;
        float text_h = 0.0f;
        if (p->font) {
            int w = 0, h = 0;
            if (TTF_GetStringSize(p->font, labels[i], 0, &w, &h)) {
                text_w = (float)w;
                text_h = (float)h;
            }
        }
        if (text_w <= 0.0f || text_h <= 0.0f) {
            text_w = (float)(strlen(labels[i]) * 8);
            text_h = 8.0f;
        }
        float tx = buttons[i].x + (buttons[i].w - text_w) * 0.5f;
        float ty = buttons[i].y + (buttons[i].h - text_h) * 0.5f;
        draw_ui_text(p, tx, ty, labels[i], th.text_primary);
    }

    /* 4. Optional Nerd Info Panel */
    if (p->show_nerd_info) {
        SDL_FRect panel = {24.0f, (float)WIN_H - 6.0f, (float)win_w - 48.0f, 146.0f};
        SDL_SetRenderDrawColor(p->renderer, th.surface.r, th.surface.g, th.surface.b, th.surface.a);
        SDL_RenderFillRect(p->renderer, &panel);
        SDL_SetRenderDrawColor(p->renderer, th.border.r, th.border.g, th.border.b, th.border.a);
        SDL_RenderRect(p->renderer, &panel);

        if (p->playlist.count > 0 && p->track_idx >= 0 && p->meta.valid) {
            char size_str[96];
            format_bytes(p->meta.file_size, size_str, sizeof(size_str));

            char line1[320];
            char line2[256];
            char line3[256];
            char line4[64];

            snprintf(line1, sizeof(line1), "Encoding  : %s (%s)", p->meta.codec, p->meta.container);
            snprintf(line2, sizeof(line2), "Rate/Bit  : %s  |  %s", p->meta.sample_rate, p->meta.bitrate);
            snprintf(line3, sizeof(line3), "File Size : %s", size_str);
            snprintf(line4, sizeof(line4), "Language  : %s",
                     p->meta.language[0] ? p->meta.language : "Unknown");

            SDL_SetRenderDrawColor(p->renderer, th.text_primary.r, th.text_primary.g, th.text_primary.b, th.text_primary.a);
            SDL_RenderDebugText(p->renderer, 36.0f, (float)WIN_H + 8.0f, line1);
            SDL_RenderDebugText(p->renderer, 36.0f, (float)WIN_H + 36.0f, line2);
            SDL_RenderDebugText(p->renderer, 36.0f, (float)WIN_H + 64.0f, line3);
            SDL_RenderDebugText(p->renderer, 36.0f, (float)WIN_H + 92.0f, line4);
        } else {
            SDL_SetRenderDrawColor(p->renderer, th.text_secondary.r, th.text_secondary.g, th.text_secondary.b, th.text_secondary.a);
            SDL_RenderDebugText(p->renderer, 36.0f, (float)WIN_H + 8.0f, "No track metadata available.");
        }
    }

    if (p->show_shortcuts) {
        float sc_top = p->show_nerd_info ? (float)WIN_H_NERD : (float)WIN_H;
        render_shortcuts_panel(p->renderer, p->font, th, win_w, sc_top,
                               MAIN_SHORTCUTS, MAIN_SHORTCUT_COUNT, p->shortcut_hover_idx);
    }

		SDL_FRect btn_unify = get_unify_btn(win_w);
		bool show_unify = p->bound_mode && !g_handoff.quit_gui_after_handoff;
		SDL_Color u_fill = th.surface;
		draw_rounded_rect(p->renderer, &btn_unify, 6.0f, u_fill, th.border, true, true);
		const char *u_label = show_unify ? "Unify" : "Unified";
		float uw = 0.0f, uh = 0.0f;
		if (p->font) {
		    int w = 0, h = 0;
		    if (TTF_GetStringSize(p->font, u_label, 0, &w, &h)) { uw = (float)w; uh = (float)h; }
		}
		if (uw <= 0.0f || uh <= 0.0f) { uw = (float)(strlen(u_label) * 8); uh = 8.0f; }
		draw_ui_text(p, btn_unify.x + (btn_unify.w - uw) * 0.5f, btn_unify.y + (btn_unify.h - uh) * 0.5f, u_label, th.text_primary);

		SDL_FRect btn_music = get_music_folder_btn(win_w);
		draw_rounded_rect(p->renderer, &btn_music, 6.0f, p->chooser_open ? th.active_btn : th.surface, th.border, true, true);

		const char *m_label = "Music";
		float mw = 0.0f, mh = 0.0f;
		if (p->font) {
		    int w = 0, h = 0;
		    if (TTF_GetStringSize(p->font, m_label, 0, &w, &h)) {
		        mw = (float)w;
		        mh = (float)h;
		    }
		}
		if (mw <= 0.0f || mh <= 0.0f) {
		    mw = (float)(strlen(m_label) * 8);
		    mh = 8.0f;
		}
		draw_ui_text(p,
		             btn_music.x + (btn_music.w - mw) * 0.5f,
		             btn_music.y + (btn_music.h - mh) * 0.5f,
		             m_label,
		             th.text_primary);

    SDL_FRect vol_btns[10];
    get_volume_buttons(win_w, vol_btns);

    SDL_FRect vol_bar = {
        vol_btns[0].x,
        vol_btns[0].y,
        vol_btns[9].x + vol_btns[9].w - vol_btns[0].x,
        vol_btns[0].h
    };
    draw_volume_bar(p->renderer, vol_bar, (float)(p->volume / 10) * vol_btns[0].w, th);

    if (p->focus_visible && p->focus_idx >= 0 && p->focus_idx < FOCUS_COUNT) {
      SDL_FRect frect = get_focus_rect(win_w, p->focus_idx);
      float radius = (p->focus_idx == 0 || p->focus_idx == 1) ? 7.0f : 8.0f;

      SDL_FRect outer_ring = {frect.x - 2.0f, frect.y - 2.0f, frect.w + 4.0f, frect.h + 4.0f};
      SDL_FRect inner_ring = {frect.x - 1.0f, frect.y - 1.0f, frect.w + 2.0f, frect.h + 2.0f};
      draw_rounded_rect(p->renderer, &outer_ring, radius + 1.0f, th.surface, th.knob, false, true);
      draw_rounded_rect(p->renderer, &inner_ring, radius,        th.surface, th.knob, false, true);
  }

    SDL_RenderPresent(p->renderer);
}

static void drop_mpris_connection(Player *p) {
    if (!p) return;
    if (p->bus) {
        if (p->mpris_ok) {
            sd_bus_release_name(p->bus, MPRIS_BUS_NAME);
        }
        sd_bus_flush(p->bus);
        sd_bus_unref(p->bus);
        p->bus = NULL;
    }
    p->mpris_ok = false;
}

static void get_resume_state_path(char *out, size_t out_sz) {
    const char *xdg = getenv("XDG_CACHE_HOME");
    if (xdg && xdg[0] != 0) {
        snprintf(out, out_sz, "%s/audioPlayer/resume_state.tsv", xdg);
        return;
    }
    const char *home = getenv("HOME");
    if (home && home[0] != 0) {
        snprintf(out, out_sz, "%s/.cache/audioPlayer/resume_state.tsv", home);
        return;
    }
    snprintf(out, out_sz, "/tmp/audioPlayer_resume_%d.tsv", (int)getuid());
}

static void save_resume_state(const Player *p) {
    if (!p) return;
    char path[PATH_MAX];
    get_resume_state_path(path, sizeof(path));

    char dir[PATH_MAX];
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) {
        *slash = 0;
        mkdir(dir, 0755);
    }

    if (p->playlist.count == 0 || p->track_idx < 0 || (size_t)p->track_idx >= p->playlist.count) {
        unlink(path);
        return;
    }

    char tmp[PATH_MAX + 16];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *fp = fopen(tmp, "w");
    if (!fp) return;
    fprintf(fp, "%d\t%.3f\t%s\n",
            p->paused ? 1 : 0,
            p->current_pos_sec,
            p->playlist.items[p->track_idx]);
    fclose(fp);
    rename(tmp, path);
}

static bool restore_resume_state(Player *p) {
    if (!p || p->playlist.count == 0) return false;
    char path[PATH_MAX];
    get_resume_state_path(path, sizeof(path));
    FILE *fp = fopen(path, "r");
    if (!fp) return false;

    char line[PATH_MAX + 64];
    bool ok = false;
    if (fgets(line, sizeof(line), fp)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == 10 || line[len - 1] == 13)) {
            line[--len] = 0;
        }
        char *t1 = strchr(line, 9);
        char *t2 = t1 ? strchr(t1 + 1, 9) : NULL;
        if (t1 && t2) {
            *t1 = 0;
            *t2 = 0;
            double pos_sec = atof(t1 + 1);
            const char *saved_path = t2 + 1;

            for (size_t i = 0; i < p->playlist.count; i++) {
                if (strcmp(p->playlist.items[i], saved_path) == 0) {
                    if (pos_sec < 0.0) pos_sec = 0.0;
                    start_track_at(p, (int)i, pos_sec); /* always resumes playing */
                    ok = true;
                    break;
                }
            }
        }
    }
    fclose(fp);
    return ok;
}

int main(int argc, char **argv) {
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "wayland,x11");
    SDL_SetHint(SDL_HINT_RENDER_VSYNC, "0");
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "2048");

    bool forwarded_any = false;
    for (int i = 1; i < argc; i++) {
        if (forward_file_to_running_instance(argv[i])) {
            forwarded_any = true;
        }
    }
    if (forwarded_any) {
        return 0;
    }

    bool headless_flag = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--headless") == 0) headless_flag = true;
    }
    if (!headless_flag) {
        char dir[256], gui_lock_path[300];
        headless_ipc_dir(dir, sizeof(dir));
        mkdir(dir, 0700);
        snprintf(gui_lock_path, sizeof(gui_lock_path), "%s/gui.lock", dir);
        g_gui_lock_fd = open(gui_lock_path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        if (g_gui_lock_fd >= 0 && flock(g_gui_lock_fd, LOCK_EX | LOCK_NB) < 0) {
            close(g_gui_lock_fd);
            return 0; /* GUI instance already open */
        }
    }

    if (!SDL_Init((headless_flag ? 0 : SDL_INIT_VIDEO) | SDL_INIT_AUDIO)) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    Player p;
    memset(&p, 0, sizeof(p));
    p.pcm_fd = -1;
    p.decode_pid = -1;
    p.download_pid = -1;
    p.track_idx = -1;
    p.volume = 100;
    p.sort_mode = load_sort_mode();
    p.last_scan_ms = SDL_GetTicks();
    p.focus_idx = 0;
    p.focus_visible = false;
    p.shuffle_enabled = true;
    p.shortcut_hover_idx = -1;
    p.chooser_shortcut_hover_idx = -1;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--headless") == 0) p.headless = true;
    }
    if (!p.headless) {
        p.window = SDL_CreateWindow("Audio Player", WIN_W, WIN_H, 0);
    if (!p.window) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_ShowWindow(p.window);

    p.renderer = SDL_CreateRenderer(p.window, NULL);
    if (!p.renderer) {
        fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        if (p.window) SDL_DestroyWindow(p.window);
        SDL_Quit();
        return 1;
    }

		p.font = load_preferred_font(13.0f);
    p.cursor_default = SDL_GetDefaultCursor();
    p.cursor_hand = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);

    }
    SDL_AudioSpec spec;
    SDL_zero(spec);
    spec.format = SDL_AUDIO_S16;
    spec.channels = CHANNELS;
    spec.freq = SAMPLE_RATE;

    p.audio_dev = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec);
    if (p.audio_dev == 0) {
        fprintf(stderr, "SDL_OpenAudioDevice failed: %s\n", SDL_GetError());
        if (p.renderer) SDL_DestroyRenderer(p.renderer);
        if (p.window) SDL_DestroyWindow(p.window);
        SDL_Quit();
        return 1;
    }

    p.stream = SDL_CreateAudioStream(&spec, &spec);
    if (!p.stream || !SDL_BindAudioStream(p.audio_dev, p.stream)) {
        fprintf(stderr, "SDL_CreateAudioStream / SDL_BindAudioStream failed: %s\n", SDL_GetError());
        SDL_CloseAudioDevice(p.audio_dev);
        if (p.renderer) SDL_DestroyRenderer(p.renderer);
        if (p.window) SDL_DestroyWindow(p.window);
        SDL_Quit();
        return 1;
    }

    int headless_fifo_fd = -1;

    if (p.headless) {
        install_headless_signal_handlers();
        headless_fifo_fd = headless_ipc_init(&p);
        if (headless_fifo_fd == -2) {
            if (p.stream) SDL_DestroyAudioStream(p.stream);
            if (p.audio_dev) SDL_CloseAudioDevice(p.audio_dev);
            SDL_Quit();
            return 0;
        }
    } else {
        /* GUI mode: initialize runtime paths without opening the FIFO for reading */
        headless_ipc_init_paths(&p);

        /* Check if a --headless daemon is already running via state.json */
        PlayerIpcState st = {0};
        if (headless_read_state(&p, &st) && st.pid > 1 && kill(st.pid, 0) == 0) {
            p.bound_mode = true;       /* Start in Bound mode; UI will display "Unify" */
            p.headless_pid = st.pid;
            /* Sync initial UI metadata from st (title, artist, posSec, lenSec, etc.) */
        } else {
            p.bound_mode = false;      /* No daemon active; GUI owns local playback */
            p.headless_pid = 0;
        }
    }

    int bus_rc = sd_bus_open_user(&p.bus);
    if (bus_rc >= 0 && p.bus) {
        int r1 = sd_bus_add_object_vtable(p.bus, NULL, "/org/mpris/MediaPlayer2",
                                        "org.mpris.MediaPlayer2", mpris_root_vtable, &p);
        int r2 = sd_bus_add_object_vtable(p.bus, NULL, "/org/mpris/MediaPlayer2",
                                        "org.mpris.MediaPlayer2.Player", mpris_player_vtable, &p);
        uint64_t name_flags = SD_BUS_NAME_ALLOW_REPLACEMENT | SD_BUS_NAME_REPLACE_EXISTING;
        int r3 = (p.bound_mode || (p.headless && headless_gui_is_locked())) ? 0 : sd_bus_request_name(p.bus, MPRIS_BUS_NAME, name_flags);
        if (r1 >= 0 && r2 >= 0 && r3 >= 0) {
            sd_bus_flush(p.bus);
            p.mpris_ok = true;
            g_handoff.owns_mpris = !p.bound_mode;
        } else {
            fprintf(stderr, "MPRIS setup failed (vtable_root=%d, vtable_player=%d, req_name=%d)\n", r1, r2, r3);
            sd_bus_unref(p.bus);
            p.bus = NULL;
            p.mpris_ok = false;
        }
    } else {
        fprintf(stderr, "sd_bus_open_user failed: %s\n", strerror(-bus_rc));
        p.bus = NULL;
        p.mpris_ok = false;
    }

    int path_arg_count = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--headless") != 0) path_arg_count++;
    }

    if (path_arg_count > 0) {
        for (int i = 1; i < argc; i++) {
            const char *arg = argv[i];
            if (strcmp(arg, "--headless") == 0) continue;
            if (strncmp(arg, "file://", 7) == 0) {
                arg += 7;
            }
            if (!player_add_watch_root(&p, arg) || !playlist_add_path(&p.playlist, arg)) {
                if (p.bus) sd_bus_unref(p.bus);
                player_free_watch_roots(&p);
                playlist_free(&p.playlist);
                SDL_CloseAudioDevice(p.audio_dev);
                if (p.renderer) SDL_DestroyRenderer(p.renderer);
                if (p.window) SDL_DestroyWindow(p.window);
                SDL_Quit();
                return 1;
            }
        }
    } else {
        const char *xdg_music = getenv("XDG_MUSIC_DIR");
        if (xdg_music && xdg_music[0] != '\0') {
            if (!player_add_watch_root(&p, xdg_music) || !playlist_add_path(&p.playlist, xdg_music)) {
                if (p.bus) sd_bus_unref(p.bus);
                player_free_watch_roots(&p);
                playlist_free(&p.playlist);
                SDL_CloseAudioDevice(p.audio_dev);
                if (p.renderer) SDL_DestroyRenderer(p.renderer);
                if (p.window) SDL_DestroyWindow(p.window);
                SDL_Quit();
                return 1;
            }
        } else {
            const char *home = getenv("HOME");
            if (home && home[0] != '\0') {
                size_t len = strlen(home) + strlen("/Music") + 1;
                char *default_music = malloc(len);
                if (!default_music) {
                    if (p.bus) sd_bus_unref(p.bus);
                    player_free_watch_roots(&p);
                    playlist_free(&p.playlist);
                    SDL_CloseAudioDevice(p.audio_dev);
                    if (p.renderer) SDL_DestroyRenderer(p.renderer);
                    if (p.window) SDL_DestroyWindow(p.window);
                    SDL_Quit();
                    return 1;
                }
                snprintf(default_music, len, "%s/Music", home);
                bool ok = player_add_watch_root(&p, default_music) &&
                          playlist_add_path(&p.playlist, default_music);
                free(default_music);
                if (!ok) {
                    if (p.bus) sd_bus_unref(p.bus);
                    player_free_watch_roots(&p);
                    playlist_free(&p.playlist);
                    SDL_CloseAudioDevice(p.audio_dev);
                    if (p.renderer) SDL_DestroyRenderer(p.renderer);
                    if (p.window) SDL_DestroyWindow(p.window);
                    SDL_Quit();
                    return 1;
                }
            }
        }
    }

    if (p.bound_mode) {
        PlayerIpcState st = {0};
        if (headless_read_state(&p, &st) && st.pid > 1 && kill(st.pid, 0) == 0) {
            apply_ipc_state_to_player(&p, &st);
            if (strcmp(st.status, "Paused") == 0) {
                headless_send_cmd("play_pause");
                p.paused = false;
            } else if (strcmp(st.status, "Stopped") == 0 && p.playlist.count > 0) {
                srand((unsigned int)(time(NULL) ^ (uintptr_t)getpid()));
                p.track_idx = rand() % (int)p.playlist.count;
                p.meta = fetch_track_meta(p.playlist.items[p.track_idx]);
                headless_send_cmd("play_file 0.000|%s", p.playlist.items[p.track_idx]);
                headless_send_cmd("fade_in");
                p.paused = false;
            }
            session_defer_state_sync(250000000ULL);
        } else {
            p.bound_mode = false;
            p.headless_pid = 0;
        }
    }
    if (p.playlist.count > 0 && !p.bound_mode && !(p.headless && headless_gui_is_locked())) {
        srand((unsigned int)(time(NULL) ^ (uintptr_t)&p ^ (uintptr_t)getpid()));
        bool restored = (path_arg_count == 0) ? restore_resume_state(&p) : false;
        if (restored) {
            if (p.shuffle_enabled) {
                rebuild_shuffle_order(&p, p.track_idx);
            }
        } else {
            int initial_idx = rand() % (int)p.playlist.count;
            if (p.shuffle_enabled) {
                rebuild_shuffle_order(&p, initial_idx);
            }
            start_track(&p, initial_idx);
        }
    }

    bool running = true;
    bool ui_dirty = true;
    int last_drawn_sec = -1;
    uint64_t paused_since_ms = 0;
    while (running) {
        if (g_signal_quit) {
            running = false;
            break;
        }
        bool transitioning = g_handoff.ramp_active || g_handoff.handoff_phase != 0;
        int wait_ms = transitioning ? 20
                    : !p.paused ? 200
                    : (p.download_pid <= 0 && (p.headless || p.audio_dev == 0)) ? 1000 : 500;
        if (!p.headless && ui_dirty) {
            wait_ms = 0;
        }
        SDL_Event ev;
        if (p.headless) {
            struct pollfd pfds[2];
            nfds_t nfds = 0;
            if (headless_fifo_fd >= 0) {
                pfds[nfds].fd = headless_fifo_fd;
                pfds[nfds].events = POLLIN;
                pfds[nfds].revents = 0;
                nfds++;
            }
            if (p.mpris_ok && p.bus) {
                int bus_fd = sd_bus_get_fd(p.bus);
                int bus_ev = sd_bus_get_events(p.bus);
                if (bus_fd >= 0 && bus_ev >= 0) {
                    pfds[nfds].fd = bus_fd;
                    pfds[nfds].events = (short)bus_ev;
                    pfds[nfds].revents = 0;
                    nfds++;
                }
            }
            if (nfds > 0) {
                poll(pfds, nfds, wait_ms);
            } else {
                SDL_Delay((Uint32)wait_ms);
            }
            if (g_signal_quit) {
                running = false;
                break;
            }
        } else if (SDL_WaitEventTimeout(&ev, wait_ms)) {
            do {
            if (ev.type == SDL_EVENT_TEXT_INPUT ||
                ev.type == SDL_EVENT_KEY_DOWN ||
                ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                ev.type == SDL_EVENT_MOUSE_WHEEL ||
                ev.type == SDL_EVENT_WINDOW_EXPOSED ||
                ev.type == SDL_EVENT_WINDOW_RESIZED ||
                ev.type == SDL_EVENT_DROP_FILE) {
                ui_dirty = true;
            }
            if (p.chooser_open &&
                ev.type != SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
                ev.type != SDL_EVENT_QUIT &&
                ev.type != SDL_EVENT_DROP_FILE &&
                ev.type != SDL_EVENT_SYSTEM_THEME_CHANGED) {
                if (p.download_modal_open) {
                    int win_w = CHOOSER_W;
                    SDL_GetWindowSize(p.window, &win_w, NULL);
                    SDL_FRect pop = get_download_pop_rect(win_w);

                    if (ev.type == SDL_EVENT_TEXT_INPUT) {
                        size_t cur_len = strlen(p.download_url);
                        size_t add_len = strlen(ev.text.text);
                        if (p.download_cursor < 0) p.download_cursor = 0;
                        if ((size_t)p.download_cursor > cur_len) p.download_cursor = (int)cur_len;
                        if (cur_len + add_len < sizeof(p.download_url)) {
                            memmove(p.download_url + p.download_cursor + add_len,
                                    p.download_url + p.download_cursor,
                                    cur_len - (size_t)p.download_cursor + 1);
                            memcpy(p.download_url + p.download_cursor, ev.text.text, add_len);
                            p.download_cursor += (int)add_len;
                        }
                    } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                        int len = (int)strlen(p.download_url);
                        if (p.download_cursor < 0) p.download_cursor = 0;
                        if (p.download_cursor > len) p.download_cursor = len;

                        if (ev.key.key == SDLK_RSHIFT) {
                            p.chooser_focus_visible = !p.chooser_focus_visible;
                            if (p.chooser_focus_visible) {
                                p.lib_selected_idx = -4;
                            }
                            continue;
                        }

                        if ((ev.key.mod & SDL_KMOD_CTRL) && ev.key.key == SDLK_V) {
                            char *clip = SDL_GetClipboardText();
                            if (clip) {
                                for (char *c = clip; *c; c++) {
                                    if (*c == '\r' || *c == '\n') *c = '\0';
                                }
                                size_t cur_len = strlen(p.download_url);
                                size_t add_len = strlen(clip);
                                if (cur_len + add_len < sizeof(p.download_url)) {
                                    memmove(p.download_url + p.download_cursor + add_len,
                                            p.download_url + p.download_cursor,
                                            cur_len - (size_t)p.download_cursor + 1);
                                    memcpy(p.download_url + p.download_cursor, clip, add_len);
                                    p.download_cursor += (int)add_len;
                                }
                                SDL_free(clip);
                            }
                        } else if (ev.key.key == SDLK_LEFT) {
                            if (p.download_cursor > 0) p.download_cursor--;
                        } else if (ev.key.key == SDLK_RIGHT) {
                            if (p.download_cursor < len) p.download_cursor++;
                        } else if (ev.key.key == SDLK_HOME) {
                            p.download_cursor = 0;
                        } else if (ev.key.key == SDLK_END) {
                            p.download_cursor = len;
                        } else if (ev.key.key == SDLK_BACKSPACE) {
                            if (p.download_cursor > 0) {
                                memmove(p.download_url + p.download_cursor - 1,
                                        p.download_url + p.download_cursor,
                                        (size_t)(len - p.download_cursor + 1));
                                p.download_cursor--;
                            }
                        } else if (ev.key.key == SDLK_DELETE) {
                            if (p.download_cursor < len) {
                                memmove(p.download_url + p.download_cursor,
                                        p.download_url + p.download_cursor + 1,
                                        (size_t)(len - p.download_cursor));
                            }
                        } else if (ev.key.key == SDLK_RETURN || ev.key.key == SDLK_KP_ENTER) {
                            start_background_download(&p, p.download_url);
                            p.download_modal_open = false;
                            SDL_StopTextInput(p.window);
                        } else if (ev.key.key == SDLK_ESCAPE ||
                                   ((ev.key.mod & SDL_KMOD_CTRL) && ev.key.key == SDLK_D)) {
                            p.download_modal_open = false;
                            SDL_StopTextInput(p.window);
                        }
                    } else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                        SDL_FRect url_box = {pop.x + 12.0f, pop.y + 34.0f, pop.w - 24.0f, 36.0f};
                        set_hand_cursor(&p, point_in_rect(ev.motion.x, ev.motion.y, &url_box));
                    } else if (ev.type == SDL_EVENT_WINDOW_MOUSE_LEAVE) {
                        set_hand_cursor(&p, false);
                    } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT) {
                        if (!point_in_rect(ev.button.x, ev.button.y, &pop)) {
                            p.download_modal_open = false;
                            SDL_StopTextInput(p.window);
                            set_hand_cursor(&p, false);
                        }
                    }
                    continue;
                }

                if (p.meta_editor_open) {
                    int win_w = CHOOSER_W;
                    SDL_GetWindowSize(p.window, &win_w, NULL);
                    MetaEditorLayout ml = meta_editor_layout(win_w);

                    if (ev.type == SDL_EVENT_TEXT_INPUT || ev.type == SDL_EVENT_KEY_DOWN) {
                        p.meta_edit_error = NULL;
                    }
                    if (ev.type == SDL_EVENT_TEXT_INPUT && p.meta_edit_field == 2) {
                        meta_editor_type_language(&p, ev.text.text);
                    } else if (ev.type == SDL_EVENT_TEXT_INPUT) {
                        char *dst = meta_edit_buffer(&p);
                        size_t cap = sizeof(p.meta_edit_title);
                        size_t cur_len = strlen(dst);
                        size_t add_len = strlen(ev.text.text);
                        if (p.meta_edit_cursor < 0) p.meta_edit_cursor = 0;
                        if ((size_t)p.meta_edit_cursor > cur_len) p.meta_edit_cursor = (int)cur_len;
                        if (cur_len + add_len < cap - 1) {
                            memmove(dst + p.meta_edit_cursor + add_len,
                                    dst + p.meta_edit_cursor,
                                    cur_len - (size_t)p.meta_edit_cursor + 1);
                            memcpy(dst + p.meta_edit_cursor, ev.text.text, add_len);
                            p.meta_edit_cursor += (int)add_len;
                        }
                    } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                        char *dst = meta_edit_buffer(&p);
                        int len = (int)strlen(dst);
                        if (p.meta_edit_cursor < 0) p.meta_edit_cursor = 0;
                        if (p.meta_edit_cursor > len) p.meta_edit_cursor = len;

                        bool ctrl = (ev.key.mod & SDL_KMOD_CTRL) != 0;

                        if (ctrl && (ev.key.key == SDLK_LEFT || ev.key.key == SDLK_RIGHT)) {
                            p.meta_edit_cursor = (ev.key.key == SDLK_LEFT)
                                ? word_left(dst, p.meta_edit_cursor)
                                : word_right(dst, p.meta_edit_cursor);
                        } else if (ctrl && (ev.key.key == SDLK_BACKSPACE || ev.key.key == SDLK_DELETE)) {
                            int from = p.meta_edit_cursor, to = p.meta_edit_cursor;
                            if (ev.key.key == SDLK_BACKSPACE) from = word_left(dst, from);
                            else to = word_right(dst, to);
                            memmove(dst + from, dst + to, (size_t)(len - to + 1));
                            p.meta_edit_cursor = from;
                        } else if (artist_suggestion_visible(&p) && !(ev.key.mod & SDL_KMOD_SHIFT) &&
                            (ev.key.key == SDLK_TAB || ev.key.key == SDLK_RIGHT)) {
                            snprintf(p.meta_edit_artist, sizeof(p.meta_edit_artist), "%s", p.artist_suggestion);
                            p.meta_edit_cursor = (int)strlen(p.meta_edit_artist);
                        } else if (ev.key.key == SDLK_TAB || ev.key.key == SDLK_UP || ev.key.key == SDLK_DOWN) {
                            bool back = ev.key.key == SDLK_UP ||
                                        (ev.key.key == SDLK_TAB && (ev.key.mod & SDL_KMOD_SHIFT));
                            meta_editor_focus(&p, (p.meta_edit_field + (back ? 2 : 1)) % 3);
                        } else if (ev.key.key == SDLK_LEFT) {
                            if (p.meta_edit_cursor > 0) {
                                p.meta_edit_cursor--;
                                while (p.meta_edit_cursor > 0 &&
                                       ((unsigned char)dst[p.meta_edit_cursor] & 0xC0) == 0x80) {
                                    p.meta_edit_cursor--;
                                }
                            }
                        } else if (ev.key.key == SDLK_RIGHT) {
                            if (p.meta_edit_cursor < len) {
                                p.meta_edit_cursor++;
                                while (p.meta_edit_cursor < len &&
                                       ((unsigned char)dst[p.meta_edit_cursor] & 0xC0) == 0x80) {
                                    p.meta_edit_cursor++;
                                }
                            }
                        } else if (ev.key.key == SDLK_HOME) {
                            p.meta_edit_cursor = 0;
                        } else if (ev.key.key == SDLK_END) {
                            p.meta_edit_cursor = len;
                        } else if (ev.key.key == SDLK_BACKSPACE) {
                            if (p.meta_edit_cursor > 0) {
                                int prev = p.meta_edit_cursor - 1;
                                while (prev > 0 && ((unsigned char)dst[prev] & 0xC0) == 0x80) {
                                    prev--;
                                }
                                memmove(dst + prev, dst + p.meta_edit_cursor, (size_t)(len - p.meta_edit_cursor + 1));
                                p.meta_edit_cursor = prev;
                            }
                        } else if (ev.key.key == SDLK_DELETE) {
                            if (p.meta_edit_cursor < len) {
                                int next = p.meta_edit_cursor + 1;
                                while (next < len && ((unsigned char)dst[next] & 0xC0) == 0x80) {
                                    next++;
                                }
                                memmove(dst + p.meta_edit_cursor, dst + next, (size_t)(len - next + 1));
                            }
                        } else if (ev.key.key == SDLK_RETURN || ev.key.key == SDLK_KP_ENTER) {
                            meta_editor_save(&p);
                        } else if (ev.key.key == SDLK_ESCAPE) {
                            meta_editor_close(&p);
                        }
                    } else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                        bool over = point_in_rect(ev.motion.x, ev.motion.y, &ml.title) ||
                                    point_in_rect(ev.motion.x, ev.motion.y, &ml.artist) ||
                                    point_in_rect(ev.motion.x, ev.motion.y, &ml.language) ||
                                    point_in_rect(ev.motion.x, ev.motion.y, &ml.save) ||
                                    point_in_rect(ev.motion.x, ev.motion.y, &ml.cancel);
                        set_hand_cursor(&p, over);
                    } else if (ev.type == SDL_EVENT_WINDOW_MOUSE_LEAVE) {
                        set_hand_cursor(&p, false);
                    } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT) {
                        if (point_in_rect(ev.button.x, ev.button.y, &ml.title)) {
                            meta_editor_focus(&p, 0);
                        } else if (point_in_rect(ev.button.x, ev.button.y, &ml.artist)) {
                            meta_editor_focus(&p, 1);
                        } else if (point_in_rect(ev.button.x, ev.button.y, &ml.language)) {
                            meta_editor_focus(&p, 2);
                        } else if (point_in_rect(ev.button.x, ev.button.y, &ml.save)) {
                            meta_editor_save(&p);
                            set_hand_cursor(&p, false);
                        } else if (point_in_rect(ev.button.x, ev.button.y, &ml.cancel) ||
                                   !point_in_rect(ev.button.x, ev.button.y, &ml.modal)) {
                            meta_editor_close(&p);
                            set_hand_cursor(&p, false);
                        }
                    }
                    continue;
                }

                if (p.chooser_search_active) {
                    if (ev.type == SDL_EVENT_TEXT_INPUT) {
                        size_t cur_len = strlen(p.chooser_search_query);
                        size_t add_len = strlen(ev.text.text);
                        if (p.chooser_search_cursor < 0) p.chooser_search_cursor = 0;
                        if ((size_t)p.chooser_search_cursor > cur_len) p.chooser_search_cursor = (int)cur_len;
                        if (cur_len + add_len < sizeof(p.chooser_search_query)) {
                            memmove(p.chooser_search_query + p.chooser_search_cursor + add_len,
                                    p.chooser_search_query + p.chooser_search_cursor,
                                    cur_len - (size_t)p.chooser_search_cursor + 1);
                            memcpy(p.chooser_search_query + p.chooser_search_cursor, ev.text.text, add_len);
                            p.chooser_search_cursor += (int)add_len;
                            chooser_rebuild_filter(&p);
                        }
                        continue;
                    } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                        int len = (int)strlen(p.chooser_search_query);
                        if (p.chooser_search_cursor < 0) p.chooser_search_cursor = 0;
                        if (p.chooser_search_cursor > len) p.chooser_search_cursor = len;
                        if (ev.key.key == SDLK_LEFT) {
                            if (p.chooser_search_cursor > 0) p.chooser_search_cursor--;
                            continue;
                        } else if (ev.key.key == SDLK_RIGHT) {
                            if (p.chooser_search_cursor < len) p.chooser_search_cursor++;
                            continue;
                        } else if (ev.key.key == SDLK_HOME) {
                            p.chooser_search_cursor = 0;
                            continue;
                        } else if (ev.key.key == SDLK_END) {
                            p.chooser_search_cursor = len;
                            continue;
                        } else if (ev.key.key == SDLK_BACKSPACE) {
                            if (p.chooser_search_cursor > 0) {
                                memmove(p.chooser_search_query + p.chooser_search_cursor - 1,
                                        p.chooser_search_query + p.chooser_search_cursor,
                                        (size_t)(len - p.chooser_search_cursor + 1));
                                p.chooser_search_cursor--;
                                chooser_rebuild_filter(&p);
                            }
                            continue;
                        } else if (ev.key.key == SDLK_DELETE) {
                            if (p.chooser_search_cursor < len) {
                                memmove(p.chooser_search_query + p.chooser_search_cursor,
                                        p.chooser_search_query + p.chooser_search_cursor + 1,
                                        (size_t)(len - p.chooser_search_cursor));
                                chooser_rebuild_filter(&p);
                            }
                            continue;
                        } else if (ev.key.key == SDLK_ESCAPE) {
                            if (p.chooser_search_query[0] != '\0') {
                                p.chooser_search_query[0] = '\0';
                                p.chooser_search_cursor = 0;
                                chooser_rebuild_filter(&p);
                            }
                            p.chooser_search_active = false;
                            SDL_StopTextInput(p.window);
                            continue;
                        } else if (ev.key.key != SDLK_UP && ev.key.key != SDLK_DOWN &&
                                   ev.key.key != SDLK_RETURN && ev.key.key != SDLK_KP_ENTER) {
                            continue;
                        }
                    }
                }

                switch (ev.type) {
                    case SDL_EVENT_MOUSE_WHEEL: {
                        static float chooser_wheel_acc = 0.0f;
                        if (p.sort_menu_open || p.lib_filtered_count <= CHOOSER_VISIBLE_ROWS) {
                            chooser_wheel_acc = 0.0f;
                            break;
                        }
                        chooser_wheel_acc += ev.wheel.y;
                        int notches = (int)chooser_wheel_acc;
                        if (notches != 0) {
                            chooser_wheel_acc -= (float)notches;
                            int max_offset = (int)p.lib_filtered_count - CHOOSER_VISIBLE_ROWS;
                            p.lib_offset -= notches;
                            if (p.lib_offset < 0) p.lib_offset = 0;
                            if (p.lib_offset > max_offset) p.lib_offset = max_offset;

                            float mx = 0.0f, my = 0.0f;
                            SDL_GetMouseState(&mx, &my);
                            int win_w = CHOOSER_W;
                            SDL_GetWindowSize(p.window, &win_w, NULL);
                            if (mx >= CHOOSER_PAD && mx <= (float)win_w - CHOOSER_PAD &&
                                my >= CHOOSER_LIST_TOP &&
                                my < CHOOSER_LIST_TOP + CHOOSER_VISIBLE_ROWS * CHOOSER_ROW_H) {
                                int slot = (int)((my - CHOOSER_LIST_TOP) / CHOOSER_ROW_H);
                                int idx = p.lib_offset + slot;
                                if (slot >= 0 && slot < CHOOSER_VISIBLE_ROWS &&
                                    idx >= 0 && (size_t)idx < p.lib_filtered_count) {
                                    p.chooser_focus_visible = false;
                                    p.lib_selected_idx = idx;
                                }
                            }
                            ui_dirty = true;
                        }
                        break;
                    }

                    case SDL_EVENT_WINDOW_MOUSE_LEAVE: {
                        if (p.sort_menu_hover != -1) {
                            p.sort_menu_hover = -1;
                            ui_dirty = true;
                        }
                        if (p.chooser_shortcut_hover_idx != -1) {
                            p.chooser_shortcut_hover_idx = -1;
                            ui_dirty = true;
                        }
                        set_hand_cursor(&p, false);
                        break;
                    }

                    case SDL_EVENT_WINDOW_FOCUS_GAINED: {
                        float mx = 0.0f, my = 0.0f;
                        SDL_GetMouseState(&mx, &my);
                        ev.motion.x = mx;
                        ev.motion.y = my;
                    }
                    /* fall through */
                    case SDL_EVENT_MOUSE_MOTION: {
                        int win_w = CHOOSER_W;
                        SDL_GetWindowSize(p.window, &win_w, NULL);
                        SDL_FRect sort_btn   = get_chooser_sort_btn_rect(win_w);
                        SDL_FRect edit_btn   = get_chooser_edit_toggle_rect(win_w);
                        SDL_FRect dl_btn     = get_chooser_download_btn_rect(win_w);
                        SDL_FRect search_box = get_chooser_search_box_rect(win_w);

                        int prev_sort_hover = p.sort_menu_hover;
                        int prev_selected = p.lib_selected_idx;
                        int prev_sc_hover = p.chooser_shortcut_hover_idx;
                        bool over_hand = false;

                        p.sort_menu_hover = -1;
                        if (p.sort_menu_open) {
                            for (int i = 0; i < SORT_MODE_COUNT; i++) {
                                SDL_FRect opt_r = get_chooser_sort_item_rect(win_w, i);
                                if (point_in_rect(ev.motion.x, ev.motion.y, &opt_r)) {
                                    p.sort_menu_hover = i;
                                    break;
                                }
                            }
                        }

                        p.chooser_shortcut_hover_idx = -1;
                        if (p.chooser_show_shortcuts) {
                            SDL_FRect sc_rects[16];
                            get_shortcut_btn_rects(win_w, (float)CHOOSER_H - 4.0f, CHOOSER_SHORTCUT_COUNT, sc_rects);
                            for (int i = 0; i < CHOOSER_SHORTCUT_COUNT; i++) {
                                if (point_in_rect(ev.motion.x, ev.motion.y, &sc_rects[i])) {
                                    p.chooser_shortcut_hover_idx = i;
                                    over_hand = true;
                                    break;
                                }
                            }
                        }

                        if (point_in_rect(ev.motion.x, ev.motion.y, &search_box) ||
                            point_in_rect(ev.motion.x, ev.motion.y, &sort_btn) ||
                            point_in_rect(ev.motion.x, ev.motion.y, &edit_btn) ||
                            point_in_rect(ev.motion.x, ev.motion.y, &dl_btn) ||
                            p.sort_menu_hover >= 0) {
                            over_hand = true;
                        } else if (!p.sort_menu_open &&
                                   ev.motion.x >= CHOOSER_PAD &&
                                   ev.motion.x <= (float)win_w - CHOOSER_PAD &&
                                   ev.motion.y >= CHOOSER_LIST_TOP &&
                                   ev.motion.y < CHOOSER_LIST_TOP + CHOOSER_VISIBLE_ROWS * CHOOSER_ROW_H) {
                            int slot = (int)((ev.motion.y - CHOOSER_LIST_TOP) / CHOOSER_ROW_H);
                            int idx = p.lib_offset + slot;
                            if (slot >= 0 && slot < CHOOSER_VISIBLE_ROWS &&
                                idx >= 0 && (size_t)idx < p.lib_filtered_count) {
                                p.chooser_focus_visible = false;
                                p.lib_selected_idx = idx;
                                over_hand = true;
                            }
                        }

                        if (p.sort_menu_hover != prev_sort_hover ||
                            p.lib_selected_idx != prev_selected ||
                            p.chooser_shortcut_hover_idx != prev_sc_hover) {
                            ui_dirty = true;
                        }
                        set_hand_cursor(&p, over_hand);
                        break;
                    }

                    case SDL_EVENT_MOUSE_BUTTON_DOWN:
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        int win_w = CHOOSER_W;
                        SDL_GetWindowSize(p.window, &win_w, NULL);
                        SDL_FRect sort_btn   = get_chooser_sort_btn_rect(win_w);
                        SDL_FRect edit_btn   = get_chooser_edit_toggle_rect(win_w);
                        SDL_FRect dl_btn     = get_chooser_download_btn_rect(win_w);
                        SDL_FRect search_box = get_chooser_search_box_rect(win_w);

                        if (point_in_rect(ev.button.x, ev.button.y, &search_box)) {
                            p.chooser_search_active = true;
                            p.chooser_search_cursor = (int)strlen(p.chooser_search_query);
                            p.sort_menu_open = false;
                            p.sort_menu_hover = -1;
                            p.chooser_focus_visible = false;
                            SDL_StartTextInput(p.window);
                            break;
                        }
                        if (p.chooser_search_active) {
                            p.chooser_search_active = false;
                            SDL_StopTextInput(p.window);
                        }

                        if (point_in_rect(ev.button.x, ev.button.y, &dl_btn)) {
                            if (p.download_pid <= 0) {
                                p.download_modal_open = true;
                                p.download_url[0] = '\0';
                                p.download_cursor = 0;
                                p.sort_menu_open = false;
                                p.sort_menu_hover = -1;
                                p.chooser_focus_visible = false;
                                SDL_StartTextInput(p.window);
                            }
                            break;
                        }

                        if (point_in_rect(ev.button.x, ev.button.y, &edit_btn)) {
                            p.chooser_edit_mode = !p.chooser_edit_mode;
                            p.sort_menu_open = false;
                            p.sort_menu_hover = -1;
                            break;
                        }

                        if (point_in_rect(ev.button.x, ev.button.y, &sort_btn)) {
                            p.sort_menu_open = !p.sort_menu_open;
                            p.sort_menu_hover = p.sort_menu_open ? (int)p.sort_mode : -1;
                            break;
                        }

                        if (p.sort_menu_open) {
                            for (int i = 0; i < SORT_MODE_COUNT; i++) {
                                SDL_FRect opt_r = get_chooser_sort_item_rect(win_w, i);
                                if (point_in_rect(ev.button.x, ev.button.y, &opt_r)) {
                                    p.sort_mode = (ChooserSortMode)i;
                                    save_sort_mode(p.sort_mode);
                                    apply_chooser_sort(&p);
                                    p.lib_offset = 0;
                                    p.lib_selected_idx = (p.lib_count > 0) ? 0 : -1;
                                    break;
                                }
                            }
                            p.sort_menu_open = false;
                            p.sort_menu_hover = -1;
                            break;
                        }

                        if (ev.button.x >= CHOOSER_PAD &&
                            ev.button.x <= (float)win_w - CHOOSER_PAD &&
                            ev.button.y >= CHOOSER_LIST_TOP &&
                            ev.button.y < CHOOSER_LIST_TOP + CHOOSER_VISIBLE_ROWS * CHOOSER_ROW_H) {
                            int slot = (int)((ev.button.y - CHOOSER_LIST_TOP) / CHOOSER_ROW_H);
                            int idx = p.lib_offset + slot;
                            if (slot >= 0 && slot < CHOOSER_VISIBLE_ROWS &&
                                idx >= 0 && (size_t)idx < p.lib_filtered_count) {
                                int lib_idx = p.lib_filtered[idx];
                                if (p.chooser_edit_mode) {
                                    meta_editor_open_item(&p, lib_idx);
                                } else {
                                    play_external_file_if_supported(&p, p.lib_items[lib_idx].path);
                                }
                            }
                            break;
                        }
                    }
                    break;

                case SDL_EVENT_KEY_DOWN: {
                        int delta = 0;
                        bool is_tab = false;
                        if (ev.key.key == SDLK_SPACE) {
                            p.chooser_focus_visible = !p.chooser_focus_visible;
                            if (p.chooser_focus_visible) {
                                p.lib_selected_idx = -4;
                            }
                            break;
                        } else if (ev.key.key == SDLK_TAB) {
                            bool shift = (ev.key.mod & SDL_KMOD_SHIFT) != 0;
                            if (!p.chooser_focus_visible) {
                                p.chooser_focus_visible = true;
                                p.lib_selected_idx = shift ? -3 : -4;
                                break;
                            }
                            is_tab = true;
                            delta = shift ? -1 : 1;
                        } else if (ev.key.key == SDLK_UP || ev.key.key == SDLK_W) {
                            p.chooser_focus_visible = true;
                            if (p.sort_menu_open) {
                                int cnt = (int)SORT_MODE_COUNT;
                                int cur = (p.sort_menu_hover >= 0) ? p.sort_menu_hover : (int)p.sort_mode;
                                p.sort_menu_hover = (cur - 1 + cnt) % cnt;
                                break;
                            }
                            delta = -1;
                        } else if (ev.key.key == SDLK_DOWN || ev.key.key == SDLK_S) {
                            p.chooser_focus_visible = true;
                            if (p.sort_menu_open) {
                                int cnt = (int)SORT_MODE_COUNT;
                                int cur = (p.sort_menu_hover >= 0) ? p.sort_menu_hover : (int)p.sort_mode;
                                p.sort_menu_hover = (cur + 1) % cnt;
                                break;
                            }
                            delta = 1;
                        } else if (ev.key.key == SDLK_RETURN || ev.key.key == SDLK_KP_ENTER) {
                            if (p.sort_menu_open) {
                                int chosen = (p.sort_menu_hover >= 0) ? p.sort_menu_hover : (int)p.sort_mode;
                                p.sort_mode = (ChooserSortMode)chosen;
                                save_sort_mode(p.sort_mode);
                                apply_chooser_sort(&p);
                                p.lib_offset = 0;
                                p.sort_menu_open = false;
                                p.sort_menu_hover = -1;
                                break;
                            }
                            if (p.chooser_focus_visible && p.lib_selected_idx == -5) {
                                p.chooser_search_active = true;
                                p.chooser_search_cursor = (int)strlen(p.chooser_search_query);
                                p.sort_menu_open = false;
                                p.sort_menu_hover = -1;
                                p.chooser_focus_visible = false;
                                SDL_StartTextInput(p.window);
                                break;
                            }
                            if (p.chooser_focus_visible && p.lib_selected_idx == -4) {
                                if (p.download_pid <= 0) {
                                    p.download_modal_open = true;
                                    p.download_url[0] = '\0';
                                    p.download_cursor = 0;
                                    p.sort_menu_open = false;
                                    p.sort_menu_hover = -1;
                                    p.chooser_focus_visible = false;
                                    SDL_StartTextInput(p.window);
                                }
                                break;
                            }
                            if (p.chooser_focus_visible && p.lib_selected_idx == -2) {
                                p.chooser_edit_mode = !p.chooser_edit_mode;
                                p.sort_menu_open = false;
                                p.sort_menu_hover = -1;
                                break;
                            }
                            if (p.chooser_focus_visible && p.lib_selected_idx == -3) {
                                p.sort_menu_open = !p.sort_menu_open;
                                p.sort_menu_hover = p.sort_menu_open ? (int)p.sort_mode : -1;
                                break;
                            }
                            if (p.lib_selected_idx >= 0 && (size_t)p.lib_selected_idx < p.lib_filtered_count) {
                                int lib_idx = p.lib_filtered[p.lib_selected_idx];
                                if (p.chooser_edit_mode) {
                                    meta_editor_open_item(&p, lib_idx);
                                } else {
                                    play_external_file_if_supported(&p, p.lib_items[lib_idx].path);
                                }
                            }
                            break;
                        } else if (ev.key.key == SDLK_F) {
                            p.chooser_search_active = true;
                            p.chooser_search_cursor = (int)strlen(p.chooser_search_query);
                            p.sort_menu_open = false;
                            p.sort_menu_hover = -1;
                            p.chooser_focus_visible = false;
                            SDL_StartTextInput(p.window);
                            break;
                        } else if (ev.key.key == SDLK_D) {
                            if (p.download_pid <= 0) {
                                p.download_modal_open = !p.download_modal_open;
                                if (p.download_modal_open) {
                                    p.download_url[0] = '\0';
                                    p.download_cursor = 0;
                                    p.sort_menu_open = false;
                                    p.sort_menu_hover = -1;
                                    p.chooser_focus_visible = false;
                                    SDL_StartTextInput(p.window);
                                } else {
                                    SDL_StopTextInput(p.window);
                                }
                            }
                            break;
                        } else if (ev.key.key == SDLK_Q || ev.key.key == SDLK_M) {
                            close_music_chooser(&p);
                            break;
                        } else if (ev.key.key == SDLK_E) {
                            p.chooser_edit_mode = !p.chooser_edit_mode;
                            p.sort_menu_open = false;
                            p.sort_menu_hover = -1;
                            break;
                        } else if (ev.key.key == SDLK_SLASH) {
                            p.chooser_show_shortcuts = !p.chooser_show_shortcuts;
                            p.chooser_shortcut_hover_idx = -1;
                            apply_window_height(&p);
                            break;
                        } else if (ev.key.key == SDLK_ESCAPE) {
                            if (p.sort_menu_open) {
                                p.sort_menu_open = false;
                                p.sort_menu_hover = -1;
                            } else if (p.chooser_show_shortcuts) {
                                p.chooser_show_shortcuts = false;
                                p.chooser_shortcut_hover_idx = -1;
                                apply_window_height(&p);
                            } else {
                                close_music_chooser(&p);
                            }
                            break;
                        }

                        if (delta != 0) {
                            int count = (int)p.lib_filtered_count;
                            if (is_tab) {
                                /* Focus ring: + (-4) -> Search (-5) -> Edit (-2) -> Sort (-3) -> Song 0..count-1 */
                                int total = 4 + count;
                                int pos;
                                if (p.lib_selected_idx == -4) pos = 0;
                                else if (p.lib_selected_idx == -5) pos = 1;
                                else if (p.lib_selected_idx == -2) pos = 2;
                                else if (p.lib_selected_idx == -3) pos = 3;
                                else if (p.lib_selected_idx >= 0 && p.lib_selected_idx < count) pos = 4 + p.lib_selected_idx;
                                else pos = (delta < 0) ? 0 : (total - 1);

                                pos = (pos + delta + total) % total;
                                if (pos == 0) p.lib_selected_idx = -4;
                                else if (pos == 1) p.lib_selected_idx = -5;
                                else if (pos == 2) p.lib_selected_idx = -2;
                                else if (pos == 3) p.lib_selected_idx = -3;
                                else p.lib_selected_idx = pos - 4;
                            } else if (count > 0) {
                                if (p.lib_selected_idx < 0) {
                                    p.lib_selected_idx = (delta < 0) ? (count - 1) : 0;
                                } else {
                                    p.lib_selected_idx = (p.lib_selected_idx + delta + count) % count;
                                }
                            }

                            if (p.lib_selected_idx >= 0) {
                                if (p.lib_selected_idx < p.lib_offset) {
                                    p.lib_offset = p.lib_selected_idx;
                                } else if (p.lib_selected_idx >= p.lib_offset + CHOOSER_VISIBLE_ROWS) {
                                    p.lib_offset = p.lib_selected_idx - CHOOSER_VISIBLE_ROWS + 1;
                                }
                            }
                        }
                        break;
                    }

                    default:
                        break;
                }
                continue;
            }

            switch (ev.type) {
                case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                    if (p.window && ev.window.windowID == SDL_GetWindowID(p.window)) {
                        if (!p.headless && !p.bound_mode) {
                            begin_handoff_to_bound(&p, true);
                        } else {
                            running = false;
                        }
                    }
                    break;
                case SDL_EVENT_QUIT:
                    if (!p.headless && !p.bound_mode && p.window) {
                        begin_handoff_to_bound(&p, true);
                    } else {
                        running = false;
                    }
                    break;
                case SDL_EVENT_DROP_FILE:
						    if (ev.drop.data && ev.drop.data[0]) {
						        play_external_file_if_supported(&p, ev.drop.data);
						    }
						    break;
								case SDL_EVENT_SYSTEM_THEME_CHANGED:
								invalidate_theme_cache();
								ui_dirty = true;
								/* ensure window size stays intact */
								if (p.show_nerd_info) {
				   		     apply_window_height(&p);
								}
								break;
								case SDL_EVENT_MOUSE_WHEEL: {
                    /* Touchpads send many fractional deltas: step once per whole notch */
                    static float wheel_acc = 0.0f;
                    float mx = 0.0f, my = 0.0f;
                    SDL_GetMouseState(&mx, &my);

                    int win_w = WIN_W;
                    SDL_GetWindowSize(p.window, &win_w, NULL);

                    SDL_FRect vol_btns[10];
                    get_volume_buttons(win_w, vol_btns);
                    SDL_FRect vol_area = {vol_btns[0].x, vol_btns[0].y, 10.0f * vol_btns[0].w, vol_btns[0].h};
                    if (!point_in_rect(mx, my, &vol_area)) {
                        wheel_acc = 0.0f;
                        break;
                    }
                    wheel_acc += ev.wheel.y;
                    int notches = (int)wheel_acc;
                    if (notches != 0) {
                        wheel_acc -= (float)notches;
                        change_volume_from_ui(&p, p.volume + notches * 10);
                    }
                    break;
                }
                case SDL_EVENT_WINDOW_FOCUS_GAINED:
                case SDL_EVENT_WINDOW_FOCUS_LOST:
                case SDL_EVENT_WINDOW_RESIZED: {
                    if (p.show_nerd_info) {
                        apply_window_height(&p);
                    }
                    if (ev.type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
                        float mx = 0.0f;
                        float my = 0.0f;
                        SDL_GetMouseState(&mx, &my);
                        update_hover_cursor(&p, mx, my);
                    }
                    break;
                }

                case SDL_EVENT_WINDOW_MOUSE_LEAVE:
                    update_hover_cursor(&p, -1.0f, -1.0f);
                    break;

                case SDL_EVENT_MOUSE_MOTION: {
                    int prev_sc_hover = p.shortcut_hover_idx;
                    p.shortcut_hover_idx = -1;
                    if (p.show_shortcuts) {
                        int win_w = WIN_W;
                        SDL_GetWindowSize(p.window, &win_w, NULL);
                        float sc_top = p.show_nerd_info ? (float)WIN_H_NERD : (float)WIN_H;
                        SDL_FRect sc_rects[16];
                        get_shortcut_btn_rects(win_w, sc_top, MAIN_SHORTCUT_COUNT, sc_rects);
                        for (int i = 0; i < MAIN_SHORTCUT_COUNT; i++) {
                            if (point_in_rect(ev.motion.x, ev.motion.y, &sc_rects[i])) {
                                p.shortcut_hover_idx = i;
                                break;
                            }
                        }
                    }
                    if (p.shortcut_hover_idx != prev_sc_hover) {
                        ui_dirty = true;
                    }
                    if (p.shortcut_hover_idx >= 0) {
                        if (p.cursor_hand && !p.using_hand_cursor) {
                            p.using_hand_cursor = true;
                            SDL_SetCursor(p.cursor_hand);
                        }
                    } else {
                        update_hover_cursor(&p, ev.motion.x, ev.motion.y);
                    }
                    break;
                }

                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        update_hover_cursor(&p, ev.button.x, ev.button.y);
                        handle_click(&p, ev.button.x, ev.button.y);
                    }
                    break;

								case SDL_EVENT_KEY_DOWN:
                    switch (ev.key.key) {
												case SDLK_TAB: {
                          bool shift = (ev.key.mod & SDL_KMOD_SHIFT) != 0;
                          if (!p.focus_visible) {
                              p.focus_visible = true;
                              p.focus_idx = shift ? (FOCUS_COUNT - 1) : 0;
                          } else if (shift) {
                              p.focus_idx = (p.focus_idx - 1 + FOCUS_COUNT) % FOCUS_COUNT;
                          } else {
                              p.focus_idx = (p.focus_idx + 1) % FOCUS_COUNT;
                          }
                          break;
                      }

                        case SDLK_RETURN:
	                      case SDLK_KP_ENTER:
                          if (p.focus_visible && p.focus_idx >= 0 && p.focus_idx < FOCUS_COUNT) {
                              int win_w = WIN_W;
                              SDL_GetWindowSize(p.window, &win_w, NULL);
                              SDL_FRect r = get_focus_rect(win_w, p.focus_idx);
                              handle_click(&p, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
                          }
                          break;

                        case SDLK_PERIOD:
                        case SDLK_SPACE:
                            if (p.bound_mode) {
                                PlayerIpcState st = {0};
                                if (headless_read_state(&p, &st) && strcmp(st.status, "Stopped") == 0 &&
                                    p.track_idx >= 0 && p.track_idx < (int)p.playlist.count) {
                                    g_handoff.last_state_sync_ns = SDL_GetTicksNS() + 250000000ULL;
                                    p.paused = false;
                                    headless_send_cmd("play_file 0.000|%s", p.playlist.items[p.track_idx]);
                                    headless_send_cmd("fade_in");
                                } else {
                                    headless_send_cmd("play_pause");
                                }
                            } else if (p.pcm_fd < 0 && !p.decode_eof) {
                                start_track(&p, p.track_idx >= 0 ? p.track_idx : 0);
                            } else {
                                p.paused = !p.paused;
                                if (p.paused) {
                                    SDL_PauseAudioDevice(p.audio_dev);
                                } else {
                                    SDL_ResumeAudioDevice(p.audio_dev);
                                }
                                mpris_notify_state(&p);
                            }
                            break;

                        case SDLK_S:
                            if (p.bound_mode) headless_send_cmd("toggle_shuffle");
                            else toggle_shuffle(&p);
                            break;

                        case SDLK_U:
                            toggle_session_bound_unify(&p);
                            break;

                        case SDLK_RSHIFT:
                            p.focus_visible = !p.focus_visible;
                            break;

                        case SDLK_LEFT:
                            seek_relative(&p, -SKIP_SECONDS);
                            break;

                        case SDLK_RIGHT:
                            seek_relative(&p, SKIP_SECONDS);
                            break;

                        case SDLK_UP:
                        case SDLK_GREATER:
                            if (p.bound_mode) headless_send_cmd("next");
                            else step_track(&p, 1);
                            break;

                        case SDLK_DOWN:
                        case SDLK_LESS:
                            if (p.bound_mode) headless_send_cmd("prev");
                            else step_track(&p, -1);
                            break;

                        case SDLK_EQUALS:
                        case SDLK_MINUS: {
                            int step = (ev.key.key == SDLK_EQUALS) ? 10 : -10;
                            change_volume_from_ui(&p, p.volume + step);
                            break;
                        }

                        case SDLK_I:
                            toggle_nerd_info(&p);
                            break;

                        case SDLK_SLASH:
                            p.show_shortcuts = !p.show_shortcuts;
                            p.shortcut_hover_idx = -1;
                            apply_window_height(&p);
                            break;

                        case SDLK_M:
                            open_music_chooser(&p);
                            break;

                        case SDLK_Q:
                        case SDLK_ESCAPE:
                            if (ev.key.key == SDLK_ESCAPE && p.show_shortcuts) {
                                p.show_shortcuts = false;
                                p.shortcut_hover_idx = -1;
                                apply_window_height(&p);
                            } else if (!p.headless && !p.bound_mode) {
                                begin_handoff_to_bound(&p, true);
                            } else {
                                running = false;
                            }
                            break;
                        default:
                            break;
                    }
                    break;

                default:
                    break;
            }
            } while (SDL_PollEvent(&ev));
        }
        if (p.headless) {
            headless_ipc_poll(&p, headless_fifo_fd);
        }
        bool prev_paused = p.paused;
        int prev_track_idx = p.track_idx;
        int prev_vol = p.volume;
        bool prev_shuf = p.shuffle_enabled;
        bool prev_bound = p.bound_mode;
        session_tick(&p, &running);
        if (p.mpris_ok && p.bus) {
            sd_bus_message *m = NULL;
            int prc;
            while ((prc = sd_bus_process(p.bus, &m)) > 0) {
                sd_bus_message_unref(m);
                m = NULL;
            }
            if (prc < 0) {
                fprintf(stderr, "sd_bus_process error: %s\n", strerror(-prc));
                drop_mpris_connection(&p);
            } else {
                sd_bus_flush(p.bus);
            }
        }

        if (p.download_pid > 0) {
            int dl_status = 0;
            pid_t done = waitpid(p.download_pid, &dl_status, WNOHANG);
            if (done == p.download_pid) {
                p.download_pid = -1;
                if (WIFEXITED(dl_status) && WEXITSTATUS(dl_status) == 0) {
                    snprintf(p.download_status, sizeof(p.download_status), "Download complete!");
                    rescan_playlist(&p);
                    if (p.chooser_open) {
                        refresh_music_library(&p);
                    }
                } else {
                    snprintf(p.download_status, sizeof(p.download_status), "Download failed");
                }
                ui_dirty = true;
            }
        }

        uint64_t now_ms = SDL_GetTicks();
        if (now_ms - p.last_scan_ms >= RESCAN_INTERVAL_MS) {
            p.last_scan_ms = now_ms;
            rescan_playlist(&p);
        }

        /* Release the audio device after 5 s idle; the stream keeps its queued PCM. */
        if (p.paused || p.bound_mode) {
            if (paused_since_ms == 0) paused_since_ms = SDL_GetTicks();
            if (p.audio_dev && !g_handoff.ramp_active && g_handoff.handoff_phase == 0 &&
                SDL_GetTicks() - paused_since_ms >= 5000) {
                SDL_CloseAudioDevice(p.audio_dev);
                p.audio_dev = 0;
            }
        } else {
            paused_since_ms = 0;
            if (!p.audio_dev && ensure_audio_device_open(&p)) {
                SDL_ResumeAudioDevice(p.audio_dev);
            }
        }

        if (!p.paused && !p.bound_mode) {
            feed_audio(&p);
        }

        if (artist_suggestion_tick(&p, SDL_GetTicks())) {
            ui_dirty = true;
        }

        if (p.paused != prev_paused || p.track_idx != prev_track_idx ||
            p.volume != prev_vol || p.shuffle_enabled != prev_shuf ||
            p.bound_mode != prev_bound) {
            ui_dirty = true;
        }
        int cur_sec = (int)p.current_pos_sec;
        if (cur_sec != last_drawn_sec) {
            last_drawn_sec = cur_sec;
            ui_dirty = true;
        }

        if (ui_dirty) {
            if (!p.headless) {
                render_ui(&p);
            }
            ui_dirty = false;
        }
    }

    flush_text_cache_for_renderer(NULL);
    stop_decoder(&p);
    if (headless_fifo_fd >= 0) close(headless_fifo_fd);
    headless_ipc_cleanup(&p);
    save_resume_state(&p);
    drop_mpris_connection(&p);
    player_free_watch_roots(&p);
    playlist_free(&p.playlist);

		if (p.font) {
		    TTF_CloseFont(p.font);
		    p.font = NULL;
		}
		if (TTF_WasInit()) {
		    TTF_Quit();
		}
    if (p.cursor_hand) {
        SDL_DestroyCursor(p.cursor_hand);
    }
    if (p.stream) {
        SDL_DestroyAudioStream(p.stream);
    }
    if (p.audio_dev) {
        SDL_CloseAudioDevice(p.audio_dev);
    }
    if (p.renderer) {
        if (p.renderer) SDL_DestroyRenderer(p.renderer);
    }
    if (p.window) {
        if (p.window) SDL_DestroyWindow(p.window);
    }
    close_music_chooser(&p);
    free_music_library(&p);
    if (g_gui_lock_fd >= 0) {
        flock(g_gui_lock_fd, LOCK_UN);
        close(g_gui_lock_fd);
        g_gui_lock_fd = -1;
    }
    SDL_Quit();
    return 0;
}