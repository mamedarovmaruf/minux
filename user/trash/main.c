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
static void draw(void) { fill(0,0,W,H,0x202124); fill(0,0,W,30,0x30343a); text("TRASH",12,11,0xf7fbff); text("NAME",14,40,0x9ca8b5); text("SIZE",300,40,0x9ca8b5); for(int i=0;i<count;i++){int y=55+i*22; if(i==selected)fill(8,y-3,368,20,0x315b84); text(items[i].name,16,y,0xf7fbff); char n[12];number(n,items[i].size);text(n,302,y,0xd7e2ee);} if(!count)text("EMPTY",16,72,0x9ca8b5); fill(8,184,112,30,0x315b84);fill(130,184,120,30,0x6b3940);fill(258,184,118,30,0x315b84);text("RESTORE",22,195,0xffffff);text("DELETE",148,195,0xffffff);text("EMPTY",280,195,0xffffff); if(confirm){fill(30,90,324,52,0x6b3940);text("CONFIRM",48,104,0xffffff);text("CLICK AGAIN",48,118,0xffffff);} if(message[0])text(message,12,175,0xff9a9a); win_present(pixels,sizeof(pixels),&AREA); }
int main(void){ if(win_open("Trash")<0)return 1; refresh(); draw(); for(;;){ struct win_event e; int rc=win_event(&e); if(rc<0)break; if(!rc){sys_sleep(10);continue;} if(e.input.type==INPUT_CLOSE)break; if(e.input.type!=INPUT_BUTTON||e.input.code!=BTN_LEFT||!e.input.value)continue; int x=e.x,y=e.y; message[0]=0; if(confirm){ if(y>=184&&y<220){ if(x>=130&&x<250) { if(selected>=0) {int r=fat_trash_remove(items[selected].storage); if(r<0)text("ERROR",12,175,0xff9a9a); refresh();} confirm=0; } else if(x>=258){fat_trash_empty();refresh();confirm=0;} } else confirm=0; draw();continue;} if(y>=50&&y<180){int i=(y-50)/22;if(i<count)selected=i;draw();continue;} if(y>=184&&y<220){if(x<125){if(selected>=0){int r=fat_trash_restore(items[selected].storage,items[selected].name);if(r==FAT_ERR_EXISTS)setmsg("NAME EXISTS");else if(r==FAT_ERR_FULL)setmsg("NO SPACE");else if(r<0)setmsg("ERROR");refresh();}}else if(x<250){confirm=1;}else{confirm=1;}draw();} } win_close();return 0;}
