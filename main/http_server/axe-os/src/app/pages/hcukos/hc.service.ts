// hcukOS - REST client for /api/v2/hc/*
import { Injectable } from '@angular/core';
import { HttpClient, HttpHeaders } from '@angular/common/http';
import { Observable, Subject, map, tap } from 'rxjs';

/** v2.0.0-alpha.3: a settings write the device could not store is an ERROR (never a green "Saved"); forms keep their values. */
export function persistedOrThrow<T>(): (src: Observable<T>) => Observable<T> {
  return src => src.pipe(map((r: any) => {
    if (r && (r.persisted === false || r.ok === false)) {
      throw new Error(r.error || 'The settings were NOT written to flash');
    }
    return r;
  }));
}

export interface HcBackup {
  enabled: boolean; url: string; port: number; user: string; password?: string; tls: boolean; enonceSubscribe?: boolean;
  protocol?: number; verifyMode?: number; verifyMaxFee?: number; verifyForce?: boolean; // v2
  sv2AuthorityPubkey?: string; sv2ChannelType?: number; sv2RequireAuth?: boolean; // rc6
}
export interface HcSlot {
  slot: number; name: string; url: string; port: number; user: string; password?: string;
  tls: boolean; enonceSubscribe: boolean; protocol: number; enabled: boolean; stock: boolean;
  backup: HcBackup;
  sv2AuthorityPubkey?: string; sv2ChannelType?: number; sv2RequireAuth?: boolean; // rc6
  /** beta6: 'Auto' or a ticker (manual override) */
  coin?: string;
  /** v2: coinbase verification per pool: 0 off, 1 address, 2 address + max fee; fee in 0.1 % */
  verifyMode?: number; verifyMaxFee?: number; verifyForce?: boolean;
  /** rc.2 (item 17): per-pool mining.suggest_difficulty, 0 = the global Settings value */
  suggestDiff?: number;
  /** rc.2 (item 14): UI only - donation default user shown shortened (not sent unless changed) */
  userMasked?: boolean;
}
/** rc.2 (item 8): Swarm data kept on the miner (key hc_swarm, part of the settings backup) */
export interface HcSwarmStore {
  v: number;
  view: 'table' | 'cards' | 'pools';
  /** user group names (cards view) */
  groups: string[];
  /** miners: ip + group index (-1 = ungrouped) */
  miners: { ip: string; g: number }[];
}

/** rc.2 (item 14): fresh-install donation pools; the Justice for Fury address is only ever shown shortened */
export const DONATION_A_USER = 'bc1qce93hy5rhg02s6aeu7mfdvxg76x66pqqtrvzs3.SortemVenor';
export const DONATION_B_USER = 'bc1qjrgpckpzygr3k2805zkrtaljq72yhevacw6p84.SortemVenor';
export const DONATION_B_SHORT = 'bc1qjrgp…w6p84';
export function maskDonationUser(user: string): string {
  return user === DONATION_B_USER ? DONATION_B_SHORT + '.SortemVenor' : user;
}

/** rc.2 (item 10): block explorer link for a height. BTC: the custom Mempool URL from Settings (Misc) when set,
 *  else mempool.space; BCH / XEC / DGB: a public explorer; other coins: no link (empty string) */
export function blockExplorerUrl(coin: string | undefined, height: number | undefined, mempoolBase?: string, blockHash?: string): string {
  const h = (blockHash || '').trim();
  if (!h && (!height || height <= 0)) return '';
  const c = (coin || '').toUpperCase();
  const ref = h || String(height);
  if (c === 'BTC' || c === '' || c === '?') {
    const base = (mempoolBase || '').trim().replace(/\/+$/, '') || 'https://mempool.space';
    return /^https?:\/\//i.test(base) ? base + '/block/' + ref : 'https://mempool.space/block/' + ref;
  }
  if (c === 'BCH') return 'https://blockchair.com/bitcoin-cash/block/' + ref;
  if (c === 'XEC') return h ? ('https://explorer.e.cash/block/' + h) : ('https://explorer.e.cash/block-height/' + height);
  if (c === 'BC2') return 'https://bitcoinii.ddns.net/block/' + ref;
  if (c === 'PPC') return 'https://chainz.cryptoid.info/ppc/block.dws?' + ref + '.htm';
  if (c === 'DGB') return 'https://chainz.cryptoid.info/dgb/block.dws?' + ref + '.htm';
  if (c === 'BCH2') return 'https://bch2.org/explorer/block/' + ref;
  if (c === 'FB') return 'https://mempool.fractalbitcoin.io/block/' + ref;
  if (c === '5TRAT') return 'https://explorer.5trat.com/block/' + ref;
  if (c === 'AUR') return 'https://chainz.cryptoid.info/aur/block.dws?' + ref + '.htm';
  return '';
}

/** beta3: percentage split across pools 1-6 (one pool at 100 % = single pool); each pool has its own backup */
export interface HcProfile {
  percent: number[]; poolOn: boolean[];
}
export interface HcPoolStatus {
  pingMs?: number; shareMs?: number;
  stale?: number; stalePct?: number;
  switchMs?: number; switchAvgMs?: number; switchMaxMs?: number; switchCount?: number;
  pool: number; connection: number; status: 'idle' | 'connecting' | 'online' | 'on_backup' | 'offline' | 'redistributed';
  statusCode: number; presetPermille: number; effectivePermille: number; gh: number;
  onBackup?: boolean; endpointPool?: number; endpointBackup?: boolean; host?: string; connected?: boolean;
  presetCenti?: number; effectiveCenti?: number; // v2: 0.01 % steps
  accepted?: number; rejected?: number; poolDifficulty?: number; bestDiff?: number; offlineForS?: number; nextRecheckS?: number;
  name?: string; // beta4: pool display name
  uptimeS?: number;            // beta5: seconds connected (current session of this connection)
  networkDifficulty?: number;  // beta5: network difficulty of the current job
  coin?: string;               // beta6: ticker of the pool (auto-detected / manual), "?" = ambiguous
}
/** beta4: hcukOS LCD screen set state */
export interface HcLcdInfo {
  screens: boolean; state: 'waiting' | 'active' | 'fallback' | 'disabled' | 'safe'; reason: string; appReady: boolean; failures: number;
}
/** beta4: uploaded images on the running LCD */
export interface HcSplashRunning { mode: number; seconds: number; idleSeconds: number; logoTile: boolean; loaded: number; }
export interface HcPreset { empty?: boolean; name: string; url: string; port: number; coin: string; protocol: number; tls: boolean; }
export interface HcPresets { custom: boolean; presets: HcPreset[]; }
export interface HcLogos {
  supported: boolean; homeW: number; homeH: number; homeBytes: number; headerMaxBytes: number;
  homeCustom: boolean; homeLoaded: boolean; headerCustom: boolean; headerKey: number; headerHidden?: boolean;
}
export interface HcSplashInfo {
  supported: boolean; width: number; height: number; format: string; bytes: number; maxImages: number;
  mode: number; fixedSlot: number; shownAtBoot: number; slots: { slot: number; valid: boolean }[];
  running?: HcSplashRunning; lcd?: HcLcdInfo;
  logos?: HcLogos;
}
export interface HcSchedule {
  name: string; enabled: boolean; days: number; start: number; end: number;
  frequency: number; coreVoltage: number; profile: HcProfile;
  pause?: boolean; // v2: stop hashing during this window
}
export interface HcStatus {
  enabled: boolean; managerActive: boolean; maxPools?: number; timeValid: boolean; localTime?: string; weekday?: number;
  activeSchedule: number; activeScheduleName: string; activePerf?: number; activePerfName?: string;
  frequency: number; coreVoltage: number; baseFrequency: number; baseCoreVoltage: number;
  maxFrequency: number; minCoreVoltage: number; maxCoreVoltage: number;
  hashrateGh: number; activeSlots?: number[];
  pool1Gh?: number; pool2Gh?: number;
  mode?: string; recheckMin?: number; pools?: HcPoolStatus[];
  safe?: { safeMode: boolean; reason: string; bootCount: number; displayFallback?: boolean; displayUp?: boolean; webUp?: boolean };
  lcd?: HcLcdInfo; busy?: boolean;
  /** rc.2 (item 14): fresh-install donation pools still in use */
  defaultsActive?: boolean;
}
/** beta4: worker = only the worker name (part after the last '.'), the firmware never sends the address */
export interface HcShare {
  diff: number; ts: number; pool: number; slot: number; worker?: string; workerKnown?: boolean; poolName?: string;
  uptimeS?: number; // beta5: miner session uptime when the share was found (0 / missing = recorded before beta5)
  coin?: string;     // v2: coin ticker at the time ("?" = unknown / recorded before v2)
  host?: string;     // v2: pool host at the time ("" = unknown)
  workerIdx?: number; // v2 long history: index into HcBest.workers (1-based)
}
/** v2: long history (raw flash): windows 7..365 days, top 100, blocks found */
export interface HcBlock {
  blockHash?: string; status?: 'pending' | 'confirmed' | 'orphaned';
  diff: number; netDiff: number; ts: number; height: number; rewardSat: number; unitsPerCoin: number; uptimeS: number;
  slot: number; workerIdx: number; coin: string; host: string;
}
export interface HcBestV2 {
  flash?: boolean; error?: string; oldestDay?: number; blockTotal?: number;
  days: { days: number; diff: number; ts: number; slot: number; coin: string; host: string; workerIdx?: number; uptimeS?: number }[];
  top: HcShare[]; blocks: HcBlock[];
}
export interface HcBest {
  now: number; timeValid: boolean;
  windows: { day: HcShare; week: HcShare; month: HcShare; year: HcShare; allTime: HcShare; };
  top: HcShare[]; daily: HcShare[];
  history?: HcShare[]; // beta5: every distinct stored share (newest first) for the CSV export
  v2?: HcBestV2;
  workers?: string[];  // v2: worker names, index 1.. = workers[0]..
}
/** v2: miner name, auto reboot, pool QR, LCD rotation, price currency */
export interface HcV2Settings {
  minerName: string; minerNameClean?: string; hostnamePreview?: string; hostname?: string;
  autoRebootHours: number; autoRebootMax?: number; poolQrUrl: string;
  lcdRotate: boolean; lcdRotateSec: number; priceCurrency: string;
  paused?: boolean; pauseInfo?: string;
}
/** beta5: block template decoded from the pool's coinbase (coinb1 / coinb2) */
export interface HcTemplate {
  connection: number; pool: number; valid: boolean; ageS?: number; height?: number; rewardSat?: number; outputs?: number;
  coin?: string; coinSource?: string; coinManual?: boolean; unitsPerCoin?: number;
  tag?: string; payoutAddr?: string; payoutType?: string; payoutSat?: number; opReturns?: number; opReturn?: string; opReturnSat?: number;
}
export type HcAlertType = 'possible_block' | 'best_all_time' | 'best_24h' | 'test';
export interface HcAlert {
  seq: number; type: HcAlertType; diff: number; other: number; pool: number; poolName: string; worker: string;
  ts: number; uptimeS: number; coin: string;
}
export interface HcAlertConfig {
  possibleBlock: boolean; newBest: number; lcd: boolean; web: boolean; webhook: boolean; webhookBlock: boolean; webhookBest: boolean;
  webhookUrlMasked?: string; webhookUrlSet?: boolean;
  lastSend?: { state: 'none' | 'skipped' | 'queued' | 'sent' | 'retrying' | 'failed'; type: string; attempts: number; http: number; reason: string; agoS: number };
}
export interface HcAlerts { config: HcAlertConfig; seq: number; alerts: HcAlert[]; now: number;
  /** rc.2 (item 9): alert latched on the LCD ('possible_block' | 'best_all_time' | ... | 'none') */
  lcdAlert?: string; lcdAlertSeq?: number; lcdAlertDetail?: HcAlert; }
/** beta5: chart history (t = unix seconds, or negative seconds-ago before the clock is synced) */
export interface HcHistory {
  range: string; timeValid: boolean; now: number; uptime: number; windowS: number; step?: number; error?: string;
  t: number[]; total: number[]; pools: number[][]; asic: (number | null)[]; vr: (number | null)[];
  rejects: { t: number; pool: number }[]; hourlyPoints?: number;
}
export interface HcUiPrefs { chart: string; range: string; saved: boolean; webTheme?: string; lcdFollowTheme?: boolean; sidebarEmblemOpacity?: number; sidebarEmblemPos?: 'left' | 'center' | 'right'; sidebarEmblemSize?: 'small' | 'medium' | 'large'; }
export interface HcQuiet { enabled: boolean; days: number; start: number; end: number; wakeOnBlock: boolean; wakeOnBest?: boolean; active?: boolean; mode?: string; }

@Injectable({ providedIn: 'root' })
export class HcService {
  constructor(private http: HttpClient) {}

  private headers(totp?: string) {
    let h = new HttpHeaders();
    if (totp) h = h.set('X-TOTP', totp);
    return h;
  }

  /** rc2: last good dashboard payloads, so <hc-dashboard> renders at once when switching back to Dashboard */
  lastStatus?: HcStatus;
  lastTemplates?: HcTemplate[];
  getStatus(): Observable<{ status: HcStatus }> {
    return this.http.get<any>('/api/v2/hc/status').pipe(tap(r => { if (r?.status) this.lastStatus = r.status; }));
  }
  getPools(): Observable<{ enabled: boolean; recheckMin: number; slots: HcSlot[]; base: HcProfile; status: HcStatus }> {
    return this.http.get<any>('/api/v2/hc/pools');
  }
  getSchedules(): Observable<{ schedules: HcSchedule[]; maxSchedules: number; status: HcStatus }> {
    return this.http.get<any>('/api/v2/hc/schedules');
  }
  getBest(): Observable<HcBest> { return this.http.get<HcBest>('/api/v2/hc/best'); }
  /** v2: the banner listens for miner-name changes */
  readonly v2Changed$ = new Subject<void>();
  notifyV2Changed(minerNameClean?: string) {
    this.v2Changed$.next();
    if (minerNameClean !== undefined) window.dispatchEvent(new CustomEvent('hc-miner-name', { detail: minerNameClean }));
  }
  getV2(): Observable<HcV2Settings> { return this.http.get<HcV2Settings>('/api/v2/hc/v2'); }
  saveV2(s: Partial<HcV2Settings> & { applyHostname?: boolean }, totp?: string) {
    return this.http.post<{ ok: boolean; restartRequired?: boolean }>('/api/v2/hc/v2', s, { headers: this.headers(totp) }).pipe(persistedOrThrow());
  }
  simulateBlock(totp?: string) {
    return this.http.post<any>('/api/v2/hc/alerts/simulate-block', {}, { headers: this.headers(totp) });
  }

  savePools(body: any, totp?: string) {
    return this.http.post<any>('/api/v2/hc/pools', body, { headers: this.headers(totp) }).pipe(persistedOrThrow());
  }
  saveSchedules(body: any, totp?: string) {
    return this.http.post<any>('/api/v2/hc/schedules', body, { headers: this.headers(totp) }).pipe(persistedOrThrow());
  }
  recover(totp?: string) {
    return this.http.post<any>('/api/v2/hc/recover', {}, { headers: this.headers(totp) });
  }
  resetBestAllTime(totp?: string) {
    return this.http.post<any>('/api/v2/hc/best/reset-alltime', {}, { headers: this.headers(totp) });
  }
  getUiPrefs(): Observable<HcUiPrefs> { return this.http.get<HcUiPrefs>('/api/v2/hc/ui'); }
  saveUiPrefs(p: Partial<HcUiPrefs>) { return this.http.post<any>('/api/v2/hc/ui', p); }
  clearBlocksFound(totp?: string) {
    return this.http.post<any>('/api/v2/hc/best/clear-blocks', {}, { headers: this.headers(totp) });
  }
  setBlockStatus(ts: number, height: number, status: 'pending' | 'confirmed' | 'orphaned', totp?: string) {
    return this.http.post<any>('/api/v2/hc/best/block-status', { ts, height, status }, { headers: this.headers(totp) });
  }
  uploadSidebarLogo(file: Blob, mime: string, totp?: string) {
    const headers = this.headers(totp).set('Content-Type', mime || 'image/png');
    return this.http.post<any>('/api/v2/hc/logo/sidebar', file, { headers });
  }
  resetSidebarLogo(totp?: string) {
    return this.http.post<any>('/api/v2/hc/logo/sidebar/reset', {}, { headers: this.headers(totp) });
  }
  applySplash(slot: number, totp?: string) {
    return this.http.post<any>('/api/v2/hc/splash/apply' + (slot > 0 ? '?slot=' + slot : ''), {}, { headers: this.headers(totp) });
  }
  uploadHomeLogo(data: Uint8Array, totp?: string) {
    const headers = this.headers(totp).set('Content-Type', 'application/octet-stream');
    return this.http.post<any>('/api/v2/hc/logo/home', new Blob([data]), { headers });
  }
  resetHomeLogo(totp?: string) { return this.http.post<any>('/api/v2/hc/logo/home/reset', {}, { headers: this.headers(totp) }); }
  uploadHeaderLogo(file: Blob, totp?: string) {
    const headers = this.headers(totp).set('Content-Type', file.type);
    return this.http.post<any>('/api/v2/hc/logo/header', file, { headers });
  }
  /** rc8: hide / show the web header logo */
  hideHeaderLogo(on: boolean, totp?: string) { return this.http.post<any>('/api/v2/hc/logo/header/hide?on=' + (on ? 1 : 0), {}, { headers: this.headers(totp) }); }
  /** rc8: Pools page presets (8 slots, pool details only, never wallet / worker) */
  /** rc9: Block-Found Auto Pool Switch */
  getBlockSwitch() { return this.http.get<any>('/api/v2/hc/blockswitch'); }
  saveBlockSwitch(slots: any[], totp?: string) { return this.http.post<any>('/api/v2/hc/blockswitch', { slots }, { headers: this.headers(totp) }); }
  getPresets() { return this.http.get<HcPresets>('/api/v2/hc/presets'); }
  savePresets(presets: HcPreset[], totp?: string) { return this.http.post<HcPresets>('/api/v2/hc/presets', { presets }, { headers: this.headers(totp) }); }
  resetPresets(totp?: string) { return this.http.post<HcPresets>('/api/v2/hc/presets', { reset: true }, { headers: this.headers(totp) }); }
  getHeaderLogoBlob(key: number) { return this.http.get('/api/v2/hc/logo/header?v=' + key, { responseType: 'blob' }); }
  resetHeaderLogo(totp?: string) { return this.http.post<any>('/api/v2/hc/logo/header/reset', {}, { headers: this.headers(totp) }); }
  /** alpha.3: clears ONLY the Top Shares list and the session best (period cards, daily history, Blocks Found stay) */
  resetBest(totp?: string) {
    return this.http.post<any>('/api/v2/hc/best/reset', {}, { headers: this.headers(totp) });
  }
  /** alpha.3: the explicit FULL wipe of the period cards + daily history + Top Shares (all-time best and Blocks Found stay) */
  resetBestHistory(totp?: string) {
    return this.http.post<any>('/api/v2/hc/best/reset-history', {}, { headers: this.headers(totp) });
  }

  // --- custom LCD splash images
  getSplash(): Observable<HcSplashInfo> { return this.http.get<HcSplashInfo>('/api/v2/hc/splash'); }
  getHomeLogoRaw(): Observable<ArrayBuffer> {
    return this.http.get('/api/v2/hc/logo/home.raw', { responseType: 'arraybuffer' });
  }
  getSplashRaw(slot: number): Observable<ArrayBuffer> {
    return this.http.get(`/api/v2/hc/splash/${slot}.raw`, { responseType: 'arraybuffer' });
  }
  uploadSplash(slot: number, data: Uint8Array, totp?: string) {
    const headers = this.headers(totp).set('Content-Type', 'application/octet-stream');
    return this.http.post<any>(`/api/v2/hc/splash/${slot}`, new Blob([data]), { headers });
  }
  deleteSplash(slot: number, totp?: string) {
    return this.http.post<any>(`/api/v2/hc/splash/${slot}/delete`, {}, { headers: this.headers(totp) });
  }
  resetSplash(totp?: string) {
    return this.http.post<any>('/api/v2/hc/splash/reset', {}, { headers: this.headers(totp) });
  }
  setSplashMode(mode: number, fixedSlot: number, totp?: string) {
    return this.http.post<any>('/api/v2/hc/splash/mode', { mode, fixedSlot }, { headers: this.headers(totp) }).pipe(persistedOrThrow());
  }
  /** beta4: running-LCD images + hcukOS LCD screens on/off */
  setSplashRunning(running: Partial<HcSplashRunning>, lcdScreens?: boolean, totp?: string) {
    const body: any = { running };
    if (lcdScreens !== undefined) body.lcdScreens = lcdScreens;
    return this.http.post<any>('/api/v2/hc/splash/mode', body, { headers: this.headers(totp) }).pipe(persistedOrThrow());
  }

  // --- beta5
  getTemplates(): Observable<{ templates: HcTemplate[] }> {
    return this.http.get<any>('/api/v2/hc/templates').pipe(tap(r => { if (r?.templates) this.lastTemplates = r.templates; }));
  }
  getAlerts(since = 0): Observable<HcAlerts> { return this.http.get<HcAlerts>(`/api/v2/hc/alerts?since=${since}`); }
  saveAlerts(body: Partial<HcAlertConfig> & { webhookUrl?: string }, totp?: string) {
    return this.http.post<any>('/api/v2/hc/alerts', body, { headers: this.headers(totp) }).pipe(persistedOrThrow());
  }
  /** rc.2 (item 10): the custom Mempool URL (Settings -> Misc), '' = mempool.space */
  getMempoolBase(): Observable<string> {
    return this.http.get<any>('/api/v2/settings').pipe(map(s => (s && s.mempoolCustom && s.mempoolUrl) ? String(s.mempoolUrl) : ''));
  }
  /** rc.2 (item 9): close the latched LCD alert (no OTP needed) */
  dismissLcdAlert() { return this.http.post<any>('/api/v2/hc/alerts/dismiss', {}); }
  /** rc.2 (item 8): Swarm list / groups / view stored on the device (null = nothing stored yet) */
  getSwarm(): Observable<{ swarm: HcSwarmStore | null }> { return this.http.get<{ swarm: HcSwarmStore | null }>('/api/v2/hc/swarm'); }
  saveSwarm(s: HcSwarmStore) { return this.http.post<any>('/api/v2/hc/swarm', s).pipe(persistedOrThrow()); }
  testAlert(totp?: string) { return this.http.post<any>('/api/v2/hc/alerts/test', {}, { headers: this.headers(totp) }); }
  getHistory(range: string): Observable<HcHistory> { return this.http.get<HcHistory>(`/api/v2/hc/history?range=${range}`); }
  getUi(): Observable<HcUiPrefs> { return this.http.get<HcUiPrefs>('/api/v2/hc/ui'); }
  /** chart legend + range, stored on the device (no OTP needed) */
  saveUi(chart: string, range: string) { return this.http.post<any>('/api/v2/hc/ui', { chart, range }); }
  getQuiet(): Observable<HcQuiet> { return this.http.get<HcQuiet>('/api/v2/hc/quiet'); }
  saveQuiet(q: HcQuiet, totp?: string) { return this.http.post<any>('/api/v2/hc/quiet', q, { headers: this.headers(totp) }).pipe(persistedOrThrow()); }
  /** settings backup (contains passwords: POST + OTP) */
  backup(totp?: string): Observable<any> { return this.http.post<any>('/api/v2/hc/backup', {}, { headers: this.headers(totp) }); }
  restore(doc: any, totp?: string) { return this.http.post<any>('/api/v2/hc/restore', doc, { headers: this.headers(totp) }); }
  getMem(): Observable<any> { return this.http.get<any>('/api/v2/hc/mem'); }
}

/** beta5: "3d 4h 12m" / "5h 03m" / "12m" / "—" for unknown (shares recorded before beta5) */
/** v2: "Found 44m after the miner last rebooted" */
export function foundAfterReboot(s?: number | null): string {
  if (!s || s <= 0) return 'uptime unknown (recorded before beta5)';
  return 'Found ' + formatUptime(s) + ' after the miner last rebooted';
}
export const UPTIME_INFO = 'Uptime = how long the miner had been running since its last restart (reboot, power cut or ' +
  'firmware update) when it found this share. It is not the pool connection time.';

export function formatUptime(s?: number | null): string {
  if (!s || s <= 0) return '—';
  const d = Math.floor(s / 86400), h = Math.floor((s % 86400) / 3600), m = Math.floor((s % 3600) / 60);
  if (d) return `${d}d ${h}h ${m}m`;
  if (h) return `${h}h ${m.toString().padStart(2, '0')}m`;
  return m ? `${m}m` : `${Math.floor(s)}s`;
}

/** beta5: chance of at least one block (Poisson): 1 - exp(-h * t / (D * 2^32)), h in H/s */
export function blockChance(hashesPerSec: number, netDiff: number, seconds: number): number {
  if (!(hashesPerSec > 0) || !(netDiff > 0) || !(seconds > 0)) return 0;
  const lambda = hashesPerSec * seconds / (netDiff * 4294967296);
  return lambda < 1e-6 ? lambda - lambda * lambda / 2 : 1 - Math.exp(-lambda);
}
/** "1 in 1,242,757" style */
export function oddsLabel(p: number): string {
  if (!(p > 0)) return '—';
  if (p >= 0.5) return (p * 100).toFixed(2) + ' %';
  return '1 in ' + Math.round(1 / p).toLocaleString('en-GB');
}
export function satToBtc(sat?: number): string {
  if (sat === undefined || sat === null) return '—';
  return (sat / 1e8).toFixed(8);
}
/** beta6: amount in coins from the coinbase units (BTC 1e8, XEC 100, PPC 1e6) */
export function unitsToCoin(units?: number, perCoin = 1e8): string {
  if (units === undefined || units === null) return '—';
  const dec = Math.max(0, Math.round(Math.log10(perCoin || 1e8)));
  return (units / (perCoin || 1e8)).toFixed(dec);
}
export const COIN_CHOICES: { value: string; label: string }[] = [
  { value: 'Auto', label: 'Auto (detect)' },
  { value: '5TRAT', label: '5TRAT' },
  { value: 'FB', label: 'FB (Fractal Bitcoin)' },
  { value: 'BCH2', label: 'BCH2 (Bitcoin Cash II)' },
  { value: 'DGB', label: 'DGB (DigiByte)' },
  { value: 'PPC', label: 'PPC (Peercoin)' },
  { value: 'BC2', label: 'BC2 (Bitcoin II)' },
  { value: 'XEC', label: 'XEC (eCash)' },
  { value: 'BCH', label: 'BCH (Bitcoin Cash)' },
  { value: 'BTC', label: 'BTC (Bitcoin)' },
  { value: 'AUR', label: 'AUR (Auroracoin)' },
  { value: 'NMC', label: 'NMC (Namecoin)' },
  { value: 'LCC', label: 'LCC (Litecoin Cash)' },
];
/** beta6: enabled pools that point at the same host with the same Worker/User string */
export function duplicateWorkers(slots: { slot: number; enabled: boolean; url: string; port: number; user: string }[]):
    { host: string; user: string; pools: number[] }[] {
  const m = new Map<string, number[]>();
  for (const s of slots) {
    const host = (s.url || '').trim().toLowerCase().replace(/^stratum\+(tcp|ssl):\/\//, '');
    const user = (s.user || '').trim();
    if (!s.enabled || !host || !user) continue;
    const k = host + '\u0000' + user;
    m.set(k, [...(m.get(k) || []), s.slot]);
  }
  const out: { host: string; user: string; pools: number[] }[] = [];
  m.forEach((pools, k) => { if (pools.length > 1) { const [host, user] = k.split('\u0000'); out.push({ host, user, pools }); } });
  return out;
}

export const NUM_POOLS = 6;

/** split / pool colours (same order on the LCD) */
export const SPLIT_COLORS = ['#F26A1B', '#D3A049', '#4F8FD8', '#3FB98A', '#C65BD6', '#E0E0E0'];

/** beta4: worker label for a best share: the worker name only, never an address.
 *  Defensive: even if a full "address.worker" string arrives, only the part after the last '.' is used. */
export function workerLabel(s?: HcShare, fallback = 'default'): string {
  if (!s || !s.diff) return '';
  let w = (s.worker || '').trim();
  const dot = w.lastIndexOf('.');
  if (dot >= 0) w = w.substring(dot + 1);
  else if (w.length > 20) w = ''; // looks like a bare address: never show it
  return w || fallback;
}

/** same algorithm as hc::normalizePercents in the firmware (largest remainder, sums to exactly 100) */
export function normalizePercents(input: number[], on: boolean[]): number[] {
  const n = NUM_POOLS;
  const w = Array.from({ length: n }, (_, i) => (on[i] && (+input[i] || 0) > 0) ? Math.floor(+input[i]) : 0);
  const enabled = on.slice(0, n).filter(x => !!x).length;
  if (!enabled) return new Array(n).fill(0);
  let sum = w.reduce((a, b) => a + b, 0);
  if (sum === 0) { for (let i = 0; i < n; i++) w[i] = on[i] ? 1 : 0; sum = enabled; }
  const out = new Array(n).fill(0);
  const rem: number[] = new Array(n).fill(-1);
  let given = 0;
  for (let i = 0; i < n; i++) {
    if (w[i] <= 0) continue;
    out[i] = Math.floor(w[i] * 100 / sum);
    rem[i] = (w[i] * 100) % sum;
    given += out[i];
  }
  while (given < 100) {
    let best = -1;
    for (let i = 0; i < n; i++) if (rem[i] >= 0 && (best < 0 || rem[i] > rem[best])) best = i;
    if (best < 0) break;
    out[best]++; rem[best] = -1; given++;
  }
  return out;
}

/** make sure a profile has the 6 percentages + on flags (older profiles: pool 1 = 100 %) */
export function upgradeProfile(p: HcProfile): HcProfile {
  if (!p) p = {} as HcProfile;
  if (!p.percent || p.percent.length !== NUM_POOLS) p.percent = [100, 0, 0, 0, 0, 0];
  if (!p.poolOn || p.poolOn.length !== NUM_POOLS) p.poolOn = p.percent.map(x => x > 0);
  if (!p.poolOn.some(x => x)) { p.poolOn[0] = true; p.percent[0] = 100; }
  return p;
}

/** default profile: pool 1 = 100 % */
export function defaultProfile(): HcProfile {
  return { percent: [100, 0, 0, 0, 0, 0], poolOn: [true, false, false, false, false, false] };
}

/** profile as sent to the firmware (percentages normalised) */
/** v2: same as hc::normalizeCenti in the firmware: hundredths of a percent, enabled pools scaled so the
 *  total is exactly 100.00; the LAST enabled pool takes the remainder (6 x 16.66 -> 5 x 16.66 + 16.70). */
export function normalizeCentiPct(input: number[], on: boolean[]): number[] {
  const n = NUM_POOLS;
  const c = Array.from({ length: n }, (_, i) => {
    const v = +input[i] || 0;
    return v > 0 ? (v >= 100 ? 10000 : Math.round(v * 100)) : 0;
  });
  const out = new Array(n).fill(0);
  let enabled = 0, last = -1, sum = 0;
  for (let i = 0; i < n; i++) { if (!on[i]) continue; enabled++; last = i; sum += c[i]; }
  if (!enabled) return out;
  let given = 0;
  if (sum === 0) {
    const each = Math.floor(10000 / enabled);
    for (let i = 0; i < n; i++) if (on[i]) { out[i] = each; given += each; }
  } else if (sum === 10000) {
    for (let i = 0; i < n; i++) if (on[i] && c[i] > 0) { out[i] = c[i]; given += c[i]; }
  } else {
    for (let i = 0; i < n; i++) {
      if (!on[i] || c[i] <= 0 || i === last) continue;
      out[i] = Math.floor(c[i] * 10000 / sum);
      given += out[i];
    }
    if (c[last] <= 0) {
      let big = -1;
      for (let i = 0; i < n; i++) if (out[i] > 0 && (big < 0 || out[i] > out[big])) big = i;
      if (big >= 0) { out[big] += 10000 - given; return out.map(v => v / 100); }
    }
    out[last] = 10000 - given;
    return out.map(v => v / 100);
  }
  let tail = -1;
  for (let i = 0; i < n; i++) if (out[i] > 0) tail = i;
  if (tail >= 0) out[tail] += 10000 - given;
  return out.map(v => v / 100);
}

export function profileForSave(p: HcProfile): any {
  const percent = normalizeCentiPct(p.percent, p.poolOn);
  return { percent, poolOn: p.poolOn };
}

export const STATUS_LABEL: { [k: string]: string } = {
  idle: 'Idle', connecting: 'Connecting', online: 'Online', on_backup: 'On backup', offline: 'Offline',
  redistributed: 'Redistributed',
};

/**
 * Convert any browser-decodable image (PNG/JPG/BMP/...) to the LCD's native format:
 * width x height RGB565, big-endian (high byte first) - the same layout as the firmware's theme images.
 * fit: 'cover' crops to fill, 'contain' letterboxes on the given background colour.
 */
export async function imageToRgb565(file: Blob, width: number, height: number,
                                    fit: 'cover' | 'contain' = 'cover', bg = '#031736'):
    Promise<{ data: Uint8Array; previewUrl: string }> {
  const url = URL.createObjectURL(file);
  try {
    const img = await new Promise<HTMLImageElement>((resolve, reject) => {
      const i = new Image();
      i.onload = () => resolve(i);
      i.onerror = () => reject(new Error('Could not decode this image (use PNG, JPG or BMP)'));
      i.src = url;
    });
    const canvas = document.createElement('canvas');
    canvas.width = width; canvas.height = height;
    const ctx = canvas.getContext('2d')!;
    ctx.fillStyle = bg;
    ctx.fillRect(0, 0, width, height);
    const sx = width / img.naturalWidth, sy = height / img.naturalHeight;
    const s = fit === 'cover' ? Math.max(sx, sy) : Math.min(sx, sy);
    const w = img.naturalWidth * s, h = img.naturalHeight * s;
    ctx.imageSmoothingQuality = 'high';
    ctx.drawImage(img, (width - w) / 2, (height - h) / 2, w, h);
    const px = ctx.getImageData(0, 0, width, height).data;
    const out = new Uint8Array(width * height * 2);
    for (let i = 0, o = 0; i < px.length; i += 4, o += 2) {
      const v = ((px[i] >> 3) << 11) | ((px[i + 1] >> 2) << 5) | (px[i + 2] >> 3);
      out[o] = v >> 8; out[o + 1] = v & 0xff;
    }
    // preview of exactly what the LCD will show (decode the RGB565 again)
    const back = ctx.createImageData(width, height);
    for (let i = 0, o = 0; o < out.length; i += 4, o += 2) {
      const v = (out[o] << 8) | out[o + 1];
      back.data[i] = ((v >> 11) & 0x1f) * 255 / 31; back.data[i + 1] = ((v >> 5) & 0x3f) * 255 / 63;
      back.data[i + 2] = (v & 0x1f) * 255 / 31; back.data[i + 3] = 255;
    }
    ctx.putImageData(back, 0, 0);
    return { data: out, previewUrl: canvas.toDataURL('image/png') };
  } finally {
    URL.revokeObjectURL(url);
  }
}

/** RGB565 big-endian buffer -> PNG data URL (preview of a stored splash) */
export function rgb565ToDataUrl(buf: ArrayBuffer, width: number, height: number): string {
  const src = new Uint8Array(buf);
  const canvas = document.createElement('canvas');
  canvas.width = width; canvas.height = height;
  const ctx = canvas.getContext('2d')!;
  const im = ctx.createImageData(width, height);
  for (let i = 0, o = 0; o + 1 < src.length && i < im.data.length; i += 4, o += 2) {
    const v = (src[o] << 8) | src[o + 1];
    im.data[i] = ((v >> 11) & 0x1f) * 255 / 31; im.data[i + 1] = ((v >> 5) & 0x3f) * 255 / 63;
    im.data[i + 2] = (v & 0x1f) * 255 / 31; im.data[i + 3] = 255;
  }
  ctx.putImageData(im, 0, 0);
  return canvas.toDataURL('image/png');
}

export function formatDiff(d: number): string {
  if (!d || d <= 0) return '—';
  const units = ['', 'k', 'M', 'G', 'T', 'P', 'E'];
  let i = 0;
  while (d >= 1000 && i < units.length - 1) { d /= 1000; i++; }
  return (d >= 100 ? d.toFixed(0) : d >= 10 ? d.toFixed(1) : d.toFixed(2)) + units[i];
}

export function formatTs(ts: number): string {
  if (!ts) return 'time unknown';
  return new Date(ts * 1000).toLocaleString('en-GB', {
    timeZone: 'Europe/London', day: 'numeric', month: 'short', year: 'numeric', hour: '2-digit', minute: '2-digit',
  });
}

export function formatGh(gh: number | undefined): string {
  if (gh === undefined || gh === null || isNaN(gh)) return '—';
  return gh >= 1000 ? (gh / 1000).toFixed(2) + ' TH/s' : gh.toFixed(0) + ' GH/s';
}

export const DAY_NAMES = ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'];

export function minToHHMM(m: number): string {
  const h = Math.floor(m / 60), mm = m % 60;
  return `${h.toString().padStart(2, '0')}:${mm.toString().padStart(2, '0')}`;
}
export function hhmmToMin(s: string): number {
  const [h, m] = (s || '0:0').split(':').map(x => parseInt(x, 10) || 0);
  return Math.min(1439, Math.max(0, h * 60 + m));
}
