# hcukOS LCD host preview

Renders the real `main/displays/hc_screens.cpp` with the firmware's LVGL 8.3 on the host
(320x170, RGB565 byte-swapped exactly like the device: `CONFIG_LV_COLOR_16_SWAP=y`).

    L=../../../managed_components/lvgl__lvgl; M=../../../main
    for f in $(find $L/src -name '*.c') $M/displays/hcfonts/*.c $M/displays/hcassets/hc_img_logo.c; do
      gcc -O1 -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE -I. -I$L -I$L/src -c $f -o obj/$(echo $f | md5sum | cut -c1-12).o; done
    # suffix.cpp = suffixString() copied out of main/utils.cpp (+ #include <math.h>)
    g++ -std=gnu++17 -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE -I. -Istub -I$L -I$L/src -I$M \
        -I../../../components/arduinojson sim.cpp $M/displays/hc_screens.cpp suffix.cpp obj/*.o -o sim && ./sim

Writes home/pools/temps/best (+ percentage-mode and stock-fallback variants) as PPM files.
