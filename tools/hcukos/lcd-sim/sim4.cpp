// hcukOS beta4 LCD host preview (real hc_screens.cpp + firmware LVGL 8.3)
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
  lv_mem_monitor_t m0; lv_mem_monitor(&m0);
  static HcScreens hs; if(!hs.init()){printf("init failed\n");return 1;}
  lv_mem_monitor_t m1; lv_mem_monitor(&m1);
  printf("LVGL heap used by the hcukOS screens: %u bytes\n",(unsigned)((m0.free_size)-(m1.free_size)));
  static HcLcdData d;
  d.hashGh=4812; d.asicT=61; d.vrT=54; d.fanPct=62; d.fanRpm=5480; d.powerW=82.4f; d.freq=600; d.mv=1150;
  strcpy(d.ip,"192.168.1.87"); strcpy(d.sched,"Day saver"); strcpy(d.clock,"22:14"); d.hcActive=true;
  d.nPools=6;
  pool(d.pools[0],1,hc::ST_ONLINE,350,false,1684,"Ocean");
  pool(d.pools[1],2,hc::ST_ON_BACKUP,200,true,962,"Braiins");
  pool(d.pools[2],3,hc::ST_ONLINE,170,false,818,"public-pool.io");
  pool(d.pools[3],4,hc::ST_ONLINE,150,false,722,"CKPool EU");
  pool(d.pools[4],5,hc::ST_REDISTRIBUTED,0,false,0,"solo.ckpool.org");
  pool(d.pools[5],6,hc::ST_ONLINE,130,false,626,"Kano");
  d.accepted=18342; d.rejected=12; strcpy(d.bestSession,"4.21G"); strcpy(d.uptime,"3d 4h 12m");
  double diffs[5]={2.1e8,1.8e9,6.4e9,41.7e9,812e9}; uint32_t ts[5]={1795600000,1795300000,1794000000,1780000000,1770000000};
  for(int i=0;i<5;i++){d.best.diff[i]=diffs[i];d.best.ts[i]=ts[i];d.best.slot[i]=i%2;}
  const char*bn[5]={"Ocean","Braiins","Ocean","Braiins","Ocean"}; for(int i=0;i<5;i++) strcpy(d.bestPoolName[i],bn[i]);
  hs.update(d);
  render(hs.home,"b4-home-6pools.ppm"); render(hs.pools,"b4-pools-6.ppm"); render(hs.temps,"b4-temps.ppm"); render(hs.best,"b4-best.ppm");
  // uploaded image: logo tile thumbnail + full-screen image screen
  static uint8_t raw[320*170*2], th[100*53*2];
  FILE*f=fopen("splash-test.raw","rb"); if(f){fread(raw,1,sizeof raw,f); fclose(f);}
  thumb(raw,th);
  static lv_img_dsc_t big, sm;
  memset(&big,0,sizeof big); big.header.w=320; big.header.h=170; big.header.cf=LV_IMG_CF_TRUE_COLOR; big.data_size=sizeof raw; big.data=raw;
  memset(&sm,0,sizeof sm); sm.header.w=100; sm.header.h=53; sm.header.cf=LV_IMG_CF_TRUE_COLOR; sm.data_size=sizeof th; sm.data=th;
  hs.setLogo(&sm); hs.setSplash(&big);
  render(hs.home,"b4-home-logo-thumb.ppm"); render(hs.splash,"b4-splash-image.ppm");
  hs.setLogo(nullptr);
  // 3 pools, no schedule
  strcpy(d.sched,""); d.nPools=3;
  pool(d.pools[0],1,hc::ST_ONLINE,500,false,2406,"Ocean");
  pool(d.pools[1],2,hc::ST_ONLINE,300,false,1444,"Braiins");
  pool(d.pools[2],3,hc::ST_OFFLINE,200,false,962,"public-pool.io");
  hs.update(d); render(hs.home,"b4-home-3pools.ppm");
  // stock single pool, safe mode
  d=HcLcdData(); d.hashGh=4700; d.asicT=60; d.vrT=50; d.nPools=1; d.safeMode=true; strcpy(d.clock,"09:41");
  pool(d.pools[0],1,hc::ST_ONLINE,1000,false,4700,"public-pool.io"); strcpy(d.ip,"192.168.1.87");
  hs.update(d); render(hs.home,"b4-home-stock-safe.ppm"); render(hs.pools,"b4-pools-stock.ppm"); render(hs.best,"b4-best-empty.ppm");
  return 0;
}
