// pspfetch: neofetch/fastfetch-style system info screen for PSP.
// User-mode only. Needs a CFW/HEN (for kuKernelGetModel via KUBridge).

#include <pspkernel.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <psppower.h>
#include <pspsysmem.h>
#include <pspiofilemgr.h>
#include <pspctrl.h>
#include <psprtc.h>
#include <pspwlan.h>
#include <psputility.h>
#include <kubridge.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

PSP_MODULE_INFO("pspfetch", 0, VERSION_MAJOR, VERSION_MINOR); // set by CMake from version.txt
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);
PSP_HEAP_SIZE_KB(256); // keep user RAM free so the "Memory" line is meaningful

#define COLS   68 // pspDebugScreen: 480 / 7 px
#define INFO_X 29

// pspDebugScreen colors are 0xAABBGGRR.
#define C_LOGO   0xFFFFC000 // PlayStation blue
#define C_ACCENT 0xFF00C8FF // amber
#define C_TEXT   0xFFFFFFFF
#define C_DIM    0xFF909090

static const char *logo[] = {
    " ________________________ ",
    "/      .------------.    \\",
    "|  ^   |            | /\\ |",
    "| < >  |    PSP     |[] O|",
    "|  v   |            | X  |",
    "| (o)  '------------'    |",
    "\\________________________/",
};

// Layout of the struct filled by sceIoDevctl("ms0:", 0x02425818, ...).
typedef struct {
    u32 maxClusters;
    u32 freeClusters;
    u32 maxSectors;
    u32 sectorSize;
    u32 sectorCount; // sectors per cluster
} MsInfo;

static int row;

// Print "label: value" on the next info row, padded so stale text is overwritten.
static void info(const char *label, const char *fmt, ...) {
    char val[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(val, sizeof val, fmt, ap);
    va_end(ap);

    pspDebugScreenSetXY(INFO_X, row++);
    pspDebugScreenSetTextColor(C_ACCENT);
    pspDebugScreenPrintf("%s", label);
    pspDebugScreenSetTextColor(C_TEXT);
    pspDebugScreenPrintf(": %-*s", COLS - 1 - INFO_X - (int)strlen(label) - 2, val);
}

static const char *model_name(int m) {
    switch (m) {
    case 0:  return "PSP-1000";
    case 1:  return "PSP-2000";
    case 4:  return "PSP go (N1000)";
    case 10: return "PSP Street (E1000)";
    default: return "PSP-3000"; // 03g, 04g, 07g, 09g
    }
}

static void draw(const char *nick, int model) {
    row = 1;

    pspDebugScreenSetTextColor(C_LOGO);
    for (int i = 0; i < (int)(sizeof logo / sizeof *logo); i++) {
        pspDebugScreenSetXY(1, 2 + i);
        pspDebugScreenPrintf("%s", logo[i]);
    }

    // Title: nick@model
    char title[64];
    snprintf(title, sizeof title, "%s@%s", nick, model_name(model));
    pspDebugScreenSetXY(INFO_X, row++);
    pspDebugScreenSetTextColor(C_ACCENT);
    pspDebugScreenPrintf("%-*s", COLS - 1 - INFO_X, title);
    pspDebugScreenSetXY(INFO_X, row++);
    pspDebugScreenSetTextColor(C_DIM);
    for (size_t i = 0; i < strlen(title); i++) pspDebugScreenPrintf("-");

    u32 fw = sceKernelDevkitVersion(); // 0x06060110 = 6.61
    info("OS", "PSP System Software %x.%x%x",
         (fw >> 24) & 0xF, (fw >> 16) & 0xF, (fw >> 8) & 0xF);
    info("Host", "%s (%02dg)", model_name(model), model + 1);

    u32 up = (u32)(sceKernelGetSystemTimeWide() / 1000000);
    info("Uptime", "%luh %lum %lus", up / 3600, up / 60 % 60, up % 60);

    info("CPU", "Allegrex MIPS32 @ %d MHz", scePowerGetCpuClockFrequency());
    info("GPU", "Graphics Engine @ %d MHz", scePowerGetBusClockFrequency());
    info("Display", "480x272 LCD");

    u32 kb = sceKernelTotalFreeMemSize() / 1024;
    info("Memory", "%lu.%lu MiB free (%d MiB total)",
         kb / 1024, kb % 1024 * 10 / 1024, model == 0 ? 32 : 64);

    MsInfo ms = {0};
    MsInfo *p = &ms; // devctl expects a pointer to the pointer
    if (sceIoDevctl("ms0:", 0x02425818, &p, sizeof(p), NULL, 0) >= 0 && ms.maxClusters) {
        u64 cl = (u64)ms.sectorSize * ms.sectorCount;
        u32 total = (u32)(ms.maxClusters * cl >> 20); // MiB
        u32 used = total - (u32)(ms.freeClusters * cl >> 20);
        info("Disk (ms0)", "%lu.%lu / %lu.%lu GiB (%lu%%)",
             used / 1024, used % 1024 * 10 / 1024,
             total / 1024, total % 1024 * 10 / 1024, used * 100 / total);
    } else {
        info("Disk (ms0)", "not inserted");
    }

    if (scePowerIsBatteryExist()) {
        int life = scePowerGetBatteryLifeTime(); // minutes, negative while charging/unknown
        info("Battery", "%d%%%s%s", scePowerGetBatteryLifePercent(),
             scePowerIsPowerOnline() ? " [AC]" : "",
             scePowerIsBatteryCharging() ? " charging" : "");
        // Each reading may fail (negative error code, e.g. PPSSPP lacks the voltage call).
        char pw[48] = "";
        int n = 0, mv = scePowerGetBatteryVolt(), temp = scePowerGetBatteryTemp();
        if (mv > 0) n += snprintf(pw + n, sizeof pw - n, "%d.%02d V  ", mv / 1000, mv % 1000 / 10);
        if (temp >= 0) n += snprintf(pw + n, sizeof pw - n, "%d C  ", temp);
        if (life > 0) snprintf(pw + n, sizeof pw - n, "%dh %02dm left", life / 60, life % 60);
        info("Power", "%s", pw[0] ? pw : "n/a");
    } else {
        info("Battery", "none (AC only)");
        info("Power", "-");
    }

    u8 mac[8] = {0};
    sceWlanGetEtherAddr(mac);
    info("WLAN", "switch %s", sceWlanGetSwitchState() ? "on" : "off");
    info("MAC", "%02X:%02X:%02X:%02X:%02X:%02X",
         mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    ScePspDateTime t;
    sceRtcGetCurrentClockLocalTime(&t);
    info("Time", "%04d-%02d-%02d %02d:%02d:%02d",
         t.year, t.month, t.day, t.hour, t.minute, t.second);

    // neofetch-style color blocks: normal and bright palettes
    static const u32 pal[2][8] = {
        {0xFF000000, 0xFF0000AA, 0xFF00AA00, 0xFF00AAAA, 0xFFAA0000, 0xFFAA00AA, 0xFFAAAA00, 0xFFAAAAAA},
        {0xFF555555, 0xFF5555FF, 0xFF55FF55, 0xFF55FFFF, 0xFFFF5555, 0xFFFF55FF, 0xFFFFFF55, 0xFFFFFFFF},
    };
    row++;
    for (int r = 0; r < 2; r++) {
        pspDebugScreenSetXY(INFO_X, row++);
        for (int c = 0; c < 8; c++) {
            pspDebugScreenSetBackColor(pal[r][c]);
            pspDebugScreenPrintf("   ");
        }
        pspDebugScreenSetBackColor(0xFF000000);
    }

    pspDebugScreenSetXY(1, 32);
    pspDebugScreenSetTextColor(C_DIM);
    pspDebugScreenPrintf("pspfetch v%s    X / HOME: exit    refreshes every second", PSPFETCH_VERSION);
}

static int exit_cb(int a, int b, void *c) {
    sceKernelExitGame();
    return 0;
}

static int cb_thread(SceSize args, void *argp) {
    sceKernelRegisterExitCallback(sceKernelCreateCallback("exit_cb", exit_cb, NULL));
    sceKernelSleepThreadCB();
    return 0;
}

int main(void) {
    SceUID th = sceKernelCreateThread("cb_thread", cb_thread, 0x11, 0xFA0, 0, NULL);
    if (th >= 0) sceKernelStartThread(th, 0, NULL);

    pspDebugScreenInit();

    char nick[128] = "user";
    sceUtilityGetSystemParamString(PSP_SYSTEMPARAM_ID_STRING_NICKNAME, nick, sizeof nick);
    nick[20] = '\0'; // keep the title on one line
    int model = kuKernelGetModel();

    SceCtrlData pad;
    sceCtrlPeekBufferPositive(&pad, 1);
    u32 prev = pad.Buttons; // X may still be held from launching in the XMB

    for (int frame = 0;; frame++) {
        if (frame % 60 == 0) draw(nick, model);
        sceDisplayWaitVblankStart();
        sceCtrlPeekBufferPositive(&pad, 1);
        if ((pad.Buttons & ~prev) & PSP_CTRL_CROSS) break;
        prev = pad.Buttons;
    }

    sceKernelExitGame();
    return 0;
}
