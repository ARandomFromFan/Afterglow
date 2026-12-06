// The Insert menu (vk_menu.cpp): options that apply while the game runs, kept in afterglow_options.ini beside the executable.
#pragma once

#include "vk_internal.h"

namespace agvk {

// (out of the box every feature is off: what the game does on its own. The ini beside the executable keeps a player's choices)
struct Options {
    int framegen = 0;     // made frames: 0 off, or 2, 3, 4 times the game's frames
    int pace = 0;         // frames shown on an even line (vk_framegen.cpp)
    int render_pct = 100; // (E23c) the internal resolution as a percentage of the game's own size: 25..100, 100 full
    int upscale = 0;      // to the window: 0 off (the plain copy to the window), 1 Catmull-Rom, 2 Lanczos
    int sharpness = 0;    // 0 to 100
    int realtime = 1;     // game time follows the clock (host/nn_vi.c); 0: per frame (slower frames, slower game)
    int handheld = 0;     // the game's handheld profile: this game renders the same size either way, so it changes nothing (host/nn_applet.c)
    int ultrawide = 0;    // 0: off (16:9), 2: on with centred 16:9 HUD (a stored 1 runs as 2)
    int show_fps = 0;
    int display_mode = 0;  // (afterglow) index into the display's own modes, largest first; the ini keeps it as WxH
    int fps_limit = 2;    // (afterglow) index into the FPS limit's steps: 0 Off (uncapped), 2 60 Hz, 3 90 ... 7 240
    int reverb = 1;       // (afterglow) 1: the audio's reverb is mixed, 0: dry (host/nn_audio.c)
    int fx_vignette = 1;    // (afterglow) the effect keys (HOS_GPARAM_FX): 1 the game's own value, 0 off
    int fx_ca = 1;          // (afterglow) host/gparam_fx_cache.c reads them back from the ini
    int fx_dof = 1;
    int fx_motion_blur = 1;
    int window_mode = 0;  // 0: Windowed, 1: Borderless fullscreen, 2: Exclusive fullscreen
    int window_size = 0;  // 0: 1280x720 default, 1: 1920x1080, 2: 2560x1440, 3: 3840x2160 (windowed only)
    int present_mode = 0; // 0: Auto (mailbox), 1: VSync (FIFO), 2: Uncapped (immediate)
    int gpu_device = 0;   // graphics card index: 0 Auto, 1..N device 0..N-1 (gpu/vk/vk_main.cpp; RX_VK_DEVICE)
    int pad_background = 0;   // the controllers count while another window has the focus (host/nn_hid.c; HOS_INPUT_BACKGROUND)
    int mouse_native = 0; // the mouse turns the camera's own angles (host/mouse_native.c); 0: as the right stick
    int mouse_sens = 100; // the mouse's sensitivity in percent: 0.1 degrees a count at 100 with native look (host/nn_hid.c)
    int mouse_invert = 0; // the mouse's up and down swapped
    int invert_cam_x = 0; // right-stick camera horizontal inversion: 0 normal, 1 inverted
    int invert_cam_y = 0; // right-stick camera vertical inversion: 0 normal, 1 inverted
    int pad_layout = 0;   // 0 Nintendo (default), 1 Xbox / PC, 2 Swap Face Buttons, 3 Custom
    int pad_glyphs = 0;   // (U13) the menu's button hints as the game draws them: 0 the plain ring, 1 ring + disc + mark
    int pad_type = 0;     // (U13) which pad those marks are for: 0 Auto (the controller's own family), 1 Xbox, 2 PlayStation, 3 Switch
    int robust = 0;       // bounds-checked buffer access: 0 Auto (on), 1 Off, 2 On (gpu/vk/vk_main.cpp; RX_VK_ROBUST)
    int preset = 0;       // quality preset: 0 Custom, 1 Minimum (4GB), 2 Low (6GB), 3 Balanced (8GB), 4 High (12GB), 5 Ultra (16GB+)
    int vram_mb = 0;      // dynamic texture cache budget limit in MB
    int mirror_mb = 0;    // staging mirror limit in MB
};
extern Options opts;
/// (vk_memory.cpp) true when the quality preset's memory budgets (vram_mb, mirror_mb) are to be used: the card has no more
/// video memory than the preset is for. A 4GB preset on an 8 GB card kept 256 MB of mirrors and 2.2 GB of textures: the
/// game's memory was read over PCIe and the textures made again every frame, 5 fps with the CPU idle (Discord, 11-08)
bool preset_caps_memory();

void menu_init();             // (the options from the file, once)
void menu_set_gpu_count(int count);
void menu_tick();             // (each frame shown: the keys, while the game's window has the focus)
bool menu_is_open();
void menu_option_set(int id, int value);   // (from the game's side: 7 the mouse's sensitivity, the - and = keys)
void menu_note_frame(bool game_frame);   // (the frame rates the FPS counter shows)
/// Over the window's image (TRANSFER_DST_OPTIMAL), w x h: the menu and the FPS counter. slot: the frame in flight, 0 to 2.
/// dst_rgba: the image takes R,G,B,A bytes (a VK_FORMAT_R8G8B8A8 one) rather than the bitmap's own B,G,R,A.
void menu_record(VkCommandBuffer cmd, VkImage dst, int slot, uint32_t w, uint32_t h, bool dst_rgba);
/// (M1b) A swapchain format's name, and whether an image in it takes R,G,B,A bytes: the menu's bitmaps are drawn in the
/// DIB's own B,G,R,A and swapped per destination, so the colours come out right on a B8G8R8A8 surface and on an R8G8B8A8.
const char* swap_format_name(VkFormat f);
bool swap_format_rgba(VkFormat f);

} // namespace agvk
