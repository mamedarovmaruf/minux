#include "ui.h"
#include "png.h"
#include "fat.h"
#include "ulib.h"
#include "kstring.h"
#include "bibata.h"
#include "font8x16.h"

#define WALL_W 1920
#define WALL_H 1080
#define LABEL_W 320
#define LABEL_H 26
#define LANGUAGE_COUNT 2

extern const uint8_t _binary_thumbs_rgb_start[], _binary_thumbs_rgb_end[];
extern const uint8_t _binary_walls_bin_start[], _binary_walls_bin_end[];
char wallpaper_name[13];
int wallpaper, save_failed;
#define PREF_FILE "MINUX.WAL"
extern const uint8_t _binary_labels_gray_start[], _binary_labels_gray_end[];
extern const uint8_t _binary_mono_gray_start[], _binary_mono_gray_end[];
extern const uint8_t _binary_mono16_gray_start[], _binary_mono16_gray_end[];
static uint32_t wall[MAX_PIXELS], frame[MAX_PIXELS];
static Rect clip;
static int lengths[LANGUAGE_COUNT][LABEL_COUNT];
int english, language_failed;
int width, height;
uint32_t accent = 0x65baff;

static const struct palette themes[] = {
    {0xf3f3f4,0xc0c0c4,0x353538,0x28282b,0x565659,0x4c4c51,0xffa5aa},
    {0x27272a,0x59595d,0xf2f1ed,0xfffefa,0xc4c3bf,0xe0dfdb,0xaa2738}
};
const struct palette *theme = themes;
int light, theme_failed, classic, cursor_failed;
#define CURSOR_FILE "MINUX.CUR"
#define THEME_FILE "MINUX.THM"

static int save_choice_failed(const char *file, int next) {
    char value = '0'+next, old[2];
    int n = fat_read(file,0,old,sizeof(old));
    return !(n == FAT_ERR_NOTFOUND || (n == 1 && (old[0]=='0' || old[0]=='1'))) ||
           fat_write(file,&value,1) != FAT_OK;
}

void choose_language(int next) {
    if (next == english && !language_failed) return;
    english = next;
    language_failed = save_choice_failed(LANGUAGE_FILE,next);
    damage((Rect){0,0,width,height});
}

void choose_theme(int next) {
    if (next == light && !theme_failed) return;
    if (next != light) {
        light = next;
        theme = &themes[light];
        damage((Rect){0,0,width,height});
    }
    theme_failed = save_choice_failed(THEME_FILE,next);
}

void choose_cursor(int next) {
    if (next == classic && !cursor_failed) return;
    classic = next;
    cursor_failed = save_choice_failed(CURSOR_FILE,next);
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

void draw_rgba(Rect r, const uint8_t *pixels, unsigned source_w, unsigned source_h) {
    if (!pixels || r.w <= 0 || r.h <= 0 || !source_w || !source_h || !intersects(r)) return;
    for (int y = 0; y < r.h; y++) {
        unsigned sy = (unsigned)y * source_h / (unsigned)r.h;
        for (int x = 0; x < r.w; x++) {
            unsigned sx = (unsigned)x * source_w / (unsigned)r.w;
            const uint8_t *p = pixels + (sy * source_w + sx) * 4;
            if (p[3]) pixel(r.x+x,r.y+y,rgb(p),p[3]);
        }
    }
}

static uint32_t le32(const uint8_t *p) {
    return p[0] | p[1]<<8 | p[2]<<16 | (uint32_t)p[3]<<24;
}

/* Source pixels live in frame only between input and the next full repaint.
   Never write wall until the entire source has been validated. */
struct bitmap {
    const uint8_t *pixels;
    unsigned w, h;
};

static uint32_t sample(const struct bitmap *b, unsigned x, unsigned y) {
    return rgb(b->pixels + (y*b->w+x)*3);
}

/* Uniform cover scale, with a centered crop for both preview and desktop. */
static void render_wall(const struct bitmap *b, uint8_t *preview) {
    unsigned w = preview ? PREVIEW_W : width, h = preview ? PREVIEW_H : height;
    uint32_t *dst = wall;
    unsigned scale = w*b->h >= h*b->w ? (b->w<<16)/w : (b->h<<16)/h;
    unsigned left = ((b->w<<16)-w*scale)/2, top = ((b->h<<16)-h*scale)/2;
    for (unsigned y = 0; y < h; y++) {
        unsigned sy = top+y*scale, iy = sy>>16, fy = (sy>>8)&255;
        unsigned next_y = iy+1 < b->h ? iy+1 : iy;
        for (unsigned x = 0; x < w; x++) {
            unsigned sx = left+x*scale, ix = sx>>16, fx = (sx>>8)&255;
            uint32_t color = sample(b,ix,iy);
            if (fx || fy) {
                unsigned next_x = ix+1 < b->w ? ix+1 : ix;
                color = mix(mix(color,sample(b,next_x,iy),fx),
                            mix(sample(b,ix,next_y),sample(b,next_x,next_y),fx),fy);
            }
            if (preview) {
                *preview++ = color >> 16;
                *preview++ = color >> 8;
                *preview++ = color;
            } else *dst++ = color;
        }
    }
}

static int load_wall(int index) {
    if ((unsigned)index >= WALL_COUNT) return 0;
    const uint8_t *src = _binary_walls_bin_start, *end = _binary_walls_bin_end;
    for (int i = 0; i <= index; i++) {
        if (end-src < 4) return 0;
        unsigned len = le32(src);
        src += 4;
        if (len > (unsigned)(end-src)) return 0;
        if (i == index) end = src+len;
        else src += len;
    }
    damage((Rect){0,0,width,height});
    uint8_t *out = (uint8_t *)frame;
    unsigned remaining = WALL_W*WALL_H;
    while (src < end) {
        if (end-src < 7 || src[0] >= remaining) return 0;
        int n = *src++;
        for (int c = 0; c < 3; c++) {
            int v = src[c]*65536 + 32768;
            int step = n ? (src[c+3]-src[c])*65536/n : 0;
            for (int i = 0; i <= n; i++, v += step) out[3*i+c] = v>>16;
        }
        remaining -= n+1;
        out += 3*(n+1);
        src += 6;
    }
    if (remaining) return 0;
    struct bitmap b = {(uint8_t *)frame,WALL_W,WALL_H};
    render_wall(&b,0);
    wallpaper = index;
    wallpaper_name[0] = 0;
    return 1;
}

/* Packed RGB saves 450,000 bytes for the built-in wallpapers under the 24 MiB limit. */
static uint8_t preview_pixels[GALLERY_ROWS][PREVIEW_W*PREVIEW_H*3];
static uint32_t preview_id[GALLERY_ROWS];
static int fallback, missing_source;

void cancel_png(void) {
    if (png_busy()) damage((Rect){0,0,width,height});
    png_reset();
}

/* Preserve the original single-byte IDs 0-9. A is the eleventh wallpaper. */
static const char wall_ids[] = "0123456789A";
_Static_assert(sizeof(wall_ids)-1 == WALL_COUNT, "wallpaper ID count");

static int wall_index(char id) {
    for (int i = 0; i < WALL_COUNT; i++)
        if (wall_ids[i] == id) return i;
    return -1;
}

/* P<id>:<8.3> keeps a built-in fallback. Recognize old BMP records
   so users can replace them, but never open the legacy image. */
static int read_choice(int *index, char *name) {
    char value[17];
    int n = fat_read(PREF_FILE,0,value,sizeof(value));
    if (n == FAT_ERR_NOTFOUND) return 1;
    if (n == 1 && wall_index(value[0]) >= 0) {
        *index = wall_index(value[0]);
        return 1;
    }
    if (n < 8 || n > 15 || wall_index(value[1]) < 0 ||
        value[2]!=':' || value[n-4]!='.') return 0;
    const char *suffix = value[0] == 'P' ? "png" : value[0] == 'B' ? "bmp" : 0;
    if (!suffix) return 0;
    for (int i = 0; i < 3; i++)
        if ((value[n-3+i]|32) != suffix[i]) return 0;
    for (int i = 3; i < n-4; i++)
        if (value[i] <= ' ' || value[i]=='.' || value[i]=='/' || value[i]=='\\') return 0;
    *index = wall_index(value[1]);
    if (value[0] == 'B') return 1;
    kmemcpy(name,value+3,n-3);
    name[n-3] = 0;
    return 1;
}

static int save_choice(const char *value, unsigned len) {
    char old[13];
    int index;
    return read_choice(&index,old) && fat_write(PREF_FILE,value,len) == FAT_OK;
}

void choose_wallpaper(int index) {
    if (index == wallpaper && !save_failed && !missing_source) return;
    if (index != wallpaper && !load_wall(index)) { save_failed = 1; return; }
    fallback = index;
    missing_source = 0;
    char value = wall_ids[index];
    save_failed = !save_choice(&value,1);
}

enum label preview_png(const char *name, int slot, int apply) {
    struct png_image image;
    enum label error = png_step(name,(uint8_t *)frame,&image);
    if (error == LOADING_IMAGE) return error;
    cancel_png();
    if (error != LABEL_COUNT) return error;
    struct bitmap b = {(uint8_t *)frame,image.width,image.height};
    if (!apply) {
        render_wall(&b,preview_pixels[slot]);
        preview_id[slot] = image.file_id;
    } else {
        if (image.file_id != preview_id[slot]) return CHANGED_IMAGE;
        char value[16] = {'P',wall_ids[fallback],':'};
        unsigned len = kstrlen(name);
        kmemcpy(value+3,name,len);
        if (!save_choice(value,len+3)) return UNSAVED;
        render_wall(&b,0);
        wallpaper = -1;
        kmemcpy(wallpaper_name,name,len+1);
        missing_source = save_failed = 0;
    }
    return LABEL_COUNT;
}

void draw_png_preview(Rect r, int slot) {
    if (!intersects(r)) return;
    for (int y = 0; y < r.h; y++)
        for (int x = 0; x < r.w; x++)
            pixel(r.x+x,r.y+y,rgb(preview_pixels[slot]+3*(y*PREVIEW_H/r.h*PREVIEW_W+x*PREVIEW_W/r.w)),255);
}

void thumbnail(Rect r, int index) {
    if (!intersects(r)) return;
    const uint8_t *p = _binary_thumbs_rgb_start + index*160*90*3;
    for (int y = 0; y < r.h; y++)
        for (int x = 0; x < r.w; x++)
            pixel(r.x+x,r.y+y,rgb(p+3*(y*90/r.h*160+x*160/r.w)),255);
}

int ui_init(void) {
    struct video_mode mode;
    if (sys_video_mode(&mode) || mode.width < 800 || mode.height < 600 ||
        mode.width > MAX_PIXELS / mode.height) return 0;
    width = mode.width;
    height = mode.height;
    if ((uintptr_t)_binary_thumbs_rgb_end - (uintptr_t)_binary_thumbs_rgb_start != WALL_COUNT * 160 * 90 * 3 ||
        (uintptr_t)_binary_mono_gray_end - (uintptr_t)_binary_mono_gray_start != 96 * 8 * 16 ||
        (uintptr_t)_binary_mono16_gray_end - (uintptr_t)_binary_mono16_gray_start != 256 * 16 * 32 ||
        (uintptr_t)_binary_labels_gray_end - (uintptr_t)_binary_labels_gray_start != LANGUAGE_COUNT * LABEL_COUNT * LABEL_W * LABEL_H)
        return 0;

    char saved[2];
    english = fat_read(LANGUAGE_FILE,0,saved,sizeof(saved)) == 1 && saved[0] == '1';
    classic = fat_read(CURSOR_FILE,0,saved,sizeof(saved)) == 1 && saved[0] == '1';
    light = fat_read(THEME_FILE,0,saved,sizeof(saved)) == 1 && saved[0] == '1';
    theme = &themes[light];
    char name[13] = {0};
    read_choice(&fallback,name);
    struct png_image image;
    enum label result = MISSING_FILE;
    if (name[0]) {
        do result = png_step(name,(uint8_t *)frame,&image);
        while (result == LOADING_IMAGE);
    }
    cancel_png();
    if (result == LABEL_COUNT) {
        struct bitmap incoming = {(uint8_t *)frame,image.width,image.height};
        render_wall(&incoming,0);
        wallpaper = -1;
        kmemcpy(wallpaper_name,name,sizeof(name));
    } else {
        missing_source = name[0] != 0;
        if (!load_wall(fallback)) return 0;
    }
    for (int i = 0; i < LANGUAGE_COUNT * LABEL_COUNT; i++) {
        const uint8_t *p = _binary_labels_gray_start + i * LABEL_W * LABEL_H;
        for (int x = 0; x < LABEL_W; x++)
            for (int y = 0; y < LABEL_H; y++)
                if (p[y * LABEL_W + x]) lengths[i / LABEL_COUNT][i % LABEL_COUNT] = x + 1;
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

/* Bibata Modern Classic swaps Ice's black and white, preserving alpha. */
void bibata(int x, int y, int dark) {
    unsigned invert = dark ? 255 : 0;
    for (int j = 0; j < POINTER_SIZE; j++)
        for (int i = 0; i < POINTER_SIZE; i++) {
            uint16_t p = pointer_pixels[j][i];
            if (p) pixel(x + i - POINTER_HOT_X, y + j - POINTER_HOT_Y,
                         ((p & 255) ^ invert) * 0x010101, p >> 8);
        }
}

static void draw_cursor(int x, int y, int edges) {
    if (edges) resize_pointer(x,y,edges);
    else bibata(x,y,classic);
}

/* During PNG decoding, frame temporarily holds RGB pixels. Recompose only
   damaged rectangles (including the old and new cursor) in bounded strips,
   present them and restore their staging bytes. The normal fast path resumes
   with a full scene repaint when the transfer ends or is cancelled. */
static int present_transfer(int x, int y, int edges) {
    static uint32_t scratch[48*1024]; /* Leave room for the PNG stream under 24 MiB. */
    for (int i = 0; i < count; i++) {
        Rect r = pending[i];
        int rows = (sizeof(scratch)/sizeof(*scratch))/r.w;
        for (int top = 0; top < r.h; top += rows) {
            clip = (Rect){r.x,r.y+top,r.w,r.h-top < rows ? r.h-top : rows};
            for (int j = 0; j < clip.h; j++) {
                int offset = (clip.y+j)*width+clip.x;
                kmemcpy(scratch+j*clip.w,frame+offset,clip.w*4);
                kmemcpy(frame+offset,wall+offset,clip.w*4);
            }
            compose();
            draw_cursor(x,y,edges);
            int rc = send_rect(clip);
            for (int j = 0; j < clip.h; j++)
                kmemcpy(frame+(clip.y+j)*width+clip.x,scratch+j*clip.w,clip.w*4);
            if (rc) return rc;
        }
    }
    return 0;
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
    if (png_busy()) {
        if (moved) { damage(last); damage(cursor); }
        int rc = present_transfer(x,y,edges);
        last = cursor;
        last_edges = edges;
        count = 0;
        return rc;
    }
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
    draw_cursor(x,y,edges);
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
    if (!intersects((Rect){x,cy-LABEL_H/2,lengths[english][id],LABEL_H})) return;
    const uint8_t *p = _binary_labels_gray_start + (english * LABEL_COUNT + id) * LABEL_W * LABEL_H;
    for (int j = 0; j < LABEL_H; j++)
        for (int i = 0; i < lengths[english][id]; i++) {
            unsigned a = p[j * LABEL_W + i];
            if (a) pixel(x + i, cy + j - LABEL_H/2, c, a);
        }
}

void centered(enum label id, Rect r, uint32_t c) {
    label(id, r.x + (r.w - lengths[english][id])/2, r.y + r.h/2, c);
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

void trash_icon(int x, int y, int size, int filled) {
    extern const uint8_t _binary_trash30_rgba_start[], _binary_trash52_rgba_start[], _binary_trash66_rgba_start[];
    extern const uint8_t _binary_trash130_rgba_start[], _binary_trash152_rgba_start[], _binary_trash166_rgba_start[];
    const uint8_t *p;
    int drawn = size == 24 ? 30 : size == 42 ? 52 : 66;
    if (filled) p = drawn == 30 ? _binary_trash130_rgba_start :
                      drawn == 52 ? _binary_trash152_rgba_start : _binary_trash166_rgba_start;
    else p = drawn == 30 ? _binary_trash30_rgba_start :
             drawn == 52 ? _binary_trash52_rgba_start : _binary_trash66_rgba_start;
    app_icon(x,y,drawn,p);
}

void widgets_icon(int x, int y, int size) {
    extern const uint8_t _binary_widgets_mark42_rgba_start[];
    draw_rgba((Rect){x-size/2,y-size/2,size,size},_binary_widgets_mark42_rgba_start,42,42);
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
            if (entry >> 12) box(c,0,colors[entry >> 12]);
            uint32_t fg = colors[(entry>>8)&15];
            if (light && (entry >> 12)) fg = (entry >> 12) == 7 ? TEXT : 0xffffff;
            unsigned ch = entry & 255;
            if (ch && ch != ' ') {
                if (c.w == 16 || (ch > 32 && ch < 127)) {
                    const uint8_t *mask = c.w == 16 ? _binary_mono16_gray_start + ch*512 :
                                                     _binary_mono_gray_start + (ch-32)*128;
                    for (int j = 0; j < c.h; j++)
                        for (int i = 0; i < c.w; i++) {
                            unsigned a = mask[j*c.w+i];
                            if (a) pixel(c.x+i,c.y+j,fg,a);
                        }
                } else {
                    const uint8_t *glyph = font8x16[ch];
                    for (int j = 0; j < 16; j++)
                        for (int i = 0; i < 8; i++)
                            if (glyph[j] & (128 >> i)) pixel(c.x+i,c.y+j,fg,255);
                }
            }
            if (focus && x == s->col && y == s->row)
                box((Rect){c.x,c.y+c.h-c.h/8,c.w,c.h/8},0,accent);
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
