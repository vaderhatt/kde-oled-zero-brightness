/*
 * kde-oled-zero-brightness — MacBook-style 0-nit OLED screen blackout for KDE Plasma 6 Wayland.
 *
 * Watches org.kde.ScreenBrightness::BrightnessChanged over sd-bus (0% idle CPU).
 * When internal display brightness reaches 0, applies a zero-VCGT ICC profile via
 * kscreen-doctor so every OLED pixel turns completely off without triggering DPMS
 * wake-on-input. Restores the normal color profile instantly when brightness > 0.
 *
 * License: MIT
 */

#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <systemd/sd-bus.h>
#include <unistd.h>

#define VERSION "1.0.0"

extern char **environ;

static volatile sig_atomic_t g_running = 1;
static bool g_blacked_out = false;

static const char *g_output_name  = "eDP-1";
static const char *g_restore_src  = "sRGB";
static char        g_icc_arg[PATH_MAX + 96];

static const char *DEST          = "org.kde.ScreenBrightness";
static const char *PATH          = "/org/kde/ScreenBrightness";
static const char *IFACE         = "org.kde.ScreenBrightness";
static const char *DISPLAY_IFACE = "org.kde.ScreenBrightness.Display";

static void on_signal(int sig) {
    (void)sig;
    g_running = 0;
}

static bool file_readable(const char *path) {
    return path && path[0] && access(path, R_OK) == 0;
}

static bool resolve_icc_path(const char *cli_icc, char *out, size_t len) {
    if (file_readable(cli_icc)) {
        snprintf(out, len, "%s", cli_icc);
        return true;
    }

    const char *env_icc = getenv("KDE_OLED_ICC");
    if (file_readable(env_icc)) {
        snprintf(out, len, "%s", env_icc);
        return true;
    }

    const char *xdg = getenv("XDG_DATA_HOME");
    if (xdg && xdg[0]) {
        snprintf(out, len, "%s/kde-oled-zero-brightness/black.icc", xdg);
        if (file_readable(out)) return true;
    }

    const char *home = getenv("HOME");
    if (home && home[0]) {
        snprintf(out, len, "%s/.local/share/kde-oled-zero-brightness/black.icc", home);
        if (file_readable(out)) return true;
    }

    static const char *const sys_paths[] = {
        "/usr/local/share/kde-oled-zero-brightness/black.icc",
        "/usr/share/kde-oled-zero-brightness/black.icc",
    };
    for (size_t i = 0; i < sizeof(sys_paths) / sizeof(sys_paths[0]); i++) {
        if (file_readable(sys_paths[i])) {
            snprintf(out, len, "%s", sys_paths[i]);
            return true;
        }
    }
    return false;
}

static void run_kscreen(bool blackout) {
    char src_arg[128];
    char *argv[4];
    if (blackout) {
        snprintf(src_arg, sizeof(src_arg), "output.%s.colorProfileSource.ICC", g_output_name);
        argv[0] = "kscreen-doctor";
        argv[1] = g_icc_arg;
        argv[2] = src_arg;
        argv[3] = NULL;
    } else {
        snprintf(src_arg, sizeof(src_arg), "output.%s.colorProfileSource.%s",
                 g_output_name, g_restore_src);
        argv[0] = "kscreen-doctor";
        argv[1] = src_arg;
        argv[2] = NULL;
    }

    pid_t pid = 0;
    if (posix_spawnp(&pid, "kscreen-doctor", NULL, NULL, argv, environ) == 0) {
        int status = 0;
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    }
}

static bool is_internal_display(sd_bus *bus, const char *display) {
    char obj_path[256];
    snprintf(obj_path, sizeof(obj_path), "%s/%s", PATH, display);
    int internal = 0;
    int r = sd_bus_get_property_trivial(bus, DEST, obj_path, DISPLAY_IFACE,
                                        "IsInternal", NULL, 'b', &internal);
    if (r < 0) {
        return strcmp(display, "display0") == 0;
    }
    return internal != 0;
}

static int get_brightness(sd_bus *bus, const char *display, int32_t *out) {
    char obj_path[256];
    snprintf(obj_path, sizeof(obj_path), "%s/%s", PATH, display);
    return sd_bus_get_property_trivial(bus, DEST, obj_path, DISPLAY_IFACE,
                                       "Brightness", NULL, 'i', out);
}

static int on_brightness_changed(sd_bus_message *m, void *userdata, sd_bus_error *err) {
    (void)err;
    sd_bus *bus = (sd_bus *)userdata;
    const char *display = NULL;
    int32_t val = -1;
    const char *client = NULL;
    const char *context = NULL;

    if (sd_bus_message_read(m, "siss", &display, &val, &client, &context) < 0) {
        return 0;
    }
    if (!display || !is_internal_display(bus, display)) {
        return 0;
    }
    if (context && (strcasestr(context, "dim") || strcasestr(context, "idle"))) {
        return 0;
    }

    if (val == 0 && !g_blacked_out) {
        run_kscreen(true);
        g_blacked_out = true;
    } else if (val > 0 && g_blacked_out) {
        run_kscreen(false);
        g_blacked_out = false;
    }
    return 0;
}

static void print_usage(const char *prog) {
    printf("Usage: %s [OPTIONS]\n"
           "\n"
           "MacBook-style 0-nit OLED screen blackout daemon for KDE Plasma 6 Wayland.\n"
           "\n"
           "Options:\n"
           "  -o, --output NAME     KWin output name (default: eDP-1, or $KDE_OLED_OUTPUT)\n"
           "  -i, --icc PATH        Path to zero-VCGT black.icc (or $KDE_OLED_ICC)\n"
           "  -r, --restore SOURCE  Color profile source on wake: sRGB or EDID (default: sRGB)\n"
           "  -V, --version         Print version and exit\n"
           "  -h, --help            Show this help and exit\n",
           prog);
}

int main(int argc, char **argv) {
    const char *cli_icc = NULL;

    const char *env_out = getenv("KDE_OLED_OUTPUT");
    if (env_out && env_out[0]) g_output_name = env_out;

    const char *env_res = getenv("KDE_OLED_RESTORE");
    if (env_res && env_res[0]) g_restore_src = env_res;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "-o") == 0 || strcmp(argv[i], "--output") == 0) && i + 1 < argc) {
            g_output_name = argv[++i];
        } else if ((strcmp(argv[i], "-i") == 0 || strcmp(argv[i], "--icc") == 0) && i + 1 < argc) {
            cli_icc = argv[++i];
        } else if ((strcmp(argv[i], "-r") == 0 || strcmp(argv[i], "--restore") == 0) && i + 1 < argc) {
            g_restore_src = argv[++i];
        } else if (strcmp(argv[i], "-V") == 0 || strcmp(argv[i], "--version") == 0) {
            printf("kde-oled-zero-brightness %s\n", VERSION);
            return 0;
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 2;
        }
    }

    char icc_path[PATH_MAX];
    if (!resolve_icc_path(cli_icc, icc_path, sizeof(icc_path))) {
        fprintf(stderr, "black.icc not found. Install via 'make install' or pass --icc <path>.\n");
        return 1;
    }

    int written = snprintf(g_icc_arg, sizeof(g_icc_arg),
                           "output.%s.iccprofile.%s", g_output_name, icc_path);
    if (written < 0 || (size_t)written >= sizeof(g_icc_arg)) {
        fprintf(stderr, "ICC path too long\n");
        return 1;
    }

    struct sigaction sa = {0};
    sa.sa_handler = on_signal;
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);

    sd_bus *bus = NULL;
    int r = sd_bus_open_user(&bus);
    if (r < 0) {
        fprintf(stderr, "sd_bus_open_user failed: %s\n", strerror(-r));
        return 1;
    }

    /* Safety check on startup: never leave panel stuck black if brightness > 0 */
    int32_t cur = 1;
    if (get_brightness(bus, "display0", &cur) < 0 || cur > 0) {
        run_kscreen(false);
    }

    sd_bus_slot *slot = NULL;
    r = sd_bus_match_signal(bus, &slot, DEST, PATH, IFACE,
                            "BrightnessChanged", on_brightness_changed, bus);
    if (r < 0) {
        fprintf(stderr, "sd_bus_match_signal failed: %s\n", strerror(-r));
        sd_bus_unref(bus);
        return 1;
    }

    while (g_running) {
        r = sd_bus_process(bus, NULL);
        if (r < 0) {
            if (r == -EINTR) continue;
            fprintf(stderr, "sd_bus_process failed: %s\n", strerror(-r));
            break;
        }
        if (r > 0) continue;

        r = sd_bus_wait(bus, UINT64_MAX);
        if (r < 0 && r != -EINTR) {
            fprintf(stderr, "sd_bus_wait failed: %s\n", strerror(-r));
            break;
        }
    }

    if (g_blacked_out) {
        run_kscreen(false);
    }
    sd_bus_slot_unref(slot);
    sd_bus_unref(bus);
    return 0;
}
