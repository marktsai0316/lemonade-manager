#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#else
#define _POSIX_C_SOURCE 200809L
#include <SDL2/SDL.h>
#include <signal.h>
#include <unistd.h>
#endif

#include "platform.h"

#include "lvgl/lvgl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *read_file(const char *path, size_t *size)
{
    FILE *file = fopen(path, "rb");
    void *data = NULL;
    if (file == NULL) return NULL;
    if (fseek(file, 0, SEEK_END) == 0) {
        long length = ftell(file);
        rewind(file);
        if (length > 0) data = malloc((size_t)length);
        if (data != NULL && fread(data, 1, (size_t)length, file) != (size_t)length) {
            free(data);
            data = NULL;
        }
        *size = data != NULL ? (size_t)length : 0;
    }
    fclose(file);
    return data;
}

static bool copy_first_line(const char *from, char *out, size_t size)
{
    while (*from == ' ' || *from == '\t' || *from == '\r' || *from == '\n') from++;
    size_t length = strcspn(from, "\r\n");
    while (length > 0 && (from[length - 1] == ' ' || from[length - 1] == '\t')) length--;
    if (length == 0 || length >= size) return false;
    memcpy(out, from, length);
    out[length] = '\0';
    return true;
}

#ifdef _WIN32

static bool widen(const char *ascii, wchar_t *out, int size)
{
    return MultiByteToWideChar(CP_UTF8, 0, ascii, -1, out, size) > 0;
}

/* LVGL runs the window in its own thread. */
static WNDPROC lvgl_window_proc;
static volatile LONG paste_pressed;

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_CHAR && wparam == 0x16) InterlockedExchange(&paste_pressed, 1); /* Ctrl+V */
    return CallWindowProcW(lvgl_window_proc, window, message, wparam, lparam);
}

bool platform_paste_pressed(void)
{
    return InterlockedExchange(&paste_pressed, 0) != 0;
}

/* Another program may be using the clipboard for a moment. */
static bool open_clipboard(void)
{
    for (int i = 0; i < 10; i++) {
        if (OpenClipboard(NULL)) return true;
        Sleep(10);
    }
    return false;
}

bool platform_create_window(const char *title, int32_t width, int32_t height)
{
    wchar_t wide[64];
    if (!widen(title, wide, 64)) return false;
    lv_display_t *display = lv_windows_create_display(wide, width, height, 100, false, false);
    if (display == NULL || lv_windows_acquire_pointer_indev(display) == NULL) return false;
    lv_indev_t *keyboard = lv_windows_acquire_keypad_indev(display);
    if (keyboard == NULL) return false;
    lv_indev_set_group(keyboard, lv_group_get_default());
    HWND window = lv_windows_get_display_window_handle(display);
    lvgl_window_proc = (WNDPROC)GetWindowLongPtrW(window, GWLP_WNDPROC);
    SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)window_proc);
    return true;
}

bool platform_copy_text(const char *ascii)
{
    wchar_t wide[256];
    if (!widen(ascii, wide, 256) || !open_clipboard()) return false;
    size_t size = (wcslen(wide) + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
    bool ok = false;
    if (memory != NULL) {
        void *target = GlobalLock(memory);
        if (target != NULL) {
            memcpy(target, wide, size);
            GlobalUnlock(memory);
            EmptyClipboard();
            ok = SetClipboardData(CF_UNICODETEXT, memory) != NULL;
        }
        if (!ok) GlobalFree(memory); /* on success the clipboard owns it */
    }
    CloseClipboard();
    return ok;
}

bool platform_paste_text(char *out, size_t size)
{
    char narrow[1024];
    bool ok = false;
    if (!open_clipboard()) return false;
    HANDLE memory = GetClipboardData(CF_UNICODETEXT);
    const wchar_t *wide = memory ? GlobalLock(memory) : NULL;
    if (wide != NULL) {
        ok = WideCharToMultiByte(CP_UTF8, 0, wide, -1, narrow, sizeof(narrow), NULL, NULL) > 0 &&
             copy_first_line(narrow, out, size);
        SecureZeroMemory(narrow, sizeof(narrow)); /* it may be an API key */
        GlobalUnlock(memory);
    }
    CloseClipboard();
    return ok;
}

bool platform_open_url(const char *ascii_url)
{
    wchar_t wide[256];
    return widen(ascii_url, wide, 256) &&
           (INT_PTR)ShellExecuteW(NULL, L"open", wide, NULL, NULL, SW_SHOWNORMAL) > 32;
}

#else

static bool paste_pressed;

static int watch_event(void *data, SDL_Event *event)
{
    (void)data;
    if (event->type == SDL_KEYDOWN && event->key.keysym.sym == SDLK_v && (event->key.keysym.mod & KMOD_CTRL))
        paste_pressed = true;
    return 0;
}

bool platform_paste_pressed(void)
{
    bool pressed = paste_pressed;
    paste_pressed = false;
    return pressed;
}

bool platform_create_window(const char *title, int32_t width, int32_t height)
{
    lv_display_t *display = lv_sdl_window_create(width, height);
    if (display == NULL) return false;
    lv_sdl_window_set_title(display, title);
    lv_sdl_window_set_resizeable(display, true);
    lv_indev_t *keyboard = lv_sdl_keyboard_create();
    if (lv_sdl_mouse_create() == NULL || keyboard == NULL) return false;
    lv_indev_set_group(keyboard, lv_group_get_default());
    SDL_AddEventWatch(watch_event, NULL);
    signal(SIGCHLD, SIG_IGN); /* no zombie processes from platform_open_url */
    return true;
}

bool platform_copy_text(const char *ascii)
{
    return SDL_SetClipboardText(ascii) == 0;
}

bool platform_paste_text(char *out, size_t size)
{
    char *text = SDL_GetClipboardText();
    bool ok = text != NULL && copy_first_line(text, out, size);
    SDL_free(text);
    return ok;
}

bool platform_open_url(const char *ascii_url)
{
    pid_t child = fork();
    if (child == 0) {
        execlp("xdg-open", "xdg-open", ascii_url, (char *)NULL);
        _exit(127);
    }
    return child > 0;
}

#endif

void *platform_load_chinese_font(size_t *size)
{
#ifdef _WIN32
    static const char *const names[] = {"msjh.ttc", "mingliu.ttc", "msyh.ttc"};
    char folder[MAX_PATH];
    UINT length = GetWindowsDirectoryA(folder, sizeof(folder));
    if (length == 0 || length >= sizeof(folder)) return NULL;
#else
    static const char *const names[] = {
        "opentype/noto/NotoSansCJK-Regular.ttc", /* Debian, Ubuntu */
        "google-noto-sans-cjk-fonts/NotoSansCJK-Regular.ttc", /* Fedora */
        "noto-cjk/NotoSansCJK-Regular.ttc", /* Arch */
        "truetype/wqy/wqy-zenhei.ttc",
    };
#endif
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        char path[512];
#ifdef _WIN32
        snprintf(path, sizeof(path), "%s\\Fonts\\%s", folder, names[i]);
#else
        snprintf(path, sizeof(path), "/usr/share/fonts/%s", names[i]);
#endif
        void *data = read_file(path, size);
        if (data != NULL) return data;
    }
    return NULL;
}
