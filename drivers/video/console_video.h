#ifndef CONSOLE_VIDEO_H
#define CONSOLE_VIDEO_H
#include "multiboot.h"
extern unsigned short *console_cells;
void console_video_init(const MultibootInfo *info);
int console_graphics(void);
int console_graphic_blit(const unsigned char *pixels);
int console_display(unsigned int *width, unsigned int *height);
int console_rgb_blit(const unsigned int *pixels, unsigned int width, unsigned int height);
void console_present(void);
/* /dev/fb0 for Linux programs: the console stays off the screen while held;
 * the framebuffer's address, size, line length, bits and RGB shifts. */
void console_hold(int on);
int console_framebuffer(unsigned int *physical, unsigned int *width, unsigned int *height,
                        unsigned int *pitch, unsigned int *bits, unsigned int *shifts);
/* Window mode: separate cells, drawn by draw() on every change; 0 ends it. */
void console_window(void (*draw)(const unsigned short *cells, int cursor));
int console_windowed(void);
void console_blit(const unsigned short *cells);
void console_video_cursor(int x, int y);
void console_cursor_visible(int visible);
unsigned char console_glyph_row(unsigned int code, unsigned int y);
/* True color drawing for the boot screen (framebuffer consoles only, 0xRRGGBB);
 * the next console_present draws the text console over all of it. */
void console_fill(int x, int y, int w, int h, unsigned int rgb);
void console_image(int x, int y, int w, int h, const unsigned int *argb, unsigned int background);
void console_text_rgb(int x, int y, const char *text, unsigned int rgb, unsigned int background, int scale);
#endif
