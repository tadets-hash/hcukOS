// hcukOS v2.0.0-alpha.4 - dashboard hashrate graphs (approved mockups 3-24h-clock / 4-heartbeat-strip):
//   * "Clock" view (default): 24-hour radial clock of the total hashrate (last 24 h, /api/v2/hc/history?range=24h)
//     with the 7-day average per hour of day (range=7d) as a band; the rings are labelled in TH/s (GH/s when small),
//     plus the heartbeat strip: one row per pool, a spike for every accepted share (live, from the accepted
//     counters in /api/v2/hc/status that the dashboard already polls every 5 s).
//   * "Classic" view: the unchanged <hc-chart> (1H / 3H / 24H / 7D).
// The choice is kept in this browser (localStorage "hcGraphView"). Read-only: no new firmware data.
import { Component, Input, OnDestroy, OnInit } from '@angular/core';
import { Subscription, catchError, of, switchMap, timer } from 'rxjs';
import { HcHistory, HcPoolStatus, HcService, SPLIT_COLORS } from './hc.service';

const VIEW_KEY = 'hcGraphView';
const TZ = 'Europe/London';
const C_TODAY = '#F26A1B';

@Component({
  selector: 'hc-graphs',
  template: `
  <div class="hcg-switch">
    <span class="hcg-switch-l">Hashrate graph</span>
    <button type="button" class="hcc-range" [class.on]="view === 'clock'" (click)="setView('clock')">Clock</button>
    <button type="button" class="hcc-range" [class.on]="view === 'classic'" (click)="setView('classic')">Classic</button>
  </div>
  <hc-chart *ngIf="view === 'classic'" [pools]="pools" [poolNames]="poolNames"></hc-chart>
  <ng-container *ngIf="view === 'clock'">
    <hc-clock></hc-clock>
    <hc-heartbeat [status]="status" [poolNames]="poolNames"></hc-heartbeat>
  </ng-container>`,
  styleUrls: ['./hcukos.scss'],
})
export class HcGraphsComponent {
  @Input() pools: number[] = [];
  @Input() poolNames: { [pool: number]: string } = {};
  @Input() status: HcPoolStatus[] = [];
  view: 'clock' | 'classic' = 'clock';
  constructor() {
    try { const v = localStorage.getItem(VIEW_KEY); if (v === 'classic' || v === 'clock') this.view = v; } catch { /* private mode */ }
  }
  setView(v: 'clock' | 'classic') {
    this.view = v;
    try { localStorage.setItem(VIEW_KEY, v); } catch { /* private mode */ }
  }
}

// ------------------------------------------------------------------------------------------------
@Component({
  selector: 'hc-clock',
  template: `
  <div class="hcc-card hcg-clock-card">
    <div class="hcc-head">
      <span class="hcc-ttl">{{ lap === '7d' ? '7-day clock' : '24-hour clock' }} <em>·</em> {{ lap === '7d' ? 'this week vs last week' : 'last 24 h vs 7-day average' }}</span>
      <span class="hcc-ranges hcg-lap">
        <button type="button" class="hcc-range" [class.on]="lap === '24h'" (click)="setLap('24h')">24h</button>
        <button type="button" class="hcc-range" [class.on]="lap === '7d'" (click)="setLap('7d')">7 days</button>
      </span>
      <span class="hcc-note" *ngIf="h?.error">{{ h?.error }}</span>
      <span class="hcc-note" *ngIf="h && !h.error && !h.timeValid">clock not synced: hours estimated from this browser</span>
    </div>
    <div class="hcg-clock-wrap">
      <svg class="hcg-clock" viewBox="0 0 560 560" role="img" aria-label="24-hour hashrate clock">
        <circle [attr.cx]="C" [attr.cy]="C" [attr.r]="R + 14" fill="#0b1c33" stroke="#1c2a44"></circle>
        <circle *ngFor="let g of rings" [attr.cx]="C" [attr.cy]="C" [attr.r]="g.r" fill="none" stroke="#22385a" stroke-width="1"></circle>
        <line *ngFor="let s of spokes" [attr.x1]="C" [attr.y1]="C" [attr.x2]="s.x" [attr.y2]="s.y" stroke="#1d3050" stroke-width="1"></line>
        <path *ngIf="avgD && lap === '24h'" [attr.d]="avgD" fill="none" stroke="#9fb4d6" stroke-opacity=".35" stroke-width="10" stroke-linejoin="round"></path>
        <!-- v2 final (item 24): previous lap in dimmed orange, fading just ahead of the now line -->
        <path *ngFor="let s of prevSegs" [attr.d]="s.d" fill="none" [attr.stroke]="cToday" [attr.stroke-opacity]="s.o" stroke-width="2" stroke-linejoin="round" stroke-linecap="round"></path>
        <path *ngIf="fillD" [attr.d]="fillD" [attr.fill]="cToday" fill-opacity=".13" stroke="none"></path>
        <path *ngIf="lineD" [attr.d]="lineD" fill="none" [attr.stroke]="cToday" stroke-width="2.4" stroke-linejoin="round" stroke-linecap="round"></path>
        <line *ngIf="nowMark" [attr.x1]="C" [attr.y1]="C" [attr.x2]="nowMark.x" [attr.y2]="nowMark.y" stroke="#f6f5f5" stroke-opacity=".55" stroke-width="1.2" stroke-dasharray="4 4"></line>
        <circle *ngIf="lastPt" [attr.cx]="lastPt.x" [attr.cy]="lastPt.y" r="5" [attr.fill]="cToday" stroke="#071525" stroke-width="2"></circle>
        <text *ngFor="let l of hourLabels" [attr.x]="l.x" [attr.y]="l.y + 5" text-anchor="middle" fill="#8aa0b8" font-size="14">{{ l.t }}</text>
        <g *ngFor="let g of rings"><ng-container *ngIf="hasData">
          <rect [attr.x]="C + g.r - 29" [attr.y]="C + 7" width="58" height="17" rx="8" fill="#071525" fill-opacity=".78"></rect>
          <text [attr.x]="C + g.r" [attr.y]="C + 20" text-anchor="middle" fill="#dfe7f3" font-size="12.5" font-weight="700">{{ g.label }}</text>
        </ng-container></g>
        <text *ngIf="!lineD" [attr.x]="C" [attr.y]="C + 40" text-anchor="middle" fill="#8aa0b8" font-size="15">{{ h ? 'collecting data…' : 'loading…' }}</text>
        <g *ngIf="lastPt">
          <rect [attr.x]="C - 62" [attr.y]="C - 46" width="124" height="40" rx="10" fill="#071525" fill-opacity=".72"></rect>
          <text [attr.x]="C" [attr.y]="C - 31" text-anchor="middle" fill="#8aa0b8" font-size="11">now</text>
          <text [attr.x]="C" [attr.y]="C - 13" text-anchor="middle" fill="#f6f5f5" font-size="18" font-weight="800">{{ nowLabel }}</text>
        </g>
      </svg>
      <div class="hcg-legend">
        <span *ngIf="lap === '24h'"><i class="hcg-sw-avg"></i>7-day average ({{ avgDays }})</span>
        <span><i class="hcg-sw-today"></i>{{ lap === '7d' ? 'this week' : 'last 24 h' }}</span>
        <span *ngIf="prevSegs.length"><i class="hcg-sw-prev"></i>{{ lap === '7d' ? 'last week' : 'previous 24 h' }}</span>
        <span><i class="hcg-sw-now"></i>now</span>
        <span *ngIf="peakLabel">peak {{ peakLabel }}</span>
      </div>
    </div>
  </div>`,
  styleUrls: ['./hcukos.scss'],
})
export class HcClockComponent implements OnInit, OnDestroy {
  readonly C = 280; readonly R = 215;
  cToday = C_TODAY;
  h?: HcHistory;
  private week?: HcHistory;
  rings: { r: number; label: string }[] = [];
  spokes: { x: number; y: number }[] = [];
  hourLabels: { x: number; y: number; t: string }[] = [];
  lineD = ''; fillD = ''; avgD = '';
  // item 2 / 24
  lap: '24h' | '7d' = '24h';
  prevSegs: { d: string; o: number }[] = [];
  private month?: HcHistory;
  private dayLabels: { x: number; y: number; t: string }[] = [];
  private hourLab: { x: number; y: number; t: string }[] = [];
  lastPt?: { x: number; y: number };
  nowMark?: { x: number; y: number; lx: number; ly: number };
  nowLabel = ''; peakLabel = ''; avgDays = 'no data yet';
  hasData = false; // ring labels only once there is something to measure
  private subs: Subscription[] = [];
  private fmt = new Intl.DateTimeFormat('en-GB', { timeZone: TZ, hour: '2-digit', minute: '2-digit', second: '2-digit', hour12: false });

  constructor(private hc: HcService) {
    for (let i = 0; i < 24; i++) {
      const a = this.ang(i * 3600);
      this.spokes.push({ x: this.C + Math.cos(a) * (this.R + 14), y: this.C + Math.sin(a) * (this.R + 14) });
      this.hourLabels.push({ x: this.C + Math.cos(a) * (this.R + 34), y: this.C + Math.sin(a) * (this.R + 34), t: String(i).padStart(2, '0') });
    }
    this.hourLab = this.hourLabels;
    const days = ['Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat', 'Sun'];
    for (let i = 0; i < 7; i++) {
      const a = (i / 7) * 2 * Math.PI - Math.PI / 2;
      this.dayLabels.push({ x: this.C + Math.cos(a) * (this.R + 34), y: this.C + Math.sin(a) * (this.R + 34), t: days[i] });
    }
    try { if (localStorage.getItem('hcClockLap') === '7d') this.lap = '7d'; } catch { /* private mode */ }
    this.applyLapLabels();
    this.render();
  }

  setLap(l: '24h' | '7d') {
    this.lap = l;
    try { localStorage.setItem('hcClockLap', l); } catch { /* private mode */ }
    this.applyLapLabels();
    this.render();
  }
  private applyLapLabels() { this.hourLabels = this.lap === '7d' ? this.dayLabels : this.hourLab; }

  ngOnInit(): void {
    this.subs.push(timer(3000, 600000).pipe(switchMap(() => this.hc.getHistory('30d').pipe(catchError(() => of(null)))))
      .subscribe(h => { if (h) { this.month = h; this.render(); } }));
    this.subs.push(timer(0, 60000).pipe(switchMap(() => this.hc.getHistory('24h').pipe(catchError(() => of(null)))))
      .subscribe(h => { if (h) { this.h = h; this.render(); } }));
    this.subs.push(timer(1500, 600000).pipe(switchMap(() => this.hc.getHistory('7d').pipe(catchError(() => of(null)))))
      .subscribe(h => { if (h) { this.week = h; this.render(); } }));
  }
  ngOnDestroy(): void { this.subs.forEach(s => s.unsubscribe()); }

  /** seconds since local (UK) midnight -> angle, 00:00 at the top, clockwise */
  private ang(sod: number) { return (sod / (this.lap === '7d' ? 7 * 86400 : 86400)) * 2 * Math.PI - Math.PI / 2; }
  /** position of a sample inside the current lap, in seconds */
  private lapPos(unix: number) { return this.lap === '7d' ? this.sow(unix) : this.sod(unix); }
  /** absolute unix seconds of a history sample (relative seconds when the miner clock is not synced) */
  private abs(h: HcHistory, t: number) { return h.timeValid ? t : Date.now() / 1000 + t; }
  private sod(unix: number): number {
    const p = this.fmt.formatToParts(new Date(unix * 1000));
    const g = (k: string) => Number(p.find(x => x.type === k)?.value || 0);
    return ((g('hour') % 24) * 3600 + g('minute') * 60 + g('second'));
  }
  /** item 24: the lap before the current one, dimmed orange, fading over the ~1/12 lap just ahead of "now" */
  private drawPrev(src: HcHistory | undefined, cur: HcHistory | undefined, rv: (v: number) => number, top: number) {
    this.prevSegs = [];
    if (!src || !(src.t || []).length) return;
    const lapS = this.lap === '7d' ? 7 * 86400 : 86400;
    const ref = cur || src;
    const nowU = ref.timeValid ? ref.now : Date.now() / 1000;
    const nowPos = this.lapPos(nowU);
    const step = src.step || 600;
    const gap = Math.max(180, step * 3) * (this.lap === '7d' ? 2 : 1);
    const fade = lapS / 12;
    let pen = false, prevT = 0, prevPos = -1;
    let segD = '', segO = -1;
    const push = () => { if (segD.includes('L')) this.prevSegs.push({ d: segD.trim(), o: Math.max(0, segO) }); segD = ''; };
    for (let i = 0; i < src.t.length; i++) {
      const v = src.total[i];
      const u = this.abs(src, src.t[i]);
      const age = nowU - u;
      if (v == null || isNaN(v) || age <= lapS - step || age > 2 * lapS + step) { pen = false; continue; }
      const pos = this.lapPos(u);
      // break at gaps and where the lap wraps around
      if (pen && (u - prevT > gap || pos < prevPos)) pen = false;
      const a = this.ang(pos);
      const pt = `${(this.C + Math.cos(a) * rv(v)).toFixed(1)},${(this.C + Math.sin(a) * rv(v)).toFixed(1)}`;
      // distance ahead of now, clockwise, in lap seconds: small = just ahead = faded
      const ahead = ((pos - nowPos) + lapS) % lapS;
      const o = 0.42 * Math.min(1, ahead / fade) * (ahead > lapS - fade * 0.25 ? Math.max(0, (lapS - ahead) / (fade * 0.25)) : 1);
      const ob = Math.round(o * 20) / 20;
      if (!pen) { push(); segD = 'M ' + pt; segO = ob; }
      else if (ob !== segO) { segD += ' L ' + pt; push(); segD = 'M ' + pt; segO = ob; }
      else segD += ' L ' + pt;
      pen = true; prevT = u; prevPos = pos;
    }
    push();
  }

  private wfmt = new Intl.DateTimeFormat('en-GB', { timeZone: TZ, weekday: 'short' });
  /** seconds since Monday 00:00 UK time (0 .. 7 days) */
  private sow(unix: number): number {
    const wd = ['Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat', 'Sun'].indexOf(this.wfmt.format(new Date(unix * 1000)));
    return (wd < 0 ? 0 : wd) * 86400 + this.sod(unix);
  }
  private fmtGh(gh: number, max: number, dec = 1) {
    return max >= 1000 ? (gh / 1000).toFixed(dec) + ' TH/s' : gh.toFixed(0) + ' GH/s';
  }

  render() {
    const h = this.h && !this.h.error ? this.h : undefined;
    const w = this.week && !this.week.error ? this.week : undefined;
    // per hour of day average from the 7-day history (hourly or finer samples)
    const sum = new Array(24).fill(0), cnt = new Array(24).fill(0);
    let firstT = Infinity, lastT = -Infinity;
    if (w) for (let i = 0; i < (w.t || []).length; i++) {
      const v = w.total[i];
      if (v == null || isNaN(v)) continue;
      const u = this.abs(w, w.t[i]);
      const hr = Math.floor(this.sod(u) / 3600) % 24;
      sum[hr] += v; cnt[hr]++;
      firstT = Math.min(firstT, u); lastT = Math.max(lastT, u);
    }
    const avg = sum.map((s, i) => cnt[i] ? s / cnt[i] : null);
    // scale: the larger of the 24 h max and the averages, rounded to a "nice" value
    let max = 0;
    if (h) for (const v of h.total || []) if (v > max) max = v;
    const m30 = this.month && !this.month.error ? this.month : undefined;
    const cur: HcHistory | undefined = this.lap === '7d' ? w : h;          // current lap
    const prevSrc: HcHistory | undefined = this.lap === '7d' ? m30 : w;    // previous lap is inside this longer history
    if (this.lap === '7d' && w) for (const v of w.total || []) if (v > max) max = v;
    for (const v of avg) if (v != null && v > max) max = v;
    const nice = (v: number) => {
      if (v <= 0) return 1000;
      const e = Math.pow(10, Math.floor(Math.log10(v))); const m = v / e;
      return (m <= 1 ? 1 : m <= 1.2 ? 1.2 : m <= 1.6 ? 1.6 : m <= 2 ? 2 : m <= 2.4 ? 2.4 : m <= 3.2 ? 3.2 : m <= 4 ? 4 : m <= 6 ? 6 : m <= 8 ? 8 : 10) * e;
    };
    // the outer ring is a value divisible by 4, so every ring has a round label (e.g. 2 / 4 / 6 / 8 TH/s)
    const top = nice(max * 1.02 || 1000);
    this.hasData = max > 0;
    const rv = (v: number) => this.R * Math.min(1, Math.max(0, v / top));
    this.rings = [1, 2, 3, 4].map(k => {
      const v = top * k / 4;
      const th = v / 1000;
      return { r: rv(v), label: top >= 1000 ? String(+th.toFixed(2)) + ' TH/s' : v.toFixed(0) + ' GH/s' };
    });
    // 7-day average band (needs at least one hour of history)
    const days = isFinite(firstT) ? (lastT - firstT) / 86400 : 0;
    this.avgDays = !isFinite(firstT) ? 'no data yet' : days >= 1 ? days.toFixed(days >= 6.95 ? 0 : 1) + ' days' : Math.max(1, Math.round(days * 24)) + ' h so far';
    const ap: string[] = [];
    for (let i = 0; i < 24; i++) {
      const v = avg[i]; if (v == null) continue;
      const a = this.ang(i * 3600 + 1800);
      ap.push(`${(this.C + Math.cos(a) * rv(v)).toFixed(1)},${(this.C + Math.sin(a) * rv(v)).toFixed(1)}`);
    }
    this.avgD = ap.length >= 2 ? 'M ' + ap.join(' L ') + (ap.length === 24 ? ' Z' : '') : '';
    // last 24 h, plotted at its time of day; gaps (no samples) break the line
    this.lineD = ''; this.fillD = ''; this.lastPt = undefined; this.nowMark = undefined; this.nowLabel = ''; this.peakLabel = '';
    const n = cur ? (cur.t || []).length : 0;
    this.prevSegs = [];
    if (!cur || !n) { this.drawPrev(prevSrc, cur, rv, top); return; }
    const hc2 = cur;
    const step = hc2.step || 60;
    const gap = Math.max(180, step * 3);
    const lapS = this.lap === '7d' ? 7 * 86400 : 86400;
    const nowU = hc2.timeValid ? hc2.now : Date.now() / 1000;
    let d = '', fill = '', pen = false, prev = 0, seg: string[] = [], peak = 0;
    const flush = () => { if (seg.length >= 2) fill += ` M ${this.C},${this.C} L ` + seg.join(' L ') + ' Z'; seg = []; };
    for (let i = 0; i < n; i++) {
      const v = hc2.total[i];
      if (v == null || isNaN(v)) { pen = false; flush(); continue; }
      const u = this.abs(hc2, hc2.t[i]);
      if (u < nowU - lapS - 60) continue; // current lap only
      if (pen && u - prev > gap) { pen = false; flush(); }
      const a = this.ang(this.lapPos(u));
      const x = this.C + Math.cos(a) * rv(v), y = this.C + Math.sin(a) * rv(v);
      const pt = `${x.toFixed(1)},${y.toFixed(1)}`;
      d += (pen ? ' L ' : ' M ') + pt; seg.push(pt);
      pen = true; prev = u; peak = Math.max(peak, v);
      if (i === n - 1) { this.lastPt = { x, y }; this.nowLabel = this.fmtGh(v, top, 2); }
    }
    flush();
    this.lineD = d.trim(); this.fillD = fill.trim();
    this.peakLabel = peak > 0 ? this.fmtGh(peak, top, 2) : '';
    const an = this.ang(this.lapPos(nowU));
    this.drawPrev(prevSrc, cur, rv, top);
    this.nowMark = { x: this.C + Math.cos(an) * (this.R + 14), y: this.C + Math.sin(an) * (this.R + 14),
                     lx: this.C + Math.cos(an) * (this.R + 52), ly: this.C + Math.sin(an) * (this.R + 52) };
  }
}

// ------------------------------------------------------------------------------------------------
interface Beat { t: number[]; last?: number; offlineSince?: number; }
interface BeatRow { pool: number; label: string; color: string; d: string; offX: number | null; tag: string; count: number; }

@Component({
  selector: 'hc-heartbeat',
  template: `
  <div class="hcc-card hcg-hb-card">
    <div class="hcc-head">
      <span class="hcc-ttl">Heartbeat <em>·</em> live shares per pool</span>
      <span class="hcc-note">last {{ winMin }} min · each spike = an accepted share · live since this page was opened</span>
    </div>
    <div class="hcg-hb-empty" *ngIf="!rows.length">waiting for pool status…</div>
    <div class="hcg-hb-row" *ngFor="let r of rows; trackBy: trackRow">
      <span class="hcg-hb-name" [style.color]="r.color" [title]="r.label">{{ r.label }}</span>
      <svg class="hcg-hb-svg" [attr.viewBox]="'0 0 ' + W + ' 40'" preserveAspectRatio="none">
        <path [attr.d]="r.d" fill="none" [attr.stroke]="r.color" stroke-width="1.6" stroke-linejoin="round" vector-effect="non-scaling-stroke"></path>
        <line *ngIf="r.offX != null" [attr.x1]="r.offX" [attr.x2]="W" y1="26" y2="26" stroke="#e5484d" stroke-width="3" vector-effect="non-scaling-stroke"></line>
      </svg>
      <span class="hcg-hb-tag" [class.off]="r.tag === 'OFFLINE'" [class.bak]="r.tag === 'BACKUP'">{{ r.tag || (r.count + (r.count === 1 ? ' share' : ' shares')) }}</span>
    </div>
    <div class="hcg-hb-axis" *ngIf="rows.length"><span>-{{ winMin }} min</span><span>-{{ winMin / 2 }} min</span><span>now</span></div>
  </div>`,
  styleUrls: ['./hcukos.scss'],
})
export class HcHeartbeatComponent implements OnInit, OnDestroy {
  @Input() poolNames: { [pool: number]: string } = {};
  @Input() set status(v: HcPoolStatus[] | null | undefined) { this.ingest(v || []); }
  readonly W = 1000;
  readonly winMin = 5;
  rows: BeatRow[] = [];
  private beats = new Map<number, Beat>();
  private pools: HcPoolStatus[] = [];
  private lastPoll = 0;
  private sub?: Subscription;

  ngOnInit(): void { this.sub = timer(0, 1000).subscribe(() => this.render()); }
  ngOnDestroy(): void { this.sub?.unsubscribe(); }
  trackRow(_: number, r: { pool: number }) { return r.pool; }

  private ingest(all: HcPoolStatus[]) {
    const list = all.filter(p => p.connection > 0); // pools in use (as the pool cards)
    const now = Date.now();
    const since = this.lastPoll && now - this.lastPoll < 30000 ? this.lastPoll : now - 5000;
    for (const p of list) {
      let b = this.beats.get(p.pool);
      if (!b) { b = { t: [] }; this.beats.set(p.pool, b); }
      const acc = p.accepted;
      if (acc != null) {
        if (b.last != null && acc > b.last) {
          // the counters are polled every 5 s: spread the new shares over that interval
          const k = Math.min(acc - b.last, 20);
          for (let i = 1; i <= k; i++) b.t.push(since + (now - since) * i / (k + 1));
        }
        b.last = acc; // a lower value = counter reset (reconnect): new baseline, no spike
      }
      const off = p.status === 'offline' || p.status === 'redistributed';
      if (off && b.offlineSince == null) b.offlineSince = p.offlineForS != null ? now - p.offlineForS * 1000 : now;
      if (!off) b.offlineSince = undefined;
    }
    this.pools = list;
    this.lastPoll = now;
    this.render();
  }

  render() {
    const now = Date.now(), win = this.winMin * 60000, t0 = now - win;
    const x = (t: number) => (t - t0) / win * this.W;
    const rows: BeatRow[] = [];
    for (const p of this.pools) {
      const b = this.beats.get(p.pool);
      if (!b) continue;
      b.t = b.t.filter(t => t >= t0);
      const base = 26;
      let d = `M 0,${base}`;
      for (const t of b.t) {
        const cx = x(t);
        d += ` L ${(cx - 4).toFixed(1)},${base} L ${(cx - 1.5).toFixed(1)},${base - 20} L ${(cx + 1).toFixed(1)},${base + 8} L ${(cx + 3.5).toFixed(1)},${base}`;
      }
      const off = b.offlineSince != null;
      const offX = off ? Math.max(0, x(b.offlineSince!)) : null;
      d += ` L ${off ? offX!.toFixed(1) : this.W},${base}`;
      const nm = this.poolNames[p.pool] || p.name || '';
      rows.push({
        pool: p.pool, label: 'P' + p.pool + (nm ? ' ' + nm : ''), color: SPLIT_COLORS[(p.pool - 1) % SPLIT_COLORS.length], d, offX,
        tag: off ? 'OFFLINE' : p.status === 'on_backup' ? 'BACKUP' : '', count: b.t.length,
      });
    }
    this.rows = rows;
  }
}
