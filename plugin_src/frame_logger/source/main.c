// rec_toast: toast "recording started/stopped" on button combo.
// Combo: hold L1+R1+L3+R3 for ~0.3s.

#include <Common.h>
#include <stdbool.h>
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include <orbis/SystemService.h>
#include <orbis/Sysmodule.h>
#include <time.h>
#include "plugin_common.h"

#define PLUGIN_NAME "rec_toast"
#define COMBO_MASK (ORBIS_PAD_BUTTON_L1 | ORBIS_PAD_BUTTON_R1 | \
                    ORBIS_PAD_BUTTON_L3 | ORBIS_PAD_BUTTON_R3)
#define POLL_US 50000   // 50 ms
#define HOLD_POLLS 6    // 6 * 50 ms = 0.3 s

attr_public const char *g_pluginName = PLUGIN_NAME;
attr_public const char *g_pluginDesc = "Recording toast on button combo.";
attr_public const char *g_pluginAuth = "psihovanniu";
attr_public u32 g_pluginVersion = 0x00000100; // 1.00

static bool g_Running = false;
static bool g_Recording = false;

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
    sleep(10); // let the game initialize its pad first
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
            if ((pData.buttons & COMBO_MASK) == COMBO_MASK)
            {
                held++;
                if (held >= HOLD_POLLS && !latched)
                {
                    latched = true;
                    g_Recording = !g_Recording;
                    if (g_Recording)
                        NotifyStatic(TEX_ICON_SYSTEM, "● Идёт запись экрана");
                    else
                        NotifyStatic(TEX_ICON_SYSTEM, "■ Запись остановлена");
                }
            }
            else
            {
                held = 0;
                latched = false;
            }
        }
        sceKernelUsleep(POLL_US);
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
    NotifyStatic(TEX_ICON_SYSTEM, "rec_toast: L1+R1+L3+R3");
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
