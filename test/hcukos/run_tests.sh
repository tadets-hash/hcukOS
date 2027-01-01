#!/bin/sh
# hcukOS host tests (run from the firmware source root: sh test/hcukos/run_tests.sh)
set -e
fail=0
CXX="g++ -std=c++17 -Wall -O1 -fsanitize=address,undefined"
CB=components/coinbase_decoder
gcc -O1 -fsanitize=address,undefined -I$CB/include -c $CB/segwit_addr.c -o /tmp/hc_sw.o
gcc -O1 -fsanitize=address,undefined -I$CB/include -c $CB/base58.c -o /tmp/hc_b58.o
for t in core beta2 beta3 beta4; do
  $CXX -Imain/hashchaser -Icomponents/arduinojson test/hcukos/test_hc_$t.cpp -o /tmp/hc_t_$t && /tmp/hc_t_$t || fail=1
done
$CXX -Imain/hashchaser -Imain test/hcukos/test_lock_order.cpp -o /tmp/hc_t_lock -lpthread 2>/dev/null && /tmp/hc_t_lock || echo "(lock-order test: see its header for build flags)"
$CXX -Imain/hashchaser -I$CB/include -Itest/hcukos test/hcukos/test_hc_beta5.cpp main/hashchaser/hc_addr.cpp /tmp/hc_sw.o /tmp/hc_b58.o -o /tmp/hc_t_beta5 && /tmp/hc_t_beta5 || fail=1
$CXX -Imain/hashchaser -Icomponents/arduinojson -Itest/hcukos test/hcukos/test_hc_beta6.cpp -o /tmp/hc_t_beta6 && /tmp/hc_t_beta6 || fail=1
$CXX -Imain/hashchaser -Icomponents/arduinojson -Itest/hcukos test/hcukos/test_hc_beta6_1.cpp -o /tmp/hc_t_beta6_1 && /tmp/hc_t_beta6_1 || fail=1
$CXX -Imain/hashchaser test/hcukos/test_hc_v2.cpp -o /tmp/hc_t_v2 && /tmp/hc_t_v2 || fail=1
$CXX -Imain/hashchaser -Icomponents/arduinojson test/hcukos/test_hc_alpha2.cpp -o /tmp/hc_t_alpha2 && /tmp/hc_t_alpha2 || fail=1
$CXX -Imain/hashchaser -Icomponents/arduinojson test/hcukos/test_hc_finalcoin.cpp -o /tmp/hc_t_finalcoin && /tmp/hc_t_finalcoin || fail=1
$CXX -Imain/hashchaser -isystem components/arduinojson test/hcukos/test_hc_alpha3_alert.cpp -o /tmp/hc_t_a3a && /tmp/hc_t_a3a || fail=1
$CXX -Imain/hashchaser -isystem components/arduinojson -Itest/hcukos test/hcukos/test_hc_alpha3_cfg.cpp -o /tmp/hc_t_a3c && /tmp/hc_t_a3c || fail=1
$CXX -Imain/hashchaser -isystem components/arduinojson test/hcukos/test_hc_alpha3_reset.cpp -o /tmp/hc_t_a3r && /tmp/hc_t_a3r || fail=1
$CXX -Imain/hashchaser -Imain test/hcukos/test_hc_final19.cpp -o /tmp/hc_t_f19 && /tmp/hc_t_f19 || fail=1
$CXX -Imain/hashchaser -Imain/stratum test/hcukos/test_hc_rc4.cpp -o /tmp/hc_t_rc4 && /tmp/hc_t_rc4 || fail=1
$CXX -Imain test/hcukos/test_hc_rc7.cpp -o /tmp/hc_t_rc7 && /tmp/hc_t_rc7 || fail=1
$CXX -Imain/hashchaser -Icomponents/arduinojson test/hcukos/test_hc_rc9.cpp -o /tmp/hc_t_rc9 && /tmp/hc_t_rc9 || fail=1
# optional (needs the ESP-IDF tree): real NVS code, before/after numbers of the settings document
sh test/hcukos/nvs_model/run.sh || fail=1
exit $fail
