#include "lvgl.h"
#include "displays/hc_screens.h"
#include "hashchaser/hc_core.h"
#include "hashchaser/hc_config.h"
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
static void pool(HcLcdPool&p,int n,int role,int st,int eff,bool bk,float gh,const char*nm){p.pool=n;p.role=role;p.status=st;p.effPermille=eff;p.onBackup=bk;p.gh=gh;snprintf(p.name,sizeof p.name,"%s",nm);}
int main(int argc,char**argv){
  lv_init();
  static lv_disp_draw_buf_t db; static lv_color_t buf[320*170]; lv_disp_draw_buf_init(&db,buf,NULL,320*170);
  static lv_disp_drv_t dd; lv_disp_drv_init(&dd); dd.hor_res=320; dd.ver_res=170; dd.flush_cb=flush; dd.draw_buf=&db; lv_disp_drv_register(&dd);
  static HcScreens hs; hs.init();
  static HcLcdData d;
  d.hashGh=4812; d.asicT=61; d.vrT=54; d.fanPct=62; d.fanRpm=5480; d.powerW=82.4f; d.freq=600; d.mv=1150;
  strcpy(d.ip,"192.168.1.87"); strcpy(d.sched,"Day saver"); d.hcActive=true; d.mode=hc::MODE_LOCKED; d.lockGh=3000;
  d.nPools=2; pool(d.pools[0],1,1,hc::ST_ONLINE,623,false,3000,"Ocean"); pool(d.pools[1],2,2,hc::ST_ONLINE,377,false,1812,"Braiins");
  d.accepted=18342; d.rejected=12; strcpy(d.bestSession,"4.21G"); strcpy(d.uptime,"3d 4h 12m");
  double diffs[5]={2.1e8,1.8e9,6.4e9,41.7e9,812e9}; uint32_t ts[5]={1795600000,1795300000,1794000000,1780000000,1770000000};
  for(int i=0;i<5;i++){d.best.diff[i]=diffs[i];d.best.ts[i]=ts[i];d.best.slot[i]=i%2;}
  const char*bn[5]={"Ocean","Braiins","Ocean","Braiins","Ocean"}; for(int i=0;i<5;i++) strcpy(d.bestPoolName[i],bn[i]);
  hs.update(d);
  render(hs.home,"home.ppm"); render(hs.pools,"pools.ppm"); render(hs.temps,"temps.ppm"); render(hs.best,"best.ppm");
  // percentage mode 4 pools with backup/redistribution
  strcpy(d.sched,""); d.mode=hc::MODE_PERCENT; d.nPools=4;
  pool(d.pools[0],1,3,hc::ST_ONLINE,450,false,2165,"Ocean");
  pool(d.pools[1],2,3,hc::ST_ON_BACKUP,250,true,1203,"Braiins");
  pool(d.pools[2],3,3,hc::ST_ONLINE,300,false,1444,"public-pool.io");
  pool(d.pools[3],5,3,hc::ST_REDISTRIBUTED,0,false,0,"solo.ckpool.org");
  hs.update(d);
  render(hs.home,"home-pct.ppm"); render(hs.pools,"pools-pct.ppm");
  // stock fallback
  d=HcLcdData(); d.hashGh=4700; d.asicT=60; d.vrT=50; d.mode=-1; d.nPools=1; pool(d.pools[0],1,4,hc::ST_ONLINE,1000,false,4700,"public-pool.io"); strcpy(d.ip,"192.168.1.87");
  hs.update(d); render(hs.home,"home-stock.ppm"); render(hs.pools,"pools-stock.ppm"); render(hs.best,"best-empty.ppm");
  return 0;
}
