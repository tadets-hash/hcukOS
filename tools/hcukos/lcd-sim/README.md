# hcukOS LCD host simulator (beta4)
Renders the hcukOS LVGL screens (main/displays/hc_screens.cpp) on a PC to PPM files, with the firmware's
LVGL 8 from managed_components and the hcfonts/hcassets C files. Build from a copy of this folder next to src/:
```
L=../src/managed_components/lvgl__lvgl; M=../src/main
# compile LVGL sources + fonts/assets to obj/*.o once (any C compiler, -DLV_CONF_INCLUDE_SIMPLE -I. -I$L)
g++ -std=gnu++17 -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE -I. -Istub -I$L -I$L/src -I$M \
    -I../src/components/arduinojson sim4.cpp $M/displays/hc_screens.cpp suffix.cpp obj/*.o -o sim4 && ./sim4
```
splash-test.raw = the HashChaserUK banner as 320x170 RGB565-BE (the same format as a web upload).

alpha.4: `sim8.cpp` renders the boot hold (splash + status line, same LVGL calls as `DisplayDriver::hcHoldBegin()`):
`gcc -c ... ../src/main/displays/images/ui_font_OpenSansBold13.c -o font13.o` then link `sim8.cpp font13.o obj/*.o`.
