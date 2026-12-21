#include "files.h"
#include "fat.h"
#include "kstring.h"
#include "ulib.h"

#define ROWS 8
#define SIDE 184
static struct fat_entry entries[ROWS];
static int apps, page, count, more, error, hint;
static int selected = -1, last = -1;
static uint32_t when;

/* Built-in windows and installed graphical clients. */
static const enum label programs[] = {SETTINGS, FILES, DEMO};

void files_cancel_click(void) { last = -1; }

void files_refresh(void) {
    files_cancel_click();
    selected = -1;
    hint = 0;
    if (apps) return;
    uint32_t cursor = 0;
    int seen = 0, rc;
    struct fat_entry entry;
    count = more = 0;
    while ((rc = fat_readdir(&cursor,&entry)) > 0) {
        if (entry.is_dir || seen++ < page*ROWS) continue;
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

static int rows(void) {
    return apps ? (int)(sizeof(programs)/sizeof(programs[0])) : count;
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
    for (int i = 0; i < rows(); i++) {
        Rect t = row(r,i);
        if (!intersects(t)) continue;
        if (selected == i) tint(t,8,accent,55);
        int cy = t.y+19;
        if (apps) {
            if (programs[i] == FILES) folder_icon(left+12,cy,24);
            else if (programs[i] == DEMO) {
                box((Rect){left+1,cy-9,22,18},3,MUTED);
                box((Rect){left+3,cy-5,18,12},1,INK);
            } else gear(left+12,cy,TEXT,INK);
            label(programs[i],left+38,cy,TEXT);
        } else {
            box((Rect){left+4,cy-10,16,20},3,MUTED);
            for (int j = 0; j < 3; j++) box((Rect){left+7,cy-5+j*4,10,1},0,INK);
            ascii_text(entries[i].name,left+38,cy,TEXT);
            size_text(entries[i].size,right,cy);
        }
    }
    if (apps) return;
    if (hint) label(USE_MINO,left,r.y+r.h-26,MUTED);
    for (int i = 0; i < 2; i++) {
        if (!(i ? more : page)) continue;
        Rect t = arrow(r,i);
        box(t,8,PANEL);
        int dx = i ? 6 : -6;
        stroke(t.x+17-dx/2,t.y+10,dx,6,1,TEXT);
        stroke(t.x+17-dx/2,t.y+22,dx,-6,1,TEXT);
    }
}

static int hit(Rect r, int x, int y) {
    return x >= r.x && x < r.x+r.w && y >= r.y && y < r.y+r.h;
}

enum label files_click(Rect r, int x, int y) {
    for (int i = 0; i < 2; i++) {
        if (hit(section(r,i),x,y)) {
            apps = i;
            files_refresh();
            damage(r);
            return LABEL_COUNT;
        }
        if (!apps && (i ? more : page) && hit(arrow(r,i),x,y)) {
            page += i ? 1 : -1;
            files_refresh();
            damage(r);
            return LABEL_COUNT;
        }
    }
    int prior = last;
    last = -1;
    if (selected >= 0) damage(row(r,selected));
    selected = -1;
    if (hint) damage((Rect){r.x+SIDE,r.y+r.h-44,r.w-SIDE,44});
    hint = 0;
    for (int i = 0; i < rows(); i++) {
        if (!hit(row(r,i),x,y)) continue;
        selected = i;
        damage(row(r,i));
        uint32_t now = sys_uptime_ms();
        if (prior == i && now-when <= 450) {
            if (apps) return programs[i];
            const char *name = entries[i].name;
            int len = kstrlen(name);
            hint = len > 4 && !kstrcmp(name+len-4, ".TXT");
            damage((Rect){r.x+SIDE,r.y+r.h-44,r.w-SIDE,44});
        } else {
            last = i;
            when = now;
        }
        break;
    }
    return LABEL_COUNT;
}
