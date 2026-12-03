// hcukOS beta5 LCD host preview (alerts) (real hc_screens.cpp + firmware LVGL 8.3)
#include "lvgl.h"
#include "displays/hc_screens.h"
#include "hashchaser/hc_core.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static lv_color_t fb[320*170];
static void flush(lv_disp_drv_t *drv, const lv_area_t *a, lv_color_t *c){
  for(int y=a->y1;y<=a->y2;y++) for(int x=a->x1;x<=a->x2;x++) fb[y*320+x]=*c++;
  lv_disp_flush_ready(drv);
}
static void save(const char *fn){
  FILE*f=fopen(fn,"wb"); fprintf(f,"P6\n320 170\n255\n");
  for(int i=0;i<320*170;i++){uint16_t v=fb[i].full; v=(uint16_t)((v>>8)|(v<<8)); unsigned char r=((v>>11)&31)*255/31,g=((v>>5)&63)*255/63,b=(v&31)*255/31; fputc(r,f);fputc(g,f);fputc(b,f);}
  fclose(f);
}
static void render(lv_obj_t *s,const char*fn){ lv_scr_load(s); lv_obj_invalidate(s); for(int i=0;i<5;i++){lv_tick_inc(50); lv_timer_handler();} lv_refr_now(NULL); save(fn);}
static void pool(HcLcdPool&p,int n,int st,int eff,bool bk,float gh,const char*nm){p.pool=n;p.status=st;p.effPermille=eff;p.onBackup=bk;p.gh=gh;snprintf(p.name,sizeof p.name,"%s",nm);}
// same box filter as hc_splash.cpp makeThumb()
static void thumb(const uint8_t *src, uint8_t *dst){
  const int TW=100,TH=53,W=320,H=170;
  for(int ty=0;ty<TH;ty++){int y0=ty*H/TH,y1=(ty+1)*H/TH; if(y1<=y0)y1=y0+1;
    for(int tx=0;tx<TW;tx++){int x0=tx*W/TW,x1=(tx+1)*W/TW; if(x1<=x0)x1=x0+1; unsigned r=0,g=0,b=0,n=0;
      for(int y=y0;y<y1;y++){const uint8_t*p=src+((size_t)y*W+x0)*2; for(int x=x0;x<x1;x++,p+=2){uint16_t v=(p[0]<<8)|p[1]; r+=v>>11; g+=(v>>5)&63; b+=v&31; n++;}}
      uint16_t v=((r/n)<<11)|((g/n)<<5)|(b/n); uint8_t*q=dst+((size_t)ty*TW+tx)*2; q[0]=v>>8; q[1]=v&255;}}
}
int main(){
  lv_init();
  static lv_disp_draw_buf_t db; static lv_color_t buf[320*170]; lv_disp_draw_buf_init(&db,buf,NULL,320*170);
  static lv_disp_drv_t dd; lv_disp_drv_init(&dd); dd.hor_res=320; dd.ver_res=170; dd.flush_cb=flush; dd.draw_buf=&db; lv_disp_drv_register(&dd);
  static HcScreens hs; if(!hs.init()){printf("init failed\n");return 1;}
  static HcLcdData d;
  d.hashGh=4812; d.asicT=61; d.vrT=54; d.fanPct=62; d.fanRpm=5480; d.powerW=82.4f; d.freq=600; d.mv=1150;
  strcpy(d.ip,"192.168.50.250"); strcpy(d.sched,"Night turbo"); strcpy(d.clock,"22:14"); d.hcActive=true; d.nPools=3;
  pool(d.pools[0],1,hc::ST_ONLINE,500,false,2406,"Ocean");
  pool(d.pools[1],2,hc::ST_ONLINE,300,false,1444,"Braiins");
  pool(d.pools[2],3,hc::ST_ONLINE,200,false,962,"solohash");
  d.accepted=18342; d.rejected=12; strcpy(d.bestSession,"4.21G"); strcpy(d.uptime,"3d 4h 12m");
  hs.update(d);
  lv_mem_monitor_t m0; lv_mem_monitor(&m0);
  hc::AlertLcd a; memset(&a,0,sizeof a);
  a.seq=1; a.type=hc::ALERT_POSSIBLE_BLOCK; a.diff=162.4e12; a.other=148.1e12; strcpy(a.pool,"solohash"); strcpy(a.worker,"Trapezium A");
  strcpy(a.coin,"BTC"); strcpy(a.clock,"22:14"); a.uptimeS=3*86400+4*3600+12*60;
  if(!hs.showAlert(a,"22:14")){printf("showAlert failed\n");return 1;}
  lv_mem_monitor_t m1; lv_mem_monitor(&m1);
  printf("LVGL heap used by the alert overlay: %u bytes\n",(unsigned)(m0.free_size-m1.free_size));

  render(hs.home,"b5-lcd-possible-block.ppm");
  hs.hideAlert();
  a.seq=2; a.type=hc::ALERT_BEST_ALL; a.diff=101e6; a.other=87.4e6; hs.showAlert(a,"22:14"); render(hs.home,"b5-lcd-new-best.ppm"); hs.hideAlert();
  a.seq=3; a.type=hc::ALERT_BEST_24H; a.diff=12.6e9; a.other=9.48e9; strcpy(a.worker,"a-very-long-worker-name-xx"); strcpy(a.pool,"public-pool.io solo EU");
  hs.showAlert(a,"22:14"); render(hs.home,"b5-lcd-new-best-24h.ppm"); hs.hideAlert();
  a.seq=4; a.type=hc::ALERT_TEST; a.diff=0; a.other=0; strcpy(a.pool,"Ocean"); strcpy(a.worker,"test");
  hs.showAlert(a,"22:14"); render(hs.home,"b5-lcd-test.ppm"); hs.hideAlert();
  lv_mem_monitor_t m2; lv_mem_monitor(&m2);
  printf("after hide: leak %d bytes\n",(int)(m0.free_size-m2.free_size));
  render(hs.home,"b5-home-after.ppm");
  for(int k=0;k<300;k++){ a.seq=10+k; a.type=(k%2)?hc::ALERT_BEST_ALL:hc::ALERT_POSSIBLE_BLOCK; hs.showAlert(a,"22:14"); lv_tick_inc(50); lv_timer_handler(); hs.hideAlert(); lv_tick_inc(50); lv_timer_handler(); }
  lv_mem_monitor_t m3; lv_mem_monitor(&m3);
  printf("after 300 show/hide cycles: %d bytes below the start (frag %u%%)\n",(int)(m0.free_size-m3.free_size),(unsigned)m3.frag_pct);
  return 0;
}
