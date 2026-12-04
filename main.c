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
#include <systemctrl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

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
static char packages[48]; // scanned once at startup: directory walks are slow on a memory stick
static char plugins[48];
static char wifi[4][48]; // first saved network profiles: "SSID [security]"
static int wifi_shown, wifi_total;
static char status[72]; // result of the last screenshot
static char cfw[40], board[48]; // detected once at startup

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

// Copy string `key` from a PARAM.SFO image. The data comes from files on the
// memory stick, so every offset is bounds-checked.
static int sfo_string(const char *sfo, u32 len, const char *key, char *out, u32 outlen) {
    u32 keys, data, count;
    if (len < 20 || memcmp(sfo, "\0PSF", 4)) return 0;
    memcpy(&keys, sfo + 8, 4);
    memcpy(&data, sfo + 12, 4);
    memcpy(&count, sfo + 16, 4);
    for (u32 i = 0; i < count && 20 + (i + 1) * 16 <= len; i++) {
        u16 koff;
        u32 dlen, doff;
        const char *e = sfo + 20 + i * 16; // key_off u16, fmt u16, len, max_len, data_off
        memcpy(&koff, e, 2);
        memcpy(&dlen, e + 4, 4);
        memcpy(&doff, e + 12, 4);
        if (keys >= len || koff >= len - keys || strncmp(sfo + keys + koff, key, len - keys - koff)) continue;
        if (data >= len || doff >= len - data || dlen > len - data - doff) return 0;
        if (dlen > outlen - 1) dlen = outlen - 1;
        memcpy(out, sfo + data + doff, dlen);
        out[dlen] = '\0';
        return 1;
    }
    return 0;
}

// CATEGORY of an EBOOT.PBP: "ME" is a PS1 game, "MG"/"EG" are PSP homebrew/games.
static int pbp_category(const char *path, char *out, u32 outlen) {
    u32 hdr[4]; // magic, version, PARAM.SFO offset, ICON0 offset
    char sfo[2048];
    int n = 0;
    SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) return 0;
    if (sceIoRead(fd, hdr, sizeof hdr) == sizeof hdr && hdr[0] == 0x50425000 && hdr[3] > hdr[2]) {
        u32 len = hdr[3] - hdr[2];
        sceIoLseek32(fd, hdr[2], PSP_SEEK_SET);
        n = sceIoRead(fd, sfo, len < sizeof sfo ? len : sizeof sfo);
    }
    sceIoClose(fd);
    return n > 0 && sfo_string(sfo, n, "CATEGORY", out, outlen);
}

static int is_iso(const char *name) {
    static const char *exts[] = {".iso", ".cso", ".zso", ".jso", ".dax"};
    const char *ext = strrchr(name, '.');
    for (int i = 0; ext && i < (int)(sizeof exts / sizeof *exts); i++)
        if (!strcasecmp(ext, exts[i])) return 1;
    return 0;
}

// Count ISO images in `path`, descending `depth` levels into category folders.
static int count_isos(const char *path, int depth) {
    int n = 0;
    SceIoDirent d;
    SceUID dir = sceIoDopen(path);
    if (dir < 0) return 0;
    memset(&d, 0, sizeof d); // Dread needs a zeroed dirent every call
    while (sceIoDread(dir, &d) > 0) {
        if (!FIO_S_ISDIR(d.d_stat.st_mode)) {
            n += is_iso(d.d_name);
        } else if (depth > 0 && d.d_name[0] != '.') {
            char sub[300];
            snprintf(sub, sizeof sub, "%s/%s", path, d.d_name);
            n += count_isos(sub, depth - 1);
        }
        memset(&d, 0, sizeof d);
    }
    sceIoDclose(dir);
    return n;
}

static void scan_packages(void) {
    int psp = 0, ps1 = 0;
    SceIoDirent d;
    SceUID dir = sceIoDopen("ms0:/PSP/GAME");
    if (dir >= 0) {
        memset(&d, 0, sizeof d);
        while (sceIoDread(dir, &d) > 0) {
            char path[300], cat[4];
            snprintf(path, sizeof path, "ms0:/PSP/GAME/%s/EBOOT.PBP", d.d_name);
            if (d.d_name[0] != '.' && FIO_S_ISDIR(d.d_stat.st_mode) && pbp_category(path, cat, sizeof cat)) {
                if (!strcmp(cat, "ME")) ps1++;
                else psp++;
            }
            memset(&d, 0, sizeof d);
        }
        sceIoDclose(dir);
    }
    snprintf(packages, sizeof packages, "%d PSP, %d PS1, %d ISO", psp, ps1, count_isos("ms0:/ISO", 1));
}

// Count plugin lines in ARK's plugins.txt ("vsh, ms0:/x.prx, on") or, when it
// is absent, PRO's vsh/game/pops.txt ("ms0:/x.prx 1"). The last field is the state.
static void scan_plugins(void) {
    static const char *ark[] = {"plugins.txt"}, *pro[] = {"vsh.txt", "game.txt", "pops.txt"};
    const char **files = pro, *cfw = "PRO";
    int nfiles = 3, on = 0, total = 0;
    SceIoStat st;
    if (sceIoGetstat("ms0:/SEPLUGINS/plugins.txt", &st) >= 0) files = ark, nfiles = 1, cfw = "ARK";

    for (int i = 0; i < nfiles; i++) {
        char path[64], buf[4096]; // shortcut: lines past 4 KiB are ignored, enough for typical lists
        snprintf(path, sizeof path, "ms0:/SEPLUGINS/%s", files[i]);
        SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
        if (fd < 0) continue;
        int len = sceIoRead(fd, buf, sizeof buf - 1);
        sceIoClose(fd);
        if (len <= 0) continue;
        buf[len] = '\0';
        for (char *line = strtok(buf, "\r\n"); line; line = strtok(NULL, "\r\n")) {
            char *end = line + strlen(line);
            while (*line == ' ' || *line == '\t') line++;
            while (end > line && (end[-1] == ' ' || end[-1] == '\t')) *--end = '\0';
            if (!*line || *line == '#' || *line == ';') continue;
            char *state = end;
            while (state > line && !strchr(" \t,", state[-1])) state--;
            total++;
            on += !strcmp(state, "1") || !strcasecmp(state, "on") ||
                  !strcasecmp(state, "enabled") || !strcasecmp(state, "true");
        }
    }
    if (total) snprintf(plugins, sizeof plugins, "%d enabled, %d total (%s)", on, total, cfw);
    else snprintf(plugins, sizeof plugins, "none");
}

// Saved network profiles (Settings > Network Settings). Shows why a network is
// rejected: the PSP only supports open, WEP and WPA/WPA2-PSK.
static void scan_wifi(void) {
    static const char *sec[] = {"open", "WEP-64", "WEP-128", "WPA"};
    for (int id = 1; id <= 10; id++) { // the PSP stores at most 10 profiles
        if (sceUtilityCheckNetParam(id) != 0) continue;
        wifi_total++;
        if (wifi_shown == (int)(sizeof wifi / sizeof *wifi)) continue;
        netData name = {0}, ssid = {0}, secure = {0};
        sceUtilityGetNetParam(id, PSP_NETPARAM_NAME, &name);
        sceUtilityGetNetParam(id, PSP_NETPARAM_SSID, &ssid);
        sceUtilityGetNetParam(id, PSP_NETPARAM_SECURE, &secure);
        const char *label = ssid.asString[0] ? ssid.asString : name.asString;
        if (secure.asUint < sizeof sec / sizeof *sec)
            snprintf(wifi[wifi_shown++], sizeof *wifi, "%.24s [%s]", label, sec[secure.asUint]);
        else // undocumented code: show it raw so it can be mapped on hardware
            snprintf(wifi[wifi_shown++], sizeof *wifi, "%.24s [type %lu]", label, secure.asUint);
    }
}

// Run a kernel function looked up by NID through the CFW (sctrlHENFindFunction
// resolves NIDs across firmwares) via KUBridge's kuKernelCall. PRO, ARK-4 and
// ARK-5 export both. *ok is 0 when the function was not found or not called.
static u32 kcall(const char *mod, const char *lib, u32 nid, u32 arg, int *ok) {
    u32 fn = sctrlHENFindFunction(mod, lib, nid);
    struct KernelCallArg a = {.arg1 = arg};
    *ok = fn && kuKernelCall((void *)fn, &a) == 0;
    return a.ret1;
}

// sctrlHENGetVersion: 0x1000 on ME/LME, 0x1001 + n on PRO (PRO-C 0x1003, PRO-D 0x1004),
// ARK's minor version on ARK (micro version in sctrlHENGetMinorVersion).
static int detect_cfw(void) {
    int v = sctrlHENGetVersion(), minor = sctrlHENGetMinorVersion();
    if (v < 0) { // no SystemCtrl: an emulator, or a HEN without it
        snprintf(cfw, sizeof cfw, "not detected");
        return 0;
    }
    if (v == 0x1000) {
        snprintf(cfw, sizeof cfw, "ME/LME");
    } else if (v > 0x1000 && v <= 0x101A) {
        snprintf(cfw, sizeof cfw, "PRO-%c", 'A' + v - 0x1001);
    } else {
        // ARK's major comes from sctrlSEGetVersion, which PRO lacks: look it up
        // instead of importing it, so the EBOOT still loads on PRO.
        int ok;
        u32 major = kcall("SystemControl", "SystemCtrlForUser", 0xB47C9D77, 0, &ok);
        if (ok) snprintf(cfw, sizeof cfw, "ARK-%lu (%lu.%d.%d)", major, major, v, minor);
        else snprintf(cfw, sizeof cfw, "ARK (?.%d.%d)", v, minor);
    }
    return 1;
}

typedef struct {
    u32 tachyon, baryon, pommel;
    const char *name;
} Board;

// Chip versions per motherboard, from iplsdk (github.com/DaveeFTW/iplsdk, MIT),
// src/model/model.c. Boards that report identical versions share an entry.
static const Board boards[] = {
    {0x00140000, 0x00010600, 0x103, "TA-079v1"},
    {0x00140000, 0x00020600, 0x103, "TA-079v2"},
    {0x00140000, 0x00030600, 0x103, "TA-079v3"},
    {0x00200000, 0x00030600, 0x103, "TA-079v4"},
    {0x00200000, 0x00040600, 0x103, "TA-079v5"},
    {0x00300000, 0x00040600, 0x103, "TA-081v1"},
    {0x00300000, 0x00040600, 0x104, "TA-081v2"},
    {0x00400000, 0x00114000, 0x112, "TA-082"},
    {0x00400000, 0x00121000, 0x112, "TA-086"},
    {0x00500000, 0x0022B200, 0x123, "TA-085v1"},
    {0x00500000, 0x00234000, 0x123, "TA-085v2"},
    {0x00500000, 0x00243000, 0x123, "TA-088v1/v2"},
    {0x00600000, 0x00243000, 0x123, "TA-088v3"},
    {0x00500000, 0x00243000, 0x132, "TA-090v1"},
    {0x00600000, 0x00263100, 0x132, "TA-090v2"},
    {0x00600000, 0x00263100, 0x133, "TA-090v3"},
    {0x00600000, 0x00285000, 0x133, "TA-092"},
    {0x00810000, 0x002C4000, 0x141, "TA-093v1"},
    {0x00810000, 0x002C4000, 0x143, "TA-093v2"},
    {0x00720000, 0x00304000, 0x133, "TA-091"},
    {0x00800000, 0x002E4000, 0x154, "TA-095v0"},
    {0x00810000, 0x002E4000, 0x154, "TA-095v1"},
    {0x00820000, 0x002E4000, 0x154, "TA-095v2"},
    {0x00810000, 0x012E4000, 0x154, "TA-095v3"},
    {0x00820000, 0x012E4000, 0x154, "TA-095v4"},
    {0x00900000, 0x00403000, 0x154, "TA-096/097"},
};

static void detect_board(void) {
    int ok, ok_baryon, ok_pommel;
    u32 baryon = 0, pommel = 0;
    u32 tachyon = kcall("sceSYSREG_Driver", "sceSysreg_driver", 0xE2A5D1EE, 0, &ok);
    // The syscon getters return a negative error code when the chip does not answer.
    int err_baryon = (int)kcall("sceSYSCON_Driver", "sceSyscon_driver", 0x7EC5A957, (u32)&baryon, &ok_baryon);
    int err_pommel = (int)kcall("sceSYSCON_Driver", "sceSyscon_driver", 0xE7E87741, (u32)&pommel, &ok_pommel);
    ok_baryon = ok_baryon && err_baryon >= 0;
    ok_pommel = ok_pommel && err_pommel >= 0;
    if (!ok || !ok_baryon) {
        snprintf(board, sizeof board, "n/a");
        return;
    }
    for (int i = 0; i < (int)(sizeof boards / sizeof *boards); i++) {
        const Board *b = &boards[i];
        // Without a Pommel version (e.g. PPSSPP) the first board that fits wins.
        if (b->tachyon == tachyon && b->baryon == baryon && (!ok_pommel || b->pommel == pommel)) {
            snprintf(board, sizeof board, "%s", b->name);
            return;
        }
    }
    snprintf(board, sizeof board, "unknown (T%06lX B%08lX P%03lX)", tachyon, baryon, pommel);
}

#ifdef PSPFETCH_DEBUG
// Debug build (-DPSPFETCH_DEBUG=ON): raw results of every step behind the Board and
// battery lines, shown under the logo and saved to ms0:/pspfetch_debug.txt.
#define DBG_ROWS 20
#define DBG_COLS 28 // fits between the screen edge and the info column
static char dbg[DBG_ROWS][DBG_COLS];
static int ndbg;

static void dlog(const char *fmt, ...) {
    if (ndbg == DBG_ROWS) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(dbg[ndbg++], DBG_COLS, fmt, ap);
    va_end(ap);
}

// Look a function up and call it in kernel mode the way kcall() does, logging each step.
static void probe(const char *tag, const char *mod, const char *lib, u32 nid) {
    u32 out = 0xDEADBEEF;
    u32 fn = sctrlHENFindFunction(mod, lib, nid);
    struct KernelCallArg a = {.arg1 = (u32)&out};
    int rc = fn ? kuKernelCall((void *)fn, &a) : 0;
    dlog("%s fn %08lX", tag, fn);
    dlog(" rc %d r %08lX o %08lX", rc, fn ? a.ret1 : 0, out);
}

static void debug_probe(void) {
    static u8 modbuf[1024] __attribute__((aligned(64))); // bigger than any firmware's SceModule
    dlog("HEN %X min %d model %d", sctrlHENGetVersion(), sctrlHENGetMinorVersion(), kuKernelGetModel());
    dlog("SYSREG mod %d", kuKernelFindModuleByName("sceSYSREG_Driver", (SceModule *)modbuf));
    dlog("SYSCON mod %d", kuKernelFindModuleByName("sceSYSCON_Driver", (SceModule *)modbuf));
    // Control: a function that surely exists, expected to return the firmware version.
    probe("dkit", "sceSystemMemoryManager", "SysMemUserForUser", 0x3FC9AE6A);
    probe("tach", "sceSYSREG_Driver", "sceSysreg_driver", 0xE2A5D1EE);
    probe("bary", "sceSYSCON_Driver", "sceSyscon_driver", 0x7EC5A957);
    probe("pomm", "sceSYSCON_Driver", "sceSyscon_driver", 0xE7E87741);
    probe("ktmp", "scePower_Service", "scePower_driver", 0x40870DAC); // kernel alias of GetBatteryTemp
    dlog("peek BC100040 %08X", kuKernelPeekw((void *)0xBC100040)); // Tachyon register
    int t = scePowerGetBatteryTemp(), v = scePowerGetBatteryVolt();
    dlog("temp %d (%08X)", t, t);
    dlog("volt %d (%08X)", v, v);
    dlog("btype %d", scePowerIsBatteryExist());

    SceUID fd = sceIoOpen("ms0:/pspfetch_debug.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0) return;
    for (int i = 0; i < ndbg; i++) {
        sceIoWrite(fd, dbg[i], strlen(dbg[i]));
        sceIoWrite(fd, "\n", 1);
    }
    sceIoClose(fd);
}

static void debug_draw(void) {
    pspDebugScreenSetTextColor(C_DIM);
    for (int i = 0; i < ndbg; i++) {
        pspDebugScreenSetXY(0, 10 + i);
        pspDebugScreenPrintf("%-*s", DBG_COLS - 1, dbg[i]);
    }
    // Live readings, to see whether temp follows the voltage over time.
    int t = scePowerGetBatteryTemp(), v = scePowerGetBatteryVolt();
    pspDebugScreenSetXY(0, 10 + ndbg + 1);
    pspDebugScreenPrintf("live t %d v %d   ", t, v);
}
#endif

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
    info("Board", "%s", board);
    info("CFW", "%s", cfw);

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
    info("Packages", "%s", packages);
    info("Plugins", "%s", plugins);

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
        int full = scePowerGetBatteryFullCapacity(), remain = scePowerGetBatteryRemainCapacity();
        if (full > 0 && remain >= 0) {
            // Stock pack per model: 1800 mAh (1000), 930 (go), 1200 (others).
            // A full charge nearer to 2200 mAh than to stock means an extended pack.
            int design = model == 0 ? 1800 : model == 4 ? 930 : 1200;
            if (full > (design + 2200) / 2) design = 2200;
            info("Capacity", "%d / %d mAh (health %d%%)", remain, full, full * 100 / design);
        }
    } else {
        info("Battery", "none (AC only)");
        info("Power", "-");
    }

    u8 mac[8] = {0};
    sceWlanGetEtherAddr(mac);
    info("WLAN", "switch %s", sceWlanGetSwitchState() ? "on" : "off");
    info("MAC", "%02X:%02X:%02X:%02X:%02X:%02X",
         mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    if (wifi_total) info("WiFi", "%d saved profile%s", wifi_total, wifi_total == 1 ? "" : "s");
    else info("WiFi", "no saved profiles");
    for (int i = 0; i < wifi_shown; i++) {
        char label[16];
        snprintf(label, sizeof label, "  #%d", i + 1);
        info(label, "%s", wifi[i]);
    }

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

#ifdef PSPFETCH_DEBUG
    debug_draw();
#define BUILD_TAG " DEBUG"
#else
#define BUILD_TAG ""
#endif
    pspDebugScreenSetXY(1, 31);
    pspDebugScreenSetTextColor(C_ACCENT);
    pspDebugScreenPrintf("%-*s", COLS - 2, status);
    pspDebugScreenSetXY(1, 32);
    pspDebugScreenSetTextColor(C_DIM);
    pspDebugScreenPrintf("pspfetch v%s%s    X / HOME: exit    [ ]: screenshot", PSPFETCH_VERSION, BUILD_TAG);
}

static void put32(u8 *p, u32 v) {
    p[0] = v;
    p[1] = v >> 8;
    p[2] = v >> 16;
    p[3] = v >> 24;
}

// Write the visible 480x272 framebuffer as a 24-bit BMP, which the XMB Photo app opens.
static int save_bmp(const char *path) {
    static u8 line[480 * 3];
    u8 hdr[54] = {'B', 'M'};
    put32(hdr + 2, sizeof hdr + 272 * sizeof line); // file size
    put32(hdr + 10, sizeof hdr);                     // pixel data offset
    put32(hdr + 14, 40);                             // BITMAPINFOHEADER size
    put32(hdr + 18, 480);
    put32(hdr + 22, 272); // positive height: rows are stored bottom-up
    hdr[26] = 1;          // planes
    hdr[28] = 24;         // bits per pixel

    void *top;
    int bufw, fmt;
    sceDisplayGetFrameBuf(&top, &bufw, &fmt, PSP_DISPLAY_SETBUF_IMMEDIATE);
    // pspDebugScreen draws in 8888 (0xAABBGGRR); read VRAM through its uncached mirror.
    const u32 *fb = (const u32 *)((u32)top | 0x40000000);

    SceUID fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0) return fd;
    int ok = sceIoWrite(fd, hdr, sizeof hdr) == sizeof hdr;
    for (int y = 271; y >= 0 && ok; y--) {
        for (int x = 0; x < 480; x++) {
            u32 p = fb[y * bufw + x];
            line[x * 3] = p >> 16; // BMP pixels are B, G, R
            line[x * 3 + 1] = p >> 8;
            line[x * 3 + 2] = p;
        }
        ok = sceIoWrite(fd, line, sizeof line) == sizeof line;
    }
    sceIoClose(fd);
    if (ok) return 0;
    sceIoRemove(path); // don't leave a truncated image behind (e.g. memory stick full)
    return -1;
}

static void screenshot(void) {
    ScePspDateTime t;
    char path[64];
    sceRtcGetCurrentClockLocalTime(&t);
    sceIoMkdir("ms0:/PICTURE", 0777); // fails harmlessly when it already exists
    snprintf(path, sizeof path, "ms0:/PICTURE/pspfetch_%04d%02d%02d_%02d%02d%02d.bmp",
             t.year, t.month, t.day, t.hour, t.minute, t.second);
    int err = save_bmp(path);
    if (err < 0) snprintf(status, sizeof status, "Screenshot failed (0x%08X)", err);
    else snprintf(status, sizeof status, "Saved %s", path);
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
    scan_packages();
    scan_plugins();
    scan_wifi();
    if (detect_cfw()) detect_board();
    else snprintf(board, sizeof board, "n/a (needs CFW)");
#ifdef PSPFETCH_DEBUG
    debug_probe();
#endif

    SceCtrlData pad;
    sceCtrlPeekBufferPositive(&pad, 1);
    u32 prev = pad.Buttons; // X may still be held from launching in the XMB

    for (int frame = 0;; frame++) {
        if (frame % 60 == 0) draw(nick, model);
        sceDisplayWaitVblankStart();
        sceCtrlPeekBufferPositive(&pad, 1);
        u32 pressed = pad.Buttons & ~prev;
        prev = pad.Buttons;
        if (pressed & PSP_CTRL_CROSS) break;
        if (pressed & PSP_CTRL_SQUARE) {
            status[0] = '\0';
            draw(nick, model); // capture without the previous status line
            screenshot();
            draw(nick, model);
        }
    }

    sceKernelExitGame();
    return 0;
}
