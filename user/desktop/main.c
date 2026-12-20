#include "ui.h"
#include "files.h"
#include "ulib.h"

enum window { NONE, SHELL, PREFS, BROWSER, WINDOW_COUNT };
enum popup { CLOSED, MENU, CONFIRM_REBOOT, CONFIRM_OFF, FAILED_POWER, FAILED_MOS };
static enum window focus, drag;
static enum popup popup;
static Rect windows[WINDOW_COUNT], normal[WINDOW_COUNT];
static int minimized[WINDOW_COUNT], maximized[WINDOW_COUNT];
static int mx, my, grab_x, grab_y;
static int mos_pid, settings_open, files_open;
static enum window order[WINDOW_COUNT] = {NONE,SHELL,PREFS,BROWSER};
static struct tty_screen screen;
static const uint32_t accents[] = {0x65baff, 0x9e91ff, 0xff86ac, 0xffba70, 0x54dbc0};

#define R(x,y,w,h) ((Rect){(x),(y),(w),(h)})
#define ICON R(20,68,104,116)
#define FILE_ICON R(132,68,104,116)
#define TOP_GEAR R(width-108,0,48,48)
#define TOP_POWER R(width-56,0,48,48)
#define MENU_BOX R(width-234,56,222,108)
#define DIALOG R(width/2-196,height/2-79,392,158)

static int inside(Rect r) {
    return mx >= r.x && mx < r.x+r.w && my >= r.y && my < r.y+r.h;
}

static int clamp(int x, int lo, int hi) {
    return x < lo ? lo : x > hi ? hi : x;
}

static int opened(enum window id) {
    if (id == SHELL) return mos_pid > 0;
    if (id == BROWSER) return files_open;
    return id == PREFS && settings_open;
}

static int visible(enum window id) {
    return opened(id) && !minimized[id];
}

static enum window top_visible(void) {
    for (int i = WINDOW_COUNT-1; i > 0; i--)
        if (visible(order[i])) return order[i];
    return NONE;
}

static void focus_window(enum window id) {
    focus = id;
    if (id == BROWSER) {
        files_refresh();
        damage(windows[id]);
    }
}

static void raise_window(enum window id) {
    if (focus == id) return;
    int i = 1;
    while (order[i] != id) i++;
    for (; i < WINDOW_COUNT-1; i++) order[i] = order[i+1];
    order[i] = id;
    focus_window(id);
}

static void activate(enum window id) {
    if (id == SHELL && !opened(id)) {
        mos_pid = sys_tty_open();
        if (mos_pid < 0) {
            popup = FAILED_MOS;
            return;
        }
        sys_tty_read(&screen);
    }
    if (id == PREFS) settings_open = 1;
    if (id == BROWSER) {
        files_open = 1;
        if (focus == id) focus_window(id);
    }
    minimized[id] = 0;
    raise_window(id);
}

static void close_window(enum window id) {
    if (id == SHELL) {
        if (mos_pid > 0) sys_kill(mos_pid);
        mos_pid = 0;
    } else if (id == BROWSER) {
        files_open = 0;
        files_reset();
    } else settings_open = 0;
    if (maximized[id]) windows[id] = normal[id];
    maximized[id] = minimized[id] = 0;
    if (focus == id) focus_window(top_visible());
    drag = NONE;
}

static Rect dock(void) {
    int count = opened(SHELL) + opened(PREFS) + opened(BROWSER);
    int w = 190 + (count ? 16 + 156*count : 0);
    return R((width-w)/2,height-84,w,68);
}

static Rect task(enum window id) {
    Rect d = dock();
    int x = d.x+198;
    for (enum window i = SHELL; i < id; i++) if (opened(i)) x += 156;
    return R(x,d.y+10,148,48);
}

static Rect palette(void) {
    Rect r = windows[PREFS];
    return R(r.x+(r.w-376)/2,r.y+(r.h-450)/2,376,450);
}

static Rect theme_button(int is_light) {
    Rect r = palette();
    return R(r.x+133+(is_light ? 0 : 109),r.y+51,107,34);
}

static Rect preview(int i) {
    Rect r = palette();
    return R(r.x+16+184*(i%2),r.y+208+118*(i/2),160,90);
}

static Rect swatch(int i) {
    Rect r = palette();
    return R(r.x+28+68*i,r.y+118,49,49);
}

enum control { CLOSE, MAXIMIZE, MINIMIZE };

static Rect button(Rect r, enum control c) {
    return R(r.x+r.w-40-36*c,r.y+4,32,32);
}

static void panel(Rect r, uint32_t edge, uint32_t fill) {
    shadow(r,15);
    box(r,15,edge);
    box(R(r.x+1,r.y+1,r.w-2,r.h-2),14,fill);
}

static enum label title_for(enum window id) {
    if (id == BROWSER) return FILES;
    if (id == PREFS) return SETTINGS;
    return screen.mode == TTY_SHELL ? MOS : MINO;
}

static void draw_window(enum window id) {
    if (!visible(id)) return;
    Rect r = windows[id], b = button(r,CLOSE);
    int active = focus == id;
    panel(r,EDGE,INK);
    box(R(r.x+1,r.y+1,r.w-2,39),14,PANEL);
    box(R(r.x+1,r.y+20,r.w-2,20),0,PANEL);
    if (id == SHELL) terminal_icon(r.x+24,r.y+20,24);
    else if (id == BROWSER) folder_icon(r.x+24,r.y+20,24);
    else gear(r.x+24,r.y+20,TEXT,PANEL);
    label(title_for(id),r.x+46,r.y+20,active ? TEXT : MUTED);
    Rect m = button(r,MINIMIZE), z = button(r,MAXIMIZE);
    if (inside(m)) box(m,9,HOVER);
    stroke(m.x+10,m.y+19,12,0,1,TEXT);
    uint32_t bg = inside(z) ? HOVER : PANEL;
    if (inside(z)) box(z,9,bg);
    if (maximized[id]) {
        box(R(z.x+12,z.y+8,12,12),2,TEXT);
        box(R(z.x+14,z.y+10,8,8),1,bg);
        z.x -= 2;
        z.y += 2;
    }
    box(R(z.x+10,z.y+10,12,12),2,TEXT);
    box(R(z.x+12,z.y+12,8,8),1,bg);
    if (inside(b)) box(b,9,0xac354e);
    uint32_t cross = inside(b) ? 0xffffff : TEXT;
    stroke(b.x+11,b.y+11,10,10,1,cross);
    stroke(b.x+21,b.y+11,-10,10,1,cross);
    if (id == BROWSER) { files_draw(r); return; }
    if (id == SHELL) {
        console(r,&screen,active && popup == CLOSED);
        return;
    }
    r = palette();
    label(APPEARANCE,r.x+16,r.y+68,TEXT);
    for (int i = 0; i < 2; i++) {
        Rect t = theme_button(i);
        box(t,9,i == light ? accent : PANEL);
        centered(i ? LIGHT : DARK,t,i == light ? 0x202024 : TEXT);
    }
    label(ACCENT,r.x+16,r.y+104,MUTED);
    for (int i = 0; i < 5; i++) {
        Rect s = swatch(i);
        int x = s.x+24, y = s.y+24;
        if (accent == accents[i] || inside(s)) disk(x,y,24,TEXT);
        disk(x,y,22,INK);
        disk(x,y,19,accents[i]);
        if (accent == accents[i]) {
            stroke(x-7,y,5,5,1,0x212124);
            stroke(x-2,y+5,10,-10,1,0x212124);
        }
    }
    label(WALLPAPERS,r.x+16,r.y+187,TEXT);
    if (save_failed || theme_failed) label(UNSAVED,r.x+128,r.y+187,DANGER);
    for (int i = 0; i < 4; i++) {
        Rect t = preview(i);
        box(R(t.x-3,t.y-3,t.w+6,t.h+6),4,i == wallpaper ? accent : EDGE);
        thumbnail(t,i);
        centered(GREMLIN+i,R(t.x-10,t.y+t.h+2,180,24),i == wallpaper ? TEXT : MUTED);
    }
}

static void draw_panels(void) {
    tint(R(0,0,width,48),0,PANEL,234);
    tint(R(0,47,width,1),0,TEXT,30);
    // Small orbital mark.
    disk(29,23,10,0x65baff);
    stroke(14,30,30,-14,2,PANEL);
    stroke(14,30,30,-14,1,TEXT);
    label(MINUX,54,23,TEXT);
    box(R(119,14,1,20),0,EDGE);
    label(DESKTOP,140,23,MUTED);
    if (inside(TOP_GEAR)) box(R(width-104,4,40,40),10,HOVER);
    if (inside(TOP_POWER)) box(R(width-52,4,40,40),10,HOVER);
    gear(width-84,24,TEXT,inside(TOP_GEAR) ? HOVER : PANEL);
    power_icon(width-32,24,TEXT,inside(TOP_POWER) ? HOVER : PANEL);

    Rect d = dock();
    shadow(d,22);
    tint(d,22,EDGE,195);
    tint(R(d.x+1,d.y+1,d.w-2,d.h-2),21,PANEL,235);
    terminal_icon(d.x+36,d.y+34,42);
    disk(d.x+94,d.y+34,21,HOVER);
    gear(d.x+94,d.y+34,TEXT,HOVER);
    folder_icon(d.x+152,d.y+34,42);
    if (opened(SHELL) || opened(PREFS) || opened(BROWSER)) box(R(d.x+187,d.y+16,1,36),0,EDGE);
    for (enum window id = SHELL; id < WINDOW_COUNT; id++) {
        if (!opened(id)) continue;
        Rect t = task(id);
        tint(t,13,id == focus ? accent : TEXT,id == focus ? 45 : inside(t) ? 38 : 14);
        centered(title_for(id),t,TEXT);
        if (id == focus) box(R(t.x+46,t.y+t.h-4,56,3),1,accent);
    }
}

static Rect option(int second) {
    Rect r = MENU_BOX;
    return R(r.x+8,r.y+8+second*46,r.w-16,46);
}

static Rect action(int confirm) {
    Rect r = DIALOG;
    return R(r.x+20+confirm*180,r.y+92,172,46);
}

static void draw_popup(void) {
    if (popup == CLOSED) return;
    if (popup == MENU) {
        panel(MENU_BOX,EDGE,PANEL);
        for (int i = 0; i < 2; i++) {
            Rect r = option(i);
            if (inside(r)) box(r,10,HOVER);
            label(i ? POWEROFF : RESTART,r.x+18,r.y+23,i ? DANGER : TEXT);
        }
        return;
    }
    Rect r = DIALOG;
    panel(r,EDGE,PANEL);
    int confirm = popup == CONFIRM_REBOOT || popup == CONFIRM_OFF;
    enum label title = popup == CONFIRM_REBOOT ? ASK_RESTART :
                       popup == CONFIRM_OFF ? ASK_OFF : popup == FAILED_MOS ? NO_MOS : NO_POWER;
    centered(title,R(r.x,r.y+18,r.w,52),TEXT);
    box(action(0),10,inside(action(0)) ? HOVER : INK);
    centered(CANCEL,action(0),TEXT);
    if (confirm) {
        box(action(1),10,popup == CONFIRM_OFF ? 0xffa3aa : 0xd5d5d8);
        centered(popup == CONFIRM_OFF ? POWEROFF : RESTART,action(1),0x212124);
    }
}

void compose(void) {
    if (inside(ICON)) tint(ICON,18,0x709ad1,44);
    terminal_icon(72,110,66);
    centered(MOS,R(20,148,104,30),0x19191c);
    centered(MOS,R(20,147,104,30),0xffffff);
    if (inside(FILE_ICON)) tint(FILE_ICON,18,0x709ad1,44);
    folder_icon(184,110,66);
    centered(FILES,R(132,148,104,30),0x19191c);
    centered(FILES,R(132,147,104,30),0xffffff);
    for (int i = 1; i < WINDOW_COUNT; i++) draw_window(order[i]);
    draw_panels();
    draw_popup();
}

static void click(void) {
    if (popup != CLOSED || focus != BROWSER || !inside(windows[BROWSER]) ||
        my < windows[BROWSER].y+40) files_cancel_click();
    if (popup == MENU) {
        popup = inside(option(0)) ? CONFIRM_REBOOT : inside(option(1)) ? CONFIRM_OFF : CLOSED;
        return;
    }
    if (popup != CLOSED) {
        if (inside(action(1))) {
            if (popup == CONFIRM_REBOOT) sys_reboot();
            if (popup == CONFIRM_OFF && sys_poweroff() < 0) {
                popup = FAILED_POWER;
                return;
            }
        }
        popup = CLOSED;
        return;
    }
    if (inside(TOP_POWER)) { popup = MENU; return; }
    if (inside(TOP_GEAR)) { activate(PREFS); return; }
    Rect d = dock();
    if (inside(d)) {
        if (inside(R(d.x+8,d.y,56,d.h))) { activate(SHELL); return; }
        if (inside(R(d.x+124,d.y,56,d.h))) { activate(BROWSER); return; }
        if (inside(R(d.x+66,d.y,56,d.h))) { activate(PREFS); return; }
        for (enum window id = SHELL; id < WINDOW_COUNT; id++)
            if (opened(id) && inside(task(id))) activate(id);
        return;
    }
    enum window id = NONE;
    for (int i = WINDOW_COUNT-1; i > 0; i--)
        if (visible(order[i]) && inside(windows[order[i]])) { id = order[i]; break; }
    if (id != NONE) {
        raise_window(id);
        Rect r = windows[id];
        if (inside(button(r,CLOSE))) {
            if (id == SHELL && screen.mode != TTY_SHELL)
                sys_tty_input(0x18);
            else close_window(id);
        } else if (inside(button(r,MINIMIZE))) {
            minimized[id] = 1;
            focus_window(top_visible());
        } else if (inside(button(r,MAXIMIZE))) {
            if (maximized[id]) windows[id] = normal[id];
            else {
                normal[id] = r;
                windows[id] = R(0,48,width,dock().y-48);
            }
            maximized[id] = !maximized[id];
        } else if (my < r.y+40 && !maximized[id]) {
            drag = id;
            grab_x = mx-r.x;
            grab_y = my-r.y;
        } else if (id == BROWSER) {
            enum label app = files_click(r,mx,my);
            if (app == SETTINGS) activate(PREFS);
            if (app == FILES) { files_reset(); activate(BROWSER); }
        } else if (id == PREFS) {
            for (int i = 0; i < 2; i++) if (inside(theme_button(i))) {
                choose_theme(i);
                damage(palette());
            }
            for (int i = 0; i < 4; i++) if (inside(preview(i))) {
                int retry = save_failed;
                choose_wallpaper(i);
                if (retry && !save_failed) damage(palette());
            }
            for (int i = 0; i < 5; i++) if (inside(swatch(i))) accent = accents[i];
        }
    } else if (inside(ICON)) activate(SHELL);
    else if (inside(FILE_ICON)) activate(BROWSER);
}

static void handle(struct input_event e) {
    if (e.type == INPUT_REL) {
        if (e.code == REL_X) mx = clamp(mx+e.value,0,width-1);
        if (e.code == REL_Y) my = clamp(my+e.value,0,height-1);
        if (drag) {
            Rect *r = &windows[drag];
            r->x = clamp(mx-grab_x,0,width-r->w);
            r->y = clamp(my-grab_y,48,dock().y-r->h);
        }
    } else if (e.type == INPUT_BUTTON && e.code == BTN_LEFT) {
        if (e.value) click();
        else drag = NONE;
    } else if (e.type == INPUT_CHAR) {
        if (popup != CLOSED) {
            if (e.value == 27) popup = CLOSED;
        } else if (focus == SHELL) sys_tty_input(e.value);
    }
}

/* Compare once per batch, so many relative events cause one move. */
struct state {
    int x, y;
    enum window focus;
    enum popup popup;
    uint32_t accent;
    Rect win[WINDOW_COUNT], dock;
    int shown[WINDOW_COUNT];
};

static struct state snapshot(void) {
    struct state s = {.x=mx,.y=my,.focus=focus,.popup=popup,.accent=accent,.dock=dock()};
    for (int i = SHELL; i < WINDOW_COUNT; i++) {
        s.win[i] = windows[i];
        s.shown[i] = visible(i);
    }
    return s;
}

static void hover(struct state *old, Rect r) {
    int was = old->x >= r.x && old->x < r.x+r.w && old->y >= r.y && old->y < r.y+r.h;
    if (was != inside(r)) damage(r);
}

static void invalidate(struct state *old) {
    int style = old->accent != accent;
    if (style) {
        damage(R(0,0,50,48));
        damage(ICON);
    }
    hover(old,ICON);
    hover(old,FILE_ICON);
    hover(old,TOP_GEAR);
    hover(old,TOP_POWER);
    if (old->popup != popup) {
        if (old->popup) damage_panel(old->popup == MENU ? MENU_BOX : DIALOG);
        if (popup) damage_panel(popup == MENU ? MENU_BOX : DIALOG);
        if (visible(SHELL)) damage(cell(windows[SHELL],screen.col,screen.row));
    }
    if (popup == MENU) {
        hover(old,option(0));
        hover(old,option(1));
    } else if (popup) hover(old,action(0));
    if (old->dock.w != dock().w) {
        damage_panel(old->dock);
        damage_panel(dock());
    } else {
        if (old->focus != focus || style) {
            if (old->focus) damage(task(old->focus));
            if (focus) damage(task(focus));
        }
    }
    /* A raised window can change stacking over either of the other windows. */
    if (old->focus != focus && visible(focus)) {
        Rect a = windows[focus];
        for (enum window id = SHELL; id < WINDOW_COUNT; id++) {
            if (id == focus || !visible(id)) continue;
            Rect b = windows[id];
            int x = a.x > b.x ? a.x : b.x, y = a.y > b.y ? a.y : b.y;
            int right = a.x+a.w < b.x+b.w ? a.x+a.w : b.x+b.w;
            int bottom = a.y+a.h < b.y+b.h ? a.y+a.h : b.y+b.h;
            if (right+40 > x && bottom+40 > y) damage_panel(R(x,y,right-x,bottom-y));
        }
    }
    for (int i = SHELL; i < WINDOW_COUNT; i++) {
        Rect a = old->win[i], b = windows[i];
        if (old->shown[i] != visible(i) || a.x != b.x || a.y != b.y || a.w != b.w || a.h != b.h) {
            if (old->shown[i]) damage_panel(a);
            if (visible(i)) damage_panel(b);
        }
        if (opened(i) && i != (int)focus) hover(old,task(i));
        if (!visible(i)) continue;
        for (int c = CLOSE; c <= MINIMIZE; c++) hover(old,button(b,c));
        if (style && i == BROWSER) damage(b);
        if (i == PREFS)
            for (int j = 0; j < 5; j++) hover(old,swatch(j));
        if (style || old->focus != focus) {
            damage(R(b.x,b.y,b.w,40));
            damage(R(b.x,b.y+40,1,b.h-40));
            damage(R(b.x+b.w-1,b.y+40,1,b.h-40));
            damage(R(b.x,b.y+b.h-16,b.w,16));
            if (i == SHELL) damage(cell(b,screen.col,screen.row));
            if (i == PREFS && style) {
                damage(theme_button(light));
                Rect t = preview(wallpaper);
                damage(R(t.x-10,t.y-3,180,120));
                for (int j = 0; j < 5; j++)
                    if (accents[j] == old->accent || accents[j] == accent) damage(swatch(j));
            }
        }
    }
}

static void update_tty(void) {
    static struct tty_screen next;
    int n = sys_tty_read(&next);
    if (n < 0) { close_window(SHELL); return; }
    if (!n) return;
    Rect r = windows[SHELL];
    for (unsigned y = 0; visible(SHELL) && y < TTY_ROWS; y++) {
        int left = TTY_COLS, right = -1;
        for (unsigned x = 0; x < TTY_COLS; x++) {
            if (screen.cells[y][x] == next.cells[y][x] &&
                ((screen.row == y && screen.col == x) == (next.row == y && next.col == x))) continue;
            if (left == TTY_COLS) left = x;
            right = x;
        }
        if (right >= left) {
            Rect span = cell(r,left,y);
            span.w *= right-left+1;
            damage(span);
        }
    }
    if (screen.mode != next.mode) {
        if (visible(SHELL)) damage(R(r.x,r.y,r.w,40));
        damage(task(SHELL));
    }
    screen = next;
}

int main(void) {
    if (!ui_init()) return 1;
    mx = width/2;
    my = height/2;
    int w = TTY_COLS*8+32, h = TTY_ROWS*16+66;
    windows[SHELL] = R((width-w)/2,clamp((height-h)/2-20,48,dock().y-h),w,h);
    windows[BROWSER] = R((width-700)/2,clamp((height-448)/2,48,dock().y-448),700,448);
    windows[PREFS] = R((width-376)/2,clamp((height-450)/2,48,dock().y-450),376,450);
    if (present(mx,my) < 0) return 1;
    for (;;) {
        struct state old = snapshot();
        struct input_event e;
        /* Drain one queue per refresh. */
        for (int i = 0; i < 256; i++) {
            int n = sys_input_event(&e);
            if (n < 0) return 1;
            if (!n) break;
            handle(e);
        }
        if (opened(SHELL)) update_tty();
        invalidate(&old);
        if (present(mx,my) < 0) return 1;
        sys_sleep(10);
    }
}
