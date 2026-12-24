#include "ulib.h"
#include "fat.h"
#include <stdint.h>
#include "font8x16.h"
#include "kstring.h"

#define START_W 384
#define START_H 224
static uint32_t pixels[WIN_MAX_PIXELS];
static unsigned width=START_W, height=START_H;
static struct fat_trash_entry items[6];
static int count, selected = -1, confirm = 0;
static char message[32];
static void setmsg(const char *s){int i=0;while(s[i]&&i<31){message[i]=s[i];i++;}message[i]=0;}
static struct win_rect area;
extern const uint8_t _binary_trash_empty96_rgba_start[];
extern const uint8_t _binary_trash_filled96_rgba_start[];

static int light_theme;
static int hover_x=-1, hover_y=-1, hover_action=-1, pressed=-1;
static uint32_t bg, panel, header, border, ink, muted, accent, danger, disabled, row_alt, selected_bg;

static void load_theme(void) {
    char value=0;
    int n=fat_read("MINUX.THM",0,&value,1);
    light_theme=n==1 && value=='1';
    if (light_theme) {
        bg=0xf2f4f7; panel=0xffffff; header=0xe7edf5; border=0xc7d0dc;
        ink=0x303743; muted=0x687586; accent=0x2d78d4; danger=0xb44c58;
        disabled=0xe0e5eb; row_alt=0xf5f7fa; selected_bg=0xdcecff;
    } else {
        bg=0x151923; panel=0x202735; header=0x283548; border=0x3c4758;
        ink=0xf3f5f8; muted=0xa9b8cb; accent=0x418ee8; danger=0x713d49;
        disabled=0x303847; row_alt=0x242d3b; selected_bg=0x315b84;
    }
}
static void fill(int x,int y,int w,int h,uint32_t c) {
    if(x<0){w+=x;x=0;} if(y<0){h+=y;y=0;}
    if(x+w>(int)width) w=(int)width-x;
    if(y+h>(int)height) h=(int)height-y;
    if(w<=0||h<=0)return;
    for(int yy=0;yy<h;yy++) for(int xx=0;xx<w;xx++) pixels[(y+yy)*width+x+xx]=c;
}
static void rounded(int x,int y,int w,int h,int radius,uint32_t c) {
    static const uint8_t cut[8]={4,2,1,0,0,0,1,2};
    if(radius>8)radius=8;
    for(int yy=0;yy<h;yy++) {
        int row=yy<radius?yy:yy>=h-radius?h-1-yy:-1;
        int inset=row>=0?cut[row]:0;
        fill(x+inset,y+yy,w-inset*2,1,c);
    }
}
static void panel_box(int x,int y,int w,int h,uint32_t c) {
    rounded(x+2,y+3,w,h,8,light_theme?0xd7dde5:0x10141b);
    rounded(x,y,w,h,8,border);
    rounded(x+1,y+1,w-2,h-2,7,c);
}
static void text(const char *s,int x,int cy,uint32_t c) {
    for(;*s;s++,x+=8) {
        uint8_t ch=(uint8_t)*s;
        if(ch<32)ch='?';
        const uint8_t *glyph=font8x16[ch];
        for(int yy=0;yy<16;yy++) for(int xx=0;xx<8;xx++)
            if(glyph[yy]&(uint8_t)(128>>xx)) fill(x+xx,cy-8+yy,1,1,c);
    }
}
static void trash_asset(int cx,int cy,int size,int filled) {
    const uint8_t *src=filled?_binary_trash_filled96_rgba_start:_binary_trash_empty96_rgba_start;
    int left=cx-size/2, top=cy-size/2;
    for(int y=0;y<size;y++) for(int x=0;x<size;x++) {
        int px=left+x, py=top+y;
        if(px<0||py<0||px>=(int)width||py>=(int)height)continue;
        unsigned sx=(unsigned)x*96/(unsigned)size, sy=(unsigned)y*96/(unsigned)size;
        const uint8_t *p=src+(sy*96+sx)*4; unsigned a=p[3];
        if(!a)continue;
        uint32_t *dst=&pixels[py*width+px]; unsigned inv=255-a;
        unsigned r=(((*dst>>16)&255)*inv+p[0]*a)/255;
        unsigned g=(((*dst>>8)&255)*inv+p[1]*a)/255;
        unsigned b=(((*dst)&255)*inv+p[2]*a)/255;
        *dst=(r<<16)|(g<<8)|b;
    }
}
static void number(char *out,uint32_t n) {
    char t[11]; int i=0; do{t[i++]=(char)('0'+n%10);n/=10;}while(n);
    int j=0; while(i)out[j++]=t[--i]; out[j]=0;
}
static void refresh(void) {
    uint32_t c=0; count=0;
    while(count<6 && fat_trash_readdir(&c,&items[count])>0)count++;
    if(selected>=count)selected=count-1;
}
static unsigned button_y(void) { return height>=260?height-40:height-38; }
static struct win_rect action_rect(int id) {
    unsigned y=button_y(), gap=8, total=width>16?width-16:width, bw=(total-gap*2)/3;
    if(id==1)return (struct win_rect){8,y,bw,30};
    if(id==2)return (struct win_rect){8+bw+gap,y,bw,30};
    if(id==3)return (struct win_rect){8+(bw+gap)*2,y,width>16?width-(8+(bw+gap)*2)-8:bw,30};
    unsigned mw=width>48?width-48:width, mx=mw<336?24:(width-mw)/2, my=height>180?(height-118)/2:62;
    if(id==4)return (struct win_rect){mx+24,my+55,128,30};
    if(id==5)return (struct win_rect){mx+168,my+55,112,30};
    return (struct win_rect){0,0,0,0};
}
static int inside_rect(struct win_rect r,int x,int y) { return x>=(int)r.x&&y>=(int)r.y&&x<(int)(r.x+r.w)&&y<(int)(r.y+r.h); }
static int row_at(int x,int y) { (void)x;
    unsigned top=58+27, bottom=button_y()>10?button_y()-10:button_y();
    if(y<(int)top||y>=(int)bottom)return -1;
    int i=(y-(int)top)/20;
    return i>=0&&i<count?i:-1;
}
static int action_at(int x,int y) {
    int row=row_at(x,y); if(row>=0)return 10+row;
    for(int id=1;id<=5;id++)if(inside_rect(action_rect(id),x,y))return id;
    return -1;
}
static int button_at(int x,int y) {
    for(int id=1;id<=5;id++)if(inside_rect(action_rect(id),x,y))return id;
    return -1;
}
static void button(int id,const char *caption,int enabled) {
    struct win_rect r=action_rect(id);
    int over=enabled&&inside_rect(r,hover_x,hover_y), down=enabled&&pressed==id;
    uint32_t color=!enabled?disabled:down?light_theme?0x1f5ea9:0x245d9c:over?light_theme?0x4b91df:0x579cf0:(id==2||id==3)?danger:accent;
    rounded(r.x+1,r.y+2,r.w,r.h,7,light_theme?0xd7dde5:0x10141b);
    rounded(r.x,r.y,r.w,r.h,7,color);
    text(caption,r.x+(r.w-(unsigned)kstrlen(caption)*8)/2,r.y+15,enabled?0xffffff:muted);
}
static void draw(void) {
    load_theme();
    unsigned bottom=button_y(), panel_top=58, panel_bottom=bottom>48?bottom-10:170;
    unsigned panel_h=panel_bottom>panel_top?panel_bottom-panel_top:112;
    fill(0,0,width,height,bg);
    fill(0,0,width,48,header); fill(0,47,width,1,accent);
    text("TRASH",20,18,ink); text(count?"DELETED FILES":"NO DELETED FILES",20,37,muted);
    trash_asset(width>44?(int)width-28:28,24,28,count>0);
    panel_box(10,panel_top,width>20?width-20:width,panel_h,panel);
    text("NAME",24,panel_top+11,muted);
    text("SIZE",width>90?(int)width-72:24,panel_top+11,muted);
    unsigned rows_top=panel_top+30, rows_bottom=panel_bottom>10?panel_bottom-10:panel_bottom, visible=rows_bottom>rows_top?(rows_bottom-rows_top)/22:0;
    for(unsigned i=0;i<(unsigned)count&&i<visible;i++) {
        int y=(int)rows_top+(int)i*22;
        uint32_t row=(int)i==selected?selected_bg:(i&1)?row_alt:panel;
        rounded(18,y-8,width>36?width-36:width,20,5,row);
        fill(28,y-4,12,12,accent);
        text(items[i].name,50,y,ink);
        char n[12]; number(n,items[i].size); text(n,width>90?(int)width-72:24,y,ink);
    }
    if(!count) {
        unsigned card_w=width>80?width-80:width;
        panel_box(30,panel_top+48,card_w,72,light_theme?0xf6f8fb:0x283548);
        trash_asset((int)width/2-106,panel_top+84,48,0);
        text("TRASH IS EMPTY",(int)(width/2-42),panel_top+72,ink);
        text("DELETED FILES WILL APPEAR HERE",(int)(width/2-42),panel_top+91,muted);
    }
    if(message[0])text(message,18,(int)bottom-14,danger);
    button(1,"RESTORE",selected>=0); button(2,"DELETE",selected>=0); button(3,"EMPTY TRASH",count>0);
    if(confirm) {
        unsigned mw=width>48?width-48:width,mx=mw<336?24:(width-mw)/2,my=height>180?(height-118)/2:62;
        panel_box(mx,my,mw,104,panel);
        fill(mx,my,mw,3,danger);
        text(confirm==1?"DELETE THIS FILE?":"EMPTY TRASH?",mx+24,my+18,ink);
        text("THIS ACTION CANNOT BE UNDONE",mx+24,my+38,muted);
        button(4,"CONFIRM",1); button(5,"CANCEL",1);
    }
    area=(struct win_rect){0,0,width,height};
    win_present(pixels,width*height*4,&area);
}
static void activate(int action) {
    if(action>=10) { selected=action-10; return; }
    if(action==1&&selected>=0) {
        int r=fat_trash_restore(items[selected].storage,items[selected].name);
        if(r==FAT_ERR_EXISTS)setmsg("NAME EXISTS"); else if(r==FAT_ERR_FULL)setmsg("NO SPACE"); else if(r<0)setmsg("RESTORE FAILED");
        refresh();
    } else if(action==2&&selected>=0)confirm=1;
    else if(action==3&&count)confirm=2;
    else if(action==4) {
        int r=confirm==1&&selected>=0?fat_trash_remove(items[selected].storage):fat_trash_empty();
        if(r<0)setmsg(r==FAT_ERR_FULL?"NO SPACE":"OPERATION FAILED");
        confirm=0; refresh();
    } else if(action==5)confirm=0;
}
int main(void) {
    if(win_open_resizable("Trash")<0)return 1;
    refresh(); draw();
    for(;;) {
        struct win_event e; int rc=win_event(&e);
        if(rc<0)break;
        if(!rc){
            static uint32_t theme_poll;
            uint32_t now=sys_uptime_ms();
            if(now-theme_poll>=250){
                theme_poll=now;
                char value=0;
                int n=fat_read("MINUX.THM",0,&value,1);
                int next=n==1&&value=='1';
                if(next!=light_theme)draw();
            }
            sys_sleep(10);continue;
        }
        if(e.input.type==INPUT_CLOSE)break;
        if(e.input.type==INPUT_RESIZE) {
            if(e.x>0&&e.y>0&&(uint64_t)e.x*(uint64_t)e.y<=WIN_MAX_PIXELS){width=(unsigned)e.x;height=(unsigned)e.y;draw();}
            continue;
        }
        if(e.input.type==INPUT_POINTER){
            int target=button_at(e.x,e.y);
            if(target!=hover_action){
                hover_x=e.x; hover_y=e.y; hover_action=target; draw();
            }
            continue;
        }
        if(e.input.type!=INPUT_BUTTON||e.input.code!=BTN_LEFT)continue;
        hover_x=e.x; hover_y=e.y;
        int target=action_at(e.x,e.y);
        if(e.input.value){pressed=target;draw();continue;}
        int chosen=pressed==target?target:-1; pressed=-1; message[0]=0;
        if(chosen>=0) activate(chosen);
        draw();
    }
    win_close();return 0;
}
