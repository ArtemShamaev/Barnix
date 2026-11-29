/* Host stand-ins for the sound API, so breachline links with the java host objects. */
#include <barnix_sound.h>
int bsnd_device(char *name, unsigned int capacity) { (void)name; (void)capacity; return 0; }
int bsnd_play(const short *samples, unsigned int frames, unsigned int rate, int volume, int pan) { (void)samples; (void)frames; (void)rate; (void)volume; (void)pan; return 0; }
unsigned int bsnd_synth(short *out, unsigned int capacity, unsigned int rate, const BsndTone *tone) { (void)out; (void)capacity; (void)rate; (void)tone; return 0; }
void bsnd_mix(short *a, const short *b, unsigned int frames) { (void)a; (void)b; (void)frames; }

/* Text and 2D drawing use BDK/runtime/gfx.c; its glyphs come from the console font. */
#include "abi/app_abi.h"
unsigned char console_glyph_row(unsigned int code, unsigned int y);
static BarnixAPI fake_api;
extern const BarnixAPI *barnix;
__attribute__((constructor)) static void host_api(void)
{
    fake_api.version = 11;
    fake_api.glyph = console_glyph_row;
    barnix = &fake_api;
}
void bsnd_volume(int volume) { (void)volume; }
int bsnd_playing(int voice) { (void)voice; return 0; }
void bsnd_stop(int voice) { (void)voice; }
