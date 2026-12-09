// hcukOS v2.0.0-alpha.4 LCD host preview: boot hold (splash + status line), same LVGL calls as
// DisplayDriver::hcHoldBegin() / hcHoldService() in main/displays/displayDriver.cpp
#include "lvgl.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
LV_FONT_DECLARE(ui_font_OpenSansBold13);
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
int main(){
  lv_init();
  static lv_disp_draw_buf_t db; static lv_color_t buf[320*170]; lv_disp_draw_buf_init(&db,buf,NULL,320*170);
  static lv_disp_drv_t dd; lv_disp_drv_init(&dd); dd.hor_res=320; dd.ver_res=170; dd.flush_cb=flush; dd.draw_buf=&db; lv_disp_drv_register(&dd);
  static uint8_t img[320*170*2]; FILE*f=fopen("splash-test.raw","rb"); if(!f||fread(img,1,sizeof img,f)!=sizeof img){printf("no splash-test.raw\n");return 1;} fclose(f);
  static lv_img_dsc_t dsc; memset(&dsc,0,sizeof dsc); dsc.header.cf=LV_IMG_CF_TRUE_COLOR; dsc.header.w=320; dsc.header.h=170; dsc.data_size=sizeof img; dsc.data=img;
  lv_obj_t *scr=lv_obj_create(NULL); lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t *im=lv_img_create(scr); lv_img_set_src(im,&dsc); lv_obj_set_align(im,LV_ALIGN_CENTER);
  // --- copy of hcHoldBegin()
  lv_obj_t *l = lv_label_create(scr);
  lv_obj_set_style_text_font(l, &ui_font_OpenSansBold13, LV_PART_MAIN);
  lv_obj_set_style_text_color(l, lv_color_hex(0xF2F2F2), LV_PART_MAIN);
  lv_obj_set_style_bg_color(l, lv_color_hex(0x000000), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(l, 170, LV_PART_MAIN);
  lv_obj_set_style_radius(l, 8, LV_PART_MAIN);
  lv_obj_set_style_pad_hor(l, 8, LV_PART_MAIN);
  lv_obj_set_style_pad_ver(l, 2, LV_PART_MAIN);
  lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
  lv_obj_set_style_max_width(l, 300, LV_PART_MAIN);
  lv_label_set_text(l, "Starting...");
  lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -4);
  const char *st[][2] = {{"Connecting to WiFi...","a4-boot-1-wifi.ppm"},
    {"WiFi 192.168.50.250  Starting miner...","a4-boot-2-miner.ppm"},
    {"WiFi 192.168.50.250  Connecting to pools...","a4-boot-3-pools.ppm"},
    {"Loading hcukOS screens...","a4-boot-4-loading.ppm"}};
  for (auto &s : st) { lv_label_set_text(l, s[0]); render(scr, s[1]); }
  printf("ok\n");
  return 0;
}
