#include "ulib.h"
#include "fat.h"
#include <stdint.h>

#define W 384
#define H 224
static uint32_t pixels[W*H];
static struct fat_trash_entry items[6];
static int count, selected = -1, confirm = 0;
static char message[32];
static void setmsg(const char *s){int i=0;while(s[i]&&i<31){message[i]=s[i];i++;}message[i]=0;}
static const struct win_rect AREA = {0,0,W,H};

static void fill(int x,int y,int w,int h,uint32_t c) { if(x<0){w+=x;x=0;} if(y<0){h+=y;y=0;} if(x+w>W)w=W-x;if(y+h>H)h=H-y; if(w<=0||h<=0)return; for(int yy=0;yy<h;yy++) for(int xx=0;xx<w;xx++) pixels[(y+yy)*W+x+xx]=c; }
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
    fill(0,0,W,H,0x151923);
    fill(0,0,W,42,0x232d3d);
    fill(0,41,W,2,0x418ee8);
    text("TRASH",16,13,0xf7fbff);
    text("RECENTLY DELETED FILES",16,27,0xa9b8cb);
    fill(8,50,368,126,0x202735);
    fill(8,50,368,22,0x2a3547);
    text("NAME",18,58,0xb9c8da);
    text("SIZE",318,58,0xb9c8da);
    for (int i=0;i<count;i++) {
        int y=77+i*20;
        if (i==selected) fill(12,y-5,360,19,0x315b84);
        else if (i&1) fill(12,y-5,360,19,0x242d3b);
        fill(20,y-1,10,10,0x4d9af0);
        text(items[i].name,38,y,0xf7fbff);
        char n[12]; number(n,items[i].size); text(n,318,y,0xd7e2ee);
    }
    if (!count) {
        fill(28,92,328,58,0x283548);
        text("TRASH IS EMPTY",92,108,0xf7fbff);
        text("DELETED FILES WILL APPEAR HERE",44,126,0xa9b8cb);
    }
    if (message[0]) text(message,14,174,0xffa6adbb);
    button(8,187,112,selected>=0 ? 0x315b84 : 0x303847,"RESTORE");
    button(128,187,112,selected>=0 ? 0x713d49 : 0x303847,"DELETE");
    button(248,187,128,count ? 0x713d49 : 0x303847,"EMPTY TRASH");
    if (confirm) {
        fill(24,62,336,104,0x303b4e);
        fill(24,62,336,3,0xe06b78);
        text(confirm==1 ? "DELETE THIS FILE?" : "EMPTY TRASH?",48,78,0xffffff);
        text("THIS ACTION CANNOT BE UNDONE",48,94,0xb9c8da);
        button(48,117,128,0x713d4d,"CONFIRM");
        button(192,117,112,0x3c4b60,"CANCEL");
    }
    win_present(pixels,sizeof(pixels),&AREA);
}
int main(void) {
    if (win_open("Trash")<0) return 1;
    refresh(); draw();
    for (;;) {
        struct win_event e;
        int rc=win_event(&e);
        if (rc<0) break;
        if (!rc) { sys_sleep(10); continue; }
        if (e.input.type==INPUT_CLOSE) break;
        if (e.input.type!=INPUT_BUTTON || e.input.code!=BTN_LEFT || !e.input.value) continue;
        int x=e.x, y=e.y;
        message[0]=0;
        if (confirm) {
            if (y>=117 && y<150 && x>=48 && x<176) {
                int r = confirm==1 && selected>=0 ? fat_trash_remove(items[selected].storage) : fat_trash_empty();
                if (r<0) setmsg(r==FAT_ERR_FULL ? "NO SPACE" : "OPERATION FAILED");
                confirm=0; refresh();
            } else if (y>=117 && y<150 && x>=192 && x<304) confirm=0;
            else confirm=0;
            draw(); continue;
        }
        if (y>=72 && y<177) {
            int i=(y-72)/20;
            if (i>=0 && i<count) selected=i;
            draw(); continue;
        }
        if (y>=187 && y<220) {
            if (x<120 && selected>=0) {
                int r=fat_trash_restore(items[selected].storage,items[selected].name);
                if (r==FAT_ERR_EXISTS) setmsg("NAME EXISTS");
                else if (r==FAT_ERR_FULL) setmsg("NO SPACE");
                else if (r<0) setmsg("RESTORE FAILED");
                refresh();
            } else if (x<240 && selected>=0) confirm=1;
            else if (x>=248 && count) confirm=2;
            draw();
        }
    }
    win_close(); return 0;
}
