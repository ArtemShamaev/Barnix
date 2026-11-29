/* Host test of Gouse Web's JPEG decoder: decodes the files given on the command line and writes raw RGB next to them. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct WImage { int width, height; unsigned int *pixels; } WImage;
void *web_alloc(unsigned int bytes) { return calloc(1, bytes); }
void *web_alloc_big(unsigned int bytes) { return calloc(1, bytes); }
#define WEB_H_STUB
#include "../apps/gouse/web_jpeg.c"
int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        static unsigned char buf[8 << 20];
        int n = (int)fread(buf, 1, sizeof(buf), f);
        fclose(f);
        WImage *img = web_jpeg(buf, n);
        if (!img) { printf("%s: FAILED\n", argv[i]); return 1; }
        char out[300]; snprintf(out, sizeof(out), "%s.rgb", argv[i]);
        FILE *o = fopen(out, "wb");
        for (int p = 0; p < img->width * img->height; p++) { unsigned int c = img->pixels[p]; fputc(c >> 16 & 255, o); fputc(c >> 8 & 255, o); fputc(c & 255, o); }
        fclose(o);
        printf("%s: %dx%d\n", argv[i], img->width, img->height);
    }
    return 0;
}
