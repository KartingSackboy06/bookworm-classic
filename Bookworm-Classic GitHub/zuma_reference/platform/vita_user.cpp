// vita_user.cpp - the player's name. Fills GamePad::UserName once at startup (called from main.cpp after the static constructors):
//   1. the PSN online ID (sceNpManagerGetNpId; needs the Vita to be signed in to PSN),
//   2. else the system user name (Settings > "Your name", read from the registry),
//   3. else nothing (the game keeps "Player 1").
// The C# side (GameApp.LoadingThreadProc patch) uses it as the profile name and renames an existing "Player 1" profile to it.
#include "xna_shim.h"
#include "zuma_log.h"
#include <cstdio>
#include <cstring>

// The PSN online-ID lookup is OFF by default: v2.34's first try (sceNpManagerGetNpId / sceNpInit with an empty config)
// crashed the app right after the intro videos. Set to 1 to test it again in isolation (the log is flushed before each call).
#ifndef ZUMA_TRY_NP
#define ZUMA_TRY_NP 0
#endif

extern "C" void zuma_log_flush();

#ifdef __vita__
#if ZUMA_TRY_NP
#include <psp2/np/mgr.h>
#endif
#include <psp2/registrymgr.h>
#include <psp2/apputil.h>
#include <psp2/system_param.h>
#endif

static void copy_name(char* dst, size_t cap, const char* src, size_t maxn)
{
    size_t n = 0;
    while (n < maxn && n + 1 < cap && src[n] && (unsigned char)src[n] >= 0x20) { dst[n] = src[n]; n++; }
    while (n > 0 && dst[n - 1] == ' ') n--;     // trim trailing spaces
    dst[n] = 0;
}

void zuma_init_user_name()
{
    char name[64] = {0};
    const char* how = "none";
#ifdef __vita__
#if ZUMA_TRY_NP
    SceNpId id;
    std::memset(&id, 0, sizeof id);
    ZLOG("[user] calling sceNpManagerGetNpId\n"); zuma_log_flush();
    int r = sceNpManagerGetNpId(&id);
    ZLOG("[user] sceNpManagerGetNpId = 0x%08x\n", (unsigned)r); zuma_log_flush();
    if (r >= 0 && id.onlineId.data[0]) {
        char tmp[17]; std::memcpy(tmp, id.onlineId.data, 16); tmp[16] = 0;   // 16 chars max, may not be NUL terminated
        copy_name(name, sizeof name, tmp, 16);
        if (name[0]) how = "PSN online ID";
    }
#endif
    if (!name[0]) {
        // The documented way for an app to read the system user name (Settings > "Your name"): SceAppUtil system params.
        SceAppUtilInitParam initParam; SceAppUtilBootParam bootParam;
        std::memset(&initParam, 0, sizeof initParam); std::memset(&bootParam, 0, sizeof bootParam);
        ZLOG("[user] calling sceAppUtilInit\n"); zuma_log_flush();
        int ri = sceAppUtilInit(&initParam, &bootParam);
        ZLOG("[user] sceAppUtilInit = 0x%08x\n", (unsigned)ri); zuma_log_flush();
        char buf[SCE_SYSTEM_PARAM_USERNAME_MAXSIZE + 1]; std::memset(buf, 0, sizeof buf);
        int rg = sceAppUtilSystemParamGetString(SCE_SYSTEM_PARAM_ID_USERNAME, (SceChar8*)buf, SCE_SYSTEM_PARAM_USERNAME_MAXSIZE);
        ZLOG("[user] sceAppUtilSystemParamGetString(USERNAME) = 0x%08x\n", (unsigned)rg); zuma_log_flush();
        if (rg >= 0) { copy_name(name, sizeof name, buf, 32); if (name[0]) how = "system user name (SceAppUtil)"; }
    }
    if (!name[0]) {
        char buf[64]; std::memset(buf, 0, sizeof buf);
        ZLOG("[user] calling sceRegMgrGetKeyStr\n"); zuma_log_flush();
        int rr = sceRegMgrGetKeyStr("/CONFIG/SYSTEM/", "username", buf, (int)sizeof buf - 1);
        ZLOG("[user] sceRegMgrGetKeyStr(username) = 0x%08x\n", (unsigned)rr); zuma_log_flush();
        if (rr >= 0) { copy_name(name, sizeof name, buf, 32); if (name[0]) how = "system user name"; }
    }
#endif
    if (name[0]) GamePad::UserName = cs::String(name);
    ZLOG("[user] player name: '%s' (%s)\n", name[0] ? name : "Player 1", how);
    std::fflush(stderr); zuma_log_flush();
}
