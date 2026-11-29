/* Breachline for Barnix: the real Breachline models (soldiers with their animations, weapons),
 * converted by scripts/breachline_models.py into apps/breachline_models.bin and linked in. */
__asm__(".section .rodata\n.balign 4\n.global bl_model_blob\nbl_model_blob:\n.incbin \"apps/breachline_models.bin\"\n.previous");
extern const unsigned char bl_model_blob[];
/* first-person arms of the Godot port, baked by scripts/breachline_arms.py */
__asm__(".section .rodata\n.balign 4\n.global bl_arms_blob\nbl_arms_blob:\n.incbin \"apps/breachline_arms.bin\"\n.previous");
extern const unsigned char bl_arms_blob[];

#define MODEL_FRAMES 12
typedef struct {
    unsigned int nv, nt, nf;
    float bmin[3], bsize[3];
    const unsigned int *colors;
    const unsigned short *idx;
    const unsigned short *pos[MODEL_FRAMES];
    const unsigned char *shade[MODEL_FRAMES];
    GLuint list[MODEL_FRAMES];
} Model;
enum { MODEL_SOLDIER_T = 0, MODEL_SOLDIER_CT = 3, MODEL_WEAPON = 6, MODEL_ARMS = 23, MODEL_COUNT = 29 };   /* arms: team * 3 + (0 both hands, 1 pistol grip, 2 right hand only) */
static Model models[MODEL_COUNT];
static int models_ready;

static void models_parse(const unsigned char *blob, int first, int limit)
{
    const unsigned int *head = (const unsigned int *)blob;
    for (int m = 0; first + m < limit && m < (int)head[0]; m++) {
        const unsigned char *p = blob + head[1 + m];
        Model *md = &models[first + m];
        const unsigned int *u = (const unsigned int *)p;
        md->nv = u[0]; md->nt = u[1]; md->nf = u[2] > MODEL_FRAMES ? MODEL_FRAMES : u[2];
        const float *f = (const float *)(p + 12);
        for (int k = 0; k < 3; k++) { md->bmin[k] = f[k]; md->bsize[k] = f[3 + k]; }
        p += 36;
        md->colors = (const unsigned int *)p; p += md->nv * 4;
        md->idx = (const unsigned short *)p; p += ((md->nt * 6 + 3) & ~3U);
        for (unsigned int k = 0; k < u[2]; k++) {
            if (k < MODEL_FRAMES) { md->pos[k] = (const unsigned short *)p; }
            p += (md->nv * 6 + 3) & ~3U;
            if (k < MODEL_FRAMES) md->shade[k] = p;
            p += (md->nv + 3) & ~3U;
        }
    }
}
static void models_load(void)
{
    models_parse(bl_model_blob, 0, MODEL_ARMS);
    models_parse(bl_arms_blob, MODEL_ARMS, MODEL_COUNT);
    models_ready = 1;
}
static GLuint model_list(Model *md, int frame)
{
    if (frame >= (int)md->nf) frame = 0;
    if (md->list[frame]) return md->list[frame];
    GLuint l = glGenLists(1);
    md->list[frame] = l;
    glNewList(l, GL_COMPILE);
    glBegin(GL_TRIANGLES);
    const unsigned short *pos = md->pos[frame];
    const unsigned char *sh = md->shade[frame];
    for (unsigned int t = 0; t < md->nt * 3; t++) {
        unsigned int v = md->idx[t], c = md->colors[v];
        float s = sh[v] / 255.0f;
        glColor3f((c >> 16 & 255) / 255.0f * s, (c >> 8 & 255) / 255.0f * s, (c & 255) / 255.0f * s);
        glVertex3f(md->bmin[0] + pos[v * 3] * (md->bsize[0] / 65535.0f), md->bmin[1] + pos[v * 3 + 1] * (md->bsize[1] / 65535.0f), md->bmin[2] + pos[v * 3 + 2] * (md->bsize[2] / 65535.0f));
    }
    glEnd();
    glEndList();
    return l;
}
