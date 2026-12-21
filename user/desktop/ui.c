#include "ui.h"
#include "fat.h"
#include "ulib.h"
#include "kstring.h"
#include "bibata.h"
#include "font8x16.h"

#define WALL_W 1920
#define WALL_H 1080
#define LABEL_W 320
#define LABEL_H 32

extern const uint8_t _binary_thumbs_rgb_start[], _binary_thumbs_rgb_end[];
extern const uint8_t _binary_wall0_bin_start[], _binary_wall0_bin_end[];
extern const uint8_t _binary_wall1_bin_start[], _binary_wall1_bin_end[];
extern const uint8_t _binary_wall2_bin_start[], _binary_wall2_bin_end[];
extern const uint8_t _binary_wall3_bin_start[], _binary_wall3_bin_end[];
static const struct { const uint8_t *start, *end; } images[] = {
    {_binary_wall0_bin_start, _binary_wall0_bin_end},
    {_binary_wall1_bin_start, _binary_wall1_bin_end},
    {_binary_wall2_bin_start, _binary_wall2_bin_end},
    {_binary_wall3_bin_start, _binary_wall3_bin_end}
};
int wallpaper, save_failed;
#define PREF_FILE "MINUX.WAL"
extern const uint8_t _binary_labels_gray_start[], _binary_labels_gray_end[];
extern const uint8_t _binary_mono_gray_start[], _binary_mono_gray_end[];
static uint32_t wall[MAX_PIXELS], frame[MAX_PIXELS];
static Rect clip;
static int lengths[LABEL_COUNT];
int width, height;
uint32_t accent = 0x65baff;

static const struct palette themes[] = {
    {0xf3f3f4,0xc0c0c4,0x353538,0x28282b,0x565659,0x4c4c51,0xffa5aa},
    {0x27272a,0x59595d,0xf2f1ed,0xfffefa,0xc4c3bf,0xe0dfdb,0xaa2738}
};
const struct palette *theme = themes;
int light, theme_failed;
#define THEME_FILE "MINUX.THM"

void choose_theme(int next) {
    if (next == light && !theme_failed) return;
    if (next != light) {
        light = next;
        theme = &themes[light];
        damage((Rect){0,0,width,height});
    }
    char value = '0'+next, old[2];
    int n = fat_read(THEME_FILE,0,old,sizeof(old));
    theme_failed = !(n == FAT_ERR_NOTFOUND || (n == 1 && (old[0]=='0' || old[0]=='1'))) ||
                   fat_write(THEME_FILE,&value,1) != FAT_OK;
}

static uint32_t mix(uint32_t bg, uint32_t fg, unsigned alpha) {
    unsigned a = alpha + (alpha >> 7), b = 256 - a;
    unsigned rb = ((bg & 0xff00ff) * b + (fg & 0xff00ff) * a) >> 8;
    unsigned g = ((bg & 0xff00) * b + (fg & 0xff00) * a) >> 8;
    return (rb & 0xff00ff) | (g & 0xff00);
}

static void pixel(int x, int y, uint32_t color, unsigned alpha) {
    if (x < clip.x || y < clip.y || x >= clip.x+clip.w || y >= clip.y+clip.h) return;
    uint32_t *p = &frame[y * width + x];
    *p = mix(*p, color, alpha);
}

static uint32_t rgb(const uint8_t *p) {
    return (p[0] << 16) | (p[1] << 8) | p[2];
}

/* The next full composition replaces frame, so it can hold the decoded
   RGB temporarily. No other full-size image buffer is allocated. */
static int load_wall(int index) {
    if ((unsigned)index >= 4) return 0;
    const uint8_t *src = images[index].start, *end = images[index].end;
    uint8_t *pixels = (uint8_t *)frame, px[3] = {0};
    unsigned n = 0;
    while (src < end) {
        unsigned op = *src++, run = 1;
        if (op >= 128) run = op - 127;
        else if (op == 127) {
            if (end-src < 3) return 0;
            for (int j = 0; j < 3; j++) px[j] = *src++;
        } else {
            if (op >= 125) return 0;
            for (int j = 2; j >= 0; j--, op /= 5) px[j] += (int)(op % 5) - 2;
        }
        if (run > WALL_W*WALL_H-n) return 0;
        while (run--) {
            for (int j = 0; j < 3; j++) pixels[3*n+j] = px[j];
            n++;
        }
    }
    if (n != WALL_W*WALL_H) return 0;
    /* Cover with a single scale. Center the crop. */
    unsigned scale = width * WALL_H >= height * WALL_W
                   ? (WALL_W << 16) / width : (WALL_H << 16) / height;
    unsigned top = ((WALL_H << 16) - height * scale) / 2;
    for (int y = 0; y < height; y++) {
        unsigned sy = top + y * scale;
        unsigned row = (sy >> 16) * WALL_W;
        for (int x = 0; x < width; x++) {
            unsigned sx = x * scale + (WALL_W * 65536u - width * scale) / 2;
            const uint8_t *p = pixels + 3 * (row + (sx >> 16));
            uint32_t color = rgb(p);
            if (scale != 65536) {
                /* Bilinear sampling for modes other than the built-in 1080p size. */
                unsigned fx = (sx >> 8) & 255, fy = (sy >> 8) & 255;
                unsigned step = (sx >> 16) < WALL_W-1 ? 3 : 0;
                const uint8_t *q = (sy >> 16) < WALL_H-1 ? p + 3*WALL_W : p;
                color = mix(mix(color, rgb(p+step), fx), mix(rgb(q), rgb(q+step), fx), fy);
            }
            wall[y * width + x] = color;
        }
    }
    wallpaper = index;
    return 1;
}

/* Only replace our one-byte setting, never an unrelated user file. */
static int read_choice(int *index) {
    char value[2];
    int n = fat_read(PREF_FILE, 0, value, sizeof(value));
    if (n == FAT_ERR_NOTFOUND) return 1;
    if (n != 1 || value[0] < '0' || value[0] > '3') return 0;
    *index = value[0] - '0';
    return 1;
}

void choose_wallpaper(int index) {
    if (index == wallpaper && !save_failed) return;
    if (index != wallpaper) {
        damage((Rect){0,0,width,height});
        if (!load_wall(index)) return;
    }
    char value = '0' + index;
    int previous;
    save_failed = !read_choice(&previous) || fat_write(PREF_FILE, &value, 1) != FAT_OK;
}

void thumbnail(Rect r, int index) {
    if (!intersects(r)) return;
    const uint8_t *p = _binary_thumbs_rgb_start + index*160*90*3;
    for (int y = 0; y < 90; y++)
        for (int x = 0; x < 160; x++, p += 3)
            pixel(r.x+x,r.y+y,rgb(p),255);
}

int ui_init(void) {
    struct video_mode mode;
    if (sys_video_mode(&mode) || mode.width < 800 || mode.height < 600 ||
        mode.width > MAX_PIXELS / mode.height) return 0;
    width = mode.width;
    height = mode.height;
    if ((uintptr_t)_binary_thumbs_rgb_end - (uintptr_t)_binary_thumbs_rgb_start != 4 * 160 * 90 * 3 ||
        (uintptr_t)_binary_mono_gray_end - (uintptr_t)_binary_mono_gray_start != 96 * 8 * 16 ||
        (uintptr_t)_binary_labels_gray_end - (uintptr_t)_binary_labels_gray_start != LABEL_COUNT * LABEL_W * LABEL_H)
        return 0;

    char saved[2];
    light = fat_read(THEME_FILE,0,saved,sizeof(saved)) == 1 && saved[0] == '1';
    theme = &themes[light];
    int index = 0;
    read_choice(&index);
    if (!load_wall(index)) return 0;
    for (int i = 0; i < LABEL_COUNT; i++) {
        const uint8_t *p = _binary_labels_gray_start + i * LABEL_W * LABEL_H;
        for (int x = 0; x < LABEL_W; x++)
            for (int y = 0; y < LABEL_H; y++)
                if (p[y * LABEL_W + x]) lengths[i] = x + 1;
    }
    return 1;
}

/* frame caches the cursor-free scene. Only redraw invalidated layers. */
#define MAX_DAMAGE 64
static Rect pending[MAX_DAMAGE];
static int count;

static Rect clipped(Rect r) {
    if (r.x < 0) { r.w += r.x; r.x = 0; }
    if (r.y < 0) { r.h += r.y; r.y = 0; }
    if (r.x+r.w > width) r.w = width-r.x;
    if (r.y+r.h > height) r.h = height-r.y;
    return r;
}

int intersects(Rect r) {
    return r.x < clip.x+clip.w && clip.x < r.x+r.w &&
           r.y < clip.y+clip.h && clip.y < r.y+r.h;
}

void damage(Rect r) {
    r = clipped(r);
    if (r.w <= 0 || r.h <= 0) return;
    for (int i = 0; i < count; i++) {
        Rect a = pending[i];
        if (r.x >= a.x && r.y >= a.y && r.x+r.w <= a.x+a.w && r.y+r.h <= a.y+a.h) return;
        if (a.x >= r.x && a.y >= r.y && a.x+a.w <= r.x+r.w && a.y+a.h <= r.y+r.h) {
            pending[i--] = pending[--count];
            continue;
        }
        /* Coalesce nearby old/new window positions without joining distant
           rectangles across untouched desktop space. */
        int x = a.x < r.x ? a.x : r.x, y = a.y < r.y ? a.y : r.y;
        int end_x = a.x+a.w > r.x+r.w ? a.x+a.w : r.x+r.w;
        int end_y = a.y+a.h > r.y+r.h ? a.y+a.h : r.y+r.h;
        if ((end_x-x)*(end_y-y) <= a.w*a.h + r.w*r.h) {
            pending[i] = (Rect){x,y,end_x-x,end_y-y};
            return;
        }
    }
    if (count == MAX_DAMAGE) {
        count = 0;
        r = (Rect){0,0,width,height};
    }
    pending[count++] = r;
}

void damage_panel(Rect r) {
    damage((Rect){r.x-20,r.y-14,r.w+40,r.h+40});
}

static int send_rect(Rect r) {
    return sys_video_rect(frame,width*height*4,r.x,r.y,r.w,r.h);
}

static void resize_pointer(int x, int y, int edges) {
    int dx = !!(edges & (EDGE_LEFT|EDGE_RIGHT));
    int dy = !!(edges & (EDGE_TOP|EDGE_BOTTOM));
    if (dx && dy && (!!(edges & EDGE_LEFT) != !!(edges & EDGE_TOP))) dy = -1;
    int length = dx && dy ? 7 : 10;
    int wing = dx && dy ? 3 : 5;
    for (int weight = 3; weight >= 1; weight -= 2) {
        uint32_t color = weight == 3 ? 0x141820 : 0xffffff;
        stroke(x-length*dx,y-length*dy,2*length*dx,2*length*dy,weight,color);
        for (int i = -1; i <= 1; i += 2) {
            int u = i*dx, v = i*dy;
            stroke(x+length*u,y+length*v,wing*(-u+v),wing*(-v-u),weight,color);
            stroke(x+length*u,y+length*v,wing*(-u-v),wing*(-v+u),weight,color);
        }
    }
}

int present(int x, int y, int edges) {
    static int last_edges;
    int hx = edges ? POINTER_SIZE/2 : POINTER_HOT_X;
    int hy = edges ? POINTER_SIZE/2 : POINTER_HOT_Y;
    static Rect last;
    Rect cursor = clipped((Rect){x-hx,y-hy,POINTER_SIZE,POINTER_SIZE});
    int moved = edges != last_edges || cursor.x != last.x || cursor.y != last.y || cursor.w != last.w || cursor.h != last.h;
    int first = !last.w;
    if (!first && !count && !moved) return 0;
    if (first) damage((Rect){0,0,width,height});
    for (int i = 0; i < count; i++) {
        clip = pending[i];
        for (int j = 0; j < clip.h; j++) {
            int offset = (clip.y+j)*width+clip.x;
            kmemcpy(frame+offset, wall+offset, clip.w*4);
        }
        compose();
    }

    /* Temporarily overlay Bibata so even overlapping updates include it. */
    clip = cursor;
    uint32_t saved[POINTER_SIZE][POINTER_SIZE];
    for (int j = 0; j < cursor.h; j++)
        kmemcpy(saved[j], frame+(cursor.y+j)*width+cursor.x, cursor.w*4);
    if (edges) resize_pointer(x,y,edges);
    else /* Bibata Modern Ice, composited last and clipped by pixel(). */
    for (int j = 0; j < POINTER_SIZE; j++)
        for (int i = 0; i < POINTER_SIZE; i++) {
            uint16_t p = pointer_pixels[j][i];
            if (p) pixel(x + i - POINTER_HOT_X, y + j - POINTER_HOT_Y,
                         (p & 255) * 0x010101, p >> 8);
        }
    int rc = 0;
    if (first) rc = sys_video_present(frame,width*height*4);
    else {
        for (int i = 0; i < count && !rc; i++) rc = send_rect(pending[i]);
        if (moved && !rc) rc = send_rect(last);
        if (moved && !rc) rc = send_rect(cursor);
    }
    for (int j = 0; j < cursor.h; j++)
        kmemcpy(frame+(cursor.y+j)*width+cursor.x, saved[j], cursor.w*4);
    last_edges = edges;
    last = cursor;
    count = 0;
    return rc;
}

/* Sample only curved corners at 4x4 subpixels. Flat spans stay inexpensive. */
void tint(Rect r, int radius, uint32_t color, unsigned opacity) {
    if (!intersects(r)) return;
    for (int y = 0; y < r.h; y++) {
        int py = r.y + y;
        if (py < clip.y || py >= clip.y+clip.h) continue;
        int dy = radius - (y < r.h/2 ? y : r.h-1-y);
        int start = dy > 0 ? radius : 0;
        for (int x = 0; x < start; x++) {
            int dx = radius - x, count = 0;
            for (int i = 1; i < 8; i += 2)
                for (int j = 1; j < 8; j += 2) {
                    int u = 8*dx-i, v = 8*dy-j;
                    count += u*u + v*v <= 64*radius*radius;
                }
            pixel(r.x+x, py, color, opacity*count/16);
            pixel(r.x+r.w-1-x, py, color, opacity*count/16);
        }
        int from = r.x + start, to = r.x + r.w - start;
        if (from < clip.x) from = clip.x;
        if (to > clip.x+clip.w) to = clip.x+clip.w;
        uint32_t *row = frame + py*width;
        if (opacity == 255) {
            for (int x = from; x < to; x++) row[x] = color;
        } else {
            for (int x = from; x < to; x++) row[x] = mix(row[x],color,opacity);
        }
    }
}

void box(Rect r, int radius, uint32_t color) {
    tint(r,radius,color,255);
}

/* Soft edge falloff from a rounded silhouette shifted six pixels down. */
void shadow(Rect r, int radius) {
    for (int y = -14; y < r.h+26; y++) {
        if (r.y+y < clip.y || r.y+y >= clip.y+clip.h) continue;
        int dy = y < r.h/2+6 ? radius+6-y : y-r.h+radius-5;
        if (dy < 0) dy = 0;
        for (int x = -20; x < r.w/2; x++) {
            int dx = x < radius ? radius-x : 0;
            /* Skip only pixels covered by the opaque interior of a window. */
            if (r.h > 100 && dx == 0 && y >= radius && y < r.h-radius) break;
            int d = dx*dx + dy*dy - radius*radius;
            if (d >= 900) continue;
            int strength = d < 0 ? 900 : 900-d;
            unsigned a = strength*strength/24000;
            pixel(r.x+x,r.y+y,0x101010,a);
            pixel(r.x+r.w-1-x,r.y+y,0x101010,a);
        }
    }
}

void disk(int x, int y, int r, uint32_t c) {
    if (!intersects((Rect){x-r,y-r,2*r+1,2*r+1})) return;
    for (int j = -r; j <= r; j++)
        for (int i = -r; i <= r; i++) {
            int d = r*r - i*i - j*j;
            if (d <= -r) continue;
            pixel(x+i,y+j,c,d >= r ? 255 : (d+r)*255/(2*r));
        }
}

/* Round-ended strokes, with squared distances in eighths of a pixel. */
void stroke(int x, int y, int dx, int dy, int weight, uint32_t c) {
    int len = dx*dx + dy*dy;
    if (!len || !intersects((Rect){x+(dx<0?dx:0)-weight,y+(dy<0?dy:0)-weight,
                                   (dx<0?-dx:dx)+2*weight+1,(dy<0?-dy:dy)+2*weight+1})) return;
    for (int j = (dy < 0 ? dy : 0)-weight; j <= (dy > 0 ? dy : 0)+weight; j++)
        for (int i = (dx < 0 ? dx : 0)-weight; i <= (dx > 0 ? dx : 0)+weight; i++) {
            int count = 0;
            for (int a = -3; a <= 3; a += 2)
                for (int b = -3; b <= 3; b += 2) {
                    int u = 8*i+a, v = 8*j+b;
                    int dot = u*dx + v*dy;
                    if (dot >= 8*len) { u -= 8*dx; v -= 8*dy; }
                    int d = u*u + v*v;
                    if (dot > 0 && dot < 8*len) d -= dot*dot/len;
                    count += d <= 64*weight*weight;
                }
            if (count) pixel(x+i,y+j,c,255*count/16);
        }
}

void label(enum label id, int x, int cy, uint32_t c) {
    if (!intersects((Rect){x,cy-16,lengths[id],32})) return;
    const uint8_t *p = _binary_labels_gray_start + id * LABEL_W * LABEL_H;
    for (int j = 0; j < LABEL_H; j++)
        for (int i = 0; i < lengths[id]; i++) {
            unsigned a = p[j * LABEL_W + i];
            if (a) pixel(x + i, cy + j - LABEL_H/2, c, a);
        }
}

void centered(enum label id, Rect r, uint32_t c) {
    label(id, r.x + (r.w - lengths[id])/2, r.y + r.h/2, c);
}

extern const uint8_t _binary_mos24_rgba_start[], _binary_mos42_rgba_start[], _binary_mos66_rgba_start[];

static void app_icon(int x, int y, int size, const uint8_t *p) {
    x -= size/2;
    y -= size/2;
    if (size >= 42) shadow((Rect){x,y,size,size},size/4);
    if (!intersects((Rect){x,y,size,size})) return;
    for (int j = 0; j < size; j++)
        for (int i = 0; i < size; i++, p += 4)
            if (p[3]) pixel(x+i,y+j,rgb(p),p[3]);
}

void quill_icon(int x, int y, int size) {
    extern const uint8_t _binary_quill24_rgba_start[], _binary_quill42_rgba_start[], _binary_quill66_rgba_start[];
    const uint8_t *p = size == 24 ? _binary_quill24_rgba_start :
                       size == 42 ? _binary_quill42_rgba_start : _binary_quill66_rgba_start;
    app_icon(x,y,size,p);
}

void terminal_icon(int x, int y, int size) {
    const uint8_t *p = size == 24 ? _binary_mos24_rgba_start :
                       size == 42 ? _binary_mos42_rgba_start : _binary_mos66_rgba_start;
    app_icon(x,y,size,p);
}

void gear(int x, int y, uint32_t c, uint32_t bg) {
    for (int i = -1; i <= 1; i++)
        for (int j = -1; j <= 1; j++) {
            int d = i && j ? 7 : 10;
            disk(x + i*d, y + j*d, 2, c);
        }
    disk(x,y,9,c);
    disk(x,y,6,bg);
    disk(x,y,3,c);
}

void power_icon(int x, int y, uint32_t c, uint32_t bg) {
    disk(x,y+1,10,c);
    disk(x,y+1,8,bg);
    box((Rect){x-4,y-10,9,10},0,bg);
    stroke(x,y-11,0,11,1,c);
}

/* Keep the TTY geometry stable across window transitions. */
Rect cell(Rect r, int x, int y) {
    int scale = r.w >= 16*TTY_COLS+32 && r.h >= 32*TTY_ROWS+66 ? 2 : 1;
    int w = 8*scale, h = 16*scale;
    return (Rect){r.x+(r.w-w*TTY_COLS)/2+x*w,
                  r.y+39+(r.h-40-h*TTY_ROWS)/2+y*h,w,h};
}

void console(Rect r, const struct tty_screen *s, int focus) {
    static const uint32_t dark_colors[] = {
        0x28282b,0x457acf,0x42ae84,0x359eac,0xe76576,0xb078de,0xd18d59,0xd5deec,
        0x657593,0x81b3ff,0x70e2ae,0x72dded,0xff8595,0xd7a4ff,0xffdb82,0xf3f3f4
    };
    static const uint32_t light_colors[] = {
        0xfffefa,0x284c85,0x20653d,0x165868,0x932636,0x693c86,0x84470f,0x323236,
        0x58585c,0x275aa7,0x177041,0x006377,0xa42939,0x713991,0x865612,0x202024
    };
    const uint32_t *colors = light ? light_colors : dark_colors;
    for (unsigned y = 0; y < TTY_ROWS; y++)
        for (unsigned x = 0; x < TTY_COLS; x++) {
            uint16_t entry = s->cells[y][x];
            Rect c = cell(r,x,y);
            if (!intersects(c)) continue;
            int k = c.w/8;
            if (entry >> 12) box(c,0,colors[entry >> 12]);
            uint32_t fg = colors[(entry>>8)&15];
            if (light && (entry >> 12)) fg = (entry >> 12) == 7 ? TEXT : 0xffffff;
            unsigned ch = entry & 255;
            if (ch > 32 && ch < 127) {
                const uint8_t *mask = _binary_mono_gray_start + (ch-32)*128;
                for (int j = 0; j < 16; j++)
                    for (int i = 0; i < 8; i++)
                        if (mask[j*8+i]) tint((Rect){c.x+i*k,c.y+j*k,k,k},0,fg,mask[j*8+i]);
            } else if (ch >= 127 || (ch && ch < 32)) {
                const uint8_t *glyph = font8x16[ch];
                for (int j = 0; j < 16; j++) {
                    if (!glyph[j]) continue;
                    for (int i = 0; i < 8; i++)
                        if (glyph[j] & (128 >> i)) tint((Rect){c.x+i*k,c.y+j*k,k,k},0,fg,255);
                }
            }
            if (focus && x == s->col && y == s->row) box((Rect){c.x,c.y+14*k,c.w,2*k},0,accent);
        }
}

/* FAT 8.3 names and byte counts use the existing monospace glyph atlas. */
void ascii_text(const char *text, int x, int cy, uint32_t color) {
    for (; *text; text++, x += 8) {
        unsigned ch = (uint8_t)*text;
        if (ch < 32 || ch > 126) ch = '?';
        const uint8_t *mask = _binary_mono_gray_start + (ch-32)*128;
        for (int j = 0; j < 16; j++)
            for (int i = 0; i < 8; i++)
                if (mask[j*8+i]) pixel(x+i,cy-8+j,color,mask[j*8+i]);
    }
}

void draw_surface(Rect r, uint32_t serial) {
    if (!intersects(r)) return;
    int x = r.x < clip.x ? clip.x : r.x;
    int end = r.x+r.w < clip.x+clip.w ? r.x+r.w : clip.x+clip.w;
    int y = r.y < clip.y ? clip.y : r.y;
    int bottom = r.y+r.h < clip.y+clip.h ? r.y+r.h : clip.y+clip.h;
    struct win_rect area = {x-r.x,y-r.y,end-x,bottom-y};
    wm_blit(serial,frame+y*width+x,width,&area);
}
