// hcukOS beta5 - dashboard block, layout D2 (approved mockup web-layout-D2-user.png):
//   total hashrate + split | 6 pool cards in one row | chart (1H/3H/24H/7D, legend saved on the device)
//   | Status · compact Block template (P1-P6) · Fans | stock ASIC stats row + footer (home page).
// Shown on the stock dashboard while the multi-pool manager is running.
import { Component, EventEmitter, Input, OnChanges, OnDestroy, OnInit, Output } from '@angular/core';
import { HttpClient } from '@angular/common/http';
import { Subscription, catchError, interval, of, startWith, switchMap } from 'rxjs';
import { HcPoolStatus, HcService, HcSlot, HcStatus, HcTemplate, SPLIT_COLORS, STATUS_LABEL, blockExplorerUrl, blockChance, formatGh, formatUptime, oddsLabel, satToBtc, unitsToCoin } from './hc.service';
import { PoolWalletLink, resolvePoolWalletUrl } from './hc-pool-link';

@Component({
  selector: 'hc-dashboard',
  templateUrl: './hc-dashboard.component.html',
  styleUrls: ['./hcukos.scss'],
})
export class HcDashboardComponent implements OnInit, OnChanges, OnDestroy {
  /** stock dashboard data (IDashboardV2) for temperatures / power / shares / fans */
  @Input() info: any;
  @Output() activeChange = new EventEmitter<boolean>();
  status?: HcStatus;
  active = false;
  formatGh = formatGh;
  formatUptime = formatUptime;
  oddsLabel = oddsLabel;
  templates: HcTemplate[] = [];
  tplSel = 0;
  readonly vrCrit = 105;
  poolNrs: number[] = [];
  poolNames: { [pool: number]: string } = {};
  private subs: Subscription[] = [];

  private slotConfigs: { [slot: number]: HcSlot } = {};
  private stockSysInfo: any = null;
  private lastEmittedGh = -1;

  constructor(private hc: HcService, private http: HttpClient) {}

  ngOnChanges(): void {
    this.emitLiveHashrate();
  }

  private emitLiveHashrate(): void {
    const gh = this.hashGh;
    if (gh > 0 && Math.abs(gh - this.lastEmittedGh) >= 0.5) {
      this.lastEmittedGh = gh;
      try { window.dispatchEvent(new CustomEvent('hc-live-hashrate', { detail: gh })); } catch {}
    }
  }

  /** rc5: live clickable pool wallet / stats dashboard link for a pool card */
  poolWalletLink(p: HcPoolStatus): PoolWalletLink | null {
    const slot = this.slotConfigs[p.pool];
    let host = p.host || '';
    let port: number | undefined = undefined;
    let user = '';
    if (slot) {
      if (p.endpointBackup && slot.backup?.enabled && slot.backup?.url) {
        host = slot.backup.url || host;
        port = slot.backup.port;
        user = slot.backup.user || slot.user || '';
      } else {
        host = slot.url || host;
        port = slot.port;
        user = slot.user || '';
      }
    } else if (this.stockSysInfo) {
      if (p.pool === 1) {
        host = this.stockSysInfo.stratumURL || host;
        port = this.stockSysInfo.stratumPort;
        user = this.stockSysInfo.stratumUser || '';
      } else if (p.pool === 2) {
        host = this.stockSysInfo.fallbackStratumURL || host;
        port = this.stockSysInfo.fallbackStratumPort;
        user = this.stockSysInfo.fallbackStratumUser || '';
      }
    }
    return resolvePoolWalletUrl(host, port, user);
  }

  /** rc.2 (item 10): custom Mempool URL from Settings ('' = mempool.space) */
  mempoolBase = '';
  heightUrl(coin: string | undefined, height: number): string { return blockExplorerUrl(coin, height, this.mempoolBase); }

  /** rc2: consecutive failed status polls (a single hiccup must not flash the stock dashboard) */
  private statusFails = 0;

  ngOnInit(): void {
    // rc2: render the last known dashboard straight away (no blank / stock flash on tab switch)
    if (this.hc.lastStatus) {
      this.status = this.hc.lastStatus;
      this.active = true;
      this.poolNrs = this.pools.map(p => p.pool);
      for (const p of this.pools) this.poolNames[p.pool] = p.name || p.host || '';
    }
    if (this.hc.lastTemplates) this.templates = this.hc.lastTemplates;
    this.subs.push(this.hc.getMempoolBase().pipe(catchError(() => of(''))).subscribe(b => this.mempoolBase = b));
    this.subs.push(this.hc.getPools().pipe(catchError(() => of(null))).subscribe(r => {
      if (!r?.slots) return;
      const m: { [slot: number]: HcSlot } = {};
      for (const sl of r.slots) m[sl.slot] = sl;
      this.slotConfigs = m;
    }));
    this.subs.push(this.http.get<any>('/api/system/info').pipe(catchError(() => of(null))).subscribe(r => {
      if (r) this.stockSysInfo = r;
    }));
    this.subs.push(interval(5000).pipe(
      startWith(0),
      switchMap(() => this.hc.getStatus().pipe(catchError(() => of(null)))),
    ).subscribe(r => {
      if (!r) {
        // rc2: only fall back to the stock dashboard if nothing was ever loaded and polling keeps failing
        if (!this.status && ++this.statusFails >= 3) this.activeChange.emit(false);
        return;
      }
      this.statusFails = 0;
      const st = r.status;
      if (st?.busy && this.status?.pools) st.pools = this.status.pools; // manager busy: keep the last list
      this.status = st;
      this.emitLiveHashrate();
      const nrs = this.pools.map(p => p.pool);
      if (nrs.join(',') !== this.poolNrs.join(',')) this.poolNrs = nrs;
      const names: { [k: number]: string } = {};
      for (const p of this.pools) names[p.pool] = p.name || p.host || '';
      this.poolNames = names;
      const a = !!st; // v2 final (item 7): shown in multi-pool AND stock mode
      if (a !== this.active) { this.active = a; this.activeChange.emit(a); }
      if (st && !st.managerActive) {
        const nrs = this.pools.map(p => p.pool);
        if (nrs.join(',') !== this.poolNrs.join(',')) this.poolNrs = nrs;
        const names: { [k: number]: string } = {};
        for (const p of this.pools) names[p.pool] = p.name || p.host || '';
        this.poolNames = names;
      }
    }));
    this.subs.push(interval(10000).pipe(
      startWith(0),
      switchMap(() => this.hc.getTemplates().pipe(catchError(() => of(null)))),
    ).subscribe(r => {
      if (!r) return;
      this.templates = r.templates || [];
      if (!this.tplTabs.some(t => t.pool === this.tplSel)) {
        const first = this.tplTabs.find(t => t.valid) || this.tplTabs[0];
        this.tplSel = first ? first.pool : 0;
      }
    }));
  }
  ngOnDestroy(): void { this.subs.forEach(s => s.unsubscribe()); }

  /** v2 final (item 7): multi-pool manager off -> the hcukOS dashboard is built from the stock pool 1 / 2 info */
  get stockMode(): boolean { return !!this.status && !this.status.managerActive; }
  get pools(): HcPoolStatus[] {
    if (this.stockMode) return this.stockPools;
    return (this.status?.pools || []).filter(p => p.connection > 0);
  }
  /** stock dashboard: network difficulty of the decoded block header per stock pool index */
  private stockNetDiff(idx: number): number {
    const bh: any[] = this.info?.coinbase?.blockHeaders || [];
    return Number(bh.find(h => h.pool === idx)?.networkDifficulty) || 0;
  }
  private get stockPools(): HcPoolStatus[] {
    const st = this.info?.stratum || {};
    const raw: any[] = Array.isArray(st.pools) ? st.pools : [];
    const dual = Number(st.activePoolMode ?? st.poolMode) === 1;
    const total = Number(this.info?.performance?.hashRate) || 0;
    const bal = Math.max(0, Math.min(100, Number(st.poolBalance ?? 50)));
    const out: HcPoolStatus[] = [];
    const mk = (nr: number, e: any, host: string, user: string, share: number, backup: boolean): HcPoolStatus => ({
      pool: nr, connection: nr, status: e?.connected ? (backup ? 'on_backup' : 'online') : 'offline',
      statusCode: 0, presetPermille: Math.round(share * 10), effectivePermille: Math.round(share * 10),
      presetCenti: Math.round(share * 100), effectiveCenti: Math.round(share * 100),
      gh: total * share / 100, onBackup: backup, host: e?.host || host || '',
      name: (e?.host || host || (backup ? 'Fallback pool' : 'Pool ' + nr)),
      accepted: e?.accepted, rejected: e?.rejected, poolDifficulty: e?.poolDifficulty, bestDiff: e?.bestDiff,
      networkDifficulty: e?.networkDifficulty || this.stockNetDiff(nr - 1) || undefined, connected: !!e?.connected,
    });
    if (dual) {
      out.push(mk(1, raw[0], this.info?.stratumURL, this.info?.stratumUser, bal, false));
      out.push(mk(2, raw[1], this.info?.fallbackStratumURL, this.info?.fallbackStratumUser, 100 - bal, false));
    } else {
      // failover: the stock info reports the pool in use (one entry)
      const e = raw[0] || {};
      const fb = !!st.usingFallback;
      out.push(mk(fb ? 2 : 1, e, fb ? this.info?.fallbackStratumURL : this.info?.stratumURL, '', 100, fb));
    }
    return out;
  }

  /** one tab per pool in use (P1-P6), template or not */
  get tplTabs(): { pool: number; valid: boolean; coin: string }[] {
    const seen = new Map<number, boolean>();
    for (const p of this.pools) seen.set(p.pool, false);
    for (const t of this.templates) if (t.pool >= 1 && t.pool <= 6 && (seen.has(t.pool) || t.valid)) seen.set(t.pool, (seen.get(t.pool) || false) || t.valid);
    return Array.from(seen.entries()).sort((a, b) => a[0] - b[0]).map(([pool, valid]) => ({ pool, valid, coin: this.coinOf(pool) }));
  }
  /** item 21: network difficulty of the selected pool's current job */
  get tplNetDiff(): number { return this.pools.find(p => p.pool === this.tplSel)?.networkDifficulty || 0; }
  get tpl(): HcTemplate | undefined { return this.templates.find(t => t.pool === this.tplSel && t.valid); }

  get hashGh(): number { return this.info?.performance?.hashRate ?? this.status?.hashrateGh ?? 0; }
  get bigValue(): string { const g = this.hashGh; return g >= 1000 ? (g / 1000).toFixed(2) : g.toFixed(0); }
  get bigUnit(): string { return this.hashGh >= 1000 ? 'TH/s' : 'GH/s'; }
  get efficiency(): number | null {
    const w = this.info?.power?.watts, th = this.hashGh / 1000;
    return w && th > 0.01 ? w / th : null;
  }
  get accepted(): number { return this.info?.performance?.sharesAccepted ?? this.pools.reduce((a, p) => a + (p.accepted || 0), 0); }
  get rejected(): number { return this.info?.performance?.sharesRejected ?? this.pools.reduce((a, p) => a + (p.rejected || 0), 0); }
  get acceptance(): number { const t = this.accepted + this.rejected; return t ? this.accepted * 100 / t : 100; }
  get counts(): { online: number; backup: number; down: number } {
    let online = 0, backup = 0, down = 0;
    for (const p of this.pools) {
      if (p.status === 'online') online++;
      else if (p.status === 'on_backup') backup++;
      else if (p.status === 'offline' || p.status === 'redistributed') down++;
    }
    return { online, backup, down };
  }
  get fans(): { speed: number; rpm: number }[] { return (this.info?.thermal?.fans || []).slice(0, 2); }
  fanLabel(i: number): string { return this.fans.length > 1 ? (i === 0 ? 'ASIC' : 'Voltage Regulator') : 'Fan'; }
  pct(v: number, min: number, max: number): number { return Math.max(0, Math.min(100, ((v || 0) - min) * 100 / (max - min))); }

  ghValue(gh?: number): string { const g = gh || 0; return g >= 1000 ? (g / 1000).toFixed(2) : g.toFixed(0); }
  ghUnit(gh?: number): string { return (gh || 0) >= 1000 ? 'TH/s' : 'GH/s'; }
  btc(sat?: number): string { return satToBtc(sat); }
  /** beta6: amounts in the coin of the selected pool (BTC 1e8 units, XEC 100, PPC 1e6) */
  coinOf(pool: number): string { return this.pools.find(p => p.pool === pool)?.coin || this.templates.find(t => t.pool === pool)?.coin || '?'; }
  amt(units?: number): string { return unitsToCoin(units, this.tpl?.unitsPerCoin || 1e8); }
  uptime(s?: number): string { return formatUptime(s); }
  /** "witness commitment aa21a9ed1234..." -> main "aa21a9ed1234…" + note */
  opMain(l?: string): string {
    if (!l) return '—';
    const m = /^witness commitment (\S+)$/.exec(l);
    return m ? m[1].replace(/\.\.\.$/, '…') : l;
  }
  opNote(l?: string): string { return l && l.startsWith('witness commitment') ? 'witness commitment' : ''; }

  color(pool: number): string { return SPLIT_COLORS[(pool - 1 + 6) % 6]; }
  label(st: string): string { return STATUS_LABEL[st] || st; }
  secs(s?: number): string {
    if (s === undefined || s === null) return '';
    return s >= 3600 ? (s / 3600).toFixed(1) + ' h' : s >= 60 ? Math.round(s / 60) + ' min' : s + ' s';
  }
  diff(d?: number): string {
    if (!d) return '—';
    const u = ['', 'k', 'M', 'G', 'T', 'P', 'E'];
    let i = 0; let v = d;
    while (v >= 1000 && i < u.length - 1) { v /= 1000; i++; }
    return (v >= 100 ? v.toFixed(0) : v.toFixed(v >= 10 ? 1 : 2)) + u[i];
  }
  trackPool(_: number, p: HcPoolStatus) { return p.pool; }

  /** v2 final (item 21): compact odds of a block - same maths as the Best Shares page */
  get odds(): { rows: { pool: number; name: string; coin: string; gh: number; net: number; day: number; year: number; color: string }[];
                totalGh: number; day: number; year: number; expected: string } {
    const rows = this.pools.filter(p => (p.networkDifficulty || 0) > 0).map(p => {
      const h = (p.gh || 0) * 1e9, net = p.networkDifficulty || 0;
      return { pool: p.pool, name: p.name || p.host || 'Pool ' + p.pool, coin: p.coin || '?', gh: p.gh || 0, net,
        day: blockChance(h, net, 86400), year: blockChance(h, net, 365.25 * 86400), color: this.color(p.pool) };
    });
    const totalGh = rows.reduce((a, r) => a + r.gh, 0);
    const day = 1 - rows.reduce((a, r) => a * (1 - r.day), 1);
    const year = 1 - rows.reduce((a, r) => a * (1 - r.year), 1);
    let expected = '—';
    if (day > 0 && day < 1) {
      const days = -1 / Math.log(1 - day);
      expected = days > 365.25 * 2 ? Math.round(days / 365.25).toLocaleString('en-GB') + ' years' : Math.round(days).toLocaleString('en-GB') + ' days';
    } else if (day >= 1) expected = 'under 1 day';
    return { rows, totalGh, day, year, expected };
  }
  /** odds as "1 in N" split for bold values: returns [prefix, value] */
  oddsParts(p: number): { pre: string; val: string } {
    const t = oddsLabel(p);
    const m = /^(.*?)([\d.,]+\s*[kMGTPE]?)$/.exec(t);
    return m ? { pre: m[1], val: m[2] } : { pre: '', val: t };
  }
  get chipTemps(): number[] { return (this.info?.thermal?.asicTemps || []).slice(0, 8); }
  get uptimeStr(): string { const u = this.info?.system?.uptime ?? this.info?.uptime; return u ? formatUptime(u) : '—'; }
  /** v2: shares in 0.01 % steps (presetCenti / effectiveCenti), permille for older firmware */
  effPct(p: HcPoolStatus): number { return p.effectiveCenti != null ? p.effectiveCenti / 100 : p.effectivePermille / 10; }
  presetPct(p: HcPoolStatus): number { return p.presetCenti != null ? p.presetCenti / 100 : p.presetPermille / 10; }
}
