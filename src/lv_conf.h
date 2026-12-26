/* Only the options that differ from LVGL's defaults. */
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_XRGB8888
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

#ifdef _WIN32
#define LV_USE_OS LV_OS_WINDOWS
#define LV_USE_WINDOWS 1
#else
#define LV_USE_OS LV_OS_PTHREAD
#define LV_USE_SDL 1
#define LV_SDL_AUTO_BACKEND 0
#endif

#define LV_FONT_MONTSERRAT_12 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_28 1
#define LV_USE_TINY_TTF 1 /* draws Chinese with a system font */

#define LV_BUILD_EXAMPLES 0
#define LV_BUILD_DEMOS 0

#endif
