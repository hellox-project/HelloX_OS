/*===============================================================
 * Blue Editor v1.2 - Text editor for HelloX OS
 *
 * Features:
 *   - Full-screen text editing (80x25 VGA/serial console)
 *   - File load/save via HelloX file API
 *   - Tab → 4 spaces
 *   - Arrow keys, Home, End, PgUp, PgDn via escape sequences
 *   - Insert/delete, Enter, Backspace
 *   - Ctrl+W = Save, Ctrl+X = Quit (reliable ASCII chars)
 *   - Auto-save on quit if modified
 *   - Status bar: filename, modified, line:col, hotkeys
 *   - Double-buffered rendering (minimal flicker)
 *
 * Key handling (serial console compatible):
 *   - Escape sequences: ESC [ A/B/C/D = arrows, etc.
 *   - Ctrl+W = save, Ctrl+X = quit+save
 *   - Backspace, Delete, Enter all work
 *
 * Build:   make in ~/hellox/hellox_lib/edit/
 * Run:     loadapp c:\\edit.exe <filename>
 *===============================================================*/

#include "hellox.h"

/* Freestanding runtime helpers (clang may emit calls to these). */
void* memcpy(void* d, const void* s, unsigned long n)
{
    unsigned long i;
    char* cd = (char*)d;
    const char* cs = (const char*)s;
    for (i = 0; i < n; i++) cd[i] = cs[i];
    return d;
}

/* ---- Constants ---- */
#define MAX_LINES      1000
#define MAX_LINE_LEN   256
#define BUF_SIZE       (80 * 1024)     /* 80KB text buffer */
#define COLS           80
#define ROWS           25
#define EDIT_ROWS      (ROWS - 1)      /* 24 edit lines, 1 status bar */
#define TAB_SIZE       4

/* ---- Editor State ---- */
static char tb[BUF_SIZE];          /* text buffer */
static int  ls[MAX_LINES];         /* line start offset in tb */
static int  ll[MAX_LINES];         /* line length */
static int  nl;                     /* number of lines */
static int  cr, cc;                 /* cursor row, col (0-based) */
static int  sr;                     /* scroll row (first visible line) */
static int  mod;                    /* modified flag */
static char fn[MAX_FILE_NAME_LEN]; /* current filename */
static int  hf;                     /* has file */
static int  run;                    /* running flag */

/* Escape sequence state: tracks multi-byte sequences across GetMessage calls. */
#define ESC_NONE    0   /* no escape in progress */
#define ESC_GOT     1   /* received ESC (27), waiting for next char */
#define ESC_CSI     2   /* received ESC [ , waiting for terminator */
#define ESC_SS3     3   /* received ESC O , waiting for terminator */
static int esc_state = ESC_NONE;
static int esc_param[4];    /* numeric parameters for CSI sequences */
static int esc_pcount;      /* number of digits collected */
static int esc_first;       /* first char after [ or O */

/* ---- Inline syscall helpers ---- */

static void pch(char ch)
{
    unsigned long v = 0x0700UL + (unsigned char)ch;
    __asm__ volatile (
        "movl %0, %%edi\n\tmovl %1, %%eax\n\tint %2\n\t"
        :: "m"(v), "i"(0x2E), "i"(0x7F)
        : "eax", "edi", "memory"
    );
}

static void setcur(int x, int y)
{
    __asm__ volatile (
        "push %%edi\n\tpush %%esi\n\tpush %%eax\n\t"
        "movl %0, %%edi\n\tmovl %1, %%esi\n\tmovl %2, %%eax\n\tint %3\n\t"
        "pop %%eax\n\tpop %%esi\n\tpop %%edi\n\t"
        :: "m"(x), "m"(y), "i"(0x3C), "i"(0x7F)
        : "eax", "esi", "edi", "memory"
    );
}

static void pch_at(int x, int y, char ch, int attr)
{
    unsigned long v = (unsigned)(attr << 8) | (unsigned char)ch;
    __asm__ volatile (
        "movl %0, %%edi\n\tmovl %1, %%eax\n\tint %2\n\t"
        :: "m"(v), "i"(0x2E), "i"(0x7F)
        : "eax", "edi", "memory"
    );
}

/* ---- Buffer ops ---- */

static void bi(void)
{
    int i;
    nl = 1; ls[0] = 0; ll[0] = 0; tb[0] = 0;
    cr = 0; cc = 0; sr = 0; mod = 0; hf = 0; run = 1; fn[0] = 0;
    esc_state = ESC_NONE;
    for (i = 0; i < 4; i++) esc_param[i] = 0;
    esc_pcount = 0;
}

static void ins(int r, int c, char ch)
{
    int i, tot;
    if (r < 0 || r >= nl) return;
    if (c < 0 || c > ll[r]) return;
    if (ll[r] >= MAX_LINE_LEN - 1) return;
    tot = 0;
    for (i = r; i < nl; i++) tot += ll[i];
    tot -= c;
    for (i = tot; i > 0; i--)
        tb[ls[r] + c + i] = tb[ls[r] + c + i - 1];
    tb[ls[r] + c] = ch;
    ll[r]++;
    for (i = r + 1; i < nl; i++) ls[i]++;
    mod = 1;
}

static void del(int r, int c)
{
    int i;
    if (r < 0 || r >= nl || c < 0 || c >= ll[r]) return;
    for (i = c; i < ll[r] - 1; i++)
        tb[ls[r] + i] = tb[ls[r] + i + 1];
    ll[r]--;
    for (i = r + 1; i < nl; i++) ls[i]--;
    mod = 1;
}

static void split(int r, int c)
{
    int i, tail;
    if (nl >= MAX_LINES) return;
    if (r < 0 || r >= nl) return;
    if (c < 0 || c > ll[r]) c = ll[r];
    tail = ll[r] - c;
    for (i = nl; i > r + 1; i--) { ls[i] = ls[i-1]; ll[i] = ll[i-1]; }
    ls[r+1] = ls[r] + c; ll[r+1] = tail; ll[r] = c;
    nl++; mod = 1;
}

static void join(int r)
{
    int i;
    if (r < 0 || r >= nl - 1) return;
    ll[r] += ll[r+1];
    for (i = r+1; i < nl-1; i++) { ls[i] = ls[i+1]; ll[i] = ll[i+1]; }
    nl--; mod = 1;
}

/* ---- File I/O ---- */

static int fload(const char* name)
{
    HANDLE h;
    DWORD sz, rd;
    int i, pos, line;
    char* p;

    h = CreateFile((char*)name, FILE_ACCESS_READ | FILE_OPEN_ALWAYS, 0, NULL);
    if (!h || h == (void*)-1) return -1;
    sz = GetFileSize(h, NULL);
    if (sz == 0 || sz >= BUF_SIZE - 4) { CloseFile(h); return -2; }
    if (!ReadFile(h, sz, tb, &rd)) { CloseFile(h); return -3; }
    tb[rd] = 0; CloseFile(h);

    p = tb; line = 0; ls[0] = 0; pos = 0;
    while (*p && line < MAX_LINES) {
        if (*p == '\n') {
            if (pos > 0 && tb[ls[line] + pos - 1] == '\r') pos--;
            ll[line] = pos; line++;
            if (line >= MAX_LINES) break;
            p++; ls[line] = (int)(p - tb); pos = 0;
        } else { p++; pos++; }
    }
    nl = (line == 0) ? 1 : line;
    for (i = 0; name[i] && i < MAX_FILE_NAME_LEN-1; i++) fn[i] = name[i];
    fn[i] = 0; hf = 1; mod = 0;
    return 0;
}

static int fsave(void)
{
    HANDLE h; DWORD wr;
    char out[BUF_SIZE];
    int i, j, p = 0;

    if (!hf || !fn[0]) return -1;
    for (i = 0; i < nl && p < BUF_SIZE - 4; i++) {
        char* ln = tb + ls[i];
        for (j = 0; j < ll[i] && p < BUF_SIZE - 4; j++) out[p++] = ln[j];
        out[p++] = '\r'; out[p++] = '\n';
    }
    h = CreateFile(fn, FILE_ACCESS_WRITE | FILE_OPEN_ALWAYS, 0, NULL);
    if (!h || h == (void*)-1) return -2;
    if (!WriteFile(h, p, out, &wr)) { CloseFile(h); return -3; }
    CloseFile(h); mod = 0;
    /* Flash status bar: show "Saved!" */
    {
        int ci;
        for (ci = 0; ci < COLS; ci++)
            pch_at(ci, EDIT_ROWS, ' ', 0x2A);  /* bright green bg */
        {
            char msg[] = "  Saved!  ";
            int i2;
            for (i2 = 0; msg[i2]; i2++)
                pch_at(i2, EDIT_ROWS, msg[i2], 0x2A);
        }
        setcur(cc, (cr - sr < EDIT_ROWS) ? cr - sr : EDIT_ROWS - 1);
    }
    return 0;
}

/* ---- Screen rendering (double-buffered) ---- */

#define SCRN_BUF_SZ (COLS * ROWS)
static char sc[SCRN_BUF_SZ];
static int  sa[SCRN_BUF_SZ];

static void scr_put(int x, int y, char ch, int attr)
{
    int i = y * COLS + x;
    if (x < 0 || x >= COLS || y < 0 || y >= ROWS) return;
    sc[i] = ch; sa[i] = attr;
}

static int psc[SCRN_BUF_SZ];
static int psa[SCRN_BUF_SZ];
static int si;

static void scr_flush(void)
{
    int i;
    if (!si) {
        for (i = 0; i < SCRN_BUF_SZ; i++) { psc[i] = -1; psa[i] = -1; }
        si = 1;
    }
    for (i = 0; i < SCRN_BUF_SZ; i++) {
        if ((int)sc[i] != psc[i] || sa[i] != psa[i]) {
            setcur(i % COLS, i / COLS);
            pch_at(i % COLS, i / COLS, sc[i], sa[i]);
            psc[i] = sc[i];
            psa[i] = sa[i];
        }
    }
}

static void render(void)
{
    int c, bl, sl;

    /* Content area */
    for (sl = 0; sl < EDIT_ROWS; sl++) {
        bl = sr + sl;
        for (c = 0; c < COLS; c++) {
            char ch = ' ';
            int attr = 0x07;
            if (bl < nl && c < ll[bl]) {
                ch = tb[ls[bl] + c];
                if ((unsigned char)ch < 0x20) ch = '.';
            }
            if (bl == cr) {
                attr = 0x70;
                if (c == cc) attr = 0x0F;
            }
            scr_put(c, sl, ch, attr);
        }
    }

    /* Status bar */
    {
        int pos = 0;
        int i;
        for (c = 0; c < COLS; c++)
            scr_put(c, EDIT_ROWS, ' ', 0x1E);
        if (hf) {
            for (i = 0; fn[i] && pos < COLS - 2; i++)
                scr_put(pos++, EDIT_ROWS, fn[i], 0x1E);
        }
        if (mod) scr_put(pos++, EDIT_ROWS, '*', 0x1E);
        scr_put(pos++, EDIT_ROWS, ' ', 0x1E);
        /* line:col */
        {
            int n = cr + 1, ni = 0, j;
            char nb[16];
            if (n == 0) nb[ni++] = '0';
            else {
                char rv[12]; int ri = 0;
                while (n > 0) { rv[ri++] = '0' + (n % 10); n /= 10; }
                while (ri > 0) nb[ni++] = rv[--ri];
            }
            for (j = 0; j < ni && pos < COLS - 1; j++)
                scr_put(pos++, EDIT_ROWS, nb[j], 0x1E);
        }
        scr_put(pos++, EDIT_ROWS, ':', 0x1E);
        {
            int n = cc + 1, ni = 0, j;
            char nb[16];
            if (n == 0) nb[ni++] = '0';
            else {
                char rv[12]; int ri = 0;
                while (n > 0) { rv[ri++] = '0' + (n % 10); n /= 10; }
                while (ri > 0) nb[ni++] = rv[--ri];
            }
            for (j = 0; j < ni && pos < COLS - 1; j++)
                scr_put(pos++, EDIT_ROWS, nb[j], 0x1E);
        }
        /* Help text */
        {
            char help[] = " ^W:Save ^X:Quit ";
            int hl = 0;
            while (help[hl]) hl++;
            int hs = COLS - hl;
            if (hs < 0) hs = 0;
            while (pos < hs && pos < COLS)
                scr_put(pos++, EDIT_ROWS, ' ', 0x1E);
            for (i = 0; help[i] && pos < COLS; i++)
                scr_put(pos++, EDIT_ROWS, help[i], 0x1E);
        }
    }

    scr_flush();

    {
        int sy = cr - sr;
        if (sy < 0) sy = 0;
        if (sy >= EDIT_ROWS) sy = EDIT_ROWS - 1;
        setcur(cc, sy);
    }
}

static void ensure(void)
{
    if (cr < sr) sr = cr;
    if (cr >= sr + EDIT_ROWS) sr = cr - EDIT_ROWS + 1;
    if (cc < 0) cc = 0;
    if (cc > ll[cr]) cc = ll[cr];
}

/* ---- Escape sequence dispatching ---- */

/* Execute an action based on parsed VK code. */
static void do_vkey(int vk)
{
    switch (vk) {
    case 37: /* LEFT */
        if (cc > 0) cc--;
        else if (cr > 0) { cr--; cc = ll[cr]; }
        break;
    case 39: /* RIGHT */
        if (cc < ll[cr]) cc++;
        else if (cr < nl - 1) { cr++; cc = 0; }
        break;
    case 38: /* UP */
        if (cr > 0) { cr--; if (cc > ll[cr]) cc = ll[cr]; }
        break;
    case 40: /* DOWN */
        if (cr < nl - 1) { cr++; if (cc > ll[cr]) cc = ll[cr]; }
        break;
    case 36: /* HOME */
        cc = 0;
        break;
    case 35: /* END */
        cc = ll[cr];
        break;
    case 33: /* PGUP */
        cr -= EDIT_ROWS; if (cr < 0) cr = 0;
        if (cc > ll[cr]) cc = ll[cr];
        break;
    case 34: /* PGDN */
        cr += EDIT_ROWS; if (cr >= nl) cr = nl - 1;
        if (cc > ll[cr]) cc = ll[cr];
        break;
    case 46: /* DELETE */
        if (cc < ll[cr]) del(cr, cc);
        else if (cr < nl - 1) join(cr);
        break;
    case 113: /* F2 */
        fsave();
        break;
    case 121: /* F10 */
        run = 0;
        break;
    }
}

/* Process a completed escape sequence. Returns 1 if handled. */
static int handle_escape_seq(void)
{
    int param = 0;
    int i;

    if (esc_state == ESC_GOT) {
        /* ESC then something unexpected - standalone ESC. Ignore. */
        esc_state = ESC_NONE;
        return 0;
    }

    if (esc_state == ESC_CSI) {
        /* ESC [ ... terminated */
        /* Calculate numeric parameter */
        for (i = 0; i < esc_pcount; i++) {
            param = param * 10 + esc_param[i];
        }

        /* '~' terminated: numeric parameter */
        if (esc_first == '~') {
            switch (param) {
            case 1:  do_vkey(36);  break;  /* Home */
            case 2:  do_vkey(45);  break;  /* Insert */
            case 3:  do_vkey(46);  break;  /* Delete */
            case 4:  do_vkey(35);  break;  /* End */
            case 5:  do_vkey(33);  break;  /* PgUp */
            case 6:  do_vkey(34);  break;  /* PgDn */
            case 11: do_vkey(112); break;  /* F1 */
            case 12: do_vkey(113); break;  /* F2 */
            case 13: do_vkey(114); break;  /* F3 */
            case 14: do_vkey(115); break;  /* F4 */
            case 15: do_vkey(116); break;  /* F5 */
            case 17: do_vkey(117); break;  /* F6 */
            case 18: do_vkey(118); break;  /* F7 */
            case 19: do_vkey(119); break;  /* F8 */
            case 20: do_vkey(120); break;  /* F9 */
            case 21: do_vkey(121); break;  /* F10 */
            case 23: do_vkey(122); break;  /* F11 */
            case 24: do_vkey(123); break;  /* F12 */
            }
        } else {
            /* Letter terminator: A=up, B=down, C=right, D=left */
            switch (esc_first) {
            case 'A': do_vkey(38); break;
            case 'B': do_vkey(40); break;
            case 'C': do_vkey(39); break;
            case 'D': do_vkey(37); break;
            case 'H': do_vkey(36); break;  /* Home */
            case 'F': do_vkey(35); break;  /* End */
            }
        }
    }

    if (esc_state == ESC_SS3) {
        /* ESC O character: function key */
        switch (esc_first) {
        case 'P': do_vkey(112); break;  /* F1 */
        case 'Q': do_vkey(113); break;  /* F2 */
        case 'R': do_vkey(114); break;  /* F3 */
        case 'S': do_vkey(115); break;  /* F4 */
        }
    }

    esc_state = ESC_NONE;
    return 1;
}

/* Feed one character into the escape sequence state machine.
 * Returns 1 if the char was consumed as part of an escape sequence,
 * 0 if it should be processed as a regular key. */
static int feed_escape(unsigned char ch)
{
    if (esc_state == ESC_NONE) {
        if (ch == 27) {
            esc_state = ESC_GOT;
            return 1;  /* consumed */
        }
        return 0;  /* not an escape */
    }

    if (esc_state == ESC_GOT) {
        /* After ESC, check for [ or O */
        if (ch == '[') {
            esc_state = ESC_CSI;
            esc_pcount = 0;
            return 1;
        }
        if (ch == 'O') {
            esc_state = ESC_SS3;
            esc_first = 0;
            return 1;
        }
        /* ESC then something else - standalone ESC followed by a key.
         * Process the current char as a regular key. */
        esc_state = ESC_NONE;
        return 0;  /* Let the caller process this char */
    }

    if (esc_state == ESC_CSI) {
        /* Collecting digits or terminator */
        if (ch >= '0' && ch <= '9' && esc_pcount < 4) {
            esc_param[esc_pcount++] = ch - '0';
            return 1;
        }
        /* Terminator: '~' or letter */
        esc_first = ch;
        handle_escape_seq();
        return 1;
    }

    if (esc_state == ESC_SS3) {
        /* Expecting a single character */
        esc_first = ch;
        handle_escape_seq();
        return 1;
    }

    /* Fallback */
    esc_state = ESC_NONE;
    return 0;
}

/* ---- Key processing ---- */

static void hkey(unsigned short cmd, unsigned short wp, unsigned long lp)
{
    unsigned char ch;
    int i;

    /* Try VKDOWN first (for VGA/PS2 keyboard with direct VK codes) */
    if (cmd == KERNEL_MESSAGE_VKDOWN) {
        unsigned char vk = (unsigned char)(wp & 0xFF);
        do_vkey((int)vk);
        return;
    }

    /* Only process AKDOWN */
    if (cmd != KERNEL_MESSAGE_AKDOWN) return;

    ch = (unsigned char)(lp & 0xFF);

    /* Feed into escape sequence parser */
    if (esc_state != ESC_NONE) {
        if (feed_escape(ch)) {
            return;  /* consumed by escape sequence */
        }
        /* If feed_escape returns 0 after ESC_GOT, the ESC was spurious
         * and ch is a regular character - fall through to process it */
    }

    /* If NOT in escape mode, check for ESC start */
    if (ch == 27) {
        esc_state = ESC_GOT;
        return;
    }

    /* Now process regular characters */
    switch (ch) {
    case 13: /* Enter */
        split(cr, cc);
        cr++; cc = 0;
        break;

    case 8: /* Backspace */
        if (cc > 0) { cc--; del(cr, cc); }
        else if (cr > 0) {
            int pl = ll[cr - 1];
            join(cr - 1); cr--; cc = pl;
        }
        break;

    case 9: /* Tab */
        for (i = 0; i < TAB_SIZE; i++) {
            ins(cr, cc, ' '); cc++;
        }
        break;

    /* Ctrl+W (23) = Save */
    case 23:
        fsave();
        break;

    /* Ctrl+X (24) = Save and Quit */
    case 24:
        run = 0;
        break;

    /* Control chars that insert as-is (Ctrl+A..Ctrl+Z except those handled) */
    default:
        if (ch >= 0x20 && ch <= 0x7E) {
            ins(cr, cc, ch); cc++;
        }
        break;
    }
}

/* ---- Entry ---- */

int _hx_main(int argc, char* argv[])
{
    MSG msg;
    int i;

    bi();

    /* Quick clear screen */
    for (i = 0; i < COLS * ROWS; i++)
        pch_at(i % COLS, i / COLS, ' ', 0x07);
    setcur(0, 0);

    /* Load file if given */
    if (argc > 1 && argv[1]) {
        int rc = fload(argv[1]);
        if (rc == -1 || rc == -2) {
            /* New file */
            for (i = 0; argv[1][i] && i < MAX_FILE_NAME_LEN - 1; i++)
                fn[i] = argv[1][i];
            fn[i] = 0; hf = 1;
        }
    }

    si = 0;
    render();

    while (run) {
        if (GetMessage(&msg)) {
            hkey(msg.command, msg.wParam, msg.lParam);
            ensure();
            render();
        }
    }

    /* Auto-save on quit */
    if (mod && hf) {
        fsave();
    }

    setcur(0, 0);
    pch('\r'); pch('\n');
    return 0;
}
