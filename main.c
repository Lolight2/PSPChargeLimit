#include <pspkernel.h>
#include <pspinit.h>
#include <pspiofilemgr.h>
#include <psppower.h>
#include <psprtc.h>
#include <systemctrl.h>

#include <string.h>

#include "charge_logic.h"

/* Keep the original module and file names for in-place upgrades. */
PSP_MODULE_INFO("GoChargeLimit", PSP_MODULE_KERNEL | PSP_MODULE_SINGLE_LOAD |
                 PSP_MODULE_SINGLE_START, 1, 2);

#define PLUGIN_VERSION "1.2.0-rc1"
#define PSP_660_VERSION 0x06060010
#define PSP_661_VERSION 0x06060110
#define DEFAULT_DIR "/seplugins/gochargelimit/"
#define CONFIG_FILE "gochargelimit.ini"
#define LOG_FILE "gochargelimit.log"
#define PATH_CAP 256
#define CONFIG_CAP 1024
#define LOG_MAX_BYTES (32 * 1024)
#define START_DELAY_SECONDS 10
#define DEFAULT_POLL_SECONDS 30

typedef int (*PowerGateFunction)(void);

static volatile int g_stop_requested;
static SceUID g_worker_id = -1;
static PowerGateFunction g_forbid_charging;
static PowerGateFunction g_permit_charging;
static ChargeState g_state;
static int g_logging;
static int g_model;
static unsigned int g_firmware;
static char g_path[PATH_CAP];
static unsigned int g_dir_length;

static int supported_model(int model)
{
    switch (model) {
    case PSP_1000:
    case PSP_2000:
    case PSP_3000: /* 03g, 04g, 07g and 09g are PSP-3000 revisions. */
    case PSP_4000:
    case PSP_7000:
    case PSP_9000:
    case PSP_GO:
    case PSP_STREET:
        return 1;
    default:
        return 0;
    }
}

/* Build the prefix at runtime. PRO can rewrite aligned ms0 literals. */
static void set_volume(int internal)
{
    g_path[0] = internal ? 'e' : 'm';
    g_path[1] = internal ? 'f' : 's';
    g_path[2] = '0';
    g_path[3] = ':';
}

/* The loader owns argp. Retain the directory before starting the worker.
   A missing argument uses the original installation path. No I/O here. */
static int remember_directory(SceSize size, const char *path)
{
    unsigned int n = 0, slash = 0, i;
    int internal = g_model == PSP_GO;
    if (path == 0 || !size || !*path) {
        set_volume(internal);
        for (i = 0; i < sizeof(DEFAULT_DIR); ++i) g_path[4 + i] = DEFAULT_DIR[i];
        g_dir_length = 4 + sizeof(DEFAULT_DIR) - 1;
        return 1;
    }
    if (size < 6 || path[2] != '0' || path[3] != ':' || path[4] != '/') return 0;
    if ((path[0] == 'e' || path[0] == 'E') && (path[1] == 'f' || path[1] == 'F')) {
        if (!internal) return 0;
    } else if (!((path[0] == 'm' || path[0] == 'M') && (path[1] == 's' || path[1] == 'S'))) {
        return 0;
    }
    for (n = 4; n < size && n < PATH_CAP && path[n]; ++n) {
        if (path[n] == ':' || path[n] == '\\') return 0;
        if (path[n] == '/') {
            if (n > 4 && (n == slash + 1 ||
                (n == slash + 2 && path[slash + 1] == '.') ||
                (n == slash + 3 && path[slash + 1] == '.' && path[slash + 2] == '.')))
                return 0;
            slash = n;
        }
    }
    if (n == PATH_CAP || slash + 1 >= n || slash + 1 + sizeof(CONFIG_FILE) > PATH_CAP) return 0;
    set_volume(internal);
    for (i = 4; i <= slash; ++i) g_path[i] = path[i];
    g_dir_length = slash + 1;
    g_path[g_dir_length] = 0;
    return 1;
}

static int select_config(SceIoStat *info)
{
    int rc;
    strcpy(g_path + g_dir_length, CONFIG_FILE);
    rc = sceIoGetstat(g_path, info);
    /* Only a genuinely missing internal INI permits fallback. */
    if (g_model == PSP_GO && (unsigned int)rc == 0x80010002U) {
        set_volume(0);
        rc = sceIoGetstat(g_path, info);
    }
    return rc >= 0 && !(info->st_attr & FIO_SO_IFDIR) &&
           info->st_size > 0 && info->st_size <= CONFIG_CAP;
}

static void append_int(char *out, int size, int *used, int value)
{
    char temp[16];
    int count = 0;
    unsigned int magnitude;
    if (value < 0) {
        if (*used + 1 < size) out[(*used)++] = '-';
        magnitude = 0U - (unsigned int)value;
    } else {
        magnitude = (unsigned int)value;
    }
    do {
        temp[count++] = (char)('0' + (magnitude % 10U));
        magnitude /= 10U;
    } while (magnitude != 0U && count < (int)sizeof(temp));
    while (count > 0 && *used + 1 < size) out[(*used)++] = temp[--count];
    out[*used] = 0;
}

static void append_text(char *out, int size, int *used, const char *text)
{
    while (text != 0 && *text != 0 && *used + 1 < size) {
        out[(*used)++] = *text++;
    }
    out[*used] = 0;
}

static void log_event(const char *event, const ChargeSample *sample, int result)
{
    char line[256];
    int used = 0;
    ScePspDateTime now;
    SceIoStat stat;
    SceUID fd;

    if (!g_logging) return;
    int rc = sceIoGetstat(g_path, &stat);
    if (rc < 0 && (unsigned int)rc != 0x80010002U) return;
    if (rc >= 0 && (stat.st_size < 0 || stat.st_size >= LOG_MAX_BYTES ||
                    (stat.st_attr & FIO_SO_IFDIR))) return;

    memset(line, 0, sizeof(line));
    if (sceRtcGetCurrentClockLocalTime(&now) >= 0) {
        append_int(line, sizeof(line), &used, now.year); append_text(line, sizeof(line), &used, "-");
        if (now.month < 10) append_text(line, sizeof(line), &used, "0");
        append_int(line, sizeof(line), &used, now.month); append_text(line, sizeof(line), &used, "-");
        if (now.day < 10) append_text(line, sizeof(line), &used, "0");
        append_int(line, sizeof(line), &used, now.day); append_text(line, sizeof(line), &used, " ");
        if (now.hour < 10) append_text(line, sizeof(line), &used, "0");
        append_int(line, sizeof(line), &used, now.hour); append_text(line, sizeof(line), &used, ":");
        if (now.minute < 10) append_text(line, sizeof(line), &used, "0");
        append_int(line, sizeof(line), &used, now.minute); append_text(line, sizeof(line), &used, ":");
        if (now.second < 10) append_text(line, sizeof(line), &used, "0");
        append_int(line, sizeof(line), &used, now.second); append_text(line, sizeof(line), &used, " ");
    }
    append_text(line, sizeof(line), &used, event);
    if (sample != 0) {
        append_text(line, sizeof(line), &used, " percent=");
        append_int(line, sizeof(line), &used, sample->percent);
        append_text(line, sizeof(line), &used, " voltage_mv=");
        append_int(line, sizeof(line), &used, sample->voltage_mv);
        append_text(line, sizeof(line), &used, " online=");
        append_int(line, sizeof(line), &used, sample->power_online);
        append_text(line, sizeof(line), &used, " charging=");
        append_int(line, sizeof(line), &used, sample->charging);
    }
    append_text(line, sizeof(line), &used, " result=");
    append_int(line, sizeof(line), &used, result);
    append_text(line, sizeof(line), &used, "\r\n");

    if (rc >= 0 && stat.st_size > LOG_MAX_BYTES - used) return;
    fd = sceIoOpen(g_path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
    if (fd >= 0) {
        sceIoWrite(fd, line, used);
        sceIoClose(fd);
    }
}

static void log_config(const ChargeConfig *config)
{
    char event[160];
    int used = 0;

    memset(event, 0, sizeof(event));
    append_text(event, sizeof(event), &used, "PSP Charge Limit " PLUGIN_VERSION " model=");
    append_int(event, sizeof(event), &used, g_model);
    append_text(event, sizeof(event), &used, g_firmware == PSP_661_VERSION ?
                " fw=6.61 limit_percent=" : " fw=6.60 limit_percent=");
    append_int(event, sizeof(event), &used, config->limit_percent);
    append_text(event, sizeof(event), &used, " stop_voltage_mv=");
    append_int(event, sizeof(event), &used, config->stop_voltage_mv);
    append_text(event, sizeof(event), &used, " resume_percent=");
    append_int(event, sizeof(event), &used, config->resume_percent);
    append_text(event, sizeof(event), &used, " resume_voltage_mv=");
    append_int(event, sizeof(event), &used, config->resume_voltage_mv);
    log_event(event, 0, 0);
}

static int parse_decimal(const char *text, int *value)
{
    int result = 0;
    int digits = 0;
    while (*text == ' ' || *text == '\t') text++;
    while (*text >= '0' && *text <= '9') {
        if (result > 100000) return 0;
        result = result * 10 + (*text++ - '0');
        digits++;
    }
    while (*text == ' ' || *text == '\t' || *text == '\r') text++;
    if (digits == 0 || (*text != 0 && *text != '\n' && *text != '#' && *text != ';')) return 0;
    *value = result;
    return 1;
}

static int read_config(ChargeConfig *config, int *poll_seconds)
{
    char data[CONFIG_CAP + 1];
    SceIoStat info;
    SceUID fd;
    int length = 0, rc, seen = 0, logging = 0;
    char *line;

    if (!select_config(&info)) return 0;
    fd = sceIoOpen(g_path, PSP_O_RDONLY, 0);
    if (fd < 0) return 0;
    do {
        rc = sceIoRead(fd, data + length, (int)sizeof(data) - length);
        if (rc <= 0) break;
        length += rc;
    } while (length < (int)sizeof(data));
    if (sceIoClose(fd) < 0 || rc != 0 || length != info.st_size) return 0;
    for (int i = 0; i < length; ++i) {
        if (!data[i]) return 0;
        if (data[i] == '\r' && i + 1 < length && data[i + 1] != '\n') return 0;
    }
    data[length] = 0;

    config->limit_percent = config->resume_percent = 0;
    config->confirmation_samples = 2;
    *poll_seconds = DEFAULT_POLL_SECONDS;
    line = data;
    if (length >= 3 && (unsigned char)line[0] == 0xef &&
        (unsigned char)line[1] == 0xbb && (unsigned char)line[2] == 0xbf)
        line += 3;
    while (*line != 0) {
        char *next = strchr(line, '\n');
        if (next != 0) *next = 0;
        while (*line == ' ' || *line == '\t') line++;
        if (*line && *line != '\r' && *line != '#' && *line != ';') {
            char *equals = strchr(line, '=');
            char *end;
            int value, field;
            if (equals == 0 || !parse_decimal(equals + 1, &value)) return 0;
            end = equals;
            while (end > line && (end[-1] == ' ' || end[-1] == '\t')) --end;
            *end = 0;
            if (!strcmp(line, "limit_percent")) { config->limit_percent = value; field = 1; }
            else if (!strcmp(line, "resume_percent")) { config->resume_percent = value; field = 2; }
            else if (!strcmp(line, "confirmation_samples")) { config->confirmation_samples = value; field = 4; }
            else if (!strcmp(line, "poll_seconds")) { *poll_seconds = value; field = 8; }
            else if (!strcmp(line, "logging")) { logging = value; field = 16; }
            else return 0;
            if (seen & field) return 0;
            seen |= field;
        }
        if (next == 0) break;
        line = next + 1;
    }

    if ((seen & 3) != 3 || (logging != 0 && logging != 1) ||
        *poll_seconds < 10 || *poll_seconds > 300) return 0;
    config->stop_voltage_mv = charge_percent_to_voltage_mv(config->limit_percent);
    config->resume_voltage_mv = charge_percent_to_voltage_mv(config->resume_percent);
    if (!charge_config_is_safe(config)) return 0;
    /* Only valid, explicitly opted-in configurations can create a log. */
    strcpy(g_path + g_dir_length, LOG_FILE);
    g_logging = logging;
    return 1;
}

static int resolve_functions(void)
{
    g_forbid_charging = (PowerGateFunction)sctrlHENFindFunction(
        "scePower_Service", "scePower_driver", 0x166922EC);
    g_permit_charging = (PowerGateFunction)sctrlHENFindFunction(
        "scePower_Service", "scePower_driver", 0xDD3D4DAC);
    return g_forbid_charging != 0 && g_permit_charging != 0 &&
           g_forbid_charging != g_permit_charging;
}

static int sample_battery(ChargeSample *sample)
{
    sample->battery_exists = scePowerIsBatteryExist();
    sample->power_online = scePowerIsPowerOnline();
    sample->charging = scePowerIsBatteryCharging();
    sample->percent = scePowerGetBatteryLifePercent();
    sample->voltage_mv = scePowerGetBatteryVolt();
    return charge_sample_is_valid(sample);
}

static void interruptible_delay_seconds(int seconds)
{
    int elapsed;
    for (elapsed = 0; elapsed < seconds && !g_stop_requested; ++elapsed) {
        sceKernelDelayThread(1000U * 1000U);
    }
}

/* One successful forbid acquires exactly one firmware hold. Only a
   successful permit releases it. Never undo someone else's hold. */
static int restore_charging(const char *event, const ChargeSample *sample)
{
    int rc;
    if (!g_state.owns_forbid || !g_permit_charging) return 1;
    rc = g_permit_charging();
    charge_logic_commit(&g_state, CHARGE_ACTION_PERMIT, rc >= 0);
    log_event(rc < 0 ? "resume request failed" : event, sample, rc);
    return rc >= 0;
}

static int worker_thread(SceSize args, void *argp)
{
    ChargeConfig config;
    ChargeSample sample;
    int poll_seconds;
    int initial_samples = 0, invalid_samples = 0, previous_online = -1;
    const char *observe = 0;
    (void)args;
    (void)argp;

    interruptible_delay_seconds(START_DELAY_SECONDS);
    if (g_stop_requested || !read_config(&config, &poll_seconds)) return 0;
    log_config(&config);
    if (!resolve_functions()) {
        log_event("disabled: charging functions unavailable", 0, -2);
        return 0;
    }

    while (!g_stop_requested) {
        int valid = sample_battery(&sample);
        /* Feed invalid readings through the filter too. A gap must break
           the sequence of consecutive high or low measurements. */
        ChargeAction action = charge_logic_step(&config, &sample, &g_state);
        if (g_stop_requested) break;
        if (!valid) {
            if (++invalid_samples >= 3) {
                log_event("disabled: invalid battery readings", &sample, -3);
                while (!g_stop_requested &&
                       !restore_charging("released after invalid readings", 0))
                    interruptible_delay_seconds(poll_seconds);
                break;
            }
        } else {
            invalid_samples = 0;
            /* One follow-up confirms monitoring below the threshold. */
            if (observe) log_event(observe, &sample, 0);
            else if (!initial_samples) log_event("initial sample", &sample, 0);
            else if (sample.power_online != previous_online) log_event("power changed", &sample, 0);
            else if (initial_samples == 2) log_event("follow-up sample", &sample, 0);
            if (initial_samples < 3) ++initial_samples;
            observe = 0;
            previous_online = sample.power_online;
            if (action == CHARGE_ACTION_FORBID && !g_stop_requested) {
                int rc = g_forbid_charging();
                charge_logic_commit(&g_state, action, rc >= 0);
                log_event(rc < 0 ? "pause request failed" : "pause requested", &sample, rc);
                if (rc >= 0) observe = "after pause";
            } else if (action == CHARGE_ACTION_PERMIT) {
                if (restore_charging("resume requested", &sample)) observe = "after resume";
            }
        }
        interruptible_delay_seconds(poll_seconds);
    }
    restore_charging("released on stop", 0);
    return 0;
}

int module_start(SceSize args, void *argp)
{
    int result;
    g_model = sceKernelGetModel();
    g_firmware = sceKernelDevkitVersion();
    if (sceKernelInitKeyConfig() != PSP_INIT_KEYCONFIG_VSH ||
        !supported_model(g_model) ||
        (g_firmware != PSP_660_VERSION && g_firmware != PSP_661_VERSION) ||
        !remember_directory(args, (const char *)argp)) return 1;
    g_stop_requested = 0;
    g_forbid_charging = 0;
    g_permit_charging = 0;
    g_logging = 0;
    memset(&g_state, 0, sizeof(g_state));
    g_worker_id = sceKernelCreateThread("GoChargeLimitWorker", worker_thread,
                                        0x40, 0x1800, 0, 0);
    if (g_worker_id < 0) return 1;
    result = sceKernelStartThread(g_worker_id, 0, 0);
    if (result < 0) {
        sceKernelDeleteThread(g_worker_id);
        g_worker_id = -1;
        return 1;
    }
    return 0;
}

int module_stop(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    g_stop_requested = 1;
    if (g_worker_id >= 0) {
        sceKernelWaitThreadEnd(g_worker_id, 0);
        sceKernelDeleteThread(g_worker_id);
        g_worker_id = -1;
    }
    /* Normally the worker restores charging before it exits. This is the
       final fail-open guard in case it never reached that cleanup path. */
    restore_charging("released by stop fallback", 0);
    return 0;
}
