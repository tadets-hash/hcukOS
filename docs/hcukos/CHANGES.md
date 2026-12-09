# hcukOS v2.0.0-alpha.2: changes

Branch `hashchaser-v2.0.0-alpha.1` on top of v2.0.0-alpha.1 (the alpha.1 notes are in `CHANGES-v2.0.0-alpha.1.md`).
Version string `hcukOS v2.0.0-alpha.2`. Targets: NerdQX and NerdQAxe++ (`BOARD=NERDQAXEPLUS2`, still untested on hardware).
Flash layout is unchanged from alpha.1: a web update from alpha.1 keeps every setting and all best-share history.

Reported on alpha.1 after switching Tabit from DGB to AUR: the ticker stayed DGB (LCD, coinbase card, best shares), the LCD
"session best" equalled the all-time best after a reboot, pool cards P1–P6 had no ticker, the simulated block alert said DGB.

## Root causes and fixes
1. **Ticker did not follow the connected pool.**
   - `coinRefresh()` read the *saved slot configuration* instead of the live connection, so after a pool/backup/failover switch it
     kept using the old host. It now reads the live host and user of every connection each ~5 s and clears the stored block
     template as soon as the connection changes (`coinConnChanged`).
   - A stale pool *name* ("DGB solo") beat the wallet address. Order is now: manual override > name/host label (only while the
     live host is the slot's own host) > **wallet address prefix wins over a conflicting label** > chain data.
   - The chain heuristic treated any height ≥ 3 000 000 as DGB; AUR is at ≈ 5.98 M. DGB now needs ≥ 15 M (it is ≈ 25 M) and a new
     AUR rule (height within ±4 % of the expected AUR height for today's date, reward 50 M – 100 G units) is checked first.
   - Best-share records, top shares, blocks found, CSV rows and alerts read the coin **live when the share is found**
     (alpha.1 used a copy refreshed every ~10 s). Records already saved as DGB while you were mining AUR keep that tag
     (there is no re-tag feature; they are only labels). A share found within ~5 s of a pool switch can still carry the old tag.
2. **Block alert / Simulate block alert showed the wrong coin.** The simulation was hard-wired to connection 1 and the real
   alert took the coin when the alert was displayed. The simulation now runs on the connection that carries the most hashrate
   (the coin you are mining), and every alert stores the live ticker at the moment it is raised.
3. **Session best equalled all-time after a reboot.** The LCD's SESSION BEST showed the all-time string from flash. It now shows
   the real session value (empty / 0 until the first share after boot); the all-time value is only used for the BD chip.
4. **Dashboard pool cards P1–P6** show a ticker badge (BTC, AUR, …; "?" = not detected yet).

## Price screen (LCD)
5. **CoinGecko fallback.** If Coinbase has no spot pair for the coin (AUR; DGB-GBP …), one batched CoinGecko `simple-price` call
   (no key) is used: your currency (GBP/USD/EUR) if CoinGecko has it, else USD, and the screen shows the currency it really is.
   The source name ("Coinbase" / "CoinGecko") and age are on the screen. If neither has a price you get
   "no AUR price on Coinbase or CoinGecko". Gentle: Coinbase "no pair" answers are remembered for 6 h, CoinGecko is called at most
   every 10 min (60 s minimum gap), 429 backs off 15 min, network errors retry after 2 min.
6. **Several coins.** With one coin the layout is unchanged. With 2 – 6 coins (e.g. 6 pools on different coins) each coin gets a
   row: ticker, price, currency, its share of the hashrate, source/age and the block height of that pool's job. 3 rows per page;
   4 – 6 coins use 2 pages ("1/2", "2/2") that rotate with the auto-rotate / button 1.

## Web / updater
7. Updater wording: "No hcukOS releases found yet (try "Show pre-releases")…" instead of the "while the repo is private" text.
8. **Hashrate split bar**: solid colour segments again (no diagonal stripes). A pool running on its backup gets a small **B** badge
   (and the "On backup" text in the legend). Offline/redistributed segments are a solid dark red.
9. **Miner name** in the top banner is centred between the logo and the theme menu (ellipsis when long, hidden below 520 px).

## About "6 pools on backup"
The status is computed in `StratumManagerHC::statusLocked`: *on backup* = the connection has valid work **and** is using backup
endpoint #2 because the primary gave no valid work for 90 s. That code did not change in v2 (the item-10 per-slot changes only
affect the coinbase-verify settings, which are off for pools 3–6 and backups by default). Backups are only used if you enabled them.
The primary is re-tested every "recheck" interval and the pool returns to it as soon as it is reachable. If all six show it, the
primaries really were failing on that device (wrong URL/port, pool rejecting the user, no network at boot). Check the log lines
`connection N: no valid work, failing over` and the pool's host on the Pools page.

## Tests
New `test_hc_alpha2` (53 checks): DGB→AUR switch (stale template, stale name), AUR/DGB chain rules, failover, manual override,
live tags, simulated block channel, session-vs-all-time best after a "reboot", multi-coin rows and paging, CoinGecko parsing.
