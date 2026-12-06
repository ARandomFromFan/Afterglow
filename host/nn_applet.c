/* nn::oe (applet), nn::account, nn::time, nn::pl, nn::err: what a game asks the system about itself.
   The answers describe a docked console in English (HOS_LANGUAGE / language.txt: another language) with one user,
   "Player". */
#include "hos.h"
uint64_t hos_hostcall(const char *name, void (*fn)(Ctx *, void *), void *user);   /* hos_hostcall.c */
#include "hos_paths.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <windows.h>   /* (the exe's folder; the browser build: the Microsoft C runtime's time functions) */

static int64_t boot_ns;

/* ---- nn::oe ------------------------------------------------------------------------------------------------- */
HLE(_ZN2nn2oe10InitializeEv) { if (!boot_ns) boot_ns = hos_now_ns(); }
HLE(_ZN2nn2oe17FinishStartupLogoEv) { hos_log("oe: startup logo finished"); }
/* GetDesiredLanguage() -> settings::LanguageCode (char[8]) by value: the language the game shows. HOS_LANGUAGE, or language.txt
   beside the exe: its first line that is not blank or a comment. The file is written on the first start, with the choices: the 16
   languages in romfs/Mals. After SkyboundTotk PR 16 by sardigital. */
static const struct { const char *code, *name; } languages[] = {
    {"en-US", "English (US)"},       {"en-GB", "English (UK)"},       {"fr", "French (France)"},     {"fr-CA", "French (Canada)"},
    {"de", "German"},                {"it", "Italian"},               {"es", "Spanish (Spain)"},     {"es-419", "Spanish (Latin America)"},
    {"pt-BR", "Portuguese (Brazil)"}, {"nl", "Dutch"},                {"pl", "Polish"},              {"ru", "Russian"},
    {"ja", "Japanese"},              {"ko", "Korean"},                {"zh-Hans", "Chinese (Simplified)"}, {"zh-Hant", "Chinese (Traditional)"},
};
static const char *desired_language(void) {
    static char lang[8];
    if (lang[0]) return lang;
    char want[32] = "";
    const char *from = "the default";
    if (getenv("HOS_LANGUAGE")) {
        snprintf(want, sizeof want, "%s", getenv("HOS_LANGUAGE"));
        from = "HOS_LANGUAGE";
    } else {
        char path[300] = "language.txt";
#if !defined(__EMSCRIPTEN__)   /* (linux too: host/posix) */
        DWORD n = hos_game_path_a(path, 260);
        while (n > 0 && path[n - 1] != 92 && path[n - 1] != 47) n--;
        snprintf(path + n, sizeof path - n, "language.txt");
#endif
        FILE *f = fopen(path, "r");
        if (f) {
            char line[80];
            int whole = 1;   /* (the first line is longer than this: its second piece, "ave, and start...", was taken for the code) */
            while (fgets(line, sizeof line, f)) {
                const int starts = whole;
                whole = strchr(line, 10) != NULL;
                if (!starts) continue;
                const char *p = line;
                if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;   /* (a BOM: Notepad's UTF-8) */
                while (*p == ' ' || *p == '\t') p++;
                if (*p == '#' || *p == '\r' || *p == '\n' || !*p) continue;
                /* (only a code the game has: a stray line was taken before, and the game stayed in English, Hookshot issue 75) */
                char code[32];
                snprintf(code, sizeof code, "%s", p);
                code[strcspn(code, " \t\r\n")] = 0;
                int known = 0;
                for (size_t i = 0; i < sizeof languages / sizeof *languages; i++)
                    if (!_stricmp(code, languages[i].code)) snprintf(code, sizeof code, "%s", languages[i].code), known = 1;
                if (!known) continue;
                snprintf(want, sizeof want, "%s", code);
                from = "language.txt";
                break;
            }
            fclose(f);
        } else if ((f = fopen(path, "w")) != NULL) {
            fputs("# The game's language. Change the line below to one of the codes listed here, save, and start the game again.\n\nen-US\n\n", f);
            for (size_t i = 0; i < sizeof languages / sizeof *languages; i++) fprintf(f, "# %-8s %s\n", languages[i].code, languages[i].name);
            fclose(f);
        }
    }
    want[strcspn(want, " \t\r\n")] = 0;
    snprintf(lang, sizeof lang, "en-US");
    int found = 0;
    for (size_t i = 0; want[0] && i < sizeof languages / sizeof *languages; i++)
        if (!_stricmp(want, languages[i].code)) snprintf(lang, sizeof lang, "%s", languages[i].code), found = 1;   /* (HOS_LANGUAGE=pt-br too, as language.txt) */
    if (want[0] && !found) hos_log("oe: language \"%s\" (%s) is not one the game has: English (US)", want, from);
    else hos_log("oe: language %s (%s)", lang, from);
    return lang;
}
HLE(_ZN2nn2oe18GetDesiredLanguageEv) {
    uint64_t v = 0;
    memcpy(&v, desired_language(), strlen(desired_language()));
    RET(v);
}
/* HOS_HANDHELD=1: handheld (the 1080p screen: 1080p output and the game's handheld resolutions) instead of docked
   (MKW docked composes 3840 x 2160) */
static inline int ini_option(const char *key, int otherwise) { return hos_ini_option(key, otherwise); }
/* (M4b) HOS_LIVE_HANDHELD=1: the Handheld profile row applies while the game runs, without a restart. Off (the default),
   the profile is read once at the start, as before. */
static int handheld_live(void) {
    static int v = -1;
    if (v < 0) v = getenv("HOS_LIVE_HANDHELD") ? atoi(getenv("HOS_LIVE_HANDHELD")) != 0 : 0;
    return v;
}
static int handheld(void) {
    if (handheld_live())   /* (the row writes the ini, and handheld_poll below re-reads it) */
        return getenv("HOS_HANDHELD") ? atoi(getenv("HOS_HANDHELD")) != 0 : ini_option("handheld_profile", 0) != 0;
    static int v = -1;
    if (v < 0) v = getenv("HOS_HANDHELD") ? atoi(getenv("HOS_HANDHELD")) != 0 : ini_option("handheld_profile", 0) != 0;
    return v;
}
static int output_mode(void) {
    static int v = -1;
    if (v < 0) {
        v = getenv("HOS_OUTPUT_RES") ? atoi(getenv("HOS_OUTPUT_RES")) : ini_option("output_res", 0);
        if (v < 0 || v > 2 || handheld()) v = 0;
        hos_log("oe: output resolution %s", v == 2 ? "3840x2160" : v == 1 ? "2560x1440" : "2048x1152 (the game's)");
    }
    return v;
}
uint32_t hos_output_size(int height) { return output_mode() == 2 ? (height ? 2160 : 3840) : (height ? 1440 : 2560); }
HLE(_ZN2nn2oe16GetOperationModeEv) { RET(handheld() ? 0 : 1); }     /* OperationMode_Handheld / _Console (docked) */
HLE(_ZN2nn2oe18GetPerformanceModeEv) { RET(handheld() ? 0 : 1); }   /* PerformanceMode_Normal / _Boost (docked) */
HLE(_ZN2nn2oe20GetCurrentFocusStateEv) { RET(1); }    /* FocusState_InFocus */
HLE(_ZN2nn2oe25GetProgramTotalActiveTimeEv) { RET(hos_now_ns() - boot_ns); }
HLE(_ZN2nn2oe24GetExpectedVolumeBalanceEPfS1_) {
    float one = 1.0f;
    memcpy(GP(ARG(0)), &one, 4);
    memcpy(GP(ARG(1)), &one, 4);
}
HLE(_ZN2nn2oe24SetExpectedVolumeBalanceEff) {}
HLE(_ZN2nn2oe15SetCpuBoostModeENS0_12CpuBoostModeE) {}
HLE(_ZN2nn2oe20SetFocusHandlingModeENS0_17FocusHandlingModeE) {}
HLE(_ZN2nn2oe27SetPerformanceConfigurationENS0_15PerformanceModeEi) {}
static volatile int oe_notif_opmode_enabled;
HLE(_ZN2nn2oe42SetOperationModeChangedNotificationEnabledEb) { oe_notif_opmode_enabled = ARG(0) != 0; }
HLE(_ZN2nn2oe44SetPerformanceModeChangedNotificationEnabledEb) {}
HLE(_ZN2nn2oe28SetResumeNotificationEnabledEb) {}
HLE(_ZN2nn2oe38SetUserInactivityDetectionTimeExtendedEb) {}
/* (E23) System notifications: a small ring the host posts into and the game's pump drains; it only ever asks for the
   graphics-scale change (id 300), which render_pct posts when the percentage changes (host/hos_render_pct.c). */
#define OE_NOTIF_RING 8
static int oe_notif[OE_NOTIF_RING];
static volatile int oe_notif_head, oe_notif_tail;
static volatile int oe_notif_scale_enabled;
void hos_render_pct_poll(void);
int hos_render_pct_enum(int rs);
extern volatile int hos_oe_scale_enum;
/* (M4b) The applet object the game's pump (f_816c1be0) is handed: the entry hook below records it, and the Handheld
   profile row's poll writes the mode the game sizes its picture by into it. 0 until the pump has run once. */
static volatile uint64_t oe_applet_obj;
/* (M4b) A handheld change is waiting for the game to read the graphics scale: the next GetCurrentGraphicsScale returns
   the other enum (see hos_render_pct_enum), which is what makes the game recompute its render size. */
volatile int hos_oe_scale_flip;
void hos_oe_post_notification(int id);   /* (the ring below) */
/* (M4b) HOS_LIVE_HANDHELD=1: read the row's value every 250 ms, as hos_render_pct_poll does for the percentage, and on a
   change hand the game's size apply what it needs in the order it reads it (code_012.c:51779-51958); id 30 is not posted. */
static void handheld_poll(void) {
    static uint64_t last_ms;
    static int seen = -1;
    if (!handheld_live()) return;
    const uint64_t now = GetTickCount64();
    if (now - last_ms < 250) return;
    last_ms = now;
    const int v = handheld();
    if (seen < 0) { seen = v; return; }   /* (the first read is the profile the game started with) */
    if (v == seen) return;
    const uint64_t obj = oe_applet_obj;
    if (!obj) return;                     /* (the pump has not run yet: nothing to tell the game; try again next poll) */
    seen = v;
    const int mode = v ? 0 : 1;           /* (0 handheld, 1 docked, as GetOperationMode) */
    hos_log("oe: handheld profile %d (live): mode %d to the guest, asking it to size its picture again", v, mode);
    G32(obj + 4) = (uint32_t)mode;
    G32(obj + 8) = (uint32_t)mode;
    hos_log("oe: applet %llx mode now %u/%u (scale %u, size table %u %u)", (unsigned long long)obj, G32(obj + 4),
            G32(obj + 8), G32(obj + 12), G32(obj + 32), G32(obj + 36));
    hos_oe_scale_flip = 1;
    hos_oe_post_notification(300);
}
/* (M4b) The pump's entry, for the object above: the game calls f_816c1be0(obj) with the applet object in x0, and the
   poll needs it to write the mode. Nothing else here; the pump runs as usual. */
ENTRY_HOOK(0x816c1be0) {
    const uint64_t obj = c->x[0];
    if (obj != oe_applet_obj) {
        hos_log("oe: applet object %llx (was %llx): mode %u/%u scale %u, size table %u %u %u %u", (unsigned long long)obj,
                (unsigned long long)oe_applet_obj, obj ? G32(obj + 4) : 0u, obj ? G32(obj + 8) : 0u,
                obj ? G32(obj + 12) : 0u, obj ? G32(obj + 32) : 0u, obj ? G32(obj + 36) : 0u, obj ? G32(obj + 40) : 0u,
                obj ? G32(obj + 44) : 0u);
        oe_applet_obj = obj;
    }
    return 0;
}
void hos_oe_post_notification(int id) {
    if (id == 300 && !oe_notif_scale_enabled) return;      /* (the game has not asked for it) */
    if (id == 30 && !oe_notif_opmode_enabled) return;      /* (the same, for the operation mode) */
    const int head = oe_notif_head;
    if (head - oe_notif_tail >= OE_NOTIF_RING) return;      /* full: drop; the pump re-reads the scale anyway */
    oe_notif[head & (OE_NOTIF_RING - 1)] = id;
    __atomic_store_n(&oe_notif_head, head + 1, __ATOMIC_RELEASE);
}
HLE(_ZN2nn2oe25TryPopNotificationMessageEPj) {
    hos_render_pct_poll();                                 /* (E23) re-reads the ini every 250 ms, queues id 300 */
    handheld_poll();                                       /* (M4b) the same for the Handheld profile row */
    const int tail = oe_notif_tail;
    if (tail == __atomic_load_n(&oe_notif_head, __ATOMIC_ACQUIRE)) HLE_RETURN(0);
    G32(ARG(0)) = (uint32_t)oe_notif[tail & (OE_NOTIF_RING - 1)];
    __atomic_store_n(&oe_notif_tail, tail + 1, __ATOMIC_RELEASE);
    RET(1);
}
HLE(_ZN2nn2oe22PopNotificationMessageEv) {
    for (;;) {
        const int tail = oe_notif_tail;
        if (tail != __atomic_load_n(&oe_notif_head, __ATOMIC_ACQUIRE)) {
            const int id = oe_notif[tail & (OE_NOTIF_RING - 1)];
            __atomic_store_n(&oe_notif_tail, tail + 1, __ATOMIC_RELEASE);
            HLE_RETURN(id);
        }
        hos_sleep_ns(1000000LL);
    }
}

/* ---- nn::account: one user ------------------------------------------------------------------------------------ */
static const uint64_t user_uid[2] = {0x0000000000000001ULL, 0x5a3c9e1f0b7d2468ULL};
HLE(_ZN2nn7account10InitializeEv) {}
/* TryOpenPreselectedUser(UserHandle*) -> bool. A handle is three words; ours carries the uid. */
HLE(_ZN2nn7account22TryOpenPreselectedUserEPNS0_10UserHandleE) {
    G64(ARG(0)) = user_uid[0];
    G64(ARG(0) + 8) = user_uid[1];
    G64(ARG(0) + 16) = 1;
    RET(1);
}
HLE(_ZN2nn7account9CloseUserERKNS0_10UserHandleE) {}
/* GetUserId(Uid*, UserHandle const&) -> Result */
HLE(_ZN2nn7account9GetUserIdEPNS0_3UidERKNS0_10UserHandleE) {
    G64(ARG(0)) = user_uid[0];
    G64(ARG(0) + 8) = user_uid[1];
    RET(0);
}
/* GetNickname(Nickname*, Uid const&) -> Result: Nickname is char[33] */
HLE(_ZN2nn7account11GetNicknameEPNS0_8NicknameERKNS0_3UidE) {
    memset(GP(ARG(0)), 0, 33);
    memcpy(GP(ARG(0)), "Player", 6);
    RET(0);
}
HLE(_ZN2nn7account16GetUserExistenceEPbRKNS0_3UidE) {
    *(uint8_t *)GP(ARG(0)) = G64(ARG(1)) == user_uid[0] && G64(ARG(1) + 8) == user_uid[1];
    RET(0);
}

/* ---- nn::time: the host clock --------------------------------------------------------------------------------- */
HLE(_ZN2nn4time10InitializeEv) { RET(0); }
HLE(_ZN2nn4time8FinalizeEv) { RET(0); }
HLE(_ZN2nn4time13IsInitializedEv) { RET(1); }
/* HOS_FIXED_TIME=<POSIX seconds>: the clock starts there at boot (runs that can be compared: what the title shows
   follows the time) */
static uint64_t now_posix(void) {
    static int64_t fixed = -1;
    if (fixed < 0) fixed = getenv("HOS_FIXED_TIME") ? _atoi64(getenv("HOS_FIXED_TIME")) : 0;
    return fixed ? (uint64_t)(fixed + hos_now_ns() / 1000000000LL) : (uint64_t)time(NULL);
}
HLE(_ZN2nn4time23StandardUserSystemClock14GetCurrentTimeEPNS0_9PosixTimeE) { G64(ARG(0)) = now_posix(); RET(0); }
HLE(_ZN2nn4time26StandardNetworkSystemClock14GetCurrentTimeEPNS0_9PosixTimeE) { G64(ARG(0)) = now_posix(); RET(0); }
/* StandardSteadyClock::now() -> time_point (std::chrono, rep int64, period seconds): one register, x0.
   (afterglow) It was a 24-byte SteadyClockTimePoint written through x8; OoT reads x0 and leaves x8 unset (it was 0:
   the write faulted at guest 0). MKW does not import it. */
HLE(_ZN2nn4time19StandardSteadyClock3nowEv) { RET((uint64_t)(hos_now_ns() / 1000000000LL)); }

/* (afterglow) nn::socket::detail::Poll(pollfd* fds, unsigned long n, int timeout_ms): offline, no descriptor is ever
   ready. OoT's gRPC poll engine (nn.npln.GrpcDispatcher) calls it through a function pointer, past the socket
   imports the runtime stubs, and the SDK's own Poll aborted on the uninitialized socket layer. It waits out the
   timeout (an infinite one in 50 ms steps, which the poll loop takes as a spurious wake) and reports a timeout. */
static void socket_poll(Ctx *c) {
    const uint64_t fds = ARG(0), n = ARG(1);
    const int timeout = (int)ARG(2);
    for (uint64_t i = 0; fds && i < n && i < 4096; i++) *(uint16_t *)GP(fds + 8 * i + 6) = 0;   /* revents */
    if (timeout != 0) {
        const int away = hos_vcore_away();
        hos_sleep_ns((int64_t)(timeout < 0 || timeout > 50 ? 50 : timeout) * 1000000);
        if (away) hos_vcore_back();
    }
    RET(0);
}
HLE(_ZN2nn6socket6detail4PollEP6pollfdmi) { socket_poll(c); }
HLE(_ZN2nn6socket6detail4PollEPNS0_6PollFdEmi) { socket_poll(c); }

/* online: a finished fake IAsyncContext; the lifted AsyncContext calls impl->vtbl (+8 release, +32 event, +48 HasDone, +56 GetResult) */
static void acct_log_once(int slot, const char *what) {
    static uint8_t done[16];
    if (slot < 0 || slot >= 16 || done[slot]) return;
    done[slot] = 1;
    hos_log("account: async %s", what);
}
static void acct_async_slot(Ctx *c, void *u) {
    static uint8_t logged[16];
    const int i = (int)(intptr_t)u - 1;
    if (i >= 0 && i < 16 && !logged[i]) { logged[i] = 1; hos_log("acct_async_slot%d", i); }
    c->x[0] = 0;
}
static void acct_async_noop(Ctx *c, void *u) {
    const int i = (int)(intptr_t)u - 1;
    acct_log_once(i, i == 1 ? "release" : i == 5 ? "cancel" : "getresult");
    c->x[0] = 0;
}
static void acct_async_event(Ctx *c, void *u) {
    acct_log_once((int)(intptr_t)u - 1, "getevent");
    *(uint32_t *)GP(ARG(1)) = HOS_HANDLE_SIGNALED;   /* Attach (nn_os_sync.c) turns this handle into a signaled event */
    *(uint8_t *)((uint8_t *)GP(ARG(1)) + 4) = 1;   /* managed */
    c->x[0] = 0;
}
static void acct_async_hasdone(Ctx *c, void *u) {
    acct_log_once((int)(intptr_t)u - 1, "hasdone");
    if (ARG(1)) *(uint8_t *)GP(ARG(1)) = 1;
    c->x[0] = 0;
}
static uint64_t acct_async_impl(void) {
    static uint64_t block;
    if (block) return block;
    block = hos_sys_alloc(0x100, 0x10);
    const uint64_t vt = block + 0x80;
    for (int i = 0; i < 16; i++) {
        char buf[24];
        const char *name = buf;
        void (*fn)(Ctx *, void *) = acct_async_slot;
        switch (i) {
        case 1: name = "acct_async_release"; fn = acct_async_noop; break;
        case 4: name = "acct_async_getevent"; fn = acct_async_event; break;
        case 5: name = "acct_async_cancel"; fn = acct_async_noop; break;
        case 6: name = "acct_async_hasdone"; fn = acct_async_hasdone; break;
        case 7: name = "acct_async_getresult"; fn = acct_async_noop; break;
        default: snprintf(buf, sizeof buf, "acct_async_slot%d", i); break;
        }
        G64(vt + 8 * (uint64_t)i) = hos_hostcall(name, fn, (void *)(intptr_t)(i + 1));
    }
    G64(block) = vt;
    return block;
}

/* (afterglow) nn::account::EnsureNetworkServiceAccountIdTokenCacheAsync(AsyncContext*, UserHandle const&): offline,
   so no network service account. The generic stub's 0 said the task started, and OoT's npln worker (main
   0x8214eac0) then waited on the AsyncContext nothing had set up. This failure (account module 124, description
   280) takes the game's error branch right after the call. Online it succeeds and points the context at the fake. */
HLE(_ZN2nn7account44EnsureNetworkServiceAccountIdTokenCacheAsyncEPNS0_12AsyncContextERKNS0_10UserHandleE) {
    if (hos_force_online()) {
        const uint64_t impl = acct_async_impl();
        if (ARG(0)) G64(ARG(0) + 24) = impl;
        static int told;
        if (!told) { told = 1; hos_log("account: token cache async (online, fake impl %#llx)", (unsigned long long)impl); }
        HLE_RETURN(0);
    }
    RET(124 | (280 << 9));
}

/* the local npln stub (playdb) reads this identity format; it never leaves 127.0.0.1 */
HLE(_ZN2nn7account37LoadNetworkServiceAccountIdTokenCacheEPmPcmRKNS0_10UserHandleE) {
    if (!hos_force_online()) HLE_RETURN(0x7C7C);
    static char token[256];
    if (!token[0]) {
        const char *code = getenv("HOS_NPLN_CODE") ? getenv("HOS_NPLN_CODE") : "100000000001";
        const char *secret = getenv("HOS_NPLN_SECRET") ? getenv("HOS_NPLN_SECRET") : "duskbloodslocal0";
        snprintf(token, sizeof token, "droplet-online-v1;code=%s;secret=%s", code, secret);
    }
    const size_t n = strlen(token);
    static int told;
    if (!told) { told = 1; hos_log("account: token cache loaded (%zu bytes)", n); }
    const uint64_t buf = ARG(1), cap = ARG(2);
    if (buf && cap > 0) {
        const size_t copy = n < cap - 1 ? n : cap - 1;
        memcpy(GP(buf), token, copy);
        ((char *)GP(buf))[copy] = 0;
    }
    if (ARG(0)) G64(ARG(0)) = n;
    HLE_RETURN(0);
}

/* (afterglow) nn::nsd::GetEnvironmentIdentifier(EnvironmentIdentifier* out): char[8]; retail units say "lp1".
   OoT (main 0x8243f490) only checks for a "t-" test prefix. Left to the SDK it asks the nsd service over HIPC. */
HLE(_ZN2nn3nsd24GetEnvironmentIdentifierEPNS0_21EnvironmentIdentifierE) {
    if (ARG(0)) { memset(GP(ARG(0)), 0, 8); memcpy(GP(ARG(0)), "lp1", 3); }
}

static void calendar(uint64_t out, uint64_t info, int64_t posix, int local) {
    time_t t = (time_t)posix;
    struct tm tmv;
    if (local) localtime_s(&tmv, &t); else gmtime_s(&tmv, &t);
    /* CalendarTime { s16 year; s8 month, day, hour, minute, second; pad } */
    uint8_t ct[8] = {0};
    int16_t year = (int16_t)(tmv.tm_year + 1900);
    memcpy(ct, &year, 2);
    ct[2] = (uint8_t)(tmv.tm_mon + 1); ct[3] = (uint8_t)tmv.tm_mday; ct[4] = (uint8_t)tmv.tm_hour;
    ct[5] = (uint8_t)tmv.tm_min; ct[6] = (uint8_t)tmv.tm_sec;
    memcpy(GP(out), ct, 8);
    if (info) {   /* CalendarAdditionalInfo { s32 dayOfWeek, dayOfYear; char tz[8]; s32 isDst; s32 utcOffset } */
        memset(GP(info), 0, 0x18);
        G32(info) = (uint32_t)tmv.tm_wday;
        G32(info + 4) = (uint32_t)tmv.tm_yday;
        memcpy(GP(info + 8), "UTC", 3);
    }
}
/* ToCalendarTime(CalendarTime*, CalendarAdditionalInfo*, PosixTime const&) -> Result */
HLE(_ZN2nn4time14ToCalendarTimeEPNS0_12CalendarTimeEPNS0_22CalendarAdditionalInfoERKNS0_9PosixTimeE) {
    calendar(ARG(0), ARG(1), (int64_t)G64(ARG(2)), 1);
    RET(0);
}
/* GetDayOfWeek(int year, int month, int day) -> DayOfWeek (0 = Sunday .. 6 = Saturday) */
HLE(_ZN2nn4time12GetDayOfWeekEiii) {
    int y = (int)ARG(0), m = (int)ARG(1), d = (int)ARG(2);
    static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m >= 1 && m <= 12) {
        y -= m < 3;
        RET((uint64_t)((y + y/4 - y/100 + y/400 + t[m-1] + d) % 7));
    } else {
        RET(0);
    }
}
/* ToCalendarTimeInUtc(PosixTime const&) -> CalendarTime (8 bytes, in x0) */
HLE(_ZN2nn4time19ToCalendarTimeInUtcERKNS0_9PosixTimeE) {
    static _Thread_local uint64_t tmp;
    if (!tmp) tmp = hos_sys_alloc(8, 8);
    calendar(tmp, 0, (int64_t)G64(ARG(0)), 0);
    RET(G64(tmp));
}
/* ToPosixTimeFromUtc(CalendarTime const&) -> PosixTime */
HLE(_ZN2nn4time18ToPosixTimeFromUtcERKNS0_12CalendarTimeE) {
    uint8_t ct[8];
    memcpy(ct, GP(ARG(0)), 8);
    struct tm tmv = {0};
    int16_t year;
    memcpy(&year, ct, 2);
    tmv.tm_year = year - 1900; tmv.tm_mon = ct[2] - 1; tmv.tm_mday = ct[3];
    tmv.tm_hour = ct[4]; tmv.tm_min = ct[5]; tmv.tm_sec = ct[6];
    RET((uint64_t)_mkgmtime(&tmv));
}
/* ClockSnapshot: an opaque 0xD0-byte record; ours holds the POSIX time at +0 */
HLE(_ZN2nn4time13ClockSnapshotC1Ev) { memset(GP(ARG(0)), 0, 0xD0); }
HLE(_ZN2nn4time13ClockSnapshot29CreateWithStandardSystemClockEPS1_) {
    memset(GP(ARG(0)), 0, 0xD0);
    G64(ARG(0)) = now_posix();
    RET(0);
}
/* CalculateSpanBetween(TimeSpan*, ClockSnapshot const& a, ClockSnapshot const& b) -> Result */
HLE(_ZN2nn4time20CalculateSpanBetweenEPNS_8TimeSpanERKNS0_13ClockSnapshotES5_) {
    G64(ARG(0)) = (uint64_t)(((int64_t)G64(ARG(2)) - (int64_t)G64(ARG(1))) * 1000000000LL);
    RET(0);
}
HLE(_ZN2nn4time48CalculateStandardUserSystemClockDifferenceByUserERKNS0_13ClockSnapshotES3_) { RET(0); }

/* ---- nn::pl: system shared fonts. We have none; report an empty one, loaded. ------------------------------------ */
static uint64_t empty_font;
HLE(_ZN2nn2pl22GetSharedFontLoadStateENS0_14SharedFontTypeE) { RET(1); }   /* SharedFontLoadState_Loaded */
HLE(_ZN2nn2pl20GetSharedFontAddressENS0_14SharedFontTypeE) {
    if (!empty_font) empty_font = hos_sys_alloc(0x1000, 0x1000);
    RET(empty_font);
}
HLE(_ZN2nn2pl17GetSharedFontSizeENS0_14SharedFontTypeE) { RET(0); }

/* ---- nn::err ------------------------------------------------------------------------------------------------- */
HLE(_ZN2nn3err9ShowErrorENS_6ResultE) { hos_log("err: the game shows error %#x (module %u, description %u)", (uint32_t)ARG(0),
                                                (uint32_t)ARG(0) & 0x1FF, ((uint32_t)ARG(0) >> 9) & 0x1FFF); }

/* ---- nn::prepo: play reports. The PlayReport builder (Add*, SetEventId) is the SDK's own code; saving one would
   send it to the prepo service. Reports are dropped. ---------------------------------------------------------- */
HLE(_ZN2nn5prepo10PlayReport4SaveEv) { RET(0); }
HLE(_ZN2nn5prepo10PlayReport4SaveERKNS_7account3UidE) { RET(0); }
/* (afterglow) PlayReport::Send(Uid const&), SDK 22's: kept nowhere, as Save. Left to the SDK it opened the prepo
   service through sm: and aborted on the empty reply (OoT's PlayReporter thread, ~5 minutes into a game). */
HLE(_ZN2nn5prepo10PlayReport4SendERKNS_7account3UidE) { RET(0); }
/* (afterglow) prepo::AsyncContext: the report "sent" at once. GetCompletionEvent(SystemEvent* out) gives an event
   already signaled (the SDK's own aborted on the context the empty IPC reply left), GetResult success. */
void hos_system_event_init(uint64_t key, int autoclear);   /* nn_os_sync.c */
void hos_system_event_signal(uint64_t key);
HLE(_ZN2nn5prepo12AsyncContext18GetCompletionEventEPNS_2os11SystemEventE) {
    if (ARG(1)) {
        hos_system_event_init(ARG(1), 0);
        hos_system_event_signal(ARG(1));
    }
    RET(0);
}
HLE(_ZN2nn5prepo12AsyncContext9GetResultEv) { RET(0); }
HLE(_ZN2nn5prepo12AsyncContextD1Ev) {}

/* ---- (mkw-recomp) MKW's account and oe calls TOTK never made: the one user, offline ------------------------- */
/* ListAllUsers(int* count, Uid* out, int max) -> Result */
HLE(_ZN2nn7account12ListAllUsersEPiPNS0_3UidEi) {
    const int n = (int)ARG(2) > 0 ? 1 : 0;
    if (n && ARG(1)) {
        G64(ARG(1)) = user_uid[0];
        G64(ARG(1) + 8) = user_uid[1];
    }
    if (ARG(0)) G32(ARG(0)) = (uint32_t)n;
    RET(0);
}
/* OpenUser(UserHandle*, Uid const&) -> Result */
HLE(_ZN2nn7account8OpenUserEPNS0_10UserHandleERKNS0_3UidE) {
    G64(ARG(0)) = G64(ARG(1));
    G64(ARG(0) + 8) = G64(ARG(1) + 8);
    G64(ARG(0) + 16) = 0;
    RET(0);
}
/* the network service account: online (HOS_FORCE_ONLINE=1) it is available; offline the game stays offline */
HLE(_ZN2nn7account32IsNetworkServiceAccountAvailableEPbRKNS0_10UserHandleE) {
    if (hos_force_online()) { *(uint8_t *)GP(ARG(0)) = 1; HLE_RETURN(0); }
    *(uint8_t *)GP(ARG(0)) = 0;
    RET(0);
}
HLE(_ZN2nn7account36EnsureNetworkServiceAccountAvailableERKNS0_10UserHandleE) {
    if (hos_force_online()) HLE_RETURN(0);
    RET(0x7C7C);   /* (an account error) */
}
HLE(_ZN2nn7account26GetNetworkServiceAccountIdEPNS0_23NetworkServiceAccountIdERKNS0_10UserHandleE) {
    if (hos_force_online()) { G64(ARG(0)) = 0x0100000000000001ULL; HLE_RETURN(0); }
    G64(ARG(0)) = 0;
    RET(0x7C7C);
}
/* nn::oe::GetCurrentGraphicsScale() -> float (docked/handheld render scale): 1.0 */
HLE(_ZN2nn2oe23GetCurrentGraphicsScaleEv) {
    /* (afterglow) HOS_GRAPHICS_SCALE=<f>: another scale, a test of whether the game sizes its picture by it (4K, issue 68) */
    static float scale = 0;
    static volatile LONG told;
    if (scale == 0) scale = getenv("HOS_GRAPHICS_SCALE") ? (float)atof(getenv("HOS_GRAPHICS_SCALE")) : 1.0f;
    if (scale <= 0) scale = 1.0f;
    if (InterlockedIncrement(&told) <= 3) hos_log("oe: GetCurrentGraphicsScale -> %.2f", scale);
    const float one = scale;
    uint32_t bits;
    memcpy(&bits, &one, 4);
    c->vreg[0][0] = bits, c->vreg[0][1] = 0;
    const char *e = getenv("HOS_RENDER_SCALE");
    int rs = e ? atoi(e) : hos_ini_option("render_scale", 0);
    if (rs < 0 || rs > 2) rs = 0;
    rs = hos_render_pct_enum(rs);              /* (E23) flips 0<->1 while a render_pct change is pending */
    hos_oe_scale_enum = rs;                    /* (E23b) the factor the guest actually gets, so the hook divides
                                                  out the same one it applied (e23a recorded the pre-flip value) */
    c->x[0] = (uint64_t)rs;
}
HLE(_ZN2nn2oe42SetGraphicsScaleChangedNotificationEnabledEb) { oe_notif_scale_enabled = ARG(0) != 0; }
HLE(_ZN2nn2oe31EnterExitRequestHandlingSectionEv) {}
HLE(_ZN2nn2oe31LeaveExitRequestHandlingSectionEv) {}
HLE(_ZN2nn2oe15EnableRecordingEv) {}
HLE(_ZN2nn2oe16DisableRecordingEv) {}
HLE(_ZN2nn2oe16EnableScreenShotEv) {}
HLE(_ZN2nn2oe17DisableScreenShotEv) {}
/* GetDisplayVersion(DisplayVersion*): a 16-byte string; the game names its BCAT regulation file from major.minor */
HLE(_ZN2nn2oe17GetDisplayVersionEPNS0_14DisplayVersionE) {
    memset(GP(ARG(0)), 0, 16);
    memcpy(GP(ARG(0)), "1.0.0", 5);
}
extern const char *hos_user_dir;
HLE(_ZN2nn2oe17GetPseudoDeviceIdEPNS_4util4UuidE) {
    static uint8_t s_uuid[16];
    static char s_str[37];
    static int s_ready = 0;
    if (!s_ready) {
        const char *udir = hos_user_dir ? hos_user_dir : "user";
        char path[MAX_PATH];
        snprintf(path, sizeof path, "%s/pseudo_device_id", udir);
        FILE *f = fopen(path, "rb");
        int loaded = 0;
        if (f) {
            uint8_t buf[64];
            size_t n = fread(buf, 1, sizeof buf, f);
            fclose(f);
            if (n == 16) {
                memcpy(s_uuid, buf, 16);
                loaded = 1;
            } else if (n >= 32) {
                char hex[33];
                int k = 0;
                for (size_t i = 0; i < n && k < 32; i++) {
                    if ((buf[i] >= '0' && buf[i] <= '9') ||
                        (buf[i] >= 'a' && buf[i] <= 'f') ||
                        (buf[i] >= 'A' && buf[i] <= 'F')) {
                        hex[k++] = (char)buf[i];
                    }
                }
                if (k == 32) {
                    for (int i = 0; i < 16; i++) {
                        unsigned int b = 0;
                        sscanf(hex + 2 * i, "%02x", &b);
                        s_uuid[i] = (uint8_t)b;
                    }
                    loaded = 1;
                }
            }
        }
        if (!loaded) {
            FILE *ur = fopen("/dev/urandom", "rb");
            if (ur) {
                (void)fread(s_uuid, 1, 16, ur);
                fclose(ur);
            } else {
                srand((unsigned)time(NULL) ^ (unsigned)hos_now_ns());
                for (int i = 0; i < 16; i++) s_uuid[i] = (uint8_t)(rand() & 0xff);
            }
            s_uuid[6] = (s_uuid[6] & 0x0f) | 0x40; /* version 4 */
            s_uuid[8] = (s_uuid[8] & 0x3f) | 0x80; /* RFC 4122 variant 1 */
            f = fopen(path, "wb");
            if (f) {
                fwrite(s_uuid, 1, 16, f);
                fclose(f);
            }
        }
        snprintf(s_str, sizeof s_str,
                 "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                 s_uuid[0], s_uuid[1], s_uuid[2], s_uuid[3],
                 s_uuid[4], s_uuid[5], s_uuid[6], s_uuid[7],
                 s_uuid[8], s_uuid[9], s_uuid[10], s_uuid[11],
                 s_uuid[12], s_uuid[13], s_uuid[14], s_uuid[15]);
        s_ready = 1;
    }
    if (ARG(0)) memcpy(GP(ARG(0)), s_uuid, 16);
    hos_log("oe: GetPseudoDeviceId -> %s", s_str);
}
/* nn::camera::sdk::CreateCameraContext(gsdrv::UniqueNativeHandle*) -> Result: no camera (GameChat's video), so the
   game does not open the camera service through a handle it never got */
HLE(_ZN2nn6camera3sdk19CreateCameraContextEPNS_5gsdrv18UniqueNativeHandleE) {
    /* the game aborts unless this succeeds: a session handle that hos_svc.c's SendSyncRequest answers generically */
    if (ARG(0)) G32(ARG(0)) = 0xC0FE0001u;
    RET(0);
}
/* StandardNetworkSystemClock::IsAccuracySufficient(): offline, so no (the lifted SDK version aborted, with no time
   service session) */
HLE(_ZN2nn4time26StandardNetworkSystemClock20IsAccuracySufficientEv) { RET(0); }
