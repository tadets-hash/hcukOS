# hcukOS

hcukOS is a modified version of NerdOS / ESP-Miner-NerdQAxePlus by shufps and contributors
(https://github.com/shufps/ESP-Miner-NerdQAxePlus), licensed under the GNU GPL v3. See CHANGES.md for the
modifications (all marked with "hcukOS"/"HashChaser" comments; new code lives in main/hashchaser/,
main/stratum/stratum_manager_hc.*, main/http_server/handler_hc.*, and axe-os/src/app/pages/hcukos/).

Build (native ESP-IDF v5.3.6 or the upstream Docker image): `export BOARD=NERDQX; idf.py set-target esp32s3; idf.py build`.
Unit tests: `g++ -std=c++17 -Imain/hashchaser test/hcukos/test_hc_core.cpp -o t && ./t`.
