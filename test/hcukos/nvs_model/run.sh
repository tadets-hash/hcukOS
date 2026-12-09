#!/bin/sh
# optional guarded test: needs the ESP-IDF tree (nvs_flash host test sources). Skips when it is not present.
# usage: sh test/hcukos/nvs_model/run.sh   (from the source root)
set -e
SRC=$(pwd)
T=${IDF_PATH:-/workspace/nerdqx-fw/toolchain/esp-idf}/components/nvs_flash
[ -d "$T/test_nvs_host" ] || { echo "nvs_model: ESP-IDF nvs_flash host sources not found - skipped"; exit 0; }
W=${NVS_MODEL_WORK:-/tmp/nvs-model}; mkdir -p $W; cp $SRC/test/hcukos/nvs_model/sdkconfig.h $W/; cd $W
INC="-I. -I$T/private_include -I$T/include -I$T/src -I$T/../esp_rom/include -I$T/../esp_rom/include/linux -I$T/../log/include -I$T/test_nvs_host -I$T/../esp_common/include -I$T/../esp32/include -I$T/../spi_flash/include -I$T/../esp_partition/include -I$T/../hal/include -I$T/../xtensa/include -I$T/../soc/linux/include -I$T/../../tools/catch"
D="-DLINUX_TARGET -DLINUX_HOST_LEGACY_TEST"
[ -f crc.o ] || gcc -c $D $INC $T/../esp_rom/linux/esp_rom_crc.c -o crc.o
if [ ! -f lib.a ]; then
 for f in nvs_types nvs_api nvs_page nvs_pagemanager nvs_storage nvs_item_hash_list nvs_handle_simple nvs_handle_locked nvs_partition_manager nvs_partition nvs_cxx_api nvs_platform; do g++ -std=c++17 -O1 -c $D $INC $T/src/$f.cpp -o $f.o; done
 g++ -std=c++17 -O1 -c $D $INC $T/test_nvs_host/spi_flash_emulation.cpp -o emu.o
 g++ -std=c++17 -O1 -c $D $INC $T/test_nvs_host/main.cpp -o main.o
 ar rcs lib.a nvs_*.o emu.o main.o crc.o
fi
g++ -std=c++17 -O1 $D $INC -isystem $SRC/components/arduinojson -I$SRC/main/hashchaser -I$SRC/test/hcukos $SRC/test/hcukos/nvs_model/nvs_model.cpp lib.a -o nvs_model
./nvs_model
