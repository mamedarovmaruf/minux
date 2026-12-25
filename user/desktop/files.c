#include "files.h"
#include "shortcuts.h"
#include "fat.h"
#include "kstring.h"
#include "ulib.h"

#define ROWS 8
#define SIDE 184
static struct fat_entry entries[ROWS];
static int apps, page, count, more, error;
static int selected = -1, last = -1;
static uint32_t when;
static enum { IDLE, OPTIONS, EDIT, REMOVE } mode;
static enum label operation, message;
static Rect menu;
static int replace;
/* Keep one excess character so overlong input cannot become a valid prefix. */
static char draft[FAT_NAME_MAX+2];
static void draw_overlay(Rect r);
static int trash_internal_name(const char *name);

void files_cancel_click(void) { last = -1; }

void files_refresh(void) {
    files_cancel_click();
    mode = IDLE;
    selected = -1;
    if (apps) {
        count = app_count() - page*ROWS;
        more = count > ROWS;
        if (more) count = ROWS;
        return;
    }
    uint32_t cursor = 0;
    int seen = 0, rc;
    struct fat_entry entry;
    count = more = 0;
    while ((rc = fat_readdir(&cursor,&entry)) > 0) {
        if (entry.is_dir || trash_internal_name(entry.name)) continue;
        if (seen++ < page*ROWS) continue;
        if (count == ROWS) { more = 1; break; }
        entries[count++] = entry;
    }
    error = rc < 0;
    if (!count && page && !error) {
        page = 0;
        files_refresh();
    }
}

void files_reset(void) {
    mode = IDLE;
    apps = page = 0;
    files_cancel_click();
}

void folder_icon(int x, int y, int size) {
    int w = size/2, h = size*3/8, r = size/9;
    box((Rect){x-w,y-h,w,h},r,0x5384be);
    box((Rect){x-w,y-h+size/8,2*w,2*h-size/8},r,0x5384be);
    box((Rect){x-w+2,y-h+size/6,2*w-4,h},r,0xe4f1ff);
    box((Rect){x-w,y-h+size/4,2*w,2*h-size/4},r,0x87b9ec);
}

static Rect section(Rect r, int i) {
    return (Rect){r.x+10,r.y+56+i*46,SIDE-20,40};
}

static Rect row(Rect r, int i) {
    return (Rect){r.x+SIDE+12,r.y+86+i*39,r.w-SIDE-24,38};
}

static Rect arrow(Rect r, int forward) {
    return (Rect){r.x+r.w-96+forward*42,r.y+r.h-42,34,32};
}

static void size_text(uint32_t value, int right, int cy) {
    char buf[11] = {0};
    int pos = 10;
    do { buf[--pos] = '0'+value%10; value /= 10; } while (value);
    ascii_text(buf+pos,right-8*(10-pos),cy,MUTED);
}

void files_draw(Rect r) {
    if (!intersects(r)) return;
    box((Rect){r.x+1,r.y+40,SIDE-1,r.h-56},0,PANEL);
    box((Rect){r.x+SIDE,r.y+40,1,r.h-56},0,EDGE);
    for (int i = 0; i < 2; i++) {
        Rect s = section(r,i);
        if (apps == i) tint(s,9,accent,65);
        if (!i) folder_icon(s.x+20,s.y+20,22);
        else for (int j = 0; j < 4; j++)
            box((Rect){s.x+11+j%2*10,s.y+11+j/2*10,8,8},2,TEXT);
        label(i ? APPS : FILES,s.x+40,s.y+20,TEXT);
    }
    int left = r.x+SIDE+23, right = r.x+r.w-24;
    label(apps ? APPS : NAME,left,r.y+63,MUTED);
    if (!apps) label(BYTES,right-118,r.y+63,MUTED);
    box((Rect){left,r.y+81,right-left,1},0,EDGE);
    if (!apps && (error || !count)) {
        label(error ? DISK_ERROR : EMPTY,left,r.y+119,MUTED);
        return;
    }
    for (int i = 0; i < count; i++) {
        Rect t = row(r,i);
        if (!intersects(t)) continue;
        if (selected == i) tint(t,8,accent,55);
        int cy = t.y+19;
        if (apps) {
            draw_app(app_at(page*ROWS+i),left+12,cy);
        } else {
            box((Rect){left+4,cy-10,16,20},3,MUTED);
            for (int j = 0; j < 3; j++) box((Rect){left+7,cy-5+j*4,10,1},0,INK);
            ascii_text(entries[i].name,left+38,cy,TEXT);
            size_text(entries[i].size,right,cy);
        }
    }
    for (int i = 0; i < 2; i++) {
        if (!(i ? more : page)) continue;
        Rect t = arrow(r,i);
        box(t,8,PANEL);
        int dx = i ? 6 : -6;
        stroke(t.x+17-dx/2,t.y+10,dx,6,1,TEXT);
        stroke(t.x+17-dx/2,t.y+22,dx,-6,1,TEXT);
    }
    draw_overlay(r);
}

static int hit(Rect r, int x, int y) {
    return x >= r.x && x < r.x+r.w && y >= r.y && y < r.y+r.h;
}

static int trash_internal_name(const char *name) {
    if (!name) return 0;
    if (!kstrcmp(name, "TRASH.MTA")) return 1;
    if (name[0] != 'T' || name[1] != 'R' || name[7] != '.' ||
        name[8] != 'B' || name[9] != 'I' || name[10] != 'N' || name[11]) return 0;
    for (int i = 2; i < 7; i++)
        if (name[i] < '0' || name[i] > '9') return 0;
    return 1;
}

static int reserved(const char *name) {
    return !kstrcmp(name,"MINUX.THM") || !kstrcmp(name,"MINUX.WAL") ||
           !kstrcmp(name,"MINUX.LAY") || !kstrcmp(name,"MINUX.CUR") ||
           !kstrcmp(name,LANGUAGE_FILE) || !kstrcmp(name,"MINUX.WID");
}

static Rect menu_item(int i) {
    return (Rect){menu.x+5,menu.y+5+i*36,menu.w-10,36};
}

static Rect dialog(Rect r) {
    return (Rect){r.x+(r.w-364)/2,r.y+(r.h-188)/2,364,188};
}

static Rect action(Rect d, int confirm) {
    return (Rect){d.x+14+confirm*172,d.y+138,164,36};
}

static void draw_overlay(Rect r) {
    if (mode == IDLE) return;
    Rect d = mode == OPTIONS ? menu : dialog(r);
    shadow(d,12);
    box(d,12,EDGE);
    box((Rect){d.x+1,d.y+1,d.w-2,d.h-2},11,PANEL);
    if (mode == OPTIONS) {
        for (int i = 0; i < 3; i++) {
            Rect t = menu_item(i);
            label(RENAME_FILE+i,t.x+12,t.y+18,i == 2 ? DANGER : TEXT);
        }
        return;
    }
    label(mode == REMOVE ? ASK_DELETE : operation,d.x+18,d.y+26,TEXT);
    ascii_text(entries[selected].name,d.x+18,d.y+52,mode == REMOVE ? TEXT : MUTED);
    if (mode != REMOVE) {
        box((Rect){d.x+14,d.y+68,d.w-28,36},7,INK);
        if (replace) tint((Rect){d.x+22,d.y+74,4+8*(int)kstrlen(draft),24},4,accent,85);
        ascii_text(draft,d.x+24,d.y+86,TEXT);
        box((Rect){d.x+25+8*(int)kstrlen(draft),d.y+76,2,20},0,accent);
        ascii_text("8.3",d.x+d.w-52,d.y+86,MUTED);
    }
    if (message != LABEL_COUNT) label(message,d.x+18,d.y+120,DANGER);
    box(action(d,0),8,INK);
    centered(CANCEL,action(d,0),TEXT);
    tint(action(d,1),8,mode == REMOVE ? DANGER : accent,65);
    centered(operation,action(d,1),mode == REMOVE ? DANGER : TEXT);
}

void files_dismiss(Rect r) {
    files_cancel_click();
    if (mode == IDLE) return;
    mode = IDLE;
    damage(r);
}

void files_right_click(Rect r, int x, int y) {
    files_dismiss(r);
    if (apps || error) return;
    for (int i = 0; i < count; i++) {
        if (!hit(row(r,i),x,y) || reserved(entries[i].name)) continue;
        selected = i;
        menu = (Rect){x,y,184,118};
        if (x+menu.w > r.x+r.w-10) menu.x = r.x+r.w-10-menu.w;
        if (y+menu.h > r.y+r.h-10) menu.y = r.y+r.h-10-menu.h;
        mode = OPTIONS;
        damage(r);
        return;
    }
}

static void begin(int index) {
    operation = RENAME_FILE+index;
    mode = operation == DELETE_FILE ? REMOVE : EDIT;
    message = LABEL_COUNT;
    const char *src = entries[selected].name;
    int n = 0;
    while (src[n] && src[n] != '.') n++;
    int base = operation == COPY_FILE && n > 6 ? 6 : n;
    kmemcpy(draft,src,base);
    if (operation == COPY_FILE) {
        draft[base++] = '_';
        draft[base++] = '1';
    }
    kmemcpy(draft+base,src+n,kstrlen(src+n)+1);
    replace = 1;
}

static void submit(void) {
    const char *src = entries[selected].name;
    if (reserved(src) || (mode == EDIT && reserved(draft))) {
        message = RESERVED_FILE;
        replace = 1;
        return;
    }
    int rc = mode == REMOVE ? fat_trash_delete(src) :
             operation == COPY_FILE ? fat_copy(src,draft) : fat_rename(src,draft);
    if (rc == FAT_OK) files_refresh();
    else {
        message = rc == FAT_ERR_EXISTS ? NAME_TAKEN :
                  rc == FAT_ERR_NAME ? BAD_NAME :
                  rc == FAT_ERR_FULL ? NO_SPACE :
                  rc == FAT_ERR_NOTFOUND ? MISSING_FILE : IO_ERROR;
        replace = 1;
    }
}

void files_char(Rect r, int ch) {
    if (mode == IDLE) return;
    if (ch == 27) { files_dismiss(r); return; }
    if (mode != EDIT) return;
    int n = kstrlen(draft);
    if (ch == '\n' || ch == '\r') submit();
    else if (ch == '\b') {
        if (n) draft[n-1] = 0;
        replace = 0;
        message = LABEL_COUNT;
    } else if (ch >= 32 && ch <= 126) {
        if (replace) n = 0;
        replace = 0;
        if (n < FAT_NAME_MAX+1) {
            draft[n] = ch >= 'a' && ch <= 'z' ? ch-'a'+'A' : ch;
            draft[n+1] = 0;
        }
        message = n >= FAT_NAME_MAX ? BAD_NAME : LABEL_COUNT;
    }
    damage(r);
}

static void overlay_click(Rect r, int x, int y) {
    damage(r);
    if (mode == OPTIONS) {
        mode = IDLE;
        for (int i = 0; i < 3; i++)
            if (hit(menu_item(i),x,y)) { begin(i); break; }
        return;
    }
    Rect d = dialog(r);
    if (hit(action(d,1),x,y)) submit();
    else if (hit(action(d,0),x,y) || !hit(d,x,y)) mode = IDLE;
}

const struct app *files_click(Rect r, int x, int y, const char **file) {
    *file = 0;
    if (mode != IDLE) { overlay_click(r,x,y); return 0; }
    for (int i = 0; i < 2; i++) {
        if (hit(section(r,i),x,y)) {
            if (apps != i) page = 0;
            apps = i;
            files_refresh();
            damage(r);
            return 0;
        }
        if ((i ? more : page) && hit(arrow(r,i),x,y)) {
            page += i ? 1 : -1;
            files_refresh();
            damage(r);
            return 0;
        }
    }
    int prior = last;
    last = -1;
    if (selected >= 0) damage(row(r,selected));
    selected = -1;
    for (int i = 0; i < count; i++) {
        if (!hit(row(r,i),x,y)) continue;
        selected = i;
        damage(row(r,i));
        uint32_t now = sys_uptime_ms();
        int twice = prior == i && now-when <= 450;
        if (apps) {
            /* A second press can still turn into a drag. */
            shortcut_press(app_at(page*ROWS+i),x,y,1,twice);
        }
        if (twice && !apps) {
            const char *name = entries[i].name;
            int len = kstrlen(name);
            if (len > 4 && name[len-4] == '.' &&
                (name[len-3]|32) == 't' && (name[len-2]|32) == 'x' && (name[len-1]|32) == 't') {
                *file = name;
                return find_app("quill");
            }
        } else if (!twice) {
            last = i;
            when = now;
        }
        break;
    }
    return 0;
}
