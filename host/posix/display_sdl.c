/* (linux) The game's window on SDL (host/hos_sdl.c: SDL3, Wayland when there is one, else X11; or SDL2): what
   host/display.c is on Windows. The window lives on the process's main thread, as SDL wants it (hos_main.c runs the
   game on a thread of its own on Linux); the Vulkan back end makes its surface through SDL (gpu/vk/vk_api.h
   AgVkWindow), on a thread of its own so the window keeps answering while the shaders are prepared.

   The keyboard's state goes to hos_posix_keys (GetAsyncKeyState, for nn_hid.c and the Insert menu), the window's focus
   and the screen's size to hos_posix_window (GetForegroundWindow, GetSystemMetrics).
   HOS_HEADLESS=1: no window. HOS_WINDOW_SIZE=<w>x<h>: its size (default 1280x720). F11: fullscreen (HOS_FULLSCREEN=1 to
   start so). Mouse: a click in the window captures it (relative motion, for nn_hid.c), Esc or leaving releases it.
   While the Insert menu is open the mouse is free (the cursor shown, for the menu's clicks: hos_mouse_pointer) and
   the game gets none of it; the capture it had comes back when the menu closes. */
#include "../hos.h"
#include "../hos_sdl.h"
#include "../hos_paths.h"

/* (the window's app id: the applications menu's entry names it as its StartupWMClass, builder/linux/afterglow_builder.py) */
#define HOS_APP_ID "io.github.ARandomFromFan.Afterglow"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "../../gpu/vk/vk_api.h"
#ifdef _WIN32
#include <SDL2/SDL_syswm.h>
#endif

int rx_start(void *hwnd);
void rx_resize(int width, int height);
int hos_sdl_display_modes(int *wh, int max);   /* (host/hos_sdl.c: the display's modes, largest first) */
int hos_posix_display_modes(int *wh, int max);   /* (M4a) the same list, cached on the thread that set SDL up */
int hos_posix_window_resize(int width, int height);   /* (M4a) the Insert menu's size rows (HOS_LIVE_RESIZE) */
int rx_idle(uint64_t timeout_ns);   /* (RX_VK_EXIT_IDLE: the renderer stops submitting and waits, bounded) */
static int exit_idle_on(void) {   /* (on by default, RX_VK_EXIT_IDLE=0 turns it off; vk_replay.cpp reads it the same way) */
    static int on = -1;
    if (on < 0) { const char* v = getenv("RX_VK_EXIT_IDLE"); on = !v || strcmp(v, "0"); }
    return on;
}
void hos_sdl_pads_pump(void);   /* host/pad_sdl.c: controllers, on this thread, as SDL's queue wants */

volatile LONG64 hos_present_count;   /* (nvn_native.c: the game's presents) */
__attribute__((visibility("default"))) volatile uint8_t hos_posix_keys[256];
__attribute__((visibility("default"))) volatile int hos_posix_window[4];   /* focused, screen width, screen height, fullscreen */

static volatile LONG mouse_dx, mouse_dy, mouse_captured;
int hos_mouse_take(int32_t *dx, int32_t *dy) {
    *dx = InterlockedExchange(&mouse_dx, 0);
    *dy = InterlockedExchange(&mouse_dy, 0);
    return mouse_captured;
}

/* (mouse_native.c) motion taken and not used, put back for the next taker (the stick's, while no camera is found) */
void hos_mouse_give_back(int32_t dx, int32_t dy) {
    InterlockedExchangeAdd(&mouse_dx, dx);
    InterlockedExchangeAdd(&mouse_dy, dy);
}

/* ---- the free mouse, for the Insert menu (gpu/vk/vk_api.h AgVkPointer): set on the main thread, read on the renderer's ---- */
static volatile LONG ptr_x, ptr_y, ptr_in, ptr_held, ptr_pressed, ptr_wheel;   /* (x, y in window units; wheel in 1/120 notches) */
static volatile int menu_open;   /* (WM_APP + 8: the menu's state, as the window last heard it) */
static void *window;
int hos_mouse_pointer(AgVkPointer *out) {
    memset(out, 0, sizeof *out);
    if (!window || mouse_captured) return 0;
    int ww = 0, wh = 0, pw = 0, ph = 0;
    hos_sdl_window_size(window, &ww, &wh);   /* (SDL's position is in the window's units: scaled to its pixels) */
    hos_sdl_pixel_size(window, &pw, &ph);
    if (ww <= 0 || wh <= 0 || pw <= 0 || ph <= 0) return 0;
    out->x = (int32_t)((int64_t)ptr_x * pw / ww), out->y = (int32_t)((int64_t)ptr_y * ph / wh);
    out->width = pw, out->height = ph;
    out->held = (uint32_t)ptr_held;
    out->pressed = (uint32_t)InterlockedExchange(&ptr_pressed, 0);
    const LONG wheel = InterlockedExchange(&ptr_wheel, 0);
    out->wheel = wheel / 120;
    if (wheel % 120) InterlockedExchangeAdd(&ptr_wheel, wheel % 120);   /* (a part of a notch: kept for the next) */
    return ptr_in && hos_posix_window[0];
}
static uint32_t sdl_button_bit(int b) { return b == 1 ? HOS_MOUSE_LEFT : b == 3 ? HOS_MOUSE_RIGHT : b == 2 ? HOS_MOUSE_MIDDLE : 0; }

/* ---- keys: SDL's scancodes (USB HID usages) as Windows' virtual keys ---- */
static void keys_update(void) {
    int n = 0;
    const uint8_t *k = hos_sdl_keys(&n);
    uint8_t v[256];
    memset(v, 0, sizeof v);
    if (k && hos_posix_window[0]) {
#define K(sc) ((sc) < n && k[sc])
        for (int i = 0; i < 26; i++) v['A' + i] = K(4 + i);
        for (int i = 0; i < 9; i++) v['1' + i] = K(30 + i);
        v['0'] = K(39);
        v[VK_RETURN] = K(40) || K(88), v[VK_ESCAPE] = K(41), v[VK_BACK] = K(42), v[VK_TAB] = K(43), v[VK_SPACE] = K(44);
        v[VK_OEM_MINUS] = K(45), v[VK_OEM_PLUS] = K(46), v[VK_OEM_1] = K(51), v[VK_OEM_3] = K(53);
        v[VK_OEM_COMMA] = K(54), v[VK_OEM_PERIOD] = K(55), v[VK_OEM_2] = K(56), v[VK_CAPITAL] = K(57);
        v[VK_OEM_4] = K(47), v[VK_OEM_6] = K(48), v[VK_OEM_5] = K(49), v[VK_OEM_7] = K(52);   /* ([ ] \ ') */
        for (int i = 0; i < 12; i++) v[VK_F1 + i] = K(58 + i);
        v[VK_PAUSE] = K(72), v[VK_INSERT] = K(73), v[VK_HOME] = K(74), v[VK_PRIOR] = K(75), v[VK_DELETE] = K(76);
        v[VK_END] = K(77), v[VK_NEXT] = K(78), v[VK_RIGHT] = K(79), v[VK_LEFT] = K(80), v[VK_DOWN] = K(81), v[VK_UP] = K(82);
        v[VK_DIVIDE] = K(84), v[VK_MULTIPLY] = K(85), v[VK_SUBTRACT] = K(86), v[VK_ADD] = K(87);
        for (int i = 0; i < 9; i++) v[VK_NUMPAD0 + 1 + i] = K(89 + i);
        v[VK_NUMPAD0] = K(98), v[VK_DECIMAL] = K(99);
        v[VK_LCONTROL] = K(224), v[VK_LSHIFT] = K(225), v[VK_LMENU] = K(226);
        v[VK_RCONTROL] = K(228), v[VK_RSHIFT] = K(229), v[VK_RMENU] = K(230);
#undef K
        v[VK_CONTROL] = v[VK_LCONTROL] || v[VK_RCONTROL];
        v[VK_SHIFT] = v[VK_LSHIFT] || v[VK_RSHIFT];
        v[VK_MENU] = v[VK_LMENU] || v[VK_RMENU];
        const uint32_t b = hos_sdl_mouse_buttons();
        v[VK_LBUTTON] = (b & 1) != 0, v[VK_MBUTTON] = (b & 2) != 0, v[VK_RBUTTON] = (b & 4) != 0;
    }
    for (int i = 0; i < 256; i++) hos_posix_keys[i] = v[i];
}

/* ---- the window ---- */
static volatile int renderer;   /* the renderer presents into the window */
static HANDLE renderer_up;   /* (set once rx_start has returned, ready or not: hos_renderer_wait) */
static int fullscreen;

#ifdef _WIN32
static HWND sdl_win32_hwnd(void *w) {
    SDL_SysWMinfo wm;
    SDL_VERSION(&wm.version);
    return SDL_GetWindowWMInfo((SDL_Window *)w, &wm) ? wm.info.win.window : NULL;
}
#else
static int create_surface(void *w, void *instance, void *surface) { return hos_sdl_vulkan_surface(w, instance, surface); }
static void drawable_size(void *w, int *width, int *height) { hos_sdl_pixel_size(w, width, height); }
static AgVkWindow vk_window = {AGVK_WINDOW_VERSION, create_surface, drawable_size, NULL};
#endif

static void mouse_capture(int on) {
    if (on == (int)mouse_captured) return;
    mouse_captured = on;
    InterlockedExchange(&mouse_dx, 0);
    InterlockedExchange(&mouse_dy, 0);
    hos_sdl_relative_mouse(window, on);
}
static void set_fullscreen(int on) {
    if (on == fullscreen) return;
    fullscreen = on;
    hos_posix_window[3] = on != 0;
    hos_sdl_fullscreen(window, on);
    hos_log("display: %s", on == 2 ? "exclusive fullscreen" : on ? "fullscreen (F11 for a window)" : "windowed");
}

static DWORD WINAPI renderer_main(void *p) {
    (void)p;
#ifdef _WIN32
    const int ok = rx_start(sdl_win32_hwnd(window));
#else
    const int ok = rx_start(&vk_window);
#endif
    if (!ok) hos_log("display: the renderer did not start: the window stays black");
    renderer = ok;
    if (ok) {   /* (a size change while it started) */
        int w = 0, h = 0;
        hos_sdl_pixel_size(window, &w, &h);
        if (w > 0 && h > 0) rx_resize(w, h);
    }
    SetEvent(renderer_up);
    return 0;
}

/* (afterglow) host/display.c's: the game's first work for the GPU waits for the renderer (nvn_native.c), so nothing it submits while
   the shaders are prepared is lost. Without a window the renderer starts on the game's own thread, before this is asked */
void hos_renderer_wait(void) {
    { const char *e = getenv("HOS_NO_RENDERER_WAIT"); if (e && atoi(e) != 0) return; }
    if (renderer_up) WaitForSingleObject(renderer_up, INFINITE);
}

static volatile int start_asked;
static volatile int fullscreen_asked = -1;   /* (the Insert menu's row, from the renderer's thread: applied on this one) */
static volatile int menu_asked = -1;         /* (the Insert menu opened or closed, likewise) */

/* PostMessageA to the window (host/posix/win32_posix.c): WM_APP + 7, the Insert menu's Fullscreen row, WM_APP + 8 the
   menu opened or closed (host/display.c's) */
__attribute__((visibility("default"))) void hos_posix_post_message(uint32_t msg, uintptr_t wp, intptr_t lp) {
    (void)lp;
    if (msg == WM_APP + 7) __atomic_store_n(&fullscreen_asked, (int)wp, __ATOMIC_RELEASE);
    if (msg == WM_APP + 8) __atomic_store_n(&menu_asked, wp ? 1 : 0, __ATOMIC_RELEASE);
}
/* the menu opened: the mouse let go (its capture kept for later); closed: the capture back, if the window still has the focus */
static int captured_before_menu;
static void menu_mouse(int open) {
    if (open == menu_open) return;
    menu_open = open;
    if (open) {
        captured_before_menu = (int)mouse_captured;
        mouse_capture(0);
        InterlockedExchange(&ptr_pressed, 0), InterlockedExchange(&ptr_wheel, 0);
    } else {
        if (captured_before_menu && hos_posix_window[0]) mouse_capture(1);
        captured_before_menu = 0;
    }
}
static int sdl_ready;
int hos_display_owns_sdl(void) { return sdl_ready; }   /* (controllers stay on this thread while it runs SDL) */

/* main(), before the game: SDL's video on this, the main, thread; the screen's size for GetSystemMetrics */
int hos_display_init(void) {
    if (getenv("HOS_HEADLESS")) return 0;
    if (!hos_sdl_load()) {
        hos_log("display: no SDL: no window");
        return 0;
    }
    hos_sdl_identity("Afterglow", HOS_APP_ID);
    hos_sdl_hint("SDL_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR", "0");
    hos_sdl_hint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1");
    /* (bundled SDL tries x11 before wayland. NVIDIA's X11 surface has no mailbox, and an immediate
       present then drops vblank for every output. Wayland has mailbox. SDL_VIDEODRIVER (SDL3: SDL_VIDEO_DRIVER) still wins.
       Under gamescope (XDG_CURRENT_DESKTOP names it: Steam Deck game mode) SDL keeps its own order.) */
    const char* desktop = getenv("XDG_CURRENT_DESKTOP");
    const int gamescope = desktop && strstr(desktop, "gamescope");
#ifndef _WIN32   /* (the Windows SDL has no wayland,x11 drivers: asking for them left the renderer without a window) */
    if (!getenv("SDL_VIDEODRIVER") && !getenv("SDL_VIDEO_DRIVER") && !gamescope)
        hos_sdl_hint(hos_sdl_load() == 3 ? "SDL_VIDEO_DRIVER" : "SDL_VIDEODRIVER", "wayland,x11");
#endif
    if (!hos_sdl_init(HOS_SDL_VIDEO | HOS_SDL_EVENTS)) {
        hos_log("display: SDL_Init: %s: no window", hos_sdl_error());
        return 0;
    }
    int w, h;
    if (hos_sdl_desktop_size(&w, &h)) hos_posix_window[1] = w, hos_posix_window[2] = h;
    sdl_ready = 1;
    return 1;
}

/* (M4a) The display's modes, read here once and kept: SDL's list is only complete on the thread that set video up, and
   the Insert menu asks from the renderer's thread, where it came back as two modes (f9bb5 run5). */
static int mode_cache[64 * 2], mode_cache_n = -1;
int hos_posix_display_modes(int *wh, int max) {
    if (mode_cache_n < 0) mode_cache_n = hos_sdl_display_modes(mode_cache, 64);
    const int n = max < mode_cache_n ? max : mode_cache_n;
    for (int i = 0; i < n * 2; i++) wh[i] = mode_cache[i];
    return n;
}

/* (M4a) The Insert menu's Window size and Resolution rows: the window follows at once, and its own pixel-size
   change remakes the swapchain through hos_display_loop's HOS_SDL_EV_RESIZED -> rx_resize.
   HOS_LIVE_RESIZE=0 puts both rows back on the restart. */
int hos_posix_window_resize(int width, int height) {
    if (!window || width < 64 || height < 64) return 0;
    hos_sdl_set_window_size(window, width, height);
    hos_log("display: window %dx%d (menu)", width, height);
    return 1;
}

/* the game's thread, when NVN is up (hos_main.c): the window is made on the main thread, which waits for this */
void hos_display_start(void) {
    if (getenv("HOS_HEADLESS") || !sdl_ready) {   /* no window: the renderer still draws, offscreen (screenshots) */
        rx_start(NULL);
        return;
    }
    renderer_up = CreateEventA(NULL, TRUE, FALSE, NULL);
    __atomic_store_n(&start_asked, 1, __ATOMIC_RELEASE);
}

/* the main thread's loop, until the process ends: the window once asked for, then its events */
void hos_display_loop(void) {
    if (!sdl_ready) {
        for (;;) Sleep(1000);
    }
    HosSdlEvent e;
    while (!__atomic_load_n(&start_asked, __ATOMIC_ACQUIRE)) hos_sdl_wait_event(&e, 10);   /* (nothing to show yet) */
    extern float hos_aspect_ratio;
    static const int win_sizes[][2] = {{1280, 720}, {1920, 1080}, {2560, 1440}, {3840, 2160}};
    int ws_idx = hos_ini_option("window_size", 0);
    int win_w = (ws_idx >= 0 && ws_idx < 4) ? win_sizes[ws_idx][0] : 1280;
    int win_h = (ws_idx >= 0 && ws_idx < 4) ? win_sizes[ws_idx][1] : 720;
    /* (HOS_DISPLAY_MODES=1: the display's own modes are listed once, and the ini's display_mode=WxH picks the window from
       them; off: the four presets above, as before. Applies after a restart either way.) */
    if (getenv("HOS_DISPLAY_MODES") && atoi(getenv("HOS_DISPLAY_MODES")) != 0) {
        int modes[64 * 2];
        const int count = hos_posix_display_modes(modes, 64);   /* (M4a) also fills the cache the menu reads */
        char line[600];
        int k = 0;
        for (int i = 0; i < count && k < (int)sizeof line - 24; i++)
            k += snprintf(line + k, sizeof line - k, "%s%dx%d", i ? " " : "", modes[i * 2], modes[i * 2 + 1]);
        hos_log("display: modes %s", count ? line : "(none: headless or no mode list)");
        char want[64];
        int w = 0, h = 0;
        if (hos_ini_text("display_mode", want, sizeof want) && sscanf(want, "%dx%d", &w, &h) == 2 && w >= 64 && h >= 64)
            win_w = w, win_h = h;
    }
    const char *size_src = "window_size";
    if (getenv("HOS_DISPLAY_MODES") && atoi(getenv("HOS_DISPLAY_MODES")) != 0) size_src = "display_mode";
    if (hos_aspect_ratio > 1.8f) win_w = (int)(win_h * hos_aspect_ratio + 0.5f), size_src = "aspect ratio";
    const char *env_ws = getenv("HOS_WINDOW_SIZE");
    if (env_ws) {
        int w = 0, h = 0;
        if (sscanf(env_ws, "%dx%d", &w, &h) == 2 && w >= 64 && h >= 64) win_w = w, win_h = h, size_src = "HOS_WINDOW_SIZE";
        else if (atoi(env_ws) >= 0 && atoi(env_ws) < 4) win_w = win_sizes[atoi(env_ws)][0], win_h = win_sizes[atoi(env_ws)][1], size_src = "HOS_WINDOW_SIZE";
    }
    hos_log("display: window %dx%d (%s)", win_w, win_h, size_src);   /* (afterglow) which source chose the size */
    window = hos_sdl_window(HOS_GAME_TITLE, win_w, win_h);
    if (!window) {
        hos_log("display: SDL_CreateWindow: %s: no window", hos_sdl_error());
        rx_start(NULL);
        SetEvent(renderer_up);
        for (;;) Sleep(1000);
    }
#ifndef _WIN32
    vk_window.window = window;
#endif
    hos_posix_window[0] = 1;
    {   /* the window's icon: afterglow.png beside the game (build.py puts it there), for X11 and the compositors that
           take one from the window; the others find it through the menu entry */
        char png[MAX_PATH];
        DWORD n = GetModuleFileNameA(NULL, png, MAX_PATH);
        while (n && png[n - 1] != '/') n--;
        snprintf(png + n, sizeof png - n, "afterglow.png");
        hos_sdl_icon(window, png);
    }
        int win_mode = 0;
    if (getenv("HOS_WINDOW_MODE")) win_mode = atoi(getenv("HOS_WINDOW_MODE"));
    else if (getenv("HOS_FULLSCREEN") && atoi(getenv("HOS_FULLSCREEN"))) win_mode = 1;
    else win_mode = hos_ini_option("window_mode", 0);
    if (win_mode < 0 || win_mode > 2) win_mode = 0;
    if (win_mode) set_fullscreen(win_mode);
    CloseHandle(CreateThread(NULL, 0, renderer_main, NULL, 0, NULL));
    for (;;) {
        hos_sdl_pads_pump();
        if (hos_sdl_wait_event(&e, 4)) {
            do {
                switch (e.type) {
                case HOS_SDL_EV_QUIT:
                case HOS_SDL_EV_CLOSE:
                    if (exit_idle_on())   /* (the GPU is mid-frame: let the renderer go idle first, bounded) */
                        hos_log("display: window closed, renderer %s", rx_idle(2000000000ull) ? "idle" : "still busy, exiting anyway");
                    hos_log("display: window closed, exiting");
                    hos_log_flush();
                    ExitProcess(0);
                case HOS_SDL_EV_RESIZED:
                    if (renderer) {
                        int w = 0, h = 0;
                        hos_sdl_pixel_size(window, &w, &h);
                        rx_resize(w, h);
                    }
                    break;
                case HOS_SDL_EV_FOCUS_GAINED:
                    hos_posix_window[0] = 1;
                    break;
                case HOS_SDL_EV_FOCUS_LOST:
                    hos_posix_window[0] = 0;
                    mouse_capture(0);
                    ptr_in = 0, ptr_held = 0;
                    break;
                case HOS_SDL_EV_MOUSE_LEAVE:
                    mouse_capture(0);
                    ptr_in = 0;
                    break;
                case HOS_SDL_EV_MOUSE_ENTER:
                    ptr_in = 1;
                    break;
                case HOS_SDL_EV_KEY_DOWN: {
                    const int scancode = e.scancode, mod = e.mod;
                    if (e.scancode == 41) mouse_capture(0);   /* Esc */
                    if (!e.repeat && (scancode == 68 || (scancode == 40 && (mod & 0x300)))) set_fullscreen(fullscreen ? 0 : 1);   /* F11, Alt+Enter */
                    break;
                }
                case HOS_SDL_EV_MOUSE_DOWN:
                    ptr_x = (LONG)e.x, ptr_y = (LONG)e.y, ptr_in = 1;
                    InterlockedOr(&ptr_held, (LONG)sdl_button_bit(e.button));
                    if (menu_open) InterlockedOr(&ptr_pressed, (LONG)sdl_button_bit(e.button));   /* (the menu's click) */
                    else if (renderer && !mouse_captured) mouse_capture(1);
                    break;
                case HOS_SDL_EV_MOUSE_UP:
                    ptr_x = (LONG)e.x, ptr_y = (LONG)e.y;
                    InterlockedAnd(&ptr_held, ~(LONG)sdl_button_bit(e.button));
                    break;
                case HOS_SDL_EV_MOUSE_WHEEL:
                    if (menu_open) InterlockedExchangeAdd(&ptr_wheel, (LONG)(e.wheel * 120));
                    break;
                case HOS_SDL_EV_MOUSE_MOTION:
                    if (!mouse_captured) ptr_x = (LONG)e.x, ptr_y = (LONG)e.y, ptr_in = 1;
                    if (mouse_captured) {   /* (SDL3's motion comes in fractions of a pixel: the remainders kept for the next) */
                        static float rx, ry;
                        rx += e.dx, ry += e.dy;
                        const LONG dx = (LONG)rx, dy = (LONG)ry;
                        rx -= (float)dx, ry -= (float)dy;
                        InterlockedExchangeAdd(&mouse_dx, dx);
                        InterlockedExchangeAdd(&mouse_dy, dy);
                    }
                    break;
                }
            } while (hos_sdl_poll_event(&e));
        }
        const int asked = __atomic_exchange_n(&fullscreen_asked, -1, __ATOMIC_ACQ_REL);
        if (asked >= 0) set_fullscreen(asked);
        const int menu = __atomic_exchange_n(&menu_asked, -1, __ATOMIC_ACQ_REL);
        if (menu >= 0) menu_mouse(menu);
        keys_update();
    }
}
