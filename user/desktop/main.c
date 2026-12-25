#include "ui.h"
#include "gallery.h"
#include "files.h"
#include "shortcuts.h"
#include "ulib.h"
#include "kstring.h"
#include "fat.h"

enum window { NONE, SHELL, PREFS, BROWSER, WIDGET_CENTER, CLIENT, WINDOW_COUNT = CLIENT + MAX_TASKS };
enum popup { CLOSED, MENU, REMOVE_SHORTCUT, UNPIN, CONFIRM_REBOOT, CONFIRM_OFF, FAILED_POWER, FAILED_MOS, FAILED_TASK, FAILED_MEMORY };
static enum window focus, drag;
static int resize_edges;
static Rect drag_start;
static enum popup popup;
static const struct app *remove_target;
static Rect windows[WINDOW_COUNT], normal[WINDOW_COUNT];
static int minimized[WINDOW_COUNT], maximized[WINDOW_COUNT];
static int mx, my, grab_x, grab_y;
static int mos_pid, settings_open, files_open, widgets_open;
static enum window order[WINDOW_COUNT];
static struct tty_screen screen;
static struct win_update clients[MAX_TASKS];

static Rect content(Rect r) {
    return (Rect){r.x+8,r.y+44,r.w-16,r.h-48};
}
static const uint32_t accents[] = {0x65baff, 0x9e91ff, 0xff86ac, 0xffba70, 0x54dbc0};

#define R(x,y,w,h) ((Rect){(x),(y),(w),(h)})
#define TOP_FILES R(width-160,0,48,48)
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

static int resizable(enum window id) {
    if (id < CLIENT) return id != NONE;
    return clients[id-CLIENT].flags & WIN_RESIZABLE;
}

static Rect minimum_frame(enum window id) {
    if (id == SHELL) return R(0,0,TTY_COLS*8+32,TTY_ROWS*16+66);
    if (id == BROWSER) return R(0,0,700,448);
    if (id == PREFS) return R(0,0,748,454);
    if (id == WIDGET_CENTER) return R(0,0,760,500);
    return R(0,0,WIN_MIN_WIDTH+16,WIN_MIN_HEIGHT+48);
}

static int opened(enum window id) {
    if (id >= CLIENT) return clients[id-CLIENT].serial != 0;
    if (id == SHELL) return mos_pid > 0;
    if (id == BROWSER) return files_open;
    if (id == WIDGET_CENTER) return widgets_open;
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
    if (focus >= CLIENT && focus != id) {
        struct win_event blur = {{INPUT_BLUR,0,0},-1,-1};
        wm_send(clients[focus-CLIENT].serial,&blur);
    }
    if (focus == BROWSER && id != BROWSER) files_dismiss(windows[BROWSER]);
    focus = id;
    if (id == BROWSER) {
        files_refresh();
        damage(windows[id]);
    }
    if (id == WIDGET_CENTER) widgets_open = 1;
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
            popup = mos_pid == SPAWN_NO_TASK ? FAILED_TASK : FAILED_MOS;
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
    if (id >= CLIENT) {
        struct win_update *u = &clients[id-CLIENT];
        wm_close(u->serial);
        u->serial = 0;
        damage_panel(windows[id]);
        minimized[id] = 0;
    } else if (id == SHELL) {
        if (mos_pid > 0) sys_kill(mos_pid);
        mos_pid = 0;
    } else if (id == BROWSER) {
        files_open = 0;
        files_reset();
    } else if (id == PREFS) { gallery_close(); settings_open = 0; }
    else { widgets_open = 0; }
    if (maximized[id]) windows[id] = normal[id];
    maximized[id] = minimized[id] = 0;
    if (focus == id) focus_window(top_visible());
    if (drag == id) { drag = NONE; resize_edges = 0; }
}

/* Pinned apps keep their saved order. Temporary slots never enter MINUX.LAY. */
#define DOCK_STEP 58
struct dock_layout {
    const struct app *apps[APP_COUNT];
    unsigned members[APP_COUNT];
    int pinned, count;
};
static struct dock_layout bar;
_Static_assert(WINDOW_COUNT <= 32, "dock window mask too small");

static Rect dock(void) {
    int w = 16 + DOCK_STEP*bar.count;
    return R((width-w)/2,height-84,w,68);
}

static void refresh_dock(void) {
    struct dock_layout next = {0};
    next.count = next.pinned = pinned_apps(next.apps);
    for (enum window id = SHELL; id < WINDOW_COUNT; id++) {
        if (!opened(id)) continue;
        const char *key = id == SHELL ? "mos" : id == PREFS ? "@settings" :
                          id == BROWSER ? "@files" : id == WIDGET_CENTER ? "@widgets" : clients[id-CLIENT].program;
        const struct app *app = find_app(key);
        if (!app) continue;
        int i = 0;
        while (i < next.count && next.apps[i] != app) i++;
        if (i == next.count) next.apps[next.count++] = app;
        next.members[i] |= 1u << id;
    }
    int changed = next.count != bar.count;
    for (int i = 0; i < next.count; i++)
        if (next.apps[i] != bar.apps[i] || next.members[i] != bar.members[i]) changed = 1;
    if (changed) damage_panel(dock());
    bar = next;
    if (changed) damage_panel(dock());
}

static int dock_slot(void) {
    Rect d = dock();
    int x = mx-d.x-8;
    return inside(d) && x >= 0 && x < bar.count*DOCK_STEP ? x/DOCK_STEP : -1;
}

static void sync_clients(void) {
    for (int i = 0; i < MAX_TASKS; i++) {
        enum window id = CLIENT+i;
        struct win_update u;
        int rc = wm_read(i,&u,0,0);
        if (rc == WIN_NO_MEMORY) popup = FAILED_MEMORY;
        if (!rc && opened(id)) close_window(id);
        if (rc != 2) continue;
        if (clients[i].serial != u.serial) {
            if (opened(id)) close_window(id);
            clients[i] = u;
            int w = u.width+16, h = u.height+48;
            /* Stagger successive groups over the available work area. */
            int cols = width/(w+16), rows = (dock().y-48)/(h+12);
            int layer = i/(cols*rows);
            int x = (width-cols*(w+16))/2+8 + i%cols*(w+16) + layer*24;
            int y = (dock().y+48-rows*(h+12))/2+6 + i/cols%rows*(h+12) + layer*28;
            windows[id] = R(clamp(x,0,width-w),clamp(y,48,dock().y-h),w,h);
            activate(id);
            damage_panel(windows[id]);
        } else if (visible(id)) {
            Rect r = content(windows[id]);
            damage(R(r.x+u.dirty.x,r.y+u.dirty.y,u.dirty.w,u.dirty.h));
        }
    }
}

static Rect palette(void) {
    Rect r = windows[PREFS];
    return R(r.x+(r.w-748)/2,r.y+(r.h-454)/2,748,454);
}

static Rect theme_button(int is_light) {
    Rect r = palette();
    return R(r.x+133+(is_light ? 0 : 109),r.y+51,107,34);
}

static Rect language_button(int en) {
    Rect r = palette();
    return R(r.x+295+94*en,r.y+109,92,32);
}

static Rect cursor_button(int dark) {
    Rect r = palette();
    return R(r.x+(dark ? 350 : 219),r.y+397,dark ? 151 : 129,34);
}

static Rect preview(int i) {
    Rect r = palette();
    if (i < 5) return R(r.x+20+144*i,r.y+151,132,74);
    return R(r.x+20+120*(i-5),r.y+274,108,61);
}

static Rect upload(void) {
    Rect r = palette();
    return R(r.x+516,r.y+394,212,40);
}

static Rect swatch(int i) {
    Rect r = palette();
    return R(r.x+408+66*i,r.y+46,49,49);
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
    if (id == WIDGET_CENTER) return WIDGETS;
    return screen.mode == TTY_SHELL ? MOS : MINO;
}

static void draw_window(enum window id) {
    if (!visible(id)) return;
    Rect r = windows[id], b = button(r,CLOSE);
    int active = focus == id;
    panel(r,EDGE,INK);
    box(R(r.x+1,r.y+1,r.w-2,39),14,PANEL);
    box(R(r.x+1,r.y+20,r.w-2,20),0,PANEL);
    if (id >= CLIENT) {
        box(R(r.x+15,r.y+12,19,16),3,MUTED);
        box(R(r.x+17,r.y+16,15,10),1,PANEL);
    } else if (id == SHELL) terminal_icon(r.x+24,r.y+20,24);
    else if (id == BROWSER) folder_icon(r.x+24,r.y+20,24);
    else if (id == WIDGET_CENTER) {
        disk(r.x+24,r.y+20,11,accent);
        disk(r.x+24,r.y+20,7,PANEL);
        stroke(r.x+24,r.y+20,0,-6,1,TEXT);
        stroke(r.x+24,r.y+20,5,2,1,TEXT);
    } else gear(r.x+24,r.y+20,TEXT,PANEL);
    if (id >= CLIENT) ascii_text(clients[id-CLIENT].title,r.x+46,r.y+20,active ? TEXT : MUTED);
    else label(title_for(id),r.x+46,r.y+20,active ? TEXT : MUTED);
    Rect m = button(r,MINIMIZE), z = button(r,MAXIMIZE);
    if (inside(m)) box(m,9,HOVER);
    stroke(m.x+10,m.y+19,12,0,1,TEXT);
    if (resizable(id)) {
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
    }
    if (inside(b)) box(b,9,0xac354e);
    uint32_t cross = inside(b) ? 0xffffff : TEXT;
    stroke(b.x+11,b.y+11,10,10,1,cross);
    stroke(b.x+21,b.y+11,-10,10,1,cross);
    if (id >= CLIENT) { draw_surface(content(r),clients[id-CLIENT].serial); return; }
    if (id == BROWSER) { files_draw(r); return; }
    if (id == WIDGET_CENTER) { widgets_manager_draw(r); return; }
    if (id == SHELL) {
        console(r,&screen,active && popup == CLOSED);
        return;
    }
    r = palette();
    if (gallery_open()) { gallery_draw(r); return; }
    label(APPEARANCE,r.x+16,r.y+68,TEXT);
    for (int i = 0; i < 2; i++) {
        Rect t = theme_button(i);
        box(t,9,i == light ? accent : PANEL);
        centered(i ? LIGHT : DARK,t,i == light ? 0x202024 : TEXT);
    }
    box(R(r.x+380,r.y+54,1,32),0,EDGE);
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
    box(R(r.x+18,r.y+103,r.w-36,1),0,EDGE);
    label(WALLPAPERS,r.x+20,r.y+125,TEXT);
    label(LANGUAGE,r.x+204,r.y+125,TEXT);
    for (int i = 0; i < 2; i++) {
        Rect t = language_button(i);
        box(t,9,i == english ? accent : PANEL);
        centered(i ? ENGLISH : RUSSIAN,t,i == english ? 0x202024 : TEXT);
    }
    if (save_failed || theme_failed || cursor_failed || language_failed || layout_failed) label(UNSAVED,r.x+506,r.y+125,DANGER);
    static const enum label titles[WALL_COUNT] = {
        GREMLIN, PLANET, NEON, CLOUDS, SUNSET, AURORA, DESERT, WAVES, ISLANDS, SATURN, MINUX
    };
    for (int i = 0; i < WALL_COUNT; i++) {
        Rect t = preview(i);
        box(R(t.x-3,t.y-3,t.w+6,t.h+6),4,i == wallpaper ? accent : EDGE);
        thumbnail(t,i);
        centered(titles[i],R(t.x-6,t.y+t.h+3,t.w+12,26),i == wallpaper ? TEXT : MUTED);
    }
    box(R(r.x+18,r.y+381,r.w-36,1),0,EDGE);
    if (wallpaper_name[0]) ascii_text(wallpaper_name,r.x+20,r.y+414,TEXT);
    else label(PNG_FORMAT,r.x+20,r.y+414,MUTED);
    ascii_text("Bibata",r.x+158,r.y+414,TEXT);
    for (int i = 0; i < 2; i++) {
        Rect t = cursor_button(i);
        box(t,9,i == classic ? accent : PANEL);
        bibata(t.x+7,t.y+3,i);
        ascii_text(i ? "Modern Classic" : "Modern Ice",t.x+(i ? 32 : 36),t.y+17,
                   i == classic ? 0x202024 : TEXT);
    }
    tint(upload(),9,accent,65);
    centered(LOAD_WALL,upload(),TEXT);
}

static void draw_panels(void) {
    tint(R(0,0,width,48),0,PANEL,234);
    tint(R(0,47,width,1),0,TEXT,30);
    /* Keep Files reachable after both its shortcut and pin are removed. */
    if (inside(TOP_FILES)) box(R(width-156,4,40,40),10,HOVER);
    folder_icon(width-136,24,24);
    if (inside(TOP_GEAR)) box(R(width-104,4,40,40),10,HOVER);
    if (inside(TOP_POWER)) box(R(width-52,4,40,40),10,HOVER);
    gear(width-84,24,TEXT,inside(TOP_GEAR) ? HOVER : PANEL);
    power_icon(width-32,24,TEXT,inside(TOP_POWER) ? HOVER : PANEL);

    Rect d = dock();
    shadow(d,22);
    tint(d,22,EDGE,195);
    tint(R(d.x+1,d.y+1,d.w-2,d.h-2),21,PANEL,235);
    for (int i = 0; i < bar.count; i++) {
        int x = d.x+8+DOCK_STEP/2+i*DOCK_STEP;
        draw_app_icon(bar.apps[i],x,d.y+35,42);
        if (bar.members[i]) {
            int active = bar.members[i] & (1u << focus);
            disk(x,d.y+7,3,active ? accent : MUTED);
        }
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
    if (popup == REMOVE_SHORTCUT || popup == UNPIN) {
        draw_app(remove_target,r.x+38,r.y+47);
        box(action(0),10,inside(action(0)) ? HOVER : INK);
        centered(CANCEL,action(0),TEXT);
        tint(action(1),10,accent,65);
        centered(popup == UNPIN ? UNPIN_APP : REMOVE_LINK,action(1),TEXT);
        return;
    }
    int confirm = popup == CONFIRM_REBOOT || popup == CONFIRM_OFF;
    enum label title = popup == CONFIRM_REBOOT ? ASK_RESTART :
                       popup == CONFIRM_OFF ? ASK_OFF : popup == FAILED_MOS ? NO_MOS :
                       popup == FAILED_TASK ? NO_TASK : popup == FAILED_MEMORY ? NO_MEMORY : NO_POWER;
    centered(title,R(r.x,r.y+18,r.w,52),TEXT);
    box(action(0),10,inside(action(0)) ? HOVER : INK);
    centered(CANCEL,action(0),TEXT);
    if (confirm) {
        box(action(1),10,popup == CONFIRM_OFF ? 0xffa3aa : 0xd5d5d8);
        centered(popup == CONFIRM_OFF ? POWEROFF : RESTART,action(1),0x212124);
    }
}

void compose(void) {
    shortcuts_draw(mx,my);
    widgets_draw(mx,my);
    for (int i = 1; i < WINDOW_COUNT; i++) draw_window(order[i]);
    draw_panels();
    shortcuts_overlay(mx,my);
    draw_popup();
}

static enum window under_pointer(void) {
    for (int i = WINDOW_COUNT-1; i > 0; i--)
        if (visible(order[i]) && inside(windows[order[i]])) return order[i];
    return NONE;
}

/* Only the frame is a resize handle. Leave the client and title buttons
   available even when the pointer is close to a corner. */
static int edges_at(enum window id) {
    if (!resizable(id) || maximized[id]) return 0;
    Rect r = windows[id];
    int x = mx-r.x, y = my-r.y;
    if (inside(content(r)) || inside(button(r,CLOSE))) return 0;
    int h = x < 8 ? EDGE_LEFT : x >= r.w-8 ? EDGE_RIGHT : 0;
    int v = y < 4 ? EDGE_TOP : y >= r.h-4 ? EDGE_BOTTOM : 0;
    if (h || v) {
        if (x < 14) h = EDGE_LEFT;
        if (x >= r.w-14) h = EDGE_RIGHT;
        if (y < 14) v = EDGE_TOP;
        if (y >= r.h-14) v = EDGE_BOTTOM;
    }
    return h|v;
}

static int cursor_edges(void) {
    if (popup != CLOSED || shortcut_active()) return 0;
    if (drag) return resize_edges;
    int e = edges_at(under_pointer());
    return e ? e : widgets_cursor_edges(mx,my);
}

static int set_geometry(enum window id, Rect next) {
    Rect old = windows[id];
    if (id >= CLIENT && (next.w != old.w || next.h != old.h)) {
        Rect area = content(next);
        int rc = wm_resize(clients[id-CLIENT].serial,area.w,area.h);
        if (rc < 0) {
            if (rc == WIN_NO_MEMORY) popup = FAILED_MEMORY;
            return 0;
        }
    }
    windows[id] = next;
    return 1;
}

/* Anchor the opposite edge and compute from the original grab point, so
   pushing against a limit and coming back does not move the anchor. */
static void resize_drag(void) {
    Rect min = minimum_frame(drag);
    int l = drag_start.x, t = drag_start.y;
    int r = l+drag_start.w, b = t+drag_start.h;
    int dx = mx-grab_x, dy = my-grab_y;
    if (resize_edges & EDGE_LEFT) l = clamp(l+dx,0,r-min.w);
    if (resize_edges & EDGE_RIGHT) r = clamp(r+dx,l+min.w,width);
    if (resize_edges & EDGE_TOP) t = clamp(t+dy,48,b-min.h);
    if (resize_edges & EDGE_BOTTOM) b = clamp(b+dy,t+min.h,dock().y);
    if (!set_geometry(drag,R(l,t,r-l,b-t))) {
        drag = NONE;
        resize_edges = 0;
    }
}

static void launch_app(const struct app *app, const char *file) {
    if (!app) return;
    if (app->builtin == MOS) { activate(SHELL); return; }
    if (app->builtin == SETTINGS) { activate(PREFS); return; }
    if (app->builtin == FILES) { files_reset(); activate(BROWSER); return; }
    if (app->builtin == WIDGETS) { activate(WIDGET_CENTER); return; }
    int pid = file ? sys_spawn_file(app->program,file) : sys_spawn(app->program);
    if (pid < 0) popup = pid == SPAWN_NO_TASK ? FAILED_TASK : FAILED_MEMORY;
}

static void minimize(enum window id) {
    minimized[id] = 1;
    focus_window(top_visible());
}

static void dock_click(int slot) {
    if (slot < 0) return;
    unsigned members = bar.members[slot];
    if (!members) { launch_app(bar.apps[slot],0); return; }
    if (members == (1u << focus)) { minimize(focus); return; }
    /* Return to the frontmost instance, then cycle through siblings on repeat clicks. */
    if (!(members & (1u << focus))) {
        for (int i = WINDOW_COUNT-1; i > 0; i--)
            if (members & (1u << order[i])) { activate(order[i]); return; }
    }
    for (int i = 1; i < WINDOW_COUNT; i++) {
        enum window id = (focus+i) % WINDOW_COUNT;
        if (members & (1u << id)) { activate(id); return; }
    }
}

static void click(void) {
    if (popup != CLOSED || focus != BROWSER || !inside(windows[BROWSER]) ||
        my < windows[BROWSER].y+40) files_dismiss(windows[BROWSER]);
    if (popup == MENU) {
        popup = inside(option(0)) ? CONFIRM_REBOOT : inside(option(1)) ? CONFIRM_OFF : CLOSED;
        return;
    }
    if (popup != CLOSED) {
        if (inside(action(1))) {
            if (popup == REMOVE_SHORTCUT || popup == UNPIN) {
                shortcut_remove(remove_target,popup == UNPIN);
                if (visible(PREFS)) damage(palette());
            }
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
    if (inside(TOP_FILES)) { activate(BROWSER); return; }
    if (inside(TOP_GEAR)) { activate(PREFS); return; }
    if (inside(dock())) { dock_click(dock_slot()); return; }
    enum window id = under_pointer();
    if (id != NONE) {
        raise_window(id);
        Rect r = windows[id];
        resize_edges = edges_at(id);
        if (resize_edges) {
            drag = id;
            drag_start = r;
            grab_x = mx;
            grab_y = my;
        } else if (inside(button(r,CLOSE))) {
            if (id == SHELL && screen.mode != TTY_SHELL)
                sys_tty_input(0x18);
            else if (id >= CLIENT) {
                /* Ask first. Only the client knows whether it can discard edits. */
                struct win_event close = {{INPUT_CLOSE,0,1},-1,-1};
                wm_send(clients[id-CLIENT].serial,&close);
            } else close_window(id);
        } else if (inside(button(r,MINIMIZE))) {
            minimize(id);
        } else if (resizable(id) && inside(button(r,MAXIMIZE))) {
            Rect next = maximized[id] ? normal[id] : R(0,48,width,dock().y-48);
            if (set_geometry(id,next)) {
                if (!maximized[id]) normal[id] = r;
                maximized[id] = !maximized[id];
            }
        } else if (my < r.y+40 && !maximized[id]) {
            drag = id;
            grab_x = mx-r.x;
            grab_y = my-r.y;
        } else if (id == BROWSER) {
            const char *file;
            const struct app *app = files_click(r,mx,my,&file);
            launch_app(app,file);
        } else if (id == WIDGET_CENTER) {
            widgets_manager_click(r,mx,my);
        } else if (id == PREFS) {
            if (gallery_open()) { gallery_click(palette(),mx,my); return; }
            if (inside(upload())) { gallery_start(); damage(palette()); return; }
            for (int i = 0; i < 2; i++) if (inside(theme_button(i))) {
                choose_theme(i);
                damage(palette());
            }
            for (int i = 0; i < 2; i++) if (inside(language_button(i))) choose_language(i);
            for (int i = 0; i < 2; i++) if (inside(cursor_button(i))) {
                choose_cursor(i);
                damage(palette());
            }
            for (int i = 0; i < WALL_COUNT; i++) if (inside(preview(i))) {
                int retry = save_failed;
                choose_wallpaper(i);
                if (retry && !save_failed) damage(palette());
            }
            for (int i = 0; i < 5; i++) if (inside(swatch(i))) accent = accents[i];
        }
    } else if (!widgets_pointer_down(mx,my)) shortcut_press(shortcut_at(mx,my),mx,my,0,1);
}

static void handle(struct input_event e) {
    static uint32_t button_owner[3], key_owner[512];
    /* Finish a captured selection even if the pointer left the client. */
    if (e.type == INPUT_BUTTON && !e.value && e.code == BTN_LEFT &&
        button_owner[BTN_LEFT] && focus >= CLIENT &&
        clients[focus-CLIENT].serial == button_owner[BTN_LEFT]) {
        Rect r = content(windows[focus]);
        struct win_event up = {e,clamp(mx-r.x,0,r.w-1),clamp(my-r.y,0,r.h-1)};
        wm_send(button_owner[BTN_LEFT],&up);
        button_owner[BTN_LEFT] = 0;
        return;
    }
    int blocked = popup != CLOSED || drag != NONE || shortcut_active() || widgets_interacting();
    if (e.value && e.type == INPUT_BUTTON && e.code <= BTN_MIDDLE) button_owner[e.code] = 0;
    if (e.value && e.type == INPUT_KEY && e.code < 512) key_owner[e.code] = 0;
    if (e.type == INPUT_BUTTON && e.code == BTN_RIGHT && e.value && !blocked) {
        int pin = inside(dock());
        enum window target = under_pointer();
        if (pin || target == NONE) {
            files_dismiss(windows[BROWSER]);
            int slot = dock_slot();
            if (pin && (slot < 0 || slot >= bar.pinned)) return;
            remove_target = pin ? bar.apps[slot] : shortcut_at(mx,my);
            if (remove_target) popup = pin ? UNPIN : REMOVE_SHORTCUT;
            return;
        }
        if (target == BROWSER) {
            raise_window(BROWSER);
            files_right_click(windows[BROWSER],mx,my);
            return;
        }
    }
    /* Hit-test before a close/minimize can expose a different client. */
    if (e.type == INPUT_BUTTON) {
        enum window target = under_pointer();
        if (target < CLIENT || !inside(content(windows[target]))) blocked = 1;
    }
    if (e.type == INPUT_REL) {
        if (e.code == REL_X) mx = clamp(mx+e.value,0,width-1);
        if (e.code == REL_Y) my = clamp(my+e.value,0,height-1);
        if (shortcut_active()) shortcut_move(mx,my);
        if (widgets_interacting()) widgets_pointer_move(mx,my);
        else if (drag && !resize_edges) {
            Rect *r = &windows[drag];
            r->x = clamp(mx-grab_x,0,width-r->w);
            r->y = clamp(my-grab_y,48,dock().y-r->h);
        }
    } else if (e.type == INPUT_BUTTON && e.code == BTN_LEFT) {
        if (e.value) click();
        else if (widgets_interacting()) {
            widgets_pointer_up();
        } else if (shortcut_active()) {
            int failed = layout_failed;
            if (shortcut_moving()) files_cancel_click();
            launch_app(shortcut_release(mx,my,dock(),under_pointer() != NONE),0);
            if (failed != layout_failed && visible(PREFS)) damage(palette());
        } else {
            if (resize_edges) resize_drag();
            drag = NONE;
            resize_edges = 0;
        }
    } else if (e.type == INPUT_CHAR) {
        if (popup != CLOSED) {
            if (e.value == 27) popup = CLOSED;
        } else if (focus == PREFS && gallery_open() && e.value == 27) {
            gallery_close();
            damage(palette());
        } else if (focus == BROWSER) files_char(windows[BROWSER],e.value);
        else if (focus == SHELL) sys_tty_input(e.value);
    }
    if (blocked || popup != CLOSED || drag || focus < CLIENT) return;
    struct win_event event = {e,-1,-1};
    if (e.type == INPUT_REL || e.type == INPUT_BUTTON) {
        Rect r = content(windows[focus]);
        if (!inside(r)) return;
        event.x = mx-r.x;
        event.y = my-r.y;
        if (e.type == INPUT_REL) event.input = (struct input_event){INPUT_POINTER,0,0};
    } else if (e.type != INPUT_KEY && e.type != INPUT_CHAR) return;
    /* Do not deliver a release to a different client after a focus change. */
    uint32_t serial = clients[focus-CLIENT].serial;
    uint32_t *owner = 0;
    if (e.type == INPUT_BUTTON && e.code <= BTN_MIDDLE) owner = &button_owner[e.code];
    if (e.type == INPUT_KEY && e.code < 512) owner = &key_owner[e.code];
    if (owner) {
        if (!e.value && *owner != serial) return;
        *owner = e.value ? serial : 0;
    }
    wm_send(serial,&event);
}

/* Compare once per batch, so many relative events cause one move. */
struct state {
    int x, y;
    enum window focus;
    enum popup popup;
    uint32_t accent;
    Rect win[WINDOW_COUNT];
    int moving;
    int shown[WINDOW_COUNT];
};

static struct state snapshot(void) {
    struct state s = {.x=mx,.y=my,.focus=focus,.popup=popup,.accent=accent,.moving=shortcut_moving()};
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
    }
    shortcuts_damage(old->x,old->y,old->moving,mx,my);
    hover(old,TOP_FILES);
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
    refresh_dock();
    if (old->focus != focus || style) damage(dock());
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
        if (!visible(i)) continue;
        for (int c = CLOSE; c <= MINIMIZE; c++) hover(old,button(b,c));
        if (style && i == BROWSER) damage(b);
        if (i == PREFS)
            for (int j = 0; j < 5; j++) hover(old,swatch(j));
        if (style || (old->focus != focus && (i == (int)focus || i == (int)old->focus))) {
            damage(R(b.x,b.y,b.w,40));
            damage(R(b.x,b.y+40,1,b.h-40));
            damage(R(b.x+b.w-1,b.y+40,1,b.h-40));
            damage(R(b.x,b.y+b.h-16,b.w,16));
            if (i == SHELL) damage(cell(b,screen.col,screen.row));
            if (i == PREFS && style) damage(palette());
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
    }
    screen = next;
}

int main(void) {
    for (int i = 0; i < WINDOW_COUNT; i++) order[i] = i;
    if (!ui_init()) return 1;
    shortcuts_load();
    refresh_dock();
    widgets_set_work_area(dock().y);
    widgets_load();
    mx = width/2;
    my = height/2;
    for (enum window id = SHELL; id < CLIENT; id++) {
        Rect r = minimum_frame(id);
        r.x = (width-r.w)/2;
        r.y = clamp((height-r.h)/2-(id == SHELL ? 20 : 0),48,dock().y-r.h);
        windows[id] = r;
    }
    if (present(mx,my,cursor_edges()) < 0) return 1;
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
        /* Coalesce both PS/2 axes and all moves in this batch. */
        if (resize_edges) resize_drag();
        if (opened(SHELL)) update_tty();
        sync_clients();
        widgets_set_work_area(dock().y);
        widgets_tick();
        static int trash_state = -1;
        int next_trash_state = fat_trash_has_items() > 0;
        if (next_trash_state != trash_state) { trash_state = next_trash_state; damage_panel(dock()); }
        invalidate(&old);
        if (gallery_open()) gallery_step(palette());
        if (present(mx,my,cursor_edges()) < 0) return 1;
        sys_sleep(10);
    }
}
