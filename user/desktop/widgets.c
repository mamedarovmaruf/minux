#include "widgets.h"
#include "fat.h"
#include "kstring.h"
#include "ulib.h"

#define WIDGET_FILE "MINUX.WID"
#define WIDGET_VERSION 1
#define WIDGET_ANALOG 1
#define WIDGET_DIGITAL 2
#define WIDGET_MIN 96
#define WIDGET_MAX_SIZE 420

struct widget {
    uint8_t type, id, enabled, style;
    int x, y, w, h;
};

struct disk_widget {
    uint8_t type, id, enabled, style;
    int16_t x, y, w, h;
} __attribute__((packed));

struct disk_file {
    uint8_t magic[4];
    uint8_t version, count, reserved[2];
    struct disk_widget widgets[WIDGET_MAX];
} __attribute__((packed));

static struct widget list[WIDGET_MAX];
static int count, selected = -1, work_bottom, moving = -1, resize_edges;
static int grab_x, grab_y;
static struct widget drag_start;
static uint8_t next_id = 1;
static int protected_file, widget_save_failed, manager_message;
static uint32_t last_second = 0xffffffffu;

typedef void (*widget_draw_fn)(Rect, int, uint32_t);
struct widget_definition {
    uint8_t type;
    enum label title;
    int default_w, default_h, update_ms;
    widget_draw_fn draw;
};

static void draw_analog(Rect r, int style, uint32_t now);
static void draw_digital(Rect r, int style, uint32_t now);
static const struct widget_definition registry[] = {
    {WIDGET_ANALOG, ANALOG_CLOCK, 184, 184, 1000, draw_analog},
    {WIDGET_DIGITAL, DIGITAL_CLOCK, 248, 128, 1000, draw_digital},
};

static const struct widget_definition *definition(uint8_t type) {
    for (unsigned i = 0; i < sizeof(registry)/sizeof(registry[0]); i++)
        if (registry[i].type == type) return &registry[i];
    return 0;
}

static int hit(Rect r, int x, int y) {
    return x >= r.x && x < r.x+r.w && y >= r.y && y < r.y+r.h;
}

static int min_int(int a, int b) { return a < b ? a : b; }
static int max_int(int a, int b) { return a > b ? a : b; }
static int bottom_edge(void) { return work_bottom ? work_bottom : height-84; }

static Rect bounds(const struct widget *w) { return (Rect){w->x,w->y,w->w,w->h}; }

static void clamp_widget(struct widget *w) {
    int bottom = bottom_edge();
    if (w->w < WIDGET_MIN) w->w = WIDGET_MIN;
    if (w->h < WIDGET_MIN) w->h = WIDGET_MIN;
    if (w->w > WIDGET_MAX_SIZE) w->w = WIDGET_MAX_SIZE;
    if (w->h > WIDGET_MAX_SIZE) w->h = WIDGET_MAX_SIZE;
    if (w->w > width-16) w->w = width-16;
    if (w->h > bottom-56) w->h = bottom-56;
    w->x = max_int(8,min_int(w->x,width-w->w-8));
    w->y = max_int(48,min_int(w->y,bottom-w->h));
}

void widgets_set_work_area(int bottom) {
    work_bottom = bottom;
    for (int i = 0; i < count; i++) {
        struct widget old = list[i];
        clamp_widget(&list[i]);
        if (old.x != list[i].x || old.y != list[i].y || old.w != list[i].w || old.h != list[i].h) {
            damage_panel(bounds(&old));
            damage_panel(bounds(&list[i]));
        }
    }
}

static void reset_defaults(void) {
    count = 0;
    selected = -1;
    protected_file = widget_save_failed = manager_message = 0;
}

static int valid_disk(const struct disk_file *f, int n) {
    if (n < 8 || n > (int)sizeof(*f) || f->magic[0] != 'M' || f->magic[1] != 'W' ||
        f->magic[2] != 'D' || f->magic[3] != '1' || f->version != WIDGET_VERSION ||
        f->count > WIDGET_MAX || n != 8 + f->count*(int)sizeof(struct disk_widget)) return 0;
    for (int i = 0; i < f->count; i++) {
        const struct disk_widget *w = &f->widgets[i];
        if (!definition(w->type) || !w->enabled ||
            w->w < WIDGET_MIN || w->h < WIDGET_MIN || w->w > WIDGET_MAX_SIZE || w->h > WIDGET_MAX_SIZE)
            return 0;
        for (int j = 0; j < i; j++) if (f->widgets[j].id == w->id) return 0;
    }
    return 1;
}

void widgets_load(void) {
    struct disk_file file;
    int n = fat_read(WIDGET_FILE,0,&file,sizeof(file));
    reset_defaults();
    if (n == FAT_ERR_NOTFOUND) return;
    if (!valid_disk(&file,n)) {
        protected_file = 1;
        widget_save_failed = 1;
        return;
    }
    count = file.count;
    for (int i = 0; i < count; i++) {
        const struct disk_widget *s = &file.widgets[i];
        list[i] = (struct widget){s->type,s->id,s->enabled,s->style,s->x,s->y,s->w,s->h};
        clamp_widget(&list[i]);
        if (list[i].id >= next_id) next_id = (uint8_t)(list[i].id+1);
    }
}

static int save(void) {
    if (protected_file) { widget_save_failed = 1; return 0; }
    struct disk_file file = {0};
    file.magic[0] = 'M'; file.magic[1] = 'W'; file.magic[2] = 'D'; file.magic[3] = '1';
    file.version = WIDGET_VERSION;
    file.count = (uint8_t)count;
    for (int i = 0; i < count; i++) {
        struct widget *w = &list[i];
        file.widgets[i] = (struct disk_widget){w->type,w->id,w->enabled,w->style,
                                               (int16_t)w->x,(int16_t)w->y,(int16_t)w->w,(int16_t)w->h};
    }
    int rc = fat_write(WIDGET_FILE,&file,8+count*sizeof(struct disk_widget));
    widget_save_failed = rc != FAT_OK;
    return !widget_save_failed;
}

static Rect default_rect(int type) {
    const struct widget_definition *def = definition(type);
    int w = def ? def->default_w : 184;
    int h = def ? def->default_h : 184;
    int offset = count * 18;
    return (Rect){width-w-32-offset,64+offset,w,h};
}

static int add_widget(int type) {
    if (count == WIDGET_MAX) { manager_message = 1; return 0; }
    Rect r = default_rect(type);
    list[count] = (struct widget){type,next_id++,1,0,r.x,r.y,r.w,r.h};
    clamp_widget(&list[count]);
    selected = count++;
    manager_message = 0;
    damage_panel(bounds(&list[selected]));
    save();
    return 1;
}

static void remove_widget(int i) {
    if (i < 0 || i >= count) return;
    damage_panel(bounds(&list[i]));
    for (; i+1 < count; i++) list[i] = list[i+1];
    count--;
    if (selected >= count) selected = count-1;
    save();
}

static void draw_segment(int x, int y, int scale, int on, uint32_t color, int horizontal) {
    if (!on) return;
    if (horizontal) box((Rect){x,y,scale*4,scale},scale/3,color);
    else box((Rect){x,y,scale,scale*4},scale/3,color);
}

static void digit(int x, int y, int scale, int value, uint32_t color) {
    static const uint8_t map[10] = {0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
    uint8_t m = value >= 0 && value < 10 ? map[value] : 0;
    draw_segment(x+scale,y,scale,m&1,color,1);
    draw_segment(x+scale,y+scale*4,scale,m&2,color,0);
    draw_segment(x+scale,y+scale*8,scale,m&4,color,1);
    draw_segment(x,y+scale*4,scale,m&8,color,0);
    draw_segment(x,y+scale*8,scale,m&16,color,0);
    draw_segment(x+scale,y+scale*8,scale,m&32,color,0);
    draw_segment(x+scale,y+scale*12,scale,m&64,color,1);
}

static void draw_digital(Rect r, int style, uint32_t now) {
    uint32_t seconds = now % (24u*60u*60u);
    int h = seconds/3600, m = (seconds/60)%60, s = seconds%60;
    uint32_t face = style ? INK : 0x15161a;
    uint32_t ink = style ? TEXT : 0xe9f3ff;
    uint32_t glow = style ? accent : 0x83d8ff;
    shadow(r,14);
    box(r,16,EDGE);
    box((Rect){r.x+2,r.y+2,r.w-4,r.h-4},14,face);
    box((Rect){r.x+18,r.y+18,r.w-36,3},2,glow);
    int scale = max_int(2,min_int(5,(r.w-48)/25));
    int total = scale*5*6 + scale*4;
    int x = r.x+(r.w-total)/2, y = r.y+r.h/2-scale*7;
    digit(x,y,scale,h/10,ink); x += scale*5;
    digit(x,y,scale,h%10,ink); x += scale*6;
    disk(x+scale,y+scale*5,scale/2,glow); disk(x+scale,y+scale*9,scale/2,glow); x += scale*3;
    digit(x,y,scale,m/10,ink); x += scale*5;
    digit(x,y,scale,m%10,ink); x += scale*6;
    disk(x+scale,y+scale*5,scale/2,glow); disk(x+scale,y+scale*9,scale/2,glow); x += scale*3;
    digit(x,y,scale,s/10,glow); x += scale*5;
    digit(x,y,scale,s%10,glow);
    label(CLOCK_UPTIME,r.x+18,r.y+r.h-17,style ? MUTED : 0x9ba8b5);
}

static void hand(int cx, int cy, int length, int dx, int dy, int weight, uint32_t color) {
    stroke(cx,cy,dx*length/100,dy*length/100,weight,color);
}

static void draw_analog(Rect r, int style, uint32_t now) {
    static const int sin60[12] = {0,50,87,100,87,50,0,-50,-87,-100,-87,-50};
    static const int cos60[12] = {100,87,50,0,-50,-87,-100,-87,-50,0,50,87};
    uint32_t seconds = now % (12u*60u*60u);
    int hour = (seconds/3600)%12, minute = (seconds/60)%60, second = seconds%60;
    uint32_t face = style ? 0xf6f1e8 : INK;
    uint32_t ink = style ? 0x26262b : TEXT;
    shadow(r,16);
    box(r,16,EDGE);
    box((Rect){r.x+3,r.y+3,r.w-6,r.h-6},14,face);
    int radius = min_int(r.w,r.h)/2-20, cx = r.x+r.w/2, cy = r.y+r.h/2;
    disk(cx,cy,radius+4,style ? 0xd4c9b8 : EDGE);
    disk(cx,cy,radius,face);
    for (int i = 0; i < 12; i++) {
        int outer = radius-5, inner = i%3 ? radius-12 : radius-18;
        stroke(cx+cos60[i]*inner/100,cy+sin60[i]*inner/100,
               cos60[i]*(outer-inner)/100,sin60[i]*(outer-inner)/100, i%3 ? 1 : 2, ink);
    }
    int di = (second*6 + 90)%360;
    /* A 12-point interpolation keeps the hand smooth enough without floating point. */
    int a = (second/5)%12, b = (a+1)%12, f = second%5;
    int sx = (sin60[a]*(5-f)+sin60[b]*f)/5, sy = (cos60[a]*(5-f)+cos60[b]*f)/5;
    int mi = (minute*12 + second/5)%60, ma = (mi/5)%12, mb = (ma+1)%12, mf = mi%5;
    int mx = (sin60[ma]*(5-mf)+sin60[mb]*mf)/5, my = (cos60[ma]*(5-mf)+cos60[mb]*mf)/5;
    int ha = ((hour%12)*5+minute/12)%12, hb = (ha+1)%12, hf = minute%12;
    int hx = (sin60[ha]*(12-hf)+sin60[hb]*hf)/12, hy = (cos60[ha]*(12-hf)+cos60[hb]*hf)/12;
    hand(cx,cy,radius*48/100,hx,hy,3,ink);
    hand(cx,cy,radius*72/100,mx,my,2,ink);
    hand(cx,cy,radius*82/100,sx,sy,1,accent);
    disk(cx,cy,5,accent); disk(cx,cy,2,ink);
    (void)di;
    label(CLOCK_UPTIME,r.x+14,r.y+r.h-14,style ? 0x746e66 : MUTED);
}

static void draw_instance(const struct widget *w, Rect r, uint32_t now) {
    const struct widget_definition *def = definition(w->type);
    if (def) def->draw(r,w->style,now);
}

void widgets_draw(int pointer_x, int pointer_y) {
    uint32_t now = sys_uptime_ms()/1000;
    (void)pointer_x;
    (void)pointer_y;
    for (int i = 0; i < count; i++) {
        if (!list[i].enabled) continue;
        Rect r = bounds(&list[i]);
        draw_instance(&list[i],r,now);
    }
}

void widgets_tick(void) {
    uint32_t now = sys_uptime_ms()/1000;
    if (now == last_second) return;
    last_second = now;
    for (int i = 0; i < count; i++) if (list[i].enabled) damage(bounds(&list[i]));
}

static int edges_at(const struct widget *w, int x, int y) {
    if (!hit(bounds(w),x,y)) return 0;
    int right = x >= w->x+w->w-10, bottom = y >= w->y+w->h-10;
    return right ? (bottom ? EDGE_RIGHT|EDGE_BOTTOM : EDGE_RIGHT) : bottom ? EDGE_BOTTOM : 0;
}

int widgets_cursor_edges(int x, int y) {
    if (moving >= 0) return resize_edges;
    for (int i = count-1; i >= 0; i--) if (list[i].enabled) {
        int e = edges_at(&list[i],x,y);
        if (e) return e;
        if (hit(bounds(&list[i]),x,y)) return 0;
    }
    return 0;
}

int widgets_pointer_down(int x, int y) {
    if (moving >= 0) return 1;
    for (int i = count-1; i >= 0; i--) if (list[i].enabled && hit(bounds(&list[i]),x,y)) {
        moving = i;
        selected = i;
        resize_edges = edges_at(&list[i],x,y);
        grab_x = x-list[i].x;
        grab_y = y-list[i].y;
        drag_start = list[i];
        return 1;
    }
    return 0;
}

void widgets_pointer_move(int x, int y) {
    if (moving < 0) return;
    struct widget old = list[moving], next = drag_start;
    if (!resize_edges) {
        next.x = x-grab_x;
        next.y = y-grab_y;
    } else {
        if (resize_edges & EDGE_RIGHT) next.w = x-drag_start.x;
        if (resize_edges & EDGE_BOTTOM) next.h = y-drag_start.y;
    }
    clamp_widget(&next);
    list[moving] = next;
    if (old.x != next.x || old.y != next.y || old.w != next.w || old.h != next.h) {
        damage_panel(bounds(&old));
        damage_panel(bounds(&next));
    }
}

void widgets_pointer_up(void) {
    if (moving < 0) return;
    moving = -1;
    resize_edges = 0;
    save();
}

int widgets_interacting(void) { return moving >= 0; }

static Rect available_card(Rect frame, int i) {
    return (Rect){frame.x+20+i*210,frame.y+92,194,108};
}
static Rect active_row(Rect frame, int i) {
    return (Rect){frame.x+20,frame.y+236+i*43,frame.w-40,36};
}
static Rect manager_button(Rect frame, int i) {
    return (Rect){frame.x+frame.w-20-132*i-124,frame.y+frame.h-58,116,38};
}

static void draw_manager_card(Rect r, int type) {
    box(r,12,EDGE);
    box((Rect){r.x+1,r.y+1,r.w-2,r.h-2},11,PANEL);
    const struct widget_definition *def = definition(type);
    struct widget sample = {type,0,1,0,r.x+8,r.y+8,78,78};
    draw_instance(&sample,bounds(&sample),sys_uptime_ms()/1000);
    label(def ? def->title : DIGITAL_CLOCK,r.x+94,r.y+33,TEXT);
    tint((Rect){r.x+94,r.y+54,82,30},7,accent,65);
    centered(ADD_WIDGET,(Rect){r.x+94,r.y+54,82,30},TEXT);
}

void widgets_manager_draw(Rect frame) {
    if (!intersects(frame)) return;
    Rect content = {frame.x+8,frame.y+44,frame.w-16,frame.h-48};
    label(WIDGET_AVAILABLE,content.x+12,content.y+24,TEXT);
    draw_manager_card(available_card(frame,0),WIDGET_ANALOG);
    draw_manager_card(available_card(frame,1),WIDGET_DIGITAL);
    label(WIDGET_ACTIVE,content.x+12,content.y+203,TEXT);
    for (int i = 0; i < count; i++) {
        Rect row = active_row(frame,i);
        if (i == selected) tint(row,8,accent,55);
        const struct widget_definition *def = definition(list[i].type);
        label(def ? def->title : DIGITAL_CLOCK,row.x+12,row.y+18,TEXT);
        ascii_text(list[i].style ? "STYLE 2" : "STYLE 1",row.x+180,row.y+18,MUTED);
        ascii_text("ID",row.x+row.w-92,row.y+18,MUTED);
        ascii_text("#",row.x+row.w-74,row.y+18,TEXT);
        char id[4] = {'0'+(list[i].id/10)%10,'0'+list[i].id%10,0};
        ascii_text(id,row.x+row.w-58,row.y+18,TEXT);
    }
    if (!count) label(EMPTY,content.x+12,content.y+235,MUTED);
    if (manager_message) label(NO_WIDGET_SLOTS,content.x+12,content.y+260,DANGER);
    else if (widget_save_failed) label(UNSAVED,content.x+12,content.y+260,DANGER);
    label(WIDGETS_HELP,content.x+12,content.y+297,MUTED);
    label(DRAG_RESIZE,content.x+12,content.y+320,MUTED);
    tint(manager_button(frame,0),8,selected >= 0 ? DANGER : EDGE,65);
    centered(REMOVE_WIDGET,manager_button(frame,0),selected >= 0 ? TEXT : MUTED);
    tint(manager_button(frame,1),8,selected >= 0 ? accent : EDGE,65);
    centered(CONFIGURE_WIDGET,manager_button(frame,1),selected >= 0 ? TEXT : MUTED);
}

int widgets_manager_click(Rect frame, int x, int y) {
    for (int i = 0; i < 2; i++) if (hit(available_card(frame,i),x,y)) {
        if (y >= frame.y+146) add_widget(i ? WIDGET_DIGITAL : WIDGET_ANALOG);
        damage(frame);
        return 1;
    }
    for (int i = 0; i < count; i++) if (hit(active_row(frame,i),x,y)) {
        selected = i;
        damage(frame);
        return 1;
    }
    if (hit(manager_button(frame,0),x,y)) {
        if (selected >= 0) remove_widget(selected);
        damage(frame);
        return 1;
    }
    if (hit(manager_button(frame,1),x,y)) {
        if (selected >= 0) { list[selected].style ^= 1; save(); damage_panel(bounds(&list[selected])); }
        damage(frame);
        return 1;
    }
    return 0;
}
