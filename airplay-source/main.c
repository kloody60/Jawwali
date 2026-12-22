/* jawwali-airplay: receives iPhone screen mirroring and writes it to stdout for the Jawwali app.
 * Built on UxPlay's receiver library (GPL-3.0, https://github.com/FDH2/UxPlay), so this program is GPL-3.0 too.
 * It is a separate executable; the app only reads its output.
 *
 * usage: jawwali-airplay <name> <key file> <h265 0|1> [local ip]
 * stdout packets: type u8, flags u8, zero u16, length u32 LE, time u64 LE (us), then the payload
 *   'V' video, Annex-B (flag 1 = H.265)     'A' sound, 16-bit stereo 44.1 kHz
 *   'S' size: u16 width, u16 height (flag 1 = H.265)   'N' connected: "name\nmodel"   'X' mirroring ended   'R' ready: port
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <winsock2.h>
#include <windows.h>
#include "raop.h"
#include "dnssd.h"
#include "stream.h"
#include "logger.h"

static CRITICAL_SECTION out_lock;
static volatile LONG want_reset = 0;
static int open_connections = 0;

static void put(char type, uint8_t flags, uint64_t us, const void *data, uint32_t len) {
    uint8_t h[16] = { (uint8_t) type, flags, 0, 0 };
    memcpy(h + 4, &len, 4);
    memcpy(h + 8, &us, 8);
    EnterCriticalSection(&out_lock);
    fwrite(h, 1, sizeof(h), stdout);
    if (len) fwrite(data, 1, len, stdout);
    if (fflush(stdout) || ferror(stdout)) ExitProcess(0); /* the app is gone */
    LeaveCriticalSection(&out_lock);
}

/* The sound goes out as it came, still packed; flags = its kind (8 = AAC-ELD while mirroring, 4 = AAC-LC). The app unpacks it. */
static void audio_process(void *cls, raop_ntp_t *ntp, audio_decode_struct *d) { if (d->data_len > 0 && (d->ct == 8 || d->ct == 4)) put('A', (uint8_t) d->ct, d->ntp_time_remote / 1000, d->data, (uint32_t) d->data_len); }
static void video_process(void *cls, raop_ntp_t *ntp, video_decode_struct *d) { if (d->data_len > 0) put('V', d->is_h265 ? 1 : 0, d->ntp_time_remote / 1000, d->data, (uint32_t) d->data_len); }
static int video_size(void *cls, video_codec_t codec, unsigned short ws, unsigned short hs, unsigned short xo, unsigned short yo, unsigned short w, unsigned short h) {
    uint16_t s[2] = { w, h };
    put('S', codec == VIDEO_CODEC_H265 ? 1 : 0, 0, s, sizeof(s));
    return 0;
}

static void conn_init(void *cls) { open_connections++; }
static void conn_destroy(void *cls) { if (--open_connections <= 0) { open_connections = 0; put('X', 0, 0, NULL, 0); } }
static void conn_feedback(void *cls) {}
static void conn_reset(void *cls, int reason) { put('X', 1, 0, NULL, 0); InterlockedExchange(&want_reset, 1); }
static void video_reset(void *cls, reset_type_t t) { if (t != RESET_TYPE_ON_VIDEO_PLAY) put('X', 0, 0, NULL, 0); }
static void nothing(void *cls) {}
static double client_volume(void *cls) { return 0.0; }
static void set_volume(void *cls, float v) {}
static void metadata(void *cls, const void *b, int n) {}
static void remote_id(void *cls, const char *a, const char *b) {}
static void progress(void *cls, uint32_t *a, uint32_t *b, uint32_t *c) {}
static void get_format(void *cls, unsigned char *ct, unsigned short *spf, bool *screen, bool *media, uint64_t *fmt) { fprintf(stderr, "audio ct=%d spf=%d\n", *ct, *spf); }
static void running(void *cls, bool on) {}
static void client(void *cls, char *id, char *model, char *name, bool *admit) {
    char t[512];
    *admit = true;
    int n = snprintf(t, sizeof(t), "%s\n%s", name ? name : "", model ? model : "");
    put('N', 0, 0, t, (uint32_t) (n < (int) sizeof(t) ? n : (int) sizeof(t) - 1));
}
static void show_pin(void *cls, char *pin) {}
static void register_client(void *cls, const char *a, const char *b, const char *c) {}
static bool check_register(void *cls, const char *pk) { return true; }
static const char *passwd(void *cls, int *len) { *len = 0; return NULL; }
static void dacp(void *cls, const char *a, const char *b) {}
static void profile(void *cls, const char **p) { *p = NULL; }
static void v_play(void *cls, const char *l, const float s) {}
static void v_float(void *cls, const float s) {}
static float v_remove(void *cls) { return 0; }
static void v_info(void *cls, playback_info_t *i) {}
static void on_log(void *cls, int level, const char *msg) { fprintf(stderr, "%s\n", msg); fflush(stderr); }

/* The app holds our stdin open; when it goes away we stop too. */
static unsigned __stdcall watch_parent(void *arg) { char c; while (fread(&c, 1, 1, stdin) == 1) {} ExitProcess(0); return 0; }

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: jawwali-airplay <name> <key file> <h265> [ip] [size]\n"); return 2; }
    SetConsoleOutputCP(CP_UTF8);
    _setmode(_fileno(stdout), _O_BINARY);
    InitializeCriticalSection(&out_lock);
    if (argc > 4 && argv[4][0]) { char e[64]; snprintf(e, sizeof(e), "JAWWALI_IP=%s", argv[4]); _putenv(e); }
    const char *name = argv[1];
    int h265 = atoi(argv[3]), size = argc > 5 ? atoi(argv[5]) : 0;
    if (size < 640 || size > 3840) size = 1920;

    /* a stable made-up address per computer name, so the iPhone sees the same receiver every time */
    uint64_t hash = 1469598103934665603ULL;
    for (const char *p = name; *p; p++) { hash ^= (uint8_t) *p; hash *= 1099511628211ULL; }
    char hw[6];
    for (int i = 0; i < 6; i++) hw[i] = (char) (hash >> (i * 8));
    hw[0] = (char) ((hw[0] & 0xFC) | 0x02);
    char mac[18];
    snprintf(mac, sizeof(mac), "%02x:%02x:%02x:%02x:%02x:%02x", (uint8_t) hw[0], (uint8_t) hw[1], (uint8_t) hw[2], (uint8_t) hw[3], (uint8_t) hw[4], (uint8_t) hw[5]);

    ntp_global_init();
    raop_callbacks_t cb;
    memset(&cb, 0, sizeof(cb));
    cb.conn_init = conn_init; cb.conn_destroy = conn_destroy; cb.conn_reset = conn_reset; cb.conn_feedback = conn_feedback;
    cb.audio_process = audio_process; cb.video_process = video_process; cb.video_set_codec_and_size = video_size;
    cb.audio_flush = nothing; cb.video_flush = nothing; cb.video_pause = nothing; cb.video_resume = nothing;
    cb.audio_set_client_volume = client_volume; cb.audio_set_volume = set_volume; cb.audio_get_format = get_format;
    cb.audio_set_metadata = metadata; cb.audio_set_coverart = metadata; cb.audio_stop_coverart_rendering = nothing;
    cb.audio_remote_control_id = remote_id; cb.audio_set_progress = progress; cb.mirror_video_running = running;
    cb.report_client_request = client; cb.display_pin = show_pin; cb.register_client = register_client; cb.check_register = check_register;
    cb.passwd = passwd; cb.export_dacp = dacp; cb.video_reset = video_reset; cb.get_custom_profile = profile;
    cb.on_video_play = v_play; cb.on_video_scrub = v_float; cb.on_video_rate = v_float; cb.on_video_stop = nothing;
    cb.on_video_acquire_playback_info = v_info; cb.on_video_playlist_remove = v_remove;

    int err = 0;
    dnssd_t *dns = dnssd_init(name, (int) strlen(name), hw, 6, 0, &err);
    if (!dns || err) { fprintf(stderr, "ERROR dnssd %d\n", err); return 3; }
    /* screen mirroring + sound; the same feature set UxPlay advertises (0x5A7FFEE6), without HLS video or legacy pairing */
    for (int bit = 0; bit < 32; bit++) dnssd_set_airplay_features(dns, bit, (0x527FFEE6u >> bit) & 1);
    for (int bit = 32; bit < 64; bit++) dnssd_set_airplay_features(dns, bit, bit == 42 ? h265 : 0);

    raop_t *raop = raop_init(&cb);
    if (!raop) { fprintf(stderr, "ERROR raop\n"); return 4; }
    raop_set_log_callback(raop, on_log, NULL);
    raop_set_log_level(raop, getenv("JAWWALI_DEBUG") ? LOGGER_DEBUG : LOGGER_INFO);
    if (raop_init2(raop, 1, mac, argv[2])) { fprintf(stderr, "ERROR raop2\n"); return 4; }
    /* a square "display": the phone then sends full height upright and full width on its side */
    raop_set_plist(raop, "width", size);
    raop_set_plist(raop, "height", size);
    raop_set_plist(raop, "refreshRate", 60);
    raop_set_plist(raop, "maxFPS", 60);
    unsigned short tcp[2] = { 0, 0 }, udp[3] = { 0, 0, 0 }, port;
    raop_set_tcp_ports(raop, tcp);
    raop_set_udp_ports(raop, udp);
    port = raop_get_port(raop);
    raop_start_httpd(raop, &port);
    raop_set_port(raop, port);
    raop_set_dnssd(raop, dns);
    if ((err = dnssd_register_raop(dns, port)) || (err = dnssd_register_airplay(dns, port))) { fprintf(stderr, "ERROR register %d\n", err); return 5; }
    put('R', 0, 0, &port, 2);

    _beginthreadex(NULL, 0, watch_parent, NULL, 0, NULL);
    for (;;) {
        Sleep(100);
        if (InterlockedExchange(&want_reset, 0)) { /* a connection was lost: free the port for the next try */
            raop_stop_httpd(raop);
            port = raop_get_port(raop);
            raop_start_httpd(raop, &port);
            raop_set_port(raop, port);
        }
    }
}
