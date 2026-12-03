#include "lvgl.h"
#include <stdio.h>
void dbgdump(lv_obj_t*o,int depth){
  lv_obj_update_layout(o);
  for(uint32_t i=0;i<lv_obj_get_child_cnt(o);i++){lv_obj_t*c=lv_obj_get_child(o,i);
    printf("%*s w=%d h=%d x=%d y=%d %s\n",depth*2,"",(int)lv_obj_get_width(c),(int)lv_obj_get_height(c),(int)lv_obj_get_x(c),(int)lv_obj_get_y(c), lv_obj_check_type(c,&lv_label_class)?lv_label_get_text(c):"");
    dbgdump(c,depth+1);}
}
