#include <stdint.h>
#include <stddef.h>
#include "uefi.h"
#include "hw.h"
#include "gfx.h"
#include "mem.h"
#include "ahci.h"
#include "fat32.h"
#include "net.h"

void *memcpy(void *d, const void *s, size_t n) { uint8_t *a=d; const uint8_t *b=s; for(size_t i=0;i<n;i++) a[i]=b[i]; return d; }
void *memset(void *d, int c, size_t n) { uint8_t *a=d; for(size_t i=0;i<n;i++) a[i]=(uint8_t)c; return d; }
void *memmove(void *d, const void *s, size_t n) {
    uint8_t *a=d; const uint8_t *b=s;
    if(a<b) for(size_t i=0;i<n;i++) a[i]=b[i]; else if(a>b) for(size_t i=n;i>0;i--) a[i-1]=b[i-1]; return d;
}
int memcmp(const void *a, const void *b, size_t n) {
    const uint8_t *p=a,*q=b; for(size_t i=0;i<n;i++) if(p[i]!=q[i]) return (int)p[i]-(int)q[i]; return 0;
}

static size_t s_len(const char *s) { size_t n=0; while(s[n]) n++; return n; }
size_t strlen(const char *s) { return s_len(s); }
static int s_eq(const char *a, const char *b) { while(*a&&*b){ if(*a!=*b) return 0; a++; b++; } return *a==*b; }
static int s_starts(const char *s, const char *p) { while(*p){ if(*s!=*p) return 0; s++; p++; } return 1; }
static void s_copy(char *d, const char *s, size_t m) { if(!m) return; size_t i=0; while(s[i]&&i+1<m){ d[i]=s[i]; i++; } d[i]=0; }
static void s_cat(char *d, const char *s, size_t m) { size_t l=s_len(d),i=0; while(s[i]&&l+i+1<m){ d[l+i]=s[i]; i++; } d[l+i]=0; }
static void u64_str(uint64_t v, char *b) { char t[24]; int i=0,j=0; if(!v){b[0]='0';b[1]=0;return;} while(v){t[i++]=(char)('0'+v%10);v/=10;} while(i) b[j++]=t[--i]; b[j]=0; }
static inline void i64_to_str(int64_t v, char *b) { if (v < 0) { *b++ = '-'; v = -v; } u64_str((uint64_t)v, b); }
static void u8_2d(uint8_t v, char *b) { b[0]=(char)('0'+v/10); b[1]=(char)('0'+v%10); b[2]=0; }
static void hex2(uint8_t v, char *b) { static const char h[]="0123456789ABCDEF"; b[0]=h[v>>4]; b[1]=h[v&15]; b[2]=0; }
static void hex64(uint64_t v, char *b) { static const char h[]="0123456789ABCDEF"; b[0]='0'; b[1]='x'; for(int i=0;i<16;i++) b[2+i]=h[(v>>(60-i*4))&15]; b[18]=0; }
static void ip_str(uint32_t ip, char *o) {
    char b[8]; o[0]=0; u64_str((ip>>24)&255,b); s_cat(o,b,20); s_cat(o,".",20);
    u64_str((ip>>16)&255,b); s_cat(o,b,20); s_cat(o,".",20); u64_str((ip>>8)&255,b); s_cat(o,b,20); s_cat(o,".",20); u64_str(ip&255,b); s_cat(o,b,20);
}
static int parse_ip(const char *s, uint32_t *out) {
    uint32_t r=0; for(int p=0;p<4;p++){ if(*s<'0'||*s>'9') return 0; uint32_t v=0; while(*s>='0'&&*s<='9'){ v=v*10+(uint32_t)(*s++-'0'); if(v>255) return 0; } r=(r<<8)|v; if(p<3&&*s++!='.') return 0; }
    if(*s) return 0; *out=r; return 1;
}
static int is_vc(char c) { return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'; }

#define C_BG_TOP   0x070B17
#define C_BG_BOT   0x11172A
#define C_PANEL    0x0D1322
#define C_HEADER   0x121A2E
#define C_BORDER_A 0x38BDF8
#define C_BORDER_B 0xA78BFA
#define C_TEXT     0xE6EDF7
#define C_DIM      0x7A8AA6
#define C_ACCENT   0x38BDF8
#define C_ACCENT2  0xA78BFA
#define C_OK       0x34D399
#define C_WARN     0xFBBF24
#define C_ERR      0xFB7185

static EFI_RUNTIME_SERVICES *gRT = NULL;
static uint64_t sys_ram_mb = 0, sys_usable_mb = 0;
static char cpu_vendor[16], cpu_brand[52];

#include "sysfs.h"
#include "apps.h"
#include "xhci.h"
#include "ext.h"

static void sasy_panic_screen(const regs_frame_t *f, uint64_t cr2) {
    char h[24]; int px=100, py=100, pw=(int)G.width-200, ph=320;
    gfx_fill_rounded_rect(G.back,px,py,pw,ph,14,0x1A0B12,248);
    gfx_rounded_border_grad(G.back,px,py,pw,ph,14,C_ERR,C_WARN,240);
    gfx_draw_text(G.back,px+28,py+28,"SASY KERNEL PANIC",C_ERR,3);
    hex64(f->vec,h); gfx_draw_text(G.back,px+28,py+84,"VEC:",C_WARN,2); gfx_draw_text(G.back,px+96,py+84,h,C_TEXT,2);
    hex64(f->rip,h); gfx_draw_text(G.back,px+28,py+122,"RIP:",C_WARN,2); gfx_draw_text(G.back,px+96,py+122,h,C_TEXT,2);
    hex64(cr2,h);    gfx_draw_text(G.back,px+28,py+160,"CR2:",C_WARN,2); gfx_draw_text(G.back,px+96,py+160,h,C_TEXT,2);
    hex64(f->err,h); gfx_draw_text(G.back,px+28,py+198,"ERR:",C_WARN,2); gfx_draw_text(G.back,px+96,py+198,h,C_TEXT,2);
    gfx_draw_text(G.back,px+28,py+260,"System halted.",C_DIM,2); cursor_enabled=0; gfx_blit_all();
}

static void cur_path_str(char *out, size_t max) {
    if(emu_active){ emu_path_str(out,max); return; }
    if(ext_active()){ ext_path_str(out,max); return; }
    if(!f32_mounted||f32_depth==0){ s_copy(out,"/",max); return; }
    out[0]=0; for(int i=0;i<f32_depth;i++){ s_cat(out,"/",max); s_cat(out,f32_path_names[i],max); }
}

#define VAR_MAX 24
#define VAR_NM 24
#define VAR_VL 96
typedef struct { uint8_t used; char name[VAR_NM], val[VAR_VL]; } var_t;
static var_t vars[VAR_MAX]; static int tz_min = 0;

static int parse_tz(const char *s, int *out) {
    if(s_starts(s,"UTC")||s_starts(s,"GMT")) s+=3;
    if(!*s||(*s=='0'&&!s[1])){ *out=0; return 1; }
    int sg=(*s=='-')?-1:1; if(*s=='+'||*s=='-') s++; if(*s<'0'||*s>'9') return 0;
    int h=0,m=0; while(*s>='0'&&*s<='9') h=h*10+(*s++-'0');
    if(*s==':'){ s++; if(*s<'0'||*s>'9') return 0; while(*s>='0'&&*s<='9') m=m*10+(*s++-'0'); }
    if(*s||h>14||m>=60) return 0; *out=sg*(h*60+m); return 1;
}
static void fmt_tz_var(int mins, char *out) {
    char b[8]; int a=mins<0?-mins:mins; s_copy(out,"UTC",24); s_cat(out,mins<0?"-":"+",24);
    u64_str((uint64_t)(a/60),b); s_cat(out,b,24); if(a%60){ s_cat(out,":",24); u8_2d((uint8_t)(a%60),b); s_cat(out,b,24); }
}
static int var_ro(const char *n) {
    return s_eq(n,"PATH")||s_eq(n,"DISPLAY")||s_eq(n,"CPU")||s_eq(n,"RAM_TOTAL")||s_eq(n,"RAM_USABLE")||
           s_eq(n,"UPTIME")||s_eq(n,"DATE")||s_eq(n,"CLOCK")||s_eq(n,"IP")||s_eq(n,"FS")||s_eq(n,"EMU")||s_eq(n,"EXT");
}
static int var_get(const char *n, char *o, size_t m) {
    char b[24];
    if(s_eq(n,"PATH")){ cur_path_str(o,m); return 1; }
    if(s_eq(n,"EMU")){ s_copy(o,emu_active?"active":"off",m); return 1; }
    if(s_eq(n,"EXT")){ u64_str((uint64_t)ext_cnt,o); return 1; }
    if(s_eq(n,"DISPLAY")){ o[0]=0; u64_str(G.width,b); s_cat(o,b,m); s_cat(o,"x",m); u64_str(G.height,b); s_cat(o,b,m); s_cat(o,"x",m); u64_str(G.bpp,b); s_cat(o,b,m); return 1; }
    if(s_eq(n,"CPU")){ s_copy(o,cpu_brand,m); return 1; }
    if(s_eq(n,"RAM_TOTAL")){ o[0]=0; u64_str(sys_ram_mb,b); s_cat(o,b,m); s_cat(o," MB",m); return 1; }
    if(s_eq(n,"RAM_USABLE")){ o[0]=0; u64_str(sys_usable_mb,b); s_cat(o,b,m); s_cat(o," MB",m); return 1; }
    if(s_eq(n,"IP")){ if(net_ready) ip_str(net_ip,o); else s_copy(o,"offline",m); return 1; }
    if(s_eq(n,"FS")){ s_copy(o,emu_active?"EMU-SANDBOX":ext_cur_vol>=0?(ext_vols[ext_cur_vol].is_fat16?"EXT-FAT16":"EXT-FAT32"):f32_mounted?"FAT32-LFN":"none",m); return 1; }
    if(s_eq(n,"UPTIME")){ uint64_t s=pit_uptime_seconds(); o[0]=0; u8_2d((uint8_t)((s/3600)%100),b); s_cat(o,b,m); s_cat(o,":",m); u8_2d((uint8_t)((s/60)%60),b); s_cat(o,b,m); s_cat(o,":",m); u8_2d((uint8_t)(s%60),b); s_cat(o,b,m); return 1; }
    if(s_eq(n,"DATE")){ rtc_time_t rt; rtc_read_offset(&rt,tz_min); o[0]=0; u64_str(rt.year,b); s_cat(o,b,m); s_cat(o,"-",m); u8_2d(rt.month,b); s_cat(o,b,m); s_cat(o,"-",m); u8_2d(rt.day,b); s_cat(o,b,m); return 1; }
    if(s_eq(n,"CLOCK")){ rtc_time_t rt; rtc_read_offset(&rt,tz_min); o[0]=0; u8_2d(rt.hour,b); s_cat(o,b,m); s_cat(o,":",m); u8_2d(rt.min,b); s_cat(o,b,m); s_cat(o,":",m); u8_2d(rt.sec,b); s_cat(o,b,m); return 1; }
    for(int i=0;i<VAR_MAX;i++) if(vars[i].used&&s_eq(vars[i].name,n)){ s_copy(o,vars[i].val,m); return 1; }
    return 0;
}
static int var_set(const char *n, const char *v) {
    if(var_ro(n)) return -1; char norm[VAR_VL]; s_copy(norm,v,sizeof(norm));
    if(s_eq(n,"TIME")){ int off=0; if(!parse_tz(v,&off)) return -2; tz_min=off; fmt_tz_var(off,norm); }
    for(int i=0;i<VAR_MAX;i++) if(vars[i].used&&s_eq(vars[i].name,n)){ s_copy(vars[i].val,norm,VAR_VL); return 0; }
    for(int i=0;i<VAR_MAX;i++) if(!vars[i].used){ vars[i].used=1; s_copy(vars[i].name,n,VAR_NM); s_copy(vars[i].val,norm,VAR_VL); return 0; }
    return -3;
}
static void expand_vars(const char *in, char *out, size_t max) {
    size_t o=0; for(size_t i=0;in[i]&&o+1<max;){
        if(in[i]=='$'&&is_vc(in[i+1])){ char nm[VAR_NM],vl[VAR_VL]; size_t ni=0; i++; while(is_vc(in[i])&&ni+1<VAR_NM) nm[ni++]=in[i++]; nm[ni]=0;
            if(var_get(nm,vl,sizeof(vl))) for(size_t k=0;vl[k]&&o+1<max;k++) out[o++]=vl[k];
            else { out[o++]='$'; for(size_t k=0;nm[k]&&o+1<max;k++) out[o++]=nm[k]; }
        } else out[o++]=in[i++];
    } out[o]=0;
}

#define FSCALE 2
#define CW (6*FSCALE)
#define CH 22
#define FOY 4
#define MAX_C 160
#define MAX_R 64
#define SB_LINES 160
#define IN_MAX 256
#define HIST_MAX 32
#define CLIP_MAX 2048
#define DD_MAX 48
#define DD_VIS 8
#define DD_RH  28

static int wx, wy, ww, wh, hdr_h, ftr_h, tx, ty, tcols, trows;
static int px_pill, py_pill, pw_pill, ph_pill, pill_hov=0;
static int clk_x, clk_y, clk_w, clk_h, clk_hov=0;
static int utc_open=0, utc_x=0, utc_y=0, utc_w=216, utc_h=82, utc_len=0;
static char utc_buf[16];
typedef struct { char ch; uint32_t fg; } cell_t;
static cell_t grid[MAX_R][MAX_C];
static cell_t *sb_buf = NULL;
static int sb_head=0, sb_cnt=0, sb_off=0;
static int cc=0, cr=0, pr=0, pc=0, ilen=0, ipos=0, hcnt=0, hidx=0;
static char ibuf[IN_MAX], hist[HIST_MAX][IN_MAX], clip[CLIP_MAX], st_msg[48];
static int sel_on=0, sel_drag=0, sr0=0, sc0=0, sr1=0, sc1=0;
static uint32_t clip_len=0; static uint64_t st_until=0;
typedef struct { uint32_t clus; int is_parent; char raw[48], lbl[48]; } dd_t;
static dd_t dd[DD_MAX]; static int dd_open=0, dd_cnt=0, dd_scr=0, dd_hov=-1, dd_x=0, dd_y=0, dd_w=300, dd_h=0;

static int focused_win;
static int wm_any_visible(void);
static int wm_rect_covered(int x, int y, int w, int h);
static int smk_draw_dock(int fy, int rlim);
static int smk_dock_mouse(int mx, int my, int press);
static int wm_mouse_dispatch(int mx, int my, int ld, int press, int rel, int dz);
static void wm_key_dispatch(uint16_t k);
static void smk_tick_all(void);
static void smk_scan_apps(void);
static void wm_composite_rect(int ox, int oy, int ow, int oh);

static void compute_layout(void) {
    wx=0; wy=0; ww=(int)G.width; wh=(int)G.height; hdr_h=46; ftr_h=30; tx=18; ty=hdr_h+10;
    tcols=(ww-36)/CW; trows=(wh-hdr_h-ftr_h-20)/CH; if(tcols>MAX_C) tcols=MAX_C; if(trows>MAX_R) trows=MAX_R;
}
static int cell_sel(int r, int c) {
    if(!sel_on||sb_off) return 0; int a=sr0*tcols+sc0, b=sr1*tcols+sc1, p=r*tcols+c;
    if(a>b){ int t=a; a=b; b=t; } return p>=a && p<=b;
}
static void render_bg(void) {
    int w=(int)G.width, h=(int)G.height;
    for(int y=0;y<h;y++){
        uint32_t base=lerp_rgb(C_BG_TOP,C_BG_BOT,h>1?(uint32_t)y*255U/(uint32_t)(h-1):0);
        uint32_t *row=G.bg+(uint32_t)y*G.width; for(int x=0;x<w;x++) row[x]=base;
    }
    gfx_fill_rect(G.bg,0,0,ww,hdr_h,C_HEADER,240); gfx_fill_rect(G.bg,0,wh-ftr_h,ww,ftr_h,C_HEADER,220);
    for(int x=0;x<ww;x++){ uint32_t dc=lerp_rgb(C_BORDER_A,C_BORDER_B,(uint32_t)x*255U/(uint32_t)ww); gfx_put_alpha(G.bg,x,hdr_h,dc,110); gfx_put_alpha(G.bg,x,wh-ftr_h,dc,70); }
}

static void draw_header(int blit) {
    gfx_restore_rect(0,0,ww,hdr_h);
    gfx_fill_rounded_rect(G.back,18,15,14,14,4,emu_active?C_WARN:C_ACCENT,255);
    gfx_fill_rounded_rect(G.back,22,19,6,6,2,C_PANEL,255);
    gfx_draw_text(G.back,42,15,"SASY",C_TEXT,2);
    char path[128]; cur_path_str(path,sizeof(path));
    px_pill=108; py_pill=10; ph_pill=26; pw_pill=(int)s_len(path)*12+38;
    if(pw_pill<84) pw_pill=84; if(pw_pill>340) pw_pill=340;
    int hi=dd_open||pill_hov; uint32_t pa=emu_active?C_WARN:ext_active()?C_OK:C_ACCENT;
    gfx_fill_rounded_rect(G.back,px_pill,py_pill,pw_pill,ph_pill,7,hi?lerp_rgb(C_PANEL,pa,38):C_PANEL,225);
    gfx_rounded_border_grad(G.back,px_pill,py_pill,pw_pill,ph_pill,7,hi?pa:pa,C_BORDER_B,hi?210:120);
    gfx_draw_text(G.back,px_pill+11,py_pill+6,path,pa,2);
    gfx_draw_chevron_down(G.back,px_pill+pw_pill-14,py_pill+12,hi?C_TEXT:pa,230);
    if(emu_active){ gfx_fill_rounded_rect(G.back,px_pill+pw_pill+8,12,46,22,6,C_WARN,230); gfx_draw_text(G.back,px_pill+pw_pill+15,16,"EMU",0x070B17,2); }
    rtc_time_t rt; rtc_read_offset(&rt,tz_min); char b[16],clk[16]={0};
    u8_2d(rt.hour,b); s_cat(clk,b,16); s_cat(clk,":",16); u8_2d(rt.min,b); s_cat(clk,b,16); s_cat(clk,":",16); u8_2d(rt.sec,b); s_cat(clk,b,16);
    clk_w=114; clk_h=26; clk_x=ww-34-clk_w; clk_y=10;
    if(utc_open||clk_hov){ gfx_fill_rounded_rect(G.back,clk_x,clk_y,clk_w,clk_h,7,lerp_rgb(C_PANEL,C_ACCENT2,42),230); gfx_rounded_border_grad(G.back,clk_x,clk_y,clk_w,clk_h,7,C_ACCENT,C_ACCENT2,200); }
    gfx_draw_text(G.back,clk_x+9,clk_y+6,clk,(utc_open||clk_hov)?0xFFFFFF:C_TEXT,2);
    char info[64]={0}; u64_str(G.width,b); s_cat(info,b,64); s_cat(info,"x",64); u64_str(G.height,b); s_cat(info,b,64);
    s_cat(info," ",64); u64_str(G.bpp,b); s_cat(info,b,64); s_cat(info,"b | ",64); u64_str(sys_ram_mb,b); s_cat(info,b,64);
    s_cat(info,"M | ",64); s_cat(info,f32_mounted?"FAT32":"NO-FS",64);
    int ix=clk_x-18-(int)s_len(info)*12; if(ix>px_pill+pw_pill+64) gfx_draw_text(G.back,ix,15,info,C_DIM,2);
    gfx_fill_rounded_rect(G.back,ww-24,18,10,10,5,e1k_link_up()?C_OK:C_WARN,((sasy_ticks/25)&1U)?255:130);
    if(blit) gfx_blit_rect(0,0,ww,hdr_h);
}

static void draw_footer(int blit) {
    int fy=wh-ftr_h; gfx_restore_rect(0,fy+1,ww,ftr_h-1);
    char tz[24],b[12],right[96]={0}; fmt_tz_var(tz_min,tz);
    if(sb_off>0){ s_cat(right,"scroll -",96); u64_str((uint64_t)sb_off,b); s_cat(right,b,96); s_cat(right,"  ",96); }
    else if(st_msg[0]&&sasy_ticks<st_until){ s_cat(right,st_msg,96); s_cat(right,"  ",96); }
    if(clip_len){ u64_str(clip_len,b); s_cat(right,"clip:",96); s_cat(right,b,96); s_cat(right,"  ",96); }
    s_cat(right,tz,96); s_cat(right,"  Ln ",96); u64_str((uint64_t)(cr+1),b); s_cat(right,b,96); s_cat(right,", Col ",96); u64_str((uint64_t)(cc+1),b); s_cat(right,b,96);
    int rx=ww-18-(int)s_len(right)*6;
    if(!smk_draw_dock(fy,rx-12)) gfx_draw_text(G.back,18,fy+11,"help  |  Alt+Tab  |  Wheel scroll  |  Ctrl+C/V",C_DIM,1);
    gfx_draw_text(G.back,rx,fy+11,right,(sb_off>0)?C_WARN:(st_msg[0]&&sasy_ticks<st_until)?C_OK:C_ACCENT2,1);
    if(blit) gfx_blit_rect(0,fy+1,ww,ftr_h-1);
}

static const cell_t *view_row(int r) {
    int vr=r-sb_off; if(vr>=0&&vr<trows) return grid[vr];
    if(!sb_buf||-vr<1||-vr>sb_cnt) return NULL;
    return sb_buf+(uint32_t)((sb_head+vr+SB_LINES)%SB_LINES)*MAX_C;
}
static void render_cell(int r, int c, int blit) {
    if(r<0||r>=trows||c<0||c>=tcols) return;
    int px=tx+c*CW, py=ty+r*CH; if(wm_rect_covered(px,py,CW,CH)) return;
    const cell_t *row=view_row(r); gfx_restore_rect(px,py,CW,CH);
    int sel=cell_sel(r,c); if(sel) gfx_fill_rect(G.back,px,py+1,CW,CH-2,C_ACCENT,95);
    if(row&&row[c].ch>' ') gfx_draw_char(G.back,px,py+FOY,row[c].ch,sel?0xFFFFFF:row[c].fg,FSCALE);
    if(blit) gfx_blit_rect(px,py,CW,CH);
}
static void draw_cur(int r, int c, int vis) {
    if(sb_off>0||dd_open||utc_open||focused_win>=0||r<0||r>=trows||c<0||c>=tcols) return;
    if(wm_rect_covered(tx+c*CW,ty+r*CH,CW,CH)) return;
    render_cell(r,c,0); if(vis) gfx_fill_rounded_rect(G.back,tx+c*CW,ty+r*CH+2,3,CH-4,1,C_ACCENT,255);
    gfx_blit_rect(tx+c*CW,ty+r*CH,CW,CH);
}
static int sb_drag = 0, sb_hov = 0;
static void draw_term_sb(int blit) {
    if (sb_cnt <= 0) return;
    int sbx = ww - 11, sby = hdr_h + 6, sbw = 6, sbh = wh - hdr_h - ftr_h - 12;
    if (wm_rect_covered(sbx, sby, sbw, sbh)) return;
    gfx_restore_rect(sbx - 1, sby, sbw + 2, sbh);
    gfx_fill_rounded_rect(G.back, sbx, sby, sbw, sbh, 3, 0x111A2E, 210);
    int tot = sb_cnt + trows, th = (sbh * trows) / tot; if (th < 22) th = 22; if (th > sbh) th = sbh;
    int tys = sby + ((sbh - th) * (sb_cnt - sb_off)) / sb_cnt;
    gfx_fill_rounded_rect(G.back, sbx, tys, sbw, th, 3, (sb_drag || sb_hov) ? C_ACCENT : C_DIM, (sb_drag || sb_hov) ? 245 : 175);
    if (blit) gfx_blit_rect(sbx - 1, sby, sbw + 2, sbh);
}
static void redraw_term(int blit) {
    for(int r=0;r<trows;r++) for(int c=0;c<tcols;c++) render_cell(r,c,0);
    if(!blit) return;
    if(wm_any_visible()){
        for(int r=0;r<trows;r++){ int ry=ty+r*CH;
            if(!wm_rect_covered(tx,ry,tcols*CW,CH)) gfx_blit_rect(tx,ry,tcols*CW,CH);
            else for(int c=0;c<tcols;c++){ int rx=tx+c*CW; if(!wm_rect_covered(rx,ry,CW,CH)) gfx_blit_rect(rx,ry,CW,CH); }
        }
    draw_term_sb(0);
    } else { gfx_blit_rect(tx,ty,tcols*CW,trows*CH); draw_term_sb(1); }
}
static void redraw_rows(int r0, int r1) {
    if(r0>r1){int t=r0;r0=r1;r1=t;} if(r0<0) r0=0; if(r1>=trows) r1=trows-1;
    for(int r=r0;r<=r1;r++) for(int c=0;c<tcols;c++) render_cell(r,c,0);
    gfx_blit_rect(tx,ty+r0*CH,tcols*CW,(r1-r0+1)*CH);
}
static void sel_clear(void) { if(!sel_on) return; int a=sr0,b=sr1; sel_on=0; sel_drag=0; redraw_rows(a,b); }
static void erase_overlay(int x, int y, int w, int h) { wm_composite_rect(x,y,w,h); }

static void utc_render(void) {
    if(!utc_open) return; utc_x=clk_x+clk_w-utc_w; utc_y=hdr_h+6; if(utc_x<8) utc_x=8;
    gfx_fill_rounded_rect(G.back,utc_x+4,utc_y+6,utc_w,utc_h,11,0,145);
    gfx_fill_rounded_rect(G.back,utc_x,utc_y,utc_w,utc_h,10,C_HEADER,248);
    gfx_rounded_border_grad(G.back,utc_x,utc_y,utc_w,utc_h,10,C_ACCENT,C_ACCENT2,220);
    gfx_draw_text(G.back,utc_x+14,utc_y+12,"UTC Offset (+1, -5, 0)",C_DIM,1);
    int bx=utc_x+14,by=utc_y+32,bw=utc_w-28,bh=34;
    gfx_fill_rounded_rect(G.back,bx,by,bw,bh,7,C_PANEL,240);
    gfx_rounded_border_grad(G.back,bx,by,bw,bh,7,C_ACCENT,C_ACCENT2,180);
    gfx_draw_text(G.back,bx+12,by+10,"UTC",C_ACCENT2,2); gfx_draw_text(G.back,bx+54,by+10,utc_buf,C_TEXT,2);
    if((sasy_ticks/25)&1U) gfx_fill_rounded_rect(G.back,bx+54+utc_len*12+2,by+7,3,20,1,C_ACCENT,255);
    gfx_blit_rect(utc_x-2,utc_y-2,utc_w+10,utc_h+12);
}
static void utc_close(void) { if(!utc_open) return; utc_open=0; erase_overlay(utc_x-2,utc_y-2,utc_w+10,utc_h+12); }

typedef struct { int depth; } dd_ctx_t;
static void dd_cb(const f32_meta_t *m, void *v) {
    int depth=((dd_ctx_t*)v)->depth; if(dd_cnt>=DD_MAX||!(m->raw[11]&0x10)) return;
    if(m->name[0]=='.'&&(m->name[1]==0||(m->name[1]=='.'&&m->name[2]==0))) return;
    dd_t *it=&dd[dd_cnt++]; it->clus=f32_entry_clus(m->raw); it->is_parent=0; s_copy(it->raw,m->name,48); it->lbl[0]=0;
    for(int k=0;k<depth&&k<3;k++) s_cat(it->lbl,"  ",48); s_cat(it->lbl,m->name,48); s_cat(it->lbl,"/",48);
    if(depth<2&&dd_cnt<DD_MAX){ dd_ctx_t sub={depth+1}; f32_iter_dir(it->clus,dd_cb,&sub); }
}
static void dd_ext_cb(const f32_meta_t *m, void *v) {
    (void)v; if(dd_cnt>=DD_MAX||!(m->raw[11]&0x10)) return;
    if(m->name[0]=='.'&&(m->name[1]==0||(m->name[1]=='.'&&m->name[2]==0))) return;
    dd_t *it=&dd[dd_cnt++]; it->clus=f32_entry_clus(m->raw); it->is_parent=0; s_copy(it->raw,m->name,48);
    s_copy(it->lbl,m->name,48); s_cat(it->lbl,"/",48);
}
static void dd_build(void) {
    dd_cnt=0;
    if(emu_active){
        dd[dd_cnt].clus=0; dd[dd_cnt].is_parent=2; s_copy(dd[dd_cnt++].lbl,"exit (leave EMU)",48);
        for(int i=1;i<EMU_MAX&&dd_cnt<DD_MAX;i++) if(emu_nodes[i].used&&emu_nodes[i].is_dir&&emu_nodes[i].parent==emu_cwd){
            dd[dd_cnt].clus=(uint32_t)i; dd[dd_cnt].is_parent=0; s_copy(dd[dd_cnt].raw,emu_nodes[i].name,48);
            s_copy(dd[dd_cnt].lbl,emu_nodes[i].name,48); s_cat(dd[dd_cnt++].lbl,"/",48);
        }
    } else if(ext_in_root){
        dd[dd_cnt].clus=0; dd[dd_cnt].is_parent=2; s_copy(dd[dd_cnt++].lbl,"/ (root)",48);
        for(int i=0;i<ext_cnt&&dd_cnt<DD_MAX;i++){
            dd[dd_cnt].clus=(uint32_t)(i+1000); dd[dd_cnt].is_parent=0; s_copy(dd[dd_cnt].raw,ext_vols[i].name,48);
            s_copy(dd[dd_cnt].lbl,ext_vols[i].name,48); s_cat(dd[dd_cnt++].lbl,"/",48);
        }
    } else if(ext_cur_vol>=0){
        dd[dd_cnt].clus=0; dd[dd_cnt].is_parent=1; s_copy(dd[dd_cnt++].lbl,".. (parent)",48);
        dd[dd_cnt].clus=0; dd[dd_cnt].is_parent=2; s_copy(dd[dd_cnt++].lbl,"/ext",48);
        ext_iter_dir(&ext_vols[ext_cur_vol],ext_vols[ext_cur_vol].cwd,dd_ext_cb,NULL);
    } else if(f32_mounted){
        if(f32_depth>0){
            dd[dd_cnt].clus=f32_depth>1?f32_path_clus[f32_depth-2]:f32_root; dd[dd_cnt].is_parent=1; s_copy(dd[dd_cnt++].lbl,".. (parent)",48);
            dd[dd_cnt].clus=f32_root; dd[dd_cnt].is_parent=2; s_copy(dd[dd_cnt++].lbl,"/ (root)",48);
        } else {
            dd[dd_cnt].clus=0xFFFFFFFFU; dd[dd_cnt].is_parent=0; s_copy(dd[dd_cnt++].lbl,"ext/",48);
        }
        dd_ctx_t ctx={0}; f32_iter_dir(f32_cwd,dd_cb,&ctx);
    }
    if(!dd_cnt){ dd[0].clus=0; dd[0].is_parent=2; s_copy(dd[0].lbl,"(no subdirs)",48); dd_cnt=1; }
    dd_scr=0; dd_hov=-1;
}
static void dd_render(void) {
    if(!dd_open) return; int vis=dd_cnt<DD_VIS?dd_cnt:DD_VIS; dd_x=px_pill; dd_y=hdr_h+6; dd_w=300; dd_h=vis*DD_RH+12;
    gfx_fill_rounded_rect(G.back,dd_x+4,dd_y+6,dd_w,dd_h,11,0,145);
    gfx_fill_rounded_rect(G.back,dd_x,dd_y,dd_w,dd_h,10,C_HEADER,248);
    gfx_rounded_border_grad(G.back,dd_x,dd_y,dd_w,dd_h,10,C_BORDER_A,C_BORDER_B,210);
    int sb=dd_cnt>DD_VIS, iw=sb?dd_w-22:dd_w-12;
    for(int i=0;i<vis;i++){
        int idx=dd_scr+i; if(idx>=dd_cnt) break; int ry=dd_y+6+i*DD_RH, rx=dd_x+6;
        if(idx==dd_hov) gfx_fill_rounded_rect(G.back,rx,ry+1,iw,DD_RH-2,6,C_ACCENT,80);
        gfx_fill_rounded_rect(G.back,rx+8,ry+10,8,8,2,idx==dd_hov?C_ACCENT:C_ACCENT2,220);
        char tr[26]; s_copy(tr,dd[idx].lbl,23); gfx_draw_text(G.back,rx+22,ry+7,tr,idx==dd_hov?0xFFFFFF:dd[idx].is_parent?C_ACCENT2:C_TEXT,2);
    }
    if(sb){ int sbx=dd_x+dd_w-12,sby=dd_y+8,sbh=dd_h-16,th=(sbh*DD_VIS)/dd_cnt; if(th<18) th=18;
        gfx_fill_rounded_rect(G.back,sbx,sby,6,sbh,3,C_PANEL,200);
        gfx_fill_rounded_rect(G.back,sbx,sby+((sbh-th)*dd_scr)/(dd_cnt-DD_VIS),6,th,3,C_ACCENT,230);
    }
    gfx_blit_rect(dd_x-2,dd_y-2,dd_w+10,dd_h+12);
}
static void dd_close(void) { if(!dd_open) return; dd_open=0; dd_hov=-1; erase_overlay(dd_x-2,dd_y-2,dd_w+10,dd_h+12); }

static void term_scroll(void) {
    sel_on=0; sel_drag=0;
    if(sb_buf){ memcpy(sb_buf+(uint32_t)sb_head*MAX_C,grid[0],sizeof(cell_t)*MAX_C); sb_head=(sb_head+1)%SB_LINES; if(sb_cnt<SB_LINES) sb_cnt++; }
    for(int r=0;r<trows-1;r++) memcpy(grid[r],grid[r+1],sizeof(cell_t)*(size_t)tcols);
    for(int c=0;c<tcols;c++){ grid[trows-1][c].ch=' '; grid[trows-1][c].fg=C_TEXT; }
    if(pr>0) pr--; cr=trows-1; if(sb_off==0) redraw_term(1);
    else draw_term_sb(1);
}
static void term_clear(void) {
    sel_on=0; sel_drag=0; sb_off=0;
    for(int r=0;r<MAX_R;r++) for(int c=0;c<MAX_C;c++){ grid[r][c].ch=' '; grid[r][c].fg=C_TEXT; }
    cr=0; cc=0; redraw_term(1);
}
static void t_putc(char ch, uint32_t col) {
    if(sb_off>0){ sb_off=0; redraw_term(1); draw_footer(1); }
    if(ch=='\n'){ cc=0; if(++cr>=trows) term_scroll(); return; }
    if(ch=='\r'){ cc=0; return; }
    if(ch=='\t'){ for(int i=4-(cc%4);i>0;i--) t_putc(' ',col); return; }
    if(cc>=tcols){ cc=0; if(++cr>=trows) term_scroll(); }
    grid[cr][cc].ch=ch; grid[cr][cc].fg=col; render_cell(cr,cc,1); cc++;
}
static void t_puts(const char *s, uint32_t col) { while(*s) t_putc(*s++,col); }
static void t_ln(const char *s, uint32_t col) { t_puts(s,col); t_putc('\n',col); }
static void set_status(const char *m) { s_copy(st_msg,m,48); st_until=sasy_ticks+(uint64_t)(PIT_BASE_HZ/pit_divisor)*2ULL; draw_footer(1); }

static void print_banner(void) {
    char b[24], b2[24]; t_putc('\n',C_TEXT);
    t_ln("  ####   ###   ####  #   #",C_ACCENT);
    t_ln(" #      #   # #       # # ",lerp_rgb(C_ACCENT,C_ACCENT2,70));
    t_ln("  ###   #####  ###     #  ",lerp_rgb(C_ACCENT,C_ACCENT2,150));
    t_ln("     #  #   #     #    #  ",lerp_rgb(C_ACCENT,C_ACCENT2,210));
    t_ln(" ####   #   # ####     #  ",C_ACCENT2); t_putc('\n',C_TEXT);
    t_puts(" OS:    ",C_ACCENT2); t_ln("SASY 1.1.0",C_OK);
    t_puts(" OS:    ",C_ACCENT2); t_ln("SASY 1.1.0",C_OK);
    t_puts(" CPU:   ",C_ACCENT2); t_ln(cpu_brand,C_TEXT);
    t_puts(" OS:    ",C_ACCENT2); t_ln("SASY 1.1.0",C_OK);
    t_puts(" Video: ",C_ACCENT2); u64_str(G.width,b); t_puts(b,C_TEXT); t_puts("x",C_DIM); u64_str(G.height,b2); t_puts(b2,C_TEXT); t_puts(" @ ",C_DIM); u64_str(G.bpp,b); t_puts(b,C_OK); t_ln("-bit",C_OK);
    t_puts(" RAM:   ",C_ACCENT2); u64_str(sys_usable_mb,b); t_puts(b,C_TEXT); t_puts(" MB usable / ",C_DIM); u64_str(sys_ram_mb,b2); t_puts(b2,C_TEXT); t_ln(" MB total",C_DIM);
    t_puts(" Disk:  ",C_ACCENT2); t_puts(f32_mounted?"FAT32-LFN":"no disk",f32_mounted?C_OK:C_WARN);
    if(ext_cnt>0){ u64_str((uint64_t)ext_cnt,b); t_puts(" | /ext: ",C_DIM); t_puts(b,C_ACCENT); t_ln(" external",C_OK); } else t_putc('\n',C_TEXT);
    t_puts(" Net:   ",C_ACCENT2); if(net_ready){ ip_str(net_ip,b); t_puts("e1000 ",C_OK); t_puts(b,C_TEXT); t_ln(net_dhcp_ok?" (DHCP + TLS)":" (fallback + TLS)",C_DIM); } else t_ln("offline",C_WARN);
    t_puts(" USB:   ",C_ACCENT2); if(xhci_ready){ u64_str((uint64_t)xhci_hid_cnt,b); t_puts("xHCI (",C_OK); t_puts(b,C_TEXT); t_puts(" HID, ",C_OK); u64_str((uint64_t)usb_msc_cnt,b); t_puts(b,C_TEXT); t_ln(" Storage)",C_OK); } else t_ln("PS/2",C_DIM);
    t_putc('\n',C_TEXT);
}

static void print_prompt(void) {
    char p[128],u[VAR_VL],h[VAR_VL]; cur_path_str(p,sizeof(p));
    if(!var_get("USER",u,sizeof(u))) s_copy(u,"sasy",sizeof(u));
    if(!var_get("HOST",h,sizeof(h))) s_copy(h,"metal",sizeof(h));
    if(emu_active) t_puts("[emu] ",C_WARN);
    t_puts(u,C_ACCENT); t_puts("@",C_DIM); t_puts(h,C_ACCENT2); t_puts(" ",C_DIM); t_puts(p,emu_active?C_WARN:ext_active()?C_ACCENT:C_OK); t_puts(" > ",C_ACCENT);
    pr=cr; pc=cc; ilen=0; ipos=0; ibuf[0]=0; draw_footer(1);
}
static void redraw_input(void) {
    int r=pr,c=pc;
    for(int i=0;i<ilen;i++){ if(c>=tcols){c=0;if(++r>=trows){term_scroll();r=trows-1;}} grid[r][c].ch=ibuf[i]; grid[r][c].fg=C_TEXT; render_cell(r,c,1); c++; }
    while(c<tcols&&grid[r][c].ch!=' '){ grid[r][c].ch=' '; grid[r][c].fg=C_TEXT; render_cell(r,c,1); c++; }
    int off=pc+ipos; cr=pr+off/tcols; cc=off%tcols; if(cr>=trows) cr=trows-1; draw_footer(1);
}
static void copy_sel(void) {
    if(!sel_on) return; int a=sr0*tcols+sc0,b=sr1*tcols+sc1; if(a>b){int t=a;a=b;b=t;}
    int rs=a/tcols,cs=a%tcols,re=b/tcols,ce=b%tcols; uint32_t out=0;
    for(int r=rs;r<=re&&out+1<CLIP_MAX;r++){ int c0=r==rs?cs:0,c1=r==re?ce:tcols-1; while(c1>=c0&&grid[r][c1].ch==' ') c1--;
        for(int c=c0;c<=c1&&out+1<CLIP_MAX;c++) clip[out++]=grid[r][c].ch?grid[r][c].ch:' '; if(r<re&&out+1<CLIP_MAX) clip[out++]='\n'; }
    clip[out]=0; clip_len=out; char msg[40]="Copied ",nb[12]; u64_str(clip_len,nb); s_cat(msg,nb,40); s_cat(msg,"B",40); set_status(msg);
}
static void paste_clip(void) {
    for(uint32_t i=0;i<clip_len;i++){ char ch=clip[i]; if(ch=='\r') continue; if(ch=='\n') ch=' ';
        if(ch>=32&&ch<=126&&ilen+1<IN_MAX&&pc+ilen+1<tcols){ for(int k=ilen;k>ipos;k--) ibuf[k]=ibuf[k-1]; ibuf[ipos++]=ch; ilen++; } }
    ibuf[ilen]=0; redraw_input(); set_status("Pasted");
}
static const char *skip_sp(const char *s) { while(*s==' ') s++; return s; }
static const char *next_w(const char *s, char *o, size_t m) { s=skip_sp(s); size_t i=0; while(*s&&*s!=' '){ if(i+1<m) o[i++]=*s; s++; } o[i]=0; return skip_sp(s); }

#include "smaker.h"
#include "tls.h"
#include "fasm.h"
#include "secnet.h"
#include "web.h"
#include "down.h"
#include "web.h"
#include "down.h"

static void ls_cb(const f32_meta_t *m, void *v) { (*(int*)v)++; t_puts(m->name,(m->raw[11]&0x10)?C_ACCENT:C_TEXT); t_puts((m->raw[11]&0x10)?"/   ":"   ",(m->raw[11]&0x10)?C_ACCENT2:C_DIM); }

static void cmd_usb_info(void) {
    char b[16], hb[4];
    for(uint16_t bus=0;bus<256;bus++) for(uint8_t dev=0;dev<32;dev++){
        if(pci_r32((uint8_t)bus,dev,0,0)==0xFFFFFFFFU) continue;
        uint8_t nfn=((pci_r32((uint8_t)bus,dev,0,0x0C)>>16)&0x80)?8:1;
        for(uint8_t fn=0;fn<nfn;fn++){
            uint32_t fid=pci_r32((uint8_t)bus,dev,fn,0); if(fid==0xFFFFFFFFU) continue;
            uint32_t cls=pci_r32((uint8_t)bus,dev,fn,0x08);
            if(((cls>>24)&0xFF)==0x0C&&((cls>>16)&0xFF)==0x03){
                uint8_t pi=(uint8_t)(cls>>8);
                t_puts(" ",C_TEXT); t_puts(pi==0x30?"xHCI":pi==0x20?"EHCI":pi==0x10?"OHCI":"UHCI",C_ACCENT);
                t_puts(" id=",C_DIM); hex2((uint8_t)(fid>>8),hb); t_puts(hb,C_TEXT); hex2((uint8_t)fid,hb); t_puts(hb,C_TEXT);
                t_puts(":",C_DIM); hex2((uint8_t)(fid>>24),hb); t_puts(hb,C_TEXT); hex2((uint8_t)(fid>>16),hb); t_ln(hb,C_TEXT);
            }
        }
    }
    for(int i=0;i<xhci_hid_cnt;i++){ t_puts("  -> ",C_OK); t_ln(xhci_hids[i].proto==1?"USB HID Boot Keyboard":"USB HID Boot Mouse",C_OK); }
    for(int i=0;i<usb_msc_cnt;i++){
        t_puts("  -> USB Storage ",C_OK); t_puts(usb_msc_devs[i].product[0]?usb_msc_devs[i].product:"drive",C_TEXT);
        t_puts(" (",C_DIM); u64_str((usb_msc_devs[i].total_sectors*512ULL)>>20,b); t_puts(b,C_ACCENT); t_ln(" MB)",C_DIM);
    }
    if(ext_cnt>0){
        t_puts(" /ext mounts:",C_ACCENT2);
        for(int i=0;i<ext_cnt;i++){ t_puts(" /ext/",C_DIM); t_puts(ext_vols[i].name,C_OK); }
        t_putc('\n',C_TEXT);
    }
}

static void cmd_ping(const char *target) {
    if(!net_ready){ t_ln("NIC offline.",C_ERR); return; }
    if(!*target){ t_ln("Usage: ping <ip|host>",C_ERR); return; }
    uint32_t dst=0; char ips[20]; if(!parse_ip(target,&dst)&&!net_dns_query(target,&dst)){ t_ln("DNS failed.",C_ERR); return; }
    ip_str(dst,ips);
    if(dst==net_ip||(dst>>24)==127){ t_puts("PING ",C_ACCENT); t_ln(ips,C_TEXT); for(int q=1;q<=4;q++){ char b[8]; u64_str((uint64_t)q,b); t_puts(" ",C_OK); t_puts(ips,C_TEXT); t_puts(" seq=",C_DIM); t_puts(b,C_TEXT); t_ln(" time=0ms (loopback)",C_ACCENT); } return; }
    uint8_t dm[6]; if(!net_resolve_arp(dst,dm)){ t_ln("ARP timeout.",C_ERR); return; }
    t_puts("PING ",C_ACCENT); t_ln(ips,C_TEXT); int sent=0,recv=0; uint8_t pkt[74],rx[1600]; uint16_t k;
    for(uint16_t seq=1;seq<=4;seq++){
        memset(pkt,0,sizeof(pkt)); uint8_t *ic=pkt+34; ic[0]=8; ic[4]=0x5A; ic[5]=0x59; ic[6]=(uint8_t)(seq>>8); ic[7]=(uint8_t)seq;
        memcpy(ic+8,"SASY-ICMP-ECHO!!",16); uint16_t cs=net_csum(ic,24); ic[2]=(uint8_t)(cs>>8); ic[3]=(uint8_t)cs;
        net_build_ip(pkt,dm,1,dst,24); uint64_t t0=timer_ms(); e1k_send(pkt,58); sent++; int got=0,canc=0;
        while(timer_ms()<t0+1500){
            if(kbd_pop(&k)&&k==KEY_CTRL_C){canc=1;break;}
            int n=e1k_recv(rx,sizeof(rx)); if(n>=42&&rx[12]==8&&rx[13]==6){net_handle_arp(rx,n);continue;}
            if(n>=42&&rx[12]==8&&rx[13]==0&&rx[23]==1){ uint8_t *ri=rx+34; if(ri[0]==0&&ri[4]==0x5A&&ri[5]==0x59&&(((uint16_t)ri[6]<<8)|ri[7])==seq){
                char b[16]; t_puts(" ",C_OK); t_puts(ips,C_TEXT); t_puts(" seq=",C_DIM); u64_str(seq,b); t_puts(b,C_TEXT);
                t_puts(" time=",C_DIM); u64_str(timer_ms()-t0,b); t_puts(b,C_ACCENT); t_ln("ms",C_DIM); got=1; recv++; break; } }
            cpu_hlt();
        }
        if(canc) break; if(!got) t_ln(" Request timed out.",C_WARN);
    }
    char b[16]; t_puts(" sent=",C_DIM); u64_str((uint64_t)sent,b); t_puts(b,C_TEXT); t_puts(" recv=",C_DIM); u64_str((uint64_t)recv,b); t_ln(b,C_OK);
}

static void cmd_exec(const char *raw) {
    const char *p=skip_sp(raw); if(!*p) return;
    if(*p=='$'){
        p++;
        if(!*p){
            static const char *ro[]={"PATH","EMU","EXT","CLOCK","DATE","UPTIME","DISPLAY","CPU","RAM_TOTAL","RAM_USABLE","FS","IP"};
            char v[VAR_VL]; for(int i=0;i<VAR_MAX;i++) if(vars[i].used){ t_puts("$",C_DIM); t_puts(vars[i].name,C_ACCENT); t_puts(" = \"",C_DIM); t_puts(vars[i].val,C_OK); t_ln("\"",C_DIM); }
            for(size_t i=0;i<sizeof(ro)/sizeof(ro[0]);i++) if(var_get(ro[i],v,sizeof(v))){ t_puts("$",C_DIM); t_puts(ro[i],C_ACCENT2); t_puts(" = \"",C_DIM); t_puts(v,C_TEXT); t_ln("\"",C_DIM); }
            return;
        }
        char nm[VAR_NM]; size_t ni=0; while(is_vc(*p)&&ni+1<VAR_NM) nm[ni++]=*p++; nm[ni]=0; const char *r=skip_sp(p);
        if(*r=='='){
            r=skip_sp(r+1); char rv[VAR_VL],vl[VAR_VL]; size_t vi=0;
            if(*r=='"'||*r=='\''){ char q=*r++; while(*r&&*r!=q&&vi+1<VAR_VL) rv[vi++]=*r++; } else { while(*r&&vi+1<VAR_VL) rv[vi++]=*r++; while(vi>0&&rv[vi-1]==' ') vi--; }
            rv[vi]=0; expand_vars(rv,vl,sizeof(vl)); if(var_set(nm,vl)==0){ draw_header(1); draw_footer(1); } else t_ln("Cannot set variable.",C_ERR); return;
        }
        char v[VAR_VL]; if(var_get(nm,v,sizeof(v))) t_ln(v,C_OK); else t_ln("Undefined variable.",C_ERR); return;
    }

    char exp[IN_MAX*2],cmd[32]; expand_vars(p,exp,sizeof(exp)); const char *args=next_w(exp,cmd,sizeof(cmd));

    if(s_eq(cmd,"exit")&&emu_active){ emu_exit(); t_ln("Exited /home/emu. Sandbox discarded.",C_OK); draw_header(1); smk_scan_apps(); draw_footer(1); return; }
    if(s_eq(cmd,"rm")&&(s_eq(args,"-rf /")||s_eq(args,"-fr /")||s_eq(args,"-r /"))){
        if(emu_active){ int n=emu_wipe_all(); char nb[12]; u64_str((uint64_t)n,nb); t_puts("[EMU] Removed ",C_WARN); t_puts(nb,C_TEXT); t_ln(" entries. Real disk untouched.",C_OK); return; }
        t_ln("Protected: cd /home/emu to emulate destructive commands.",C_ERR); return;
    }
    if(emu_active){
        if(s_eq(cmd,"pwd")){ char pa[128]; emu_path_str(pa,128); t_ln(pa,C_WARN); return; }
        if(s_eq(cmd,"ls")){ int c=0; for(int i=1;i<EMU_MAX;i++) if(emu_nodes[i].used&&emu_nodes[i].parent==emu_cwd){ t_puts(emu_nodes[i].name,emu_nodes[i].is_dir?C_ACCENT:C_TEXT); t_puts(emu_nodes[i].is_dir?"/   ":"   ",C_DIM); c++; } if(!c) t_puts("(empty)",C_DIM); t_putc('\n',C_TEXT); return; }
        if(s_eq(cmd,"cd")){ char t[64]; next_w(args,t,64); if(!emu_cd_path(t)) t_ln("Not found.",C_ERR); draw_header(1); return; }
        if(s_eq(cmd,"mkdir")||s_eq(cmd,"touch")){ char n[32]; next_w(args,n,32); if(!*n||emu_alloc(emu_cwd,n,s_eq(cmd,"mkdir"))<0) t_ln("Failed.",C_ERR); return; }
        if(s_eq(cmd,"write")||s_eq(cmd,"append")){ char n[32]; const char *txt=next_w(args,n,32); int id=emu_find(emu_cwd,n); if(id<0) id=emu_alloc(emu_cwd,n,0); if(id<0){t_ln("Failed.",C_ERR);return;} if(!s_eq(cmd,"append")) emu_nodes[id].size=0; uint32_t ps=emu_nodes[id].size; while(*txt&&ps+2<EMU_DATA) emu_nodes[id].data[ps++]=*txt++; emu_nodes[id].data[ps++]='\n'; emu_nodes[id].data[ps]=0; emu_nodes[id].size=ps; return; }
        if(s_eq(cmd,"cat")){ char n[32]; next_w(args,n,32); int id=emu_find(emu_cwd,n); if(id<0||emu_nodes[id].is_dir) t_ln("Not found.",C_ERR); else t_puts(emu_nodes[id].data,C_TEXT); return; }
        if(s_eq(cmd,"rm")){ char n[32]; next_w(args,n,32); int id=emu_find(emu_cwd,n); if(id>0) emu_nodes[id].used=0; else t_ln("Not found.",C_ERR); return; }
    }

    /* ---- /ext external storage virtual directory handling ---- */
    if(ext_active()){
        if(s_eq(cmd,"pwd")){ char pa[128]; ext_path_str(pa,128); t_ln(pa,C_ACCENT); return; }
        if(s_eq(cmd,"cd")){
            char t[64]; next_w(args,t,64);
            if(!*t || s_eq(t,"/home/sasy") || s_eq(t,"/")){ ext_in_root=0; ext_cur_vol=-1; f32_cd_path(*t?t:"/home/sasy"); }
            else if(s_starts(t,"/") && !s_starts(t,"/ext")){ ext_in_root=0; ext_cur_vol=-1; if(!f32_cd_path(t)) t_ln("Not found.",C_ERR); }
            else { int rc=ext_cd(t); if(rc==2) f32_cd_path("/"); else if(rc==0) t_ln("Not found.",C_ERR); }
            draw_header(1); return;
        }
        if(ext_in_root){
            if(s_eq(cmd,"ls")){ for(int i=0;i<ext_cnt;i++){ t_puts(ext_vols[i].name,C_ACCENT); t_puts("/   ",C_ACCENT2); } if(!ext_cnt) t_puts("(no external storage detected)",C_DIM); t_putc('\n',C_TEXT); return; }
            t_ln("Enter a drive: cd <name>",C_DIM); return;
        }
        ext_vol_t *v=&ext_vols[ext_cur_vol];
        if(s_eq(cmd,"ls")){ int c=0; ext_iter_dir(v,v->cwd,ls_cb,&c); if(!c) t_puts("(empty)",C_DIM); t_putc('\n',C_TEXT); return; }
        if(s_eq(cmd,"mkdir")){
            char nm[64]; next_w(args,nm,64); if(!*nm||ext_find(v,v->cwd,nm,NULL)){ t_ln("Invalid.",C_ERR); return; }
            uint32_t nc=ext_alloc_clus(v); if(!nc||!ext_create_entry(v,v->cwd,nm,0x10,nc,0)){ t_ln("mkdir failed.",C_ERR); return; }
            uint8_t z[512]; memset(z,0,512); memset(z,' ',11); z[0]='.'; z[11]=0x10; wr16(z+20,(uint16_t)(nc>>16)); wr16(z+26,(uint16_t)nc);
            uint32_t par=(v->cwd==v->root_clus)?0:v->cwd; memset(z+32,' ',11); z[32]='.'; z[33]='.'; z[43]=0x10; wr16(z+52,(uint16_t)(par>>16)); wr16(z+58,(uint16_t)par);
            ext_dev_rw(v,ext_clus_lba(v,nc),z,1); return;
        }
        if(s_eq(cmd,"touch")){ char nm[64]; next_w(args,nm,64); if(*nm&&!ext_find(v,v->cwd,nm,NULL)) ext_create_entry(v,v->cwd,nm,0x20,0,0); return; }
        if(s_eq(cmd,"write")||s_eq(cmd,"append")){
            char nm[64]; const char *txt=next_w(args,nm,64); uint8_t buf[1024]; uint32_t l=0;
            while(*txt&&l+2<sizeof(buf)){ if(txt[0]=='\\'&&txt[1]=='n'){buf[l++]='\n';txt+=2;} else buf[l++]=(uint8_t)*txt++; } buf[l++]='\n';
            if(!*nm||!ext_write_file(v,nm,buf,l,s_eq(cmd,"append"))) t_ln("Write failed.",C_ERR); return;
        }
        if(s_eq(cmd,"cat")){
            char nm[64]; next_w(args,nm,64); f32_meta_t m; if(!ext_find(v,v->cwd,nm,&m)||(m.raw[11]&0x10)){ t_ln("File not found.",C_ERR); return; }
            uint32_t sz=rd32(m.raw+28),got=0; if(!sz){ t_ln("(empty)",C_DIM); return; }
            uint8_t *buf=ext_read_alloc(v,f32_entry_clus(m.raw),sz,&got); if(!buf) return;
            t_puts((char*)buf,C_TEXT); if(got&&buf[got-1]!='\n') t_putc('\n',C_TEXT); kfree(buf); return;
        }
        if(s_eq(cmd,"rm")){
            char nm[64]; next_w(args,nm,64); f32_meta_t m; if(!ext_find(v,v->cwd,nm,&m)){ t_ln("Not found.",C_ERR); return; }
            uint32_t ec=f32_entry_clus(m.raw); if((m.raw[11]&0x10)&&ec>=2){ int em=1; ext_iter_dir(v,ec,f32_empty_cb,&em); if(!em){ t_ln("Not empty.",C_ERR); return; } }
            ext_rm_meta(v,&m); return;
        }
        if(s_eq(cmd,"stat")){
            char nm[64],b[24]; next_w(args,nm,64); f32_meta_t m; if(!ext_find(v,v->cwd,nm,&m)){ t_ln("Not found.",C_ERR); return; }
            t_puts("Name: ",C_ACCENT2); t_ln(m.name,C_TEXT); t_puts("Size: ",C_ACCENT2); u64_str(rd32(m.raw+28),b); t_puts(b,C_TEXT); t_ln(" bytes",C_DIM); return;
        }
        if(s_eq(cmd,"df")){
            uint32_t fc=0; for(uint32_t c=2;c<v->totclus+2;c++) if(ext_fat_get(v,c)==0U) fc++;
            char b[20]; t_puts("Total: ",C_ACCENT2); u64_str(((uint64_t)v->totclus*v->spc*512ULL)>>20,b); t_puts(b,C_TEXT); t_ln(" MB",C_DIM);
            t_puts("Free:  ",C_ACCENT2); u64_str(((uint64_t)fc*v->spc*512ULL)>>20,b); t_puts(b,C_OK); t_ln(" MB",C_DIM); return;
        }
    }

    if(s_eq(cmd,"help")){
        t_puts(" FS:   ",C_ACCENT2); t_ln("ls cd pwd mkdir touch write append cat rm cp mv stat df sync hexdump",C_TEXT);
        t_puts(" Apps: ",C_ACCENT2); t_ln("edit sasyeditor fasm smaker run files paint monitor calc fg",C_TEXT);
        t_puts(" Net:  ",C_ACCENT2); t_ln("ping dns http https web down headers cert portcheck portscan serve hash ifconfig arp",C_TEXT);
        t_puts(" Sys:  ",C_ACCENT2); t_ln("clear free usb exit reboot shutdown",C_TEXT);
    } else if(s_eq(cmd,"clear")||s_eq(cmd,"cls")) term_clear();
    else if(s_eq(cmd,"usb")) cmd_usb_info();
    else if(s_eq(cmd,"free")){
        size_t tot,used,fr; uint32_t blks; kheap_stats(&tot,&used,&fr,&blks); char b[20];
        t_puts("Heap: ",C_ACCENT2); u64_str(used/1024,b); t_puts(b,C_TEXT); t_puts(" KB used / ",C_DIM); u64_str(fr/1024,b); t_puts(b,C_OK); t_ln(" KB free",C_DIM);
        t_puts("RAM:  ",C_ACCENT2); u64_str(sys_usable_mb,b); t_puts(b,C_TEXT); t_puts(" MB usable / ",C_DIM); u64_str(sys_ram_mb,b); t_puts(b,C_TEXT); t_ln(" MB total",C_DIM);
    } else if(s_eq(cmd,"edit")||s_eq(cmd,"sasyeditor")){ char f[64]; next_w(args,f,64); smk_open_editor(f); }
    else if(s_eq(cmd,"fasm")) cmd_fasm(args);
    else if(s_eq(cmd,"smaker")) cmd_smaker_compile(args);
    else if(s_eq(cmd,"run")){ char f[64]; next_w(args,f,64); if(!cmd_smk_run(f)) t_ln("App not found.",C_ERR); }
    else if(s_eq(cmd,"fg")){ if(z_cnt>0) wm_restore(z_ord[z_cnt-1]); }
    else if(s_starts(cmd,"./")){ if(!cmd_smk_run(cmd+2)) t_ln("App not found.",C_ERR); }
    else if(s_eq(cmd,"reboot")){ if(f32_mounted) ahci_flush(); if(gRT&&gRT->ResetSystem) gRT->ResetSystem(EfiResetCold,0,0,NULL); outb(0x64,0xFE); cpu_cli(); for(;;) cpu_hlt(); }
    else if(s_eq(cmd,"shutdown")||s_eq(cmd,"poweroff")){ if(f32_mounted) ahci_flush(); outw(0x604,0x2000); outw(0xB004,0x2000); if(gRT&&gRT->ResetSystem) gRT->ResetSystem(EfiResetShutdown,0,0,NULL); t_ln("Halted.",C_DIM); cpu_cli(); for(;;) cpu_hlt(); }
    else if(s_eq(cmd,"ifconfig")||s_eq(cmd,"net")){
        if(!net_ready){ t_ln("NIC offline.",C_ERR); return; }
        char ip[20],g[20],d[20],hb[4]; ip_str(net_ip,ip); ip_str(net_gw,g); ip_str(net_dns,d);
        t_puts("MAC: ",C_ACCENT2); for(int i=0;i<6;i++){ hex2(net_mac[i],hb); t_puts(hb,C_TEXT); if(i<5) t_putc(':',C_DIM); } t_putc('\n',C_TEXT);
        t_puts("IP:  ",C_ACCENT2); t_ln(ip,C_OK); t_puts("GW:  ",C_ACCENT2); t_ln(g,C_TEXT); t_puts("DNS: ",C_ACCENT2); t_ln(d,C_TEXT);
    } else if(s_eq(cmd,"arp")){ int any=0; char ip[20],hb[4]; for(int i=0;i<16;i++) if(arp_tab[i].used){ ip_str(arp_tab[i].ip,ip); t_puts(ip,C_TEXT); t_puts(" -> ",C_DIM); for(int j=0;j<6;j++){ hex2(arp_tab[i].mac[j],hb); t_puts(hb,C_ACCENT); if(j<5) t_putc(':',C_DIM); } t_putc('\n',C_TEXT); any=1; } if(!any) t_ln("(empty)",C_DIM); }
    else if(s_eq(cmd,"dns")){ char h[64],ips[20]; next_w(args,h,64); uint32_t res=0; if(net_ready&&net_dns_query(h,&res)){ ip_str(res,ips); t_ln(ips,C_OK); } else t_ln("DNS failed.",C_ERR); }
    else if(s_eq(cmd,"ping")){ char h[64]; next_w(args,h,64); cmd_ping(h); }
    else if(s_eq(cmd,"https")) cmd_https(args);
    else if(s_eq(cmd,"hash")) cmd_hash(args);
    else if(s_eq(cmd,"headers")) cmd_headers(args);
    else if(s_eq(cmd,"portcheck")) cmd_portcheck(args);
    else if(s_eq(cmd,"portscan")) cmd_portscan(args);
    else if(s_eq(cmd,"cert")) cmd_cert(args);
    else if(s_eq(cmd,"serve")) cmd_serve(args);
    else if(s_eq(cmd,"web")) cmd_web(args);
    else if(s_eq(cmd,"down")) cmd_down(args);
    else if(s_eq(cmd,"web")) cmd_web(args);
    else if(s_eq(cmd,"down")) cmd_down(args);
    else if(s_eq(cmd,"http")){
        char h[64],pa[64]; const char *rr=next_w(args,h,64); if(!*h){ t_ln("Usage: http <host> [path]",C_ERR); return; }
        next_w(rr,pa,64); if(!*pa) s_copy(pa,"/",64);
        uint32_t dip=0,got=0; uint8_t *buf=kmalloc(16384);
        if(net_ready&&buf&&(parse_ip(h,&dip)||net_dns_query(h,&dip))&&net_http_get(h,dip,pa,buf,16383,&got)==0){
            buf[got]=0; uint32_t sh=got>512?512:got; for(uint32_t i=0;i<sh;i++) if(buf[i]!='\r') t_putc((buf[i]>=32&&buf[i]<=126)||buf[i]=='\n'?(char)buf[i]:'.',C_TEXT);
            if(sh&&buf[sh-1]!='\n') t_putc('\n',C_TEXT);
        } else t_ln("HTTP failed.",C_ERR);
        if(buf) kfree(buf);
    } else if(!f32_mounted) t_ln("No FAT32 disk.",C_ERR);
    else if(s_eq(cmd,"sync")){ f32_sync_fsinfo(); t_ln(ahci_flush()?"Synced.":"Failed.",C_OK); }
    else if(s_eq(cmd,"pwd")){ char pa[128]; cur_path_str(pa,128); t_ln(pa,C_TEXT); }
    else if(s_eq(cmd,"ls")){ int c=0; if(f32_cwd==f32_root){ t_puts("ext",C_ACCENT); t_puts("/   ",C_ACCENT2); c++; } f32_iter_dir(f32_cwd,ls_cb,&c); if(!c) t_puts("(empty)",C_DIM); t_putc('\n',C_TEXT); }
    else if(s_eq(cmd,"cd")){
        char t[64]; next_w(args,t,64);
        if(s_eq(t,"/ext")||s_starts(t,"/ext/")||(f32_cwd==f32_root&&(s_eq(t,"ext")||s_starts(t,"ext/")))){ if(!ext_cd(s_starts(t,"ext")?"/ext":t)) t_ln("Not found.",C_ERR); else if(s_starts(t,"ext/")) ext_cd(t+4); }
        else if(s_eq(t,"/home/emu")||(f32_cwd==sys_home_clus&&f32_cieq(t,"emu"))){ emu_enter(); t_ln("Entered /home/emu sandbox ('exit' discards).",C_WARN); }
        else if(!*t) f32_cd_path("/home/sasy"); else if(!f32_cd_path(t)) t_ln("Directory not found.",C_ERR);
        draw_header(1); smk_scan_apps(); draw_footer(1);
    } else if(s_eq(cmd,"mkdir")){
        if(sys_is_bin_dir(f32_cwd)){ t_ln("/bin accepts only binaries.",C_ERR); return; }
        char nm[64]; next_w(args,nm,64); if(!*nm||!f32_ensure_dir(f32_cwd,nm)) t_ln("mkdir failed.",C_ERR); else ahci_flush();
    } else if(s_eq(cmd,"touch")){
        if(sys_is_bin_dir(f32_cwd)){ t_ln("/bin accepts only binaries.",C_ERR); return; }
        char nm[64]; next_w(args,nm,64); if(*nm&&!f32_find(f32_cwd,nm,NULL)) f32_create_entry_lfn(f32_cwd,nm,0x20,0,0);
    } else if(s_eq(cmd,"write")||s_eq(cmd,"append")){
        if(sys_is_bin_dir(f32_cwd)){ t_ln("/bin accepts only binaries.",C_ERR); return; }
        char nm[64]; const char *txt=next_w(args,nm,64); uint8_t buf[1024]; uint32_t l=0;
        while(*txt&&l+2<sizeof(buf)){ if(txt[0]=='\\'&&txt[1]=='n'){buf[l++]='\n';txt+=2;} else buf[l++]=(uint8_t)*txt++; } buf[l++]='\n';
        if(!*nm||!f32_write_stream(nm,buf,l,s_eq(cmd,"append"))) t_ln("Write failed.",C_ERR);
    } else if(s_eq(cmd,"cat")){
        char nm[64]; next_w(args,nm,64); f32_meta_t m; if(!f32_find(f32_cwd,nm,&m)||(m.raw[11]&0x10)){ t_ln("File not found.",C_ERR); return; }
        uint32_t sz=rd32(m.raw+28),got=0; if(!sz){ t_ln("(empty)",C_DIM); return; }
        uint8_t *buf=f32_read_alloc(f32_entry_clus(m.raw),sz,&got); if(!buf) return;
        t_puts((char*)buf,C_TEXT); if(got&&buf[got-1]!='\n') t_putc('\n',C_TEXT); kfree(buf);
    } else if(s_eq(cmd,"rm")){
        char nm[64]; next_w(args,nm,64); f32_meta_t m; if(!f32_find(f32_cwd,nm,&m)){ t_ln("Not found.",C_ERR); return; }
        uint32_t ec=f32_entry_clus(m.raw); if((m.raw[11]&0x10)&&ec>=2&&!f32_dir_empty(ec)){ t_ln("Not empty.",C_ERR); return; }
        f32_rm_meta(&m); smk_scan_apps(); draw_footer(1);
    } else if(s_eq(cmd,"cp")){
        char s1[64],s2[64]; next_w(next_w(args,s1,64),s2,64); f32_meta_t m;
        if(!*s1||!*s2||!f32_find(f32_cwd,s1,&m)||(m.raw[11]&0x10)){ t_ln("cp failed.",C_ERR); return; }
        uint32_t got=0; uint8_t *buf=f32_read_alloc(f32_entry_clus(m.raw),rd32(m.raw+28),&got); if(!buf) return;
        if(sys_is_bin_dir(f32_cwd)&&!sys_is_valid_bin_buf(buf,got)){ t_ln("/bin accepts only binaries.",C_ERR); kfree(buf); return; }
        f32_write_stream(s2,buf,got,0); kfree(buf); smk_scan_apps(); draw_footer(1);
    } else if(s_eq(cmd,"mv")){
        char s1[64],s2[64]; next_w(next_w(args,s1,64),s2,64); f32_meta_t m;
        if(!*s1||!*s2||!f32_find(f32_cwd,s1,&m)||f32_find(f32_cwd,s2,NULL)){ t_ln("mv failed.",C_ERR); return; }
        f32_create_entry_lfn(f32_cwd,s2,m.raw[11],f32_entry_clus(m.raw),rd32(m.raw+28));
        for(int i=0;i<m.nslots;i++) if(ahci_read(m.slots[i].lba,f32_sec)){ f32_sec[m.slots[i].off]=0xE5; ahci_write(m.slots[i].lba,f32_sec); }
        smk_scan_apps(); draw_footer(1);
    } else if(s_eq(cmd,"stat")){
        char nm[64],b[24]; next_w(args,nm,64); f32_meta_t m; if(!f32_find(f32_cwd,nm,&m)){ t_ln("Not found.",C_ERR); return; }
        t_puts("Name: ",C_ACCENT2); t_ln(m.name,C_TEXT); t_puts("Size: ",C_ACCENT2); u64_str(rd32(m.raw+28),b); t_puts(b,C_TEXT); t_ln(" bytes",C_DIM);
    } else if(s_eq(cmd,"df")){
        char b[20]; uint32_t fc=f32_free_clusters();
        t_puts("Total: ",C_ACCENT2); u64_str(((uint64_t)f32_totclus*f32_spc*512ULL)>>20,b); t_puts(b,C_TEXT); t_ln(" MB",C_DIM);
        t_puts("Free:  ",C_ACCENT2); u64_str(((uint64_t)fc*f32_spc*512ULL)>>20,b); t_puts(b,C_OK); t_ln(" MB",C_DIM);
    } else if(s_eq(cmd,"hexdump")){
        char nm[64],hb[4]; next_w(args,nm,64); f32_meta_t m; if(!f32_find(f32_cwd,nm,&m)||(m.raw[11]&0x10)){ t_ln("Not found.",C_ERR); return; }
        uint32_t got=0,lim=rd32(m.raw+28)>128?128:rd32(m.raw+28); uint8_t *buf=f32_read_alloc(f32_entry_clus(m.raw),lim,&got); if(!buf) return;
        for(uint32_t i=0;i<got;i+=16){ hex2((uint8_t)i,hb); t_puts(hb,C_ACCENT2); t_puts(": ",C_DIM);
            for(uint32_t j=0;j<16;j++){ if(i+j<got){hex2(buf[i+j],hb);t_puts(hb,C_TEXT);t_putc(' ',C_TEXT);} else t_puts("   ",C_DIM); }
            t_puts("|",C_DIM); for(uint32_t j=0;j<16&&i+j<got;j++) t_putc(buf[i+j]>=32&&buf[i+j]<=126?(char)buf[i+j]:'.',C_OK); t_ln("|",C_DIM);
        } kfree(buf);
    } else if(!cmd_smk_run(cmd)) { t_puts("Unknown command: ",C_ERR); t_ln(cmd,C_TEXT); }
}

static void detect_cpu(void) {
    uint32_t a,b,c,d; cpuid(0,0,&a,&b,&c,&d); memcpy(cpu_vendor,&b,4); memcpy(cpu_vendor+4,&d,4); memcpy(cpu_vendor+8,&c,4); cpu_vendor[12]=0;
    cpuid(0x80000000U,0,&a,&b,&c,&d);
    if(a>=0x80000004U){ uint32_t *o=(uint32_t*)cpu_brand; cpuid(0x80000002U,0,&o[0],&o[1],&o[2],&o[3]); cpuid(0x80000003U,0,&o[4],&o[5],&o[6],&o[7]); cpuid(0x80000004U,0,&o[8],&o[9],&o[10],&o[11]); cpu_brand[48]=0; char *p=cpu_brand; while(*p==' ') p++; if(p!=cpu_brand) memmove(cpu_brand,p,s_len(p)+1); }
    else s_copy(cpu_brand,cpu_vendor,sizeof(cpu_brand));
}

static int in_rect(int mx, int my, int x, int y, int w, int h) { return mx>=x&&my>=y&&mx<x+w&&my<y+h; }
static void dd_pick(int idx) {
    if(idx<0||idx>=dd_cnt){ dd_close(); return; } dd_t sel=dd[idx]; dd_close();
    if(emu_active){ if(sel.is_parent==2) emu_exit(); else emu_cwd=(int16_t)sel.clus; }
    else if(ext_in_root){ if(sel.is_parent==2) { ext_in_root=0; f32_cd_path("/"); } else if(sel.clus>=1000) ext_cd(sel.raw); }
    else if(ext_cur_vol>=0){ if(sel.is_parent==2) ext_cd("/ext"); else if(sel.is_parent==1) ext_cd(".."); else ext_cd(sel.raw); }
    else if(f32_mounted){
        if(sel.clus==0xFFFFFFFFU) ext_cd("/ext");
        else if(sel.is_parent==2) f32_cd_path("/");
        else if(sel.is_parent==1){ if(f32_depth>0){ f32_depth--; f32_cwd=f32_depth?f32_path_clus[f32_depth-1]:f32_root; } }
        else if(sel.clus==sys_emu_clus) emu_enter();
        else { f32_cwd=sel.clus; if(f32_depth<16){ f32_path_clus[f32_depth]=sel.clus; s_copy(f32_path_names[f32_depth],sel.raw,48); f32_depth++; } }
    }
    draw_header(1); smk_scan_apps(); draw_footer(1); t_putc('\n',C_TEXT); print_prompt();
}
static void sb_scroll_by(int d) { int ns=sb_off+d; if(ns<0) ns=0; if(ns>sb_cnt) ns=sb_cnt; if(ns!=sb_off){ sb_off=ns; redraw_term(1); draw_footer(1); } }

static uint8_t prev_btns = 0;
static void handle_mouse(void) {
    int mx,my,dz; uint8_t btns; cpu_cli(); mx=mouse_x; my=mouse_y; btns=mouse_btns; dz=mouse_wheel; mouse_wheel=0; mouse_dirty=0; cpu_sti();
    int ld=btns&1, lp=prev_btns&1, press=ld&&!lp, rel=!ld&&lp; prev_btns=btns;
    if(smk_dock_mouse(mx,my,press)){ if(pill_hov||clk_hov){pill_hov=0;clk_hov=0;draw_header(1);} return; }
    if(wm_mouse_dispatch(mx,my,ld,press,rel,dz)){ if(pill_hov||clk_hov){pill_hov=0;clk_hov=0;draw_header(1);} return; }

    int op=in_rect(mx,my,px_pill,py_pill,pw_pill,ph_pill), oc=in_rect(mx,my,clk_x,clk_y,clk_w,clk_h);
    if(op!=pill_hov||oc!=clk_hov){ pill_hov=op; clk_hov=oc; draw_header(1); }
    if(utc_open){ if(press&&!in_rect(mx,my,utc_x,utc_y,utc_w,utc_h)) utc_close(); }
    else if(dd_open){
        if(dz&&dd_cnt>DD_VIS){ int ns=dd_scr+(dz>0?1:-1); if(ns<0) ns=0; if(ns>dd_cnt-DD_VIS) ns=dd_cnt-DD_VIS; if(ns!=dd_scr){dd_scr=ns;dd_render();} }
        if(in_rect(mx,my,dd_x,dd_y,dd_w,dd_h)){ int nh=dd_scr+(my-(dd_y+6))/DD_RH; if(nh>=0&&nh<dd_cnt){ if(nh!=dd_hov){dd_hov=nh;dd_render();} if(press){dd_pick(nh);gfx_cursor_update(mx,my,CURSOR_ARROW);return;} } }
        else if(press) dd_close();
    } else if(press&&oc){ int h=tz_min/60; char b[8]; utc_buf[0]=0; s_cat(utc_buf,tz_min>=0?"+":"-",16); if(h<0) h=-h; u64_str((uint64_t)h,b); s_cat(utc_buf,b,16); utc_len=(int)s_len(utc_buf); utc_open=1; draw_header(1); utc_render(); }
    else if(press&&op){ dd_build(); dd_open=1; draw_header(1); dd_render(); }
    else {
        int sbx = ww - 16, sby = hdr_h + 6, sbh = wh - hdr_h - ftr_h - 12;
        int ov_sb = (sb_cnt > 0 && mx >= sbx && my >= sby && my < sby + sbh);
        if (sb_drag && ld) {
            int tot = sb_cnt + trows, th = (sbh * trows) / tot; if (th < 22) th = 22;
            int sp = sbh - th; if (sp < 1) sp = 1;
            int pos = my - sby - th / 2; if (pos < 0) pos = 0; if (pos > sp) pos = sp;
            int ns = sb_cnt - (pos * sb_cnt) / sp;
            if (ns != sb_off) { sb_off = ns; redraw_term(1); draw_footer(1); }
            gfx_cursor_update(mx, my, CURSOR_HAND); return;
        }
        if (rel && sb_drag) { sb_drag = 0; draw_term_sb(1); }
        if (ov_sb != sb_hov) { sb_hov = ov_sb; draw_term_sb(1); }
        if (press && ov_sb) {
            sb_drag = 1; int tot = sb_cnt + trows, th = (sbh * trows) / tot; if (th < 22) th = 22;
            int sp = sbh - th; if (sp < 1) sp = 1;
            int pos = my - sby - th / 2; if (pos < 0) pos = 0; if (pos > sp) pos = sp;
            sb_off = sb_cnt - (pos * sb_cnt) / sp;
            redraw_term(1); draw_footer(1); gfx_cursor_update(mx, my, CURSOR_HAND); return;
        }
        if(dz&&in_rect(mx,my,tx,ty,tcols*CW,trows*CH)) sb_scroll_by(dz<0?3:-3);
        int ov_t=in_rect(mx,my,tx,ty,tcols*CW,trows*CH), r=(my-ty)/CH, c=(mx-tx)/CW;
        if(r<0) r=0; if(c<0) c=0; if(r>=trows) r=trows-1; if(c>=tcols) c=tcols-1;
        if(press){ if(ov_t){ sel_clear(); sel_on=1; sel_drag=1; sr0=sr1=r; sc0=sc1=c; render_cell(r,c,1); } else sel_clear(); }
        else if(sel_drag&&ld&&(r!=sr1||c!=sc1)){ int o=sr1; sr1=r; sc1=c; redraw_rows(o,r); }
        else if(rel&&sel_drag){ sel_drag=0; if(sr0==sr1&&sc0==sc1) sel_clear(); }
    }
    gfx_cursor_update(mx,my,(op||oc||(dd_open&&in_rect(mx,my,dd_x,dd_y,dd_w,dd_h)))?CURSOR_HAND:(!dd_open&&!utc_open&&in_rect(mx,my,tx,ty,tcols*CW,trows*CH))?CURSOR_IBEAM:CURSOR_ARROW);
}

static uint8_t mmap_buf[131072];
static uint32_t popcnt32(uint32_t v) { uint32_t n=0; while(v){ n+=v&1U; v>>=1; } return n; }

EFI_STATUS EFIAPI efi_main(EFI_HANDLE img, EFI_SYSTEM_TABLE *stbl) {
    EFI_BOOT_SERVICES *BS=stbl->BootServices; gRT=stbl->RuntimeServices;
    BS->SetWatchdogTimer(0,0,0,NULL);
    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop=NULL;
    EFI_STATUS st=BS->LocateProtocol(&gEfiGopGuid,NULL,(void**)&gop); if(st!=EFI_SUCCESS||!gop||!gop->Mode) return st;
    UINT32 best=gop->Mode->Mode; int bs=-1;
    for(UINT32 m=0;m<gop->Mode->MaxMode;m++){
        EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *i=NULL; UINTN sz=0;
        if(gop->QueryMode(gop,m,&sz,&i)!=EFI_SUCCESS||!i||i->PixelFormat==PixelBltOnly) continue;
        int sc=(i->HorizontalResolution==1280&&i->VerticalResolution==720)?1000:(i->HorizontalResolution==1920&&i->VerticalResolution==1080)?850:200;
        if(i->PixelFormat==PixelBlueGreenRedReserved8BitPerColor) sc+=20; if(sc>bs){bs=sc;best=m;}
    }
    gop->SetMode(gop,best);
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *mi=gop->Mode->Info;
    G.fb=(volatile uint32_t*)(uintptr_t)gop->Mode->FrameBufferBase; G.width=mi->HorizontalResolution; G.height=mi->VerticalResolution;
    G.pitch=mi->PixelsPerScanLine; G.format=mi->PixelFormat;
    mask_info(mi->PixelInformation.RedMask,&G.r_shift,&G.r_bits); mask_info(mi->PixelInformation.GreenMask,&G.g_shift,&G.g_bits); mask_info(mi->PixelInformation.BlueMask,&G.b_shift,&G.b_bits);
    G.bpp=(G.format==PixelBlueGreenRedReserved8BitPerColor||G.format==PixelRedGreenBlueReserved8BitPerColor)?32:popcnt32(mi->PixelInformation.RedMask|mi->PixelInformation.GreenMask|mi->PixelInformation.BlueMask|mi->PixelInformation.ReservedMask);
    if(!G.bpp) G.bpp=32;

    UINTN fbp=((UINTN)G.width*G.height*4+4095)/4096; EFI_PHYSICAL_ADDRESS a1=0,a2=0,a3=0,a4=0,a5=0,a6=0;
    if(BS->AllocatePages(EFI_ALLOCATE_ANY_PAGES,EFI_LOADER_DATA,fbp,&a1)!=EFI_SUCCESS) return 1;
    if(BS->AllocatePages(EFI_ALLOCATE_ANY_PAGES,EFI_LOADER_DATA,fbp,&a2)!=EFI_SUCCESS) return 1;
    if(BS->AllocatePages(EFI_ALLOCATE_ANY_PAGES,EFI_LOADER_DATA,4,&a3)!=EFI_SUCCESS) return 1;
    if(BS->AllocatePages(EFI_ALLOCATE_ANY_PAGES,EFI_LOADER_DATA,18,&a4)!=EFI_SUCCESS) return 1;
    if(BS->AllocatePages(EFI_ALLOCATE_ANY_PAGES,EFI_LOADER_DATA,4096,&a5)!=EFI_SUCCESS) return 1;
    if(BS->AllocatePages(EFI_ALLOCATE_ANY_PAGES,EFI_LOADER_DATA,32,&a6)==EFI_SUCCESS) xhci_dma=(uint8_t*)(uintptr_t)a6;
    G.back=(uint32_t*)(uintptr_t)a1; G.bg=(uint32_t*)(uintptr_t)a2; ahci_dma=(uint8_t*)(uintptr_t)a3; net_dma=(uint8_t*)(uintptr_t)a4;
    kheap_init((void*)(uintptr_t)a5, 4096ULL*4096ULL);

    for(int k=0;k<8;k++){
        UINTN msz=sizeof(mmap_buf),key=0,dsz=0; UINT32 dv=0;
        if(BS->GetMemoryMap(&msz,(EFI_MEMORY_DESCRIPTOR*)mmap_buf,&key,&dsz,&dv)!=EFI_SUCCESS||!dsz) continue;
        uint64_t tp=0,up=0;
        for(UINTN o=0;o+dsz<=msz;o+=dsz){ EFI_MEMORY_DESCRIPTOR *d=(EFI_MEMORY_DESCRIPTOR*)(mmap_buf+o);
            if((d->Type>=EfiLoaderCode&&d->Type<=EfiConventionalMemory)||d->Type==EfiACPIReclaimMemory||d->Type==EfiACPIMemoryNVS||d->Type==EfiPersistentMemory) tp+=d->NumberOfPages;
            if(d->Type==EfiConventionalMemory||d->Type==EfiBootServicesCode||d->Type==EfiBootServicesData) up+=d->NumberOfPages; }
        sys_ram_mb=(tp*4096ULL)>>20; sys_usable_mb=(up*4096ULL)>>20;
        if(BS->ExitBootServices(img,key)==EFI_SUCCESS) break;
    }

    cpu_cli(); hw_panic_cb=sasy_panic_screen; gdt_init(); pic_remap(); idt_init(); pit_init(50);
    ps2_init((int)G.width,(int)G.height); detect_cpu();
    memset(vars,0,sizeof(vars)); var_set("TIME","UTC+0"); var_set("USER","sasy"); var_set("HOST","metal");
    compute_layout(); sb_buf=(cell_t*)kmalloc(sizeof(cell_t)*SB_LINES*MAX_C);
    for(int r=0;r<MAX_R;r++) for(int c=0;c<MAX_C;c++){ grid[r][c].ch=' '; grid[r][c].fg=C_TEXT; }
    cursor_accent=C_ACCENT; cursor_enabled=mouse_present; cpu_sti();

    timer_calibrate_tsc(); ahci_init(); f32_mount_any();
    int sys_port=f32_mounted?ahci_active_port:-1;
    net_init(); xhci_init(); if(usb_mouse_present) cursor_enabled=1;
    if(f32_mounted){ sysfs_init_dirs(); apps_compile_seed("paint",app_paint_sm); apps_compile_seed("monitor",app_monitor_sm); apps_compile_seed("calc",app_calc_sm); ahci_flush(); }
        apps_compile_seed("files",app_files_sm);
        apps_compile_seed("files",app_files_sm);
    ext_init(sys_port);
    smk_scan_apps();

    render_bg(); memcpy(G.back,G.bg,(size_t)G.width*G.height*4);
    draw_header(0); redraw_term(0); draw_footer(0); gfx_blit_all();
    print_banner(); print_prompt();
    if(cursor_enabled) gfx_cursor_update(mouse_x,mouse_y,CURSOR_ARROW);

    int cvis=1; uint64_t lb=0,lh=0; draw_cur(cr,cc,1);
    for(;;){
        xhci_poll();
        if(mouse_dirty) handle_mouse();
        smk_tick_all();
        srv_tick();
        srv_tick();
        uint16_t k=0; int hk=0;
        while(kbd_pop(&k)){
            hk=1;
            if(k==KEY_ALT_TAB){ wm_alt_tab(); continue; }
            if(focused_win>=0&&wins[focused_win].active&&!wins[focused_win].min){ wm_key_dispatch(k); continue; }
            if(k==KEY_PGUP){ sb_scroll_by(8); continue; }
            if(k==KEY_PGDN){ sb_scroll_by(-8); continue; }
            if(utc_open){
                if(k==27){ utc_close(); continue; }
                if(k=='\n'||k=='\r'){ int off=0; if(parse_tz(utc_buf,&off)){ tz_min=off; char ntv[24]; fmt_tz_var(off,ntv); var_set("TIME",ntv); set_status(ntv); } utc_close(); continue; }
                if(k=='\b'&&utc_len>0){ utc_buf[--utc_len]=0; utc_render(); continue; }
                if(utc_len<6&&((k>='0'&&k<='9')||k=='+'||k=='-'||k==':')){ utc_buf[utc_len++]=(char)k; utc_buf[utc_len]=0; utc_render(); continue; }
                continue;
            }
            if(dd_open){
                if(k==27){ dd_close(); continue; }
                if(k==KEY_UP){ dd_hov=dd_hov>0?dd_hov-1:dd_cnt-1; if(dd_hov<dd_scr) dd_scr=dd_hov; if(dd_hov>=dd_scr+DD_VIS) dd_scr=dd_hov-DD_VIS+1; dd_render(); continue; }
                if(k==KEY_DOWN){ dd_hov=dd_hov+1<dd_cnt?dd_hov+1:0; if(dd_hov<dd_scr) dd_scr=dd_hov; if(dd_hov>=dd_scr+DD_VIS) dd_scr=dd_hov-DD_VIS+1; dd_render(); continue; }
                if(k=='\n'||k=='\r'){ if(dd_hov>=0) dd_pick(dd_hov); else dd_close(); continue; }
                dd_close();
            }
            if(sb_off>0){ sb_off=0; redraw_term(1); draw_footer(1); }
            draw_cur(cr,cc,0);
            if(k==KEY_CTRL_C){ if(sel_on) copy_sel(); else { t_ln("^C",C_DIM); print_prompt(); } }
            else if(k==KEY_CTRL_V) paste_clip();
            else if(k==KEY_CTRL_L){ term_clear(); print_prompt(); }
            else if(k=='\n'||k=='\r'){
                ibuf[ilen]=0; int eo=pc+ilen; cr=pr+eo/tcols; cc=eo%tcols; if(cr>=trows) cr=trows-1; t_putc('\n',C_TEXT);
                if(ilen>0){ if(hcnt<HIST_MAX) s_copy(hist[hcnt++],ibuf,IN_MAX); else { for(int i=1;i<HIST_MAX;i++) s_copy(hist[i-1],hist[i],IN_MAX); s_copy(hist[HIST_MAX-1],ibuf,IN_MAX); } hidx=hcnt; cmd_exec(ibuf); }
                print_prompt();
            } else if(k=='\b'&&ipos>0){ for(int i=ipos-1;i<ilen-1;i++) ibuf[i]=ibuf[i+1]; ilen--; ipos--; ibuf[ilen]=0; redraw_input(); }
            else if(k==KEY_DEL&&ipos<ilen){ for(int i=ipos;i<ilen-1;i++) ibuf[i]=ibuf[i+1]; ilen--; ibuf[ilen]=0; redraw_input(); }
            else if(k==KEY_LEFT&&ipos>0){ ipos--; redraw_input(); } else if(k==KEY_RIGHT&&ipos<ilen){ ipos++; redraw_input(); }
            else if(k==KEY_HOME){ ipos=0; redraw_input(); } else if(k==KEY_END){ ipos=ilen; redraw_input(); }
            else if(k==KEY_UP&&hcnt>0&&hidx>0){ s_copy(ibuf,hist[--hidx],IN_MAX); ilen=ipos=(int)s_len(ibuf); redraw_input(); }
            else if(k==KEY_DOWN&&hidx<hcnt){ hidx++; if(hidx==hcnt) ibuf[0]=0; else s_copy(ibuf,hist[hidx],IN_MAX); ilen=ipos=(int)s_len(ibuf); redraw_input(); }
            else if(k>=32&&k<=126&&ilen+1<IN_MAX&&pc+ilen+1<tcols){ for(int i=ilen;i>ipos;i--) ibuf[i]=ibuf[i-1]; ibuf[ipos++]=(char)k; ilen++; ibuf[ilen]=0; redraw_input(); }
            cvis=1; lb=sasy_ticks; draw_cur(cr,cc,1);
        }
        if(utc_open&&sasy_ticks-lb>=25){ lb=sasy_ticks; utc_render(); }
        else if(!hk&&sasy_ticks-lb>=25){ lb=sasy_ticks; cvis^=1; draw_cur(cr,cc,cvis); }
        if(sasy_ticks-lh>=50){ lh=sasy_ticks; draw_header(1); if(st_msg[0]&&sasy_ticks>=st_until){ st_msg[0]=0; draw_footer(1); } }
        cpu_hlt();
    }
}
