# hcukOS

hcukOS is a modified version of NerdOS / ESP-Miner-NerdQAxePlus by shufps and contributors
(https://github.com/shufps/ESP-Miner-NerdQAxePlus), licensed under the GNU GPL v3. See CHANGES.md for the
modifications (all marked with "hcukOS"/"HashChaser" comments; new code lives in main/hashchaser/,
main/stratum/stratum_manager_hc.*, main/http_server/handler_hc.*, and axe-os/src/app/pages/hcukos/).

Build (native ESP-IDF v5.3.6 or the upstream Docker image): `export BOARD=NERDQX` (or `NERDQAXEPLUS2` for the NerdQAxe++), then `idf.py set-target esp32s3; idf.py build`
(build the web UI first: `cd main/http_server/axe-os && npm ci && npm run build`).
All unit tests at once: `sh test/hcukos/run_tests.sh`.
Unit tests (from test/hcukos):
- `g++ -std=c++17 -I../../main/hashchaser test_hc_core.cpp -o t1 && ./t1`
- `g++ -std=c++17 -I../../main/hashchaser test_hc_beta2.cpp -o t2 && ./t2`
- `g++ -std=c++17 -I../../main/hashchaser -I../../components/arduinojson test_hc_beta3.cpp -o t3 && ./t3`
- `g++ -std=c++17 -pthread -I../../main/hashchaser test_lock_order.cpp -o t4 && ./t4`
- `g++ -std=c++17 -I../../main/hashchaser -I../../main -I../../components/arduinojson test_hc_beta4.cpp -o t5 && ./t5`
