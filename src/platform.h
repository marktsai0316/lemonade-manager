/* The few things that differ between Windows (Win32) and Linux (SDL2). */
#ifndef PLATFORM_H
#define PLATFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Creates the window with mouse and keyboard input. */
bool platform_create_window(const char *title, int32_t width, int32_t height);
bool platform_copy_text(const char *ascii);
/* The first line of the clipboard, without spaces around it. */
bool platform_paste_text(char *out, size_t size);
/* True once after Ctrl+V, which LVGL does not report. */
bool platform_paste_pressed(void);
bool platform_open_url(const char *ascii_url);
/* Reads the system's Chinese font into memory that is never freed. NULL if there is none. */
void *platform_load_chinese_font(size_t *size);

#endif
