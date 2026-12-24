#include "ulib.h"
#include "fat.h"
#include <stdint.h>

#define START_W 384
#define START_H 224
static uint32_t pixels[WIN_MAX_PIXELS];
static unsigned width=START_W, height=START_H;
static struct fat_trash_entry items[6];
static int count, selected = -1, confirm = 0;
static char message[32];
static void setmsg(const char *s){int i=0;while(s[i]&&i<31){message[i]=s[i];i++;}message[i]=0;}
static struct win_rect area;

static void fill(int x,int y,int w,int h,uint32_t c) { if(x<0){w+=x;x=0;} if(y<0){h+=y;y=0;} if(x+w>(int)width)w=(int)width-x;if(y+h>(int)height)h=(int)height-y; if(w<=0||h<=0)return; for(int yy=0;yy<h;yy++) for(int xx=0;xx<w;xx++) pixels[(y+yy)*width+x+xx]=c; }
static const uint8_t glyphs[][5] = {
 {0x7e,0x09,0x09,0x09,0x7e},{0x7f,0x49,0x49,0x49,0x36},{0x3e,0x41,0x41,0x41,0x22},{0x7f,0x41,0x41,0x22,0x1c},{0x7f,0x49,0x49,0x49,0x41},{0x7f,0x09,0x09,0x09,0x01},{0x3e,0x41,0x49,0x49,0x7a},{0x7f,0x08,0x08,0x08,0x7f},{0,0x41,0x7f,0x41,0},{0x20,0x40,0x41,0x3f,0x01},{0x7f,0x08,0x14,0x22,0x41},{0x7f,0x40,0x40,0x40,0x40},{0x7f,0x02,0x04,0x02,0x7f},{0x7f,0x04,0x08,0x10,0x7f},{0x3e,0x41,0x41,0x41,0x3e},{0x7f,0x09,0x09,0x09,0x06},{0x3e,0x41,0x51,0x21,0x5e},{0x7f,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},{0x01,0x01,0x7f,0x01,0x01},{0x3f,0x40,0x40,0x40,0x3f},{0x1f,0x20,0x40,0x20,0x1f},{0x7f,0x20,0x18,0x20,0x7f},{0x63,0x14,0x08,0x14,0x63},{0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43},
 {0x3e,0x45,0x49,0x51,0x3e},{0,0x21,0x7f,0x01,0},{0x21,0x43,0x45,0x49,0x31},{0x42,0x41,0x51,0x69,0x46},{0x0c,0x14,0x24,0x7f,0x04},{0x72,0x51,0x51,0x51,0x4e},{0x1e,0x29,0x49,0x49,0x06},{0x40,0x47,0x48,0x50,0x60},{0x36,0x49,0x49,0x49,0x36},{0x30,0x49,0x49,0x4a,0x3c}
};
static void text(const char *s,int x,int y,uint32_t c) { for(;*s;s++,x+=6) { int n=-1; char ch=*s; if(ch>='A'&&ch<='Z')n=ch-'A'; else if(ch>='0'&&ch<='9')n=26+ch-'0'; if(n<0)continue; for(int yy=0;yy<7;yy++) for(int xx=0;xx<5;xx++) if(glyphs[n][xx]&(1<<yy)) fill(x+xx,y+yy,1,1,c); } }
static void number(char *out,uint32_t n) { char t[11]; int i=0; do{t[i++]=(char)('0'+n%10);n/=10;}while(n); int j=0; while(i)out[j++]=t[--i];out[j]=0; }
static void refresh(void) { uint32_t c=0; count=0; while(count<6 && fat_trash_readdir(&c,&items[count])>0)count++; if(selected>=count)selected=count-1; }
static void button(int x, int y, int w, uint32_t color, const char *caption) {
    fill(x,y,w,30,color);
    text(caption,x+12,y+11,0xf7fbff);
}
static void draw(void) {
    unsigned bottom = height >= 260 ? height - 38 : 187;
    unsigned panel_top = 58;
    unsigned panel_bottom = bottom > 48 ? bottom - 10 : 170;
    unsigned panel_h = panel_bottom > panel_top ? panel_bottom-panel_top : 112;
    unsigned button_y = bottom;
    fill(0,0,width,height,0x151923);
    fill(0,0,width,42,0x232d3d);
    fill(0,41,width,2,0x418ee8);
    text("TRASH",16,13,0xf7fbff);
    text("RECENTLY DELETED FILES",16,27,0xa9b8cb);
    fill(8,panel_top,width>16?width-16:width,panel_h,0x202735);
    fill(8,panel_top,width>16?width-16:width,22,0x2a3547);
    text("NAME",18,panel_top+8,0xb9c8da);
    text("SIZE",width>70?(int)width-66:18,panel_top+8,0xb9c8da);
    unsigned rows_top=panel_top+27;
    unsigned rows_bottom=panel_bottom>8?panel_bottom-8:panel_bottom;
    unsigned row_h=20;
    unsigned visible=rows_bottom>rows_top?(rows_bottom-rows_top)/row_h:0;
    for (unsigned i=0;i<(unsigned)count && i<visible;i++) {
        int y=(int)rows_top+(int)i*(int)row_h;
        if ((int)i==selected) fill(12,y-5,width>24?width-24:width,19,0x315b84);
        else if (i&1) fill(12,y-5,width>24?width-24:width,19,0x242d3b);
        fill(20,y-1,10,10,0x4d9af0);
        text(items[i].name,38,y,0xf7fbff);
        char n[12]; number(n,items[i].size);
        text(n,width>70?(int)width-66:18,y,0xd7e2ee);
    }
    if (!count) {
        unsigned card_w=width>56?width-56:width;
        fill(28,panel_top+42,card_w,58,0x283548);
        text("TRASH IS EMPTY",92,panel_top+58,0xf7fbff);
        text("DELETED FILES WILL APPEAR HERE",44,panel_top+76,0xa9b8cb);
    }
    if (message[0]) text(message,14,(int)button_y-13,0xffa6adbb);
    unsigned gap=8, total=width>16?width-16:width;
    unsigned bw=(total-gap*2)/3;
    button(8,button_y,bw,selected>=0 ? 0x315b84 : 0x303847,"RESTORE");
    button(8+bw+gap,button_y,bw,selected>=0 ? 0x713d49 : 0x303847,"DELETE");
    button(8+(bw+gap)*2,button_y,width>16?width-(8+(bw+gap)*2)-8:bw, count ? 0x713d49 : 0x303847,"EMPTY TRASH");
    if (confirm) {
        unsigned mw=width>48?width-48:width, mx=mw<336?24:(width-mw)/2;
        unsigned my=height>180?(height-118)/2:62;
        fill(mx,my,mw,104,0x303b4e);
        fill(mx,my,mw,3,0xe06b78);
        text(confirm==1 ? "DELETE THIS FILE?" : "EMPTY TRASH?",mx+24,my+16,0xffffff);
        text("THIS ACTION CANNOT BE UNDONE",mx+24,my+32,0xb9c8da);
        button(mx+24,my+55,128,0x713d4d,"CONFIRM");
        button(mx+168,my+55,112,0x3c4b60,"CANCEL");
    }
    area=(struct win_rect){0,0,width,height};
    win_present(pixels,width*height*4,&area);
}
int main(void) {
    if (win_open_resizable("Trash")<0) return 1;
    refresh(); draw();
    for (;;) {
        struct win_event e;
        int rc=win_event(&e);
        if (rc<0) break;
        if (!rc) { sys_sleep(10); continue; }
        if (e.input.type==INPUT_CLOSE) break;
        if (e.input.type==INPUT_RESIZE) {
            if (e.x>0 && e.y>0 && (uint64_t)e.x*(uint64_t)e.y<=WIN_MAX_PIXELS) {
                width=(unsigned)e.x; height=(unsigned)e.y; draw();
            }
            continue;
        }
        if (e.input.type!=INPUT_BUTTON || e.input.code!=BTN_LEFT || !e.input.value) continue;
        int x=e.x, y=e.y;
        unsigned bottom = height >= 260 ? height - 38 : 187;
        unsigned gap=8,total=width>16?width-16:width,bw=(total-gap*2)/3;
        message[0]=0;
        if (confirm) {
            unsigned mw=width>48?width-48:width, mx=mw<336?24:(width-mw)/2;
            unsigned my=height>180?(height-118)/2:62;
            if (y >= (int)my+55 && y < (int)my+88 && x >= (int)mx+24 && x < (int)mx+152) {
                int r = confirm==1 && selected>=0 ? fat_trash_remove(items[selected].storage) : fat_trash_empty();
                if (r<0) setmsg(r==FAT_ERR_FULL ? "NO SPACE" : "OPERATION FAILED");
                confirm=0; refresh();
            } else if (y >= (int)my+55 && y < (int)my+88 && x >= (int)mx+168 && x < (int)mx+280) confirm=0;
            else confirm=0;
            draw(); continue;
        }
        if (y>=58+27 && y<(int)bottom-10) {
            int i=(y-(58+27))/20;
            if (i>=0 && i<count) selected=i;
            draw(); continue;
        }
        if (y >= (int)bottom && y < (int)bottom+30) {
            if (x<8+(int)bw && selected>=0) {
                int r=fat_trash_restore(items[selected].storage,items[selected].name);
                if (r==FAT_ERR_EXISTS) setmsg("NAME EXISTS");
                else if (r==FAT_ERR_FULL) setmsg("NO SPACE");
                else if (r<0) setmsg("RESTORE FAILED");
                refresh();
            } else if (x<(int)(8+bw+gap+bw) && selected>=0) confirm=1;
            else if (x>=8+(int)(bw+gap)*2 && count) confirm=2;
            draw();
        }
    }
    win_close(); return 0;
}
