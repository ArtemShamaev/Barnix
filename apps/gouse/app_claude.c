/* Claude: a launcher window for Claude Code on the web. It opens claude.ai in Gouse Web;
 * "Continue with Google" is chosen on the site's own sign-in page. */
#include "gouse.h"

enum { B_CODE = 1, B_LOGIN, B_CHAT };
static void paint(GWindow *w, BgxCanvas *c)
{
    bgx_fill(c, 0, 0, w->w, w->h, g_theme.face);
    bgx_fill(c, 0, 0, w->w, 54, 0xd97757);
    g_text(c, 16, 10, "Claude Code", 0xffffff);
    g_text(c, 16, 30, "Anthropic's coding agent, in Gouse Web", 0xffe8dc);
    int y = 66;
    static const char *const lines[] = {
        "1. Press 'Sign in' and choose 'Continue with Google'",
        "    on the claude.ai page that opens in Gouse Web.",
        "2. After signing in press 'Open Claude Code'.",
        "",
        "The pages need the browser engine of Gouse Web; if a page",
        "does not work, open the same address on another computer."};
    for (unsigned int i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) { g_text(c, 16, y, lines[i], g_theme.text); y += 16; }
    g_button(w, c, B_LOGIN, 16, y + 10, 150, 30, "Sign in");
    g_button(w, c, B_CODE, 176, y + 10, 170, 30, "Open Claude Code");
    g_button(w, c, B_CHAT, 356, y + 10, 100, 30, "Chat");
}
static void event(GWindow *w, GEvent *e)
{
    if (e->type != EV_COMMAND) return;
    if (e->id == B_LOGIN) g_browse("https://claude.ai/login");
    else if (e->id == B_CODE) g_browse("https://claude.ai/code");
    else if (e->id == B_CHAT) g_browse("https://claude.ai/new");
    (void)w;
}
const GApp app_claude = {"Claude Code", "Claude Code on the web (sign in with Google)", ICON_CLAUDE, 480, 280, 400, 240, APP_SINGLE, 0, 0, 0, 0, event, 0, paint, 0};
