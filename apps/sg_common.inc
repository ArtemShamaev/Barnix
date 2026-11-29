/* Silence of Cassiopeia for Barnix: shared code (math, sound, subtitles, texts, UI helpers). Included by spacegun.c. */

#define PI_F 3.14159265f
void *memcpy(void *destination, const void *source, size_t size);
typedef struct { float x, y, z; } V3;
static V3 v3(float x, float y, float z) { V3 v = {x, y, z}; return v; }
static V3 vadd(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static V3 vsub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static V3 vmul(V3 a, float k) { return v3(a.x * k, a.y * k, a.z * k); }
static float vdot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 vcross(V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static float vlen(V3 a) { return sqrtf(vdot(a, a)); }
static V3 vnorm(V3 a) { float l = vlen(a); return l > 1e-6f ? vmul(a, 1.0f / l) : v3(0, 0, -1); }
static V3 vlerp(V3 a, V3 b, float t) { return vadd(vmul(a, 1 - t), vmul(b, t)); }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static float absf_(float v) { return v < 0 ? -v : v; }
static float minf_(float a, float b) { return a < b ? a : b; }
static float maxf_(float a, float b) { return a > b ? a : b; }
static float movef(float v, float to, float step) { return v < to ? minf_(v + step, to) : maxf_(v - step, to); }

static unsigned int rng_state = 1;
static unsigned int rnd(void) { rng_state = rng_state * 1664525u + 1013904223u; return rng_state >> 8; }
static float rndf(void) { return (rnd() & 0xffff) / 65536.0f; }
static float rndr(float a, float b) { return a + (b - a) * rndf(); }
static int same(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static int starts(const char *a, const char *b) { while (*b && *a == *b) { a++; b++; } return !*b; }
static int number(const char *a) { int v = 0; while (*a >= '0' && *a <= '9') v = v * 10 + *a++ - '0'; return v; }
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void msg(char *out, int size, const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    int n = 0;
    for (; *fmt && n < size - 1; fmt++) {
        if (*fmt != '%') { out[n++] = *fmt; continue; }
        fmt++;
        if (*fmt == 'd') {
            int v = va_arg(ap, int); char t[16]; int k = 0, neg = v < 0; unsigned int u = neg ? -(unsigned)v : (unsigned)v;
            do { t[k++] = '0' + u % 10; u /= 10; } while (u);
            if (neg && n < size - 1) out[n++] = '-';
            while (k && n < size - 1) out[n++] = t[--k];
        } else if (*fmt == 's') { const char *s = va_arg(ap, const char *); while (*s && n < size - 1) out[n++] = *s++; }
        else if (*fmt == '%') out[n++] = '%';
    }
    out[n] = 0; va_end(ap);
}

/* ---------------------------------------------------------------- state shared by both chapters */
static int view_w, view_h, ui = 1, mouse_x, mouse_y;
static int difficulty = 1;                     /* 0 story, 1 normal, 2 nightmare (Game.DIFF of the original) */
static float diff_monster_damage(void) { static const float v[3] = {0.45f, 0.8f, 1.2f}; return v[difficulty]; }
static float diff_monster_speed(void) { static const float v[3] = {0.72f, 0.88f, 1.05f}; return v[difficulty]; }
static float diff_battery(void) { static const float v[3] = {0.4f, 0.7f, 1.0f}; return v[difficulty]; }
static float diff_parasite_damage(void) { static const float v[3] = {0.35f, 0.7f, 1.0f}; return v[difficulty]; }
static float diff_parasite_count(void) { static const float v[3] = {0.5f, 0.75f, 1.0f}; return v[difficulty]; }
static int diff_ammo(void) { static const int v[3] = {28, 20, 12}; return v[difficulty]; }
static float diff_regen(void) { static const float v[3] = {6.0f, 3.0f, 0.0f}; return v[difficulty]; }

#include "bpak.inc"

/* ---------------------------------------------------------------- sound */
#define SND_RATE 22050
enum { SD_LASER, SD_HURT, SD_BOOM, SD_SQUELCH, SD_PICKUP, SD_DOOR, SD_STEP, SD_SCREECH, SD_BEEP, SD_REACTOR, SD_CLICK, SD_PLASMA, SD_STING, SD_COUNT };
static short snd_pcm[SD_COUNT][SND_RATE / 2];
static unsigned int snd_frames[SD_COUNT];
static float snd_gap[SD_COUNT];
static int snd_ready;
static void snd_make(int id, int wave, unsigned int hz, unsigned int hz_end, unsigned int ms, int vol)
{
    BsndTone t = {wave, hz, hz_end, ms, 0, ms / 2, vol};
    snd_frames[id] = bsnd_synth(snd_pcm[id], SND_RATE / 2, SND_RATE, &t);
}
static void snd_init(void)
{
    if (bsnd_device(0, 0) != BARNIX_SOUND_CARD) return;
    snd_make(SD_LASER, BSND_SAW, 1500, 300, 110, 55); snd_make(SD_HURT, BSND_NOISE, 300, 100, 160, 100);
    snd_make(SD_BOOM, BSND_NOISE, 400, 60, 420, 120); snd_make(SD_SQUELCH, BSND_NOISE, 900, 200, 160, 80);
    snd_make(SD_PICKUP, BSND_SINE, 700, 1300, 140, 90); snd_make(SD_DOOR, BSND_NOISE, 250, 120, 260, 70);
    snd_make(SD_STEP, BSND_NOISE, 200, 100, 60, 40); snd_make(SD_SCREECH, BSND_SAW, 2200, 1100, 360, 80);
    snd_make(SD_BEEP, BSND_SQUARE, 800, 800, 90, 60); snd_make(SD_REACTOR, BSND_SINE, 60, 200, 480, 120);
    snd_make(SD_CLICK, BSND_SQUARE, 900, 700, 25, 60); snd_make(SD_PLASMA, BSND_SAW, 900, 120, 200, 90);
    snd_make(SD_STING, BSND_SAW, 140, 90, 480, 100);
    snd_ready = 1;
}
/* sound files of the original (the pack), by effect; the synthesized clips above are the fallback */
static const char *sfx_file[SD_COUNT] = {"ship_laser", "hurt", "explosion", "squelch", "pickup", "door", "step0", "screech", "beep", "reactor", "click", "plasma", "stinger"};
static int sfx_pak(int id, int vol)
{
    char name[40];
    msg(name, sizeof(name), "s/%s.bsnd", id == SD_STEP ? (const char *[4]){"step0", "step1", "step2", "step3"}[rnd() & 3] : sfx_file[id]);
    return snd_play_pak(name, clampi(vol * 2, 0, 256), 0) >= 0;
}
static void sfx(int id, int vol)
{
    if (!snd_ready || snd_gap[id] > 0) return;
    snd_gap[id] = id == SD_STEP ? 0.2f : 0.05f;
    if (pak_dir && sfx_pak(id, vol)) return;
    bsnd_play(snd_pcm[id], snd_frames[id], SND_RATE, clampi(vol, 0, 127), 0);
}
/* looped ambience: a slot restarts its clip when it ends */
static int loop_voice[4] = {-1, -1, -1, -1};
static void loop_tick(int slot, const char *name, int volume)
{
    if (!snd_ready || !pak_dir) return;
    if (loop_voice[slot] >= 0 && bsnd_playing(loop_voice[slot])) return;
    char full[48]; msg(full, sizeof(full), "s/%s.bsnd", name);
    loop_voice[slot] = snd_play_pak(full, volume, 0);
}
static void loops_stop(void) { for (int i = 0; i < 4; i++) { if (loop_voice[i] >= 0) bsnd_stop(loop_voice[i]); loop_voice[i] = -1; } }

/* ---------------------------------------------------------------- subtitles: the voiced lines of the original, as text */
enum { SP_PILOT, SP_RYABOV, SP_CERERA, SP_LANSKAYA, SP_COMPUTER, SP_STATION, SP_UNKNOWN, SP_COUNT };
static const char *speaker_name[SP_COUNT] = {"ПИЛОТ", "РЯБОВ", "ЦЕРЕРА", "ЛАНСКАЯ", "БОРТОВОЙ КОМПЬЮТЕР", "СТАНЦИЯ", "???"};
static const unsigned int speaker_col[SP_COUNT] = {0xe0e8f0, 0xffc880, 0x90d8ff, 0xc0ffd0, 0xa0a8b8, 0xa0a8b8, 0xff6060};
typedef struct { int who; const char *text; } Line;
enum { L_CER1, L_RYAB1, L_PIL1, L_CER2, L_UNK1, L_RYAB2, L_PIL_CONTACT, L_RYAB3, L_CER3, L_PIL2, L_PIL3, L_RYAB4, L_HULL, L_DOCK1, L_DOCK2,
       L_S2_RYAB1, L_S2_PIL1, L_S2_PIL2, L_S2_HUB, L_S2_BIO, L_S2_CLAMPS, L_S2_CER1, L_S2_DARK, L_LAN1, L_PIL_WHO, L_LAN2, L_LAN3, L_LAN4,
       L_LAN_AGAIN, L_RYAB_AGAIN, L_RYAB_WAIT, L_CELLS, L_REACTOR_DEAD, L_REACTOR, L_STATION, L_RUN, L_RYAB_RUN, L_LAN_RADIO, L_HATCH_LOCKED, L_CAPTAIN, L_COUNT };
static const Line lines[L_COUNT] = {
    {SP_CERERA, "\"Мотылёк\", говорит \"Церера\". \"Кассиопея-7\" молчит девятнадцать суток. Отвечает только автоматический маяк."},
    {SP_RYABOV, "Слышал, командир? Девятнадцать суток. На таких станциях кофе дольше заканчивается."},
    {SP_PILOT, "Рябов, следи за реактором катера. Сегодня без шуток."},
    {SP_CERERA, "Задача: пристыковаться, найти экипаж и забрать бортовой журнал. Через поле обломков идите аккуратнее."},
    {SP_UNKNOWN, "Кто-нибудь... не стыкуйтесь... оно в вентиляции... оно поёт..."},
    {SP_RYABOV, "Это что сейчас было? Командир, это не наш канал. Сигнал идёт с самой станции."},
    {SP_PILOT, "Что это?.. Оно движется на меня!"},
    {SP_RYABOV, "Оно живое! Командир, стреляй, стреляй!"},
    {SP_CERERA, "\"Мотылёк\", телеметрия фиксирует биологические объекты. Повторяю: биологические. Будьте осторожны."},
    {SP_PILOT, "\"Кассиопея\", это \"Мотылёк\". Запрашиваю стыковку."},
    {SP_PILOT, "Ответа нет... Но огни стыковочного узла включились. Сами."},
    {SP_RYABOV, "Сами по себе огни не включаются, командир. Мне это не нравится."},
    {SP_COMPUTER, "Внимание. Целостность корпуса критическая."},
    {SP_COMPUTER, "Захват. Выравнивание по оси."},
    {SP_COMPUTER, "Стыковка завершена. Давление выровнено. Шлюз открыт."},
    {SP_RYABOV, "Я останусь у шлюза и буду держать катер под парами. Иди, командир. Я на связи."},
    {SP_PILOT, "Есть кто живой? \"Кассиопея\", ответьте."},
    {SP_PILOT, "Тишина. Только вентиляция... и что-то в ней."},
    {SP_PILOT, "Центральный отсек. Терминал должен быть у северной стены."},
    {SP_PILOT, "Сорок биосигналов. А экипаж - ноль. Тогда кто здесь?"},
    {SP_RYABOV, "Командир, захваты не отпускают катер. Без питания станции мы здесь застряли."},
    {SP_CERERA, "\"Мотылёк\", нужен перезапуск реактора. Три энергоячейки, и захваты отпустят. Мы с вами."},
    {SP_PILOT, "Свет... Кто-то отключил свет."},
    {SP_LANSKAYA, "Стойте! Не стреляйте! Я человек... Я пока ещё человек."},
    {SP_PILOT, "Кто вы?"},
    {SP_LANSKAYA, "Доктор Ланская. Это я привезла образец Т-17 на станцию. Это всё моя вина."},
    {SP_LANSKAYA, "Они не выносят света. Держите фонарь на них, и они отступят. Ячейки - в медотсеке, здесь, в лаборатории, и в каютах."},
    {SP_LANSKAYA, "Запустите реактор. Я буду ждать у шлюза... если доберусь."},
    {SP_LANSKAYA, "Идите. И не бегите - они слышат шаги."},
    {SP_RYABOV, "Захваты держат намертво. Ищи питание, командир. Я прикрою катер."},
    {SP_RYABOV, "Люк открыт! Залезай, командир, уходим!"},
    {SP_PILOT, "Все три ячейки. Теперь - к реактору."},
    {SP_PILOT, "Пульт мёртв. Без ячеек его не запустить."},
    {SP_PILOT, "Ячейки на месте... Запуск."},
    {SP_STATION, "Питание восстановлено. Захваты стыковочного узла разблокированы. Внимание: множественные биосигналы."},
    {SP_PILOT, "Они идут сюда. Все. Бегом к катеру!"},
    {SP_RYABOV, "Захваты отпустили! Командир, я грею двигатели. Быстрее!"},
    {SP_LANSKAYA, "Я добралась до шлюза, я с вашим инженером. Поторопитесь!"},
    {SP_PILOT, "Люк не открывается. Захваты держат катер."},
    {SP_UNKNOWN, "Нам нужен корабль..."},
};
#define SUBQ 8
static const char *voice_key[40] = {"s1_cer1", "s1_ryab1", "s1_pil1", "s1_cer2", "s1_unk1", "s1_ryab2", "s1_pil_contact", "s1_ryab3", "s1_cer3", "s1_pil2", "s1_pil3", "s1_ryab4", "s1_hull", "s1_dock1", "s1_dock2",
    "s2_ryab1", "s2_pil1", "s2_pil2", "s2_hub", "s2_bio", "s2_ryab_clamps", "s2_cer1", "s2_dark", "s2_lan1", "s2_pil_who", "s2_lan2", "s2_lan3", "s2_lan4", "s2_lan_again", "s2_ryab_again", "s2_ryab_wait", "s2_cells",
    "s2_reactor_dead", "s2_reactor", "s2_station", "s2_run", "s2_ryab_run", "s2_lan_radio", "s2_hatch_locked", "s2_captain"};
static struct { int line; float delay, age, dur; int started; } subq[SUBQ];
static int speaking_line = -1;
static int subn;
static void say(int line, float delay)
{
    if (subn >= SUBQ) return;
    subq[subn].line = line; subq[subn].delay = delay; subq[subn].age = 0; subq[subn].started = 0;
    subq[subn].dur = 2.4f + slen(lines[line].text) * 0.028f;
    subn++;
}
static void say_now(int line) { subn = 0; say(line, 0); }
static void subs_update(float dt)
{
    /* the first line plays, the following ones wait for it (their delay counts after it ends) */
    if (!subn) return;
    if (subq[0].delay > 0) { subq[0].delay -= dt; return; }
    if (!subq[0].started) {                      /* the line begins: its voice plays and sets how long the text stays */
        subq[0].started = 1; speaking_line = subq[0].line;
        char full[48]; msg(full, sizeof(full), "v/%s.bsnd", voice_key[subq[0].line]);
        Snd *sn = pak_dir ? snd_get(full) : 0;
        if (sn && snd_ready) { bsnd_play(sn->pcm, sn->frames, sn->rate, 256, 0); subq[0].dur = (float)sn->frames / sn->rate + 0.5f; }
    }
    subq[0].age += dt;
    if (subq[0].age >= subq[0].dur) { for (int i = 1; i < subn; i++) subq[i - 1] = subq[i]; subn--; if (!subn) speaking_line = -1; }
}
static void subs_clear(void) { subn = 0; speaking_line = -1; }

/* ---------------------------------------------------------------- texts */
static const char *note_title[7] = {"ГЛАВНЫЙ ТЕРМИНАЛ - \"КАССИОПЕЯ-7\"", "Журнал дежурного шлюза - сутки 312", "Медицинский журнал - д-р Орлова",
    "Лаборатория - образец Т-17 - д-р Ланская", "Личное письмо - не отправлено", "Записка техника - нацарапано маркером на ящике", "Последняя запись - капитан Громов"};
static const char *note_text[7] = {
    "СОСТОЯНИЕ СИСТЕМ\n\n  РЕАКТОР ............. АВАРИЙНЫЙ ОСТАНОВ (РУЧНОЙ)\n  ПИТАНИЕ ............. РЕЗЕРВ 4%\n  ЖИЗНЕОБЕСПЕЧЕНИЕ .... ОГРАНИЧЕНО\n"
    "  СТЫКОВОЧНЫЕ ЗАХВАТЫ . ЗАБЛОКИРОВАНЫ - НЕТ ПИТАНИЯ\n  ЭКИПАЖ .............. 0 / 14 БИОСИГНАЛОВ\n  ПРОЧИЕ БИОСИГНАЛЫ ... ОШИБКА ДАТЧИКА (>40)\n\n"
    "ДЛЯ ПЕРЕЗАПУСКА РЕАКТОРА ТРЕБУЮТСЯ 3 ЭНЕРГОЯЧЕЙКИ.\nПУЛЬТ РЕАКТОРА - ВОСТОЧНЫЙ ОТСЕК.\n\nПОСЛЕДНИЙ ВХОД: ГРОМОВ А. В. - СУТКИ 331",
    "Приняли челнок с Немезиды. Двенадцать контейнеров ледяных кернов, один с маркировкой Т-17 - под личную ответственность доктора Ланской.\n\n"
    "Контейнер Т-17 был тёплым на ощупь. Лёд при минус ста восьмидесяти не бывает тёплым.\n\nЛанская сказала не забивать голову.\nЗаписал. Забил.",
    "Сутки 315. Техник Валиев: температура 33,9. Жалуется на \"пение в вентиляции\". Зрачки не реагируют на свет - но, когда включаешь лампу, он кричит и закрывает лицо.\n\n"
    "Сутки 316. Ещё четверо с теми же симптомами. Под кожей - тёмные нитевидные структуры, светятся в ультрафиолете.\n\n"
    "Сутки 317. Валиев исчез из изолятора. Замок цел. Решётка вентиляции вырвана изнутри.\n\nОни не выносят яркого света. Держите лампы включёнными.\nДержите лампы включёнными.",
    "Это не бактерия и не вирус. Это архитектор. Т-17 не убивает носителя - он перестраивает его. Кости удлиняются, нервная система становится частью общей сети.\n\n"
    "Они слышат друг друга. Они слышат нас.\n\nЕсли \"Церера\" кого-нибудь пришлёт - образец не должен покинуть станцию. Ни в каком виде. Ни в ком.",
    "Сонечка, папа скоро вернётся. Здесь очень красиво: под нами огромная планета в полоску, как твой мармелад.\n\n"
    "Пишу при лампе - на станции опять отключили питание. Не бойся темноты, солнышко. В темноте ничего нет.\n\n. . .\n\n"
    "Я слышу, как оно поёт за стеной. Оно знает твоё имя.\nОткуда оно знает твоё имя",
    "Кто читает: энергоячейки для перезапуска реактора - в медотсеке, лаборатории и каютах. Я разнёс их, чтобы ОНИ не собрали всё в одном месте. Они понимают, зачем нужны ячейки.\n\n"
    "Три ячейки в пульт реактора - и захваты шлюза отпустят.\n\nНе бегай: они слышат шаги. Береги фонарь - свет их жжёт. Пока светишь - они пятятся.",
    "Сутки 331. Я заглушил реактор сам. Без питания захваты держат все корабли. Никто не улетит - и ничто не улетит.\n\n"
    "\"Церера\" не отвечает. Или отвечает не \"Церера\".\n\nЕсли ты читаешь это - значит, огни шлюза включили не мы. Оно хотело, чтобы ты пристыковался. Ему нужен корабль.\n\nНе дай ему уйти с тобой.",
};

/* ---------------------------------------------------------------- UI helpers */
static void text(BgxCanvas *c, int x, int y, const char *s, unsigned int color) { bgx_text_shadow(c, x, y, s, color, ui); }
static int tw(const char *s) { return bgx_text_width(s, ui); }
static int lh(void) { return 18 * ui; }
static int hit(int x, int y, int w, int h) { return mouse_x >= x && mouse_x < x + w && mouse_y >= y && mouse_y < y + h; }
static int button(BgxCanvas *c, int x, int y, int w, int h, const char *label, unsigned int col, int active, int lclick)
{
    int over = hit(x, y, w, h);
    bgx_fill(c, x, y, w, h, active ? 0xffffff : 0x101418);
    bgx_fill(c, x + 1, y + 1, w - 2, h - 2, over ? col + 0x303030 : col);
    text(c, x + (w - tw(label)) / 2, y + (h - 16 * ui) / 2, label, 0xffffff);
    return lclick && over;
}
/* draws a string wrapped to maxc characters, breaking at spaces and at \n; returns the number of lines */
static int wrapped(BgxCanvas *c, int x, int y, const char *s, int maxc, unsigned int col, int maxlines)
{
    char line[200];
    int lines_n = 0;
    while (*s && lines_n < maxlines) {
        int n = 0, cp = 0, lastsp = -1, nl = 0;
        while (s[n] && cp < maxc) {
            if (s[n] == '\n') { nl = 1; break; }
            if (s[n] == ' ') lastsp = n;
            if (((unsigned char)s[n] & 0xc0) != 0x80) cp++;
            n++;
            while (s[n] && ((unsigned char)s[n] & 0xc0) == 0x80) n++;
        }
        int adv = n;
        if (!nl && s[n] && lastsp > 0) { n = lastsp; adv = n; }
        int m = n < 198 ? n : 198;
        for (int i = 0; i < m; i++) line[i] = s[i];
        line[m] = 0;
        text(c, x, y + lines_n * lh(), line, col);
        lines_n++;
        s += adv; if (nl) s++;
        while (*s == ' ') s++;
    }
    return lines_n;
}
static void draw_subtitles(BgxCanvas *c)
{
    if (!subn || subq[0].delay > 0) return;
    const Line *l = &lines[subq[0].line];
    int maxc = view_w / (8 * ui) - 12;
    if (maxc > 90) maxc = 90;
    int w = maxc * 8 * ui + 16, x = view_w / 2 - w / 2, y = view_h - 96 * ui;
    bgx_blend(c, x, y - 4, w, 4 * lh() + 8, 0x000000, 150);
    text(c, x + 8, y, speaker_name[l->who], speaker_col[l->who]);
    wrapped(c, x + 8, y + lh(), l->text, maxc, 0xffffff, 3);
}
static void sg_quad(float x0, float y0, float z0, float x1, float y1, float z1, float x2, float y2, float z2, float x3, float y3, float z3)
{
    glVertex3f(x0, y0, z0); glVertex3f(x1, y1, z1); glVertex3f(x2, y2, z2); glVertex3f(x3, y3, z3);
}
/* an axis-aligned box with a flat shade per face; texture coordinates follow the size (sg_uv = repeats per metre) */
static float sg_uv = 0.25f;
static void sg_face(float r, float g, float b, float a0, float a1, float b0, float b1, float x0, float y0, float z0, float x1, float y1, float z1, float x2, float y2, float z2, float x3, float y3, float z3)
{
    glColor3f(r, g, b);
    glTexCoord2f(a0 * sg_uv, b0 * sg_uv); glVertex3f(x0, y0, z0); glTexCoord2f(a1 * sg_uv, b0 * sg_uv); glVertex3f(x1, y1, z1);
    glTexCoord2f(a1 * sg_uv, b1 * sg_uv); glVertex3f(x2, y2, z2); glTexCoord2f(a0 * sg_uv, b1 * sg_uv); glVertex3f(x3, y3, z3);
}
static void sg_box(float x0, float y0, float z0, float x1, float y1, float z1, float r, float g, float b)
{
    sg_face(r, g, b, x0, x1, z0, z1, x0, y1, z0, x0, y1, z1, x1, y1, z1, x1, y1, z0);
    sg_face(r * 0.8f, g * 0.8f, b * 0.8f, x0, x1, y0, y1, x0, y0, z1, x1, y0, z1, x1, y1, z1, x0, y1, z1);
    sg_face(r * 0.8f, g * 0.8f, b * 0.8f, x0, x1, y0, y1, x1, y0, z0, x0, y0, z0, x0, y1, z0, x1, y1, z0);
    sg_face(r * 0.62f, g * 0.62f, b * 0.62f, z0, z1, y0, y1, x1, y0, z1, x1, y0, z0, x1, y1, z0, x1, y1, z1);
    sg_face(r * 0.62f, g * 0.62f, b * 0.62f, z0, z1, y0, y1, x0, y0, z0, x0, y0, z1, x0, y1, z1, x0, y1, z0);
    sg_face(r * 0.45f, g * 0.45f, b * 0.45f, x0, x1, z0, z1, x0, y0, z0, x1, y0, z0, x1, y0, z1, x0, y0, z1);
}
static void sg_boxc(unsigned int c, float k, float x0, float y0, float z0, float x1, float y1, float z1)
{
    sg_box(x0, y0, z0, x1, y1, z1, (c >> 16 & 255) / 255.0f * k, (c >> 8 & 255) / 255.0f * k, (c & 255) / 255.0f * k);
}
