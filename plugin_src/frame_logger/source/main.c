// rec_toast: toast "recording started/stopped" on a configurable button combo.
// Config: /data/GoldHEN/rec_toast.ini (created with defaults on first run)

#include <Common.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include <orbis/SystemService.h>
#include <orbis/Sysmodule.h>
#include <time.h>
#include "plugin_common.h"

#define PLUGIN_NAME "rec_toast"
#define CONFIG_PATH "/data/GoldHEN/rec_toast.ini"
#define POLL_MS 50

attr_public const char *g_pluginName = PLUGIN_NAME;
attr_public const char *g_pluginDesc = "Recording toast on configurable button combo.";
attr_public const char *g_pluginAuth = "psihovanniu";
attr_public u32 g_pluginVersion = 0x00000200;

static bool g_Running = false;
static bool g_Recording = false;

static uint32_t g_ComboMask = 0;
static int g_HoldPolls = 6;
static char g_TextStart[96] = "● Идёт запись экрана";
static char g_TextStop[96] = "■ Запись остановлена";

typedef struct { const char *name; uint32_t mask; } BtnName;
static const BtnName g_Buttons[] = {
    {"L1", ORBIS_PAD_BUTTON_L1},
    {"R1", ORBIS_PAD_BUTTON_R1},
    {"L2", ORBIS_PAD_BUTTON_L2},
    {"R2", ORBIS_PAD_BUTTON_R2},
    {"L3", ORBIS_PAD_BUTTON_L3},
    {"R3", ORBIS_PAD_BUTTON_R3},
    {"CROSS", ORBIS_PAD_BUTTON_CROSS},
    {"CIRCLE", ORBIS_PAD_BUTTON_CIRCLE},
    {"SQUARE", ORBIS_PAD_BUTTON_SQUARE},
    {"TRIANGLE", ORBIS_PAD_BUTTON_TRIANGLE},
    {"UP", ORBIS_PAD_BUTTON_UP},
    {"DOWN", ORBIS_PAD_BUTTON_DOWN},
    {"LEFT", ORBIS_PAD_BUTTON_LEFT},
    {"RIGHT", ORBIS_PAD_BUTTON_RIGHT},
    {"OPTIONS", ORBIS_PAD_BUTTON_OPTIONS},
    {"TOUCHPAD", ORBIS_PAD_BUTTON_TOUCH_PAD},
};

static uint32_t parse_combo(const char *s)
{
    char buf[128];
    uint32_t mask = 0;
    strncpy(buf, s, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = 0;
    for (char *p = buf; *p; p++)
        *p = (char)toupper((unsigned char)*p);
    char *save = NULL;
    for (char *tok = strtok_r(buf, "+", &save); tok; tok = strtok_r(NULL, "+", &save))
    {
        while (*tok == ' ') tok++;
        size_t n = strlen(tok);
        while (n > 0 && tok[n - 1] == ' ') tok[--n] = 0;
        for (size_t i = 0; i < sizeof(g_Buttons) / sizeof(g_Buttons[0]); i++)
        {
            if (strcmp(tok, g_Buttons[i].name) == 0)
            {
                mask |= g_Buttons[i].mask;
                break;
            }
        }
    }
    return mask;
}

static void write_default_config(void)
{
    FILE *f = fopen(CONFIG_PATH, "w");
    if (!f) return;
    fputs("combo=L1+R1+L3+R3\n", f);
    fputs("hold_ms=300\n", f);
    fputs("text_start=● Идёт запись экрана\n", f);
    fputs("text_stop=■ Запись остановлена\n", f);
    fclose(f);
}

static void load_config(void)
{
    g_ComboMask = parse_combo("L1+R1+L3+R3");
    FILE *f = fopen(CONFIG_PATH, "r");
    if (!f)
    {
        write_default_config();
        return;
    }
    char line[256];
    while (fgets(line, sizeof(line), f))
    {
        size_t n = strlen(line);
        while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        const char *key = line;
        const char *val = eq + 1;
        if (strcmp(key, "combo") == 0)
        {
            uint32_t m = parse_combo(val);
            if (m) g_ComboMask = m;
        }
        else if (strcmp(key, "hold_ms") == 0)
        {
            int ms = atoi(val);
            if (ms < POLL_MS) ms = POLL_MS;
            g_HoldPolls = ms / POLL_MS;
        }
        else if (strcmp(key, "text_start") == 0 && val[0])
        {
            strncpy(g_TextStart, val, sizeof(g_TextStart) - 1);
            g_TextStart[sizeof(g_TextStart) - 1] = 0;
        }
        else if (strcmp(key, "text_stop") == 0 && val[0])
        {
            strncpy(g_TextStop, val, sizeof(g_TextStop) - 1);
            g_TextStop[sizeof(g_TextStop) - 1] = 0;
        }
    }
    fclose(f);
}

static int32_t GetHandle(void)
{
    int32_t padHandle = 0;
    int32_t userID = 0;
    OrbisUserServiceInitializeParams param;
    param.priority = ORBIS_KERNEL_PRIO_FIFO_LOWEST;
    sceUserServiceInitialize(&param);
    sceUserServiceGetInitialUser(&userID);
    if ((padHandle = scePadOpen(userID, 0, 0, 0)) == ORBIS_PAD_ERROR_ALREADY_OPENED)
    {
        padHandle = scePadGetHandle(userID, 0, 0);
    }
    else if ((padHandle = scePadOpen(userID, 0, 0, 0)) < 0)
    {
        final_printf("scePadOpen: return 0x%08x\n", padHandle);
        padHandle = 0;
    }
    return padHandle;
}

static void *rec_toast_thread(void *args)
{
    sleep(10);
    load_config();
    if (scePadInit() < 0)
    {
        NotifyStatic(TEX_ICON_SYSTEM, "rec_toast: pad init failed");
        g_Running = false;
        scePthreadExit(NULL);
        return NULL;
    }

    int32_t padHandle = 0;
    int held = 0;
    bool latched = false;
    OrbisPadData pData;

    while (g_Running)
    {
        if (padHandle <= 0)
        {
            padHandle = GetHandle();
        }
        if (padHandle > 0 && scePadReadState(padHandle, &pData) == 0 && pData.connected)
        {
            if ((pData.buttons & g_ComboMask) == g_ComboMask)
            {
                held++;
                if (held >= g_HoldPolls && !latched)
                {
                    latched = true;
                    g_Recording = !g_Recording;
                    Notify(TEX_ICON_SYSTEM, "%s", g_Recording ? g_TextStart : g_TextStop);
                }
            }
            else
            {
                held = 0;
                latched = false;
            }
        }
        sceKernelUsleep(POLL_MS * 1000);
    }
    scePthreadExit(NULL);
    return NULL;
}

s32 attr_public plugin_load(s32 argc, const char *argv[])
{
    final_printf("[GoldHEN] <%s\\Ver.0x%08x> %s\n", g_pluginName, g_pluginVersion, __func__);
    boot_ver();
    g_Running = true;
    OrbisPthread thread;
    scePthreadCreate(&thread, NULL, rec_toast_thread, NULL, "rec_toast_thread");
    NotifyStatic(TEX_ICON_SYSTEM, "rec_toast loaded");
    return 0;
}

s32 attr_public plugin_unload(s32 argc, const char *argv[])
{
    final_printf("[GoldHEN] <%s\\Ver.0x%08x> %s\n", g_pluginName, g_pluginVersion, __func__);
    g_Running = false;
    return 0;
}

s32 attr_module_hidden module_start(s64 argc, const void *args)
{
    return 0;
}

s32 attr_module_hidden module_stop(s64 argc, const void *args)
{
    return 0;
}
