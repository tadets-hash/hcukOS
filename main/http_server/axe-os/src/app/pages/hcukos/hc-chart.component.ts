// hcukOS beta5 - dashboard chart (layout D2): total + per-pool hashrate, ASIC / VR temperature and
// rejected shares over 1H / 3H / 24H / 7D. Data: /api/v2/hc/history (PSRAM rings + hourly NVS ring).
// The legend chips and the range are stored ON THE DEVICE (/api/v2/hc/ui), so they survive reboots,
// firmware updates and work the same in every browser.
import { Component, ElementRef, Input, NgZone, OnDestroy, OnInit, ViewChild } from '@angular/core';
import { Subscription, Subject, catchError, debounceTime, of, switchMap, timer } from 'rxjs';
import { HcHistory, HcService, SPLIT_COLORS } from './hc.service';

interface Chip { key: string; label: string; color: string; on: boolean; }
interface Line { key: string; d: string; color: string; width: number; dash?: string; }

const RANGES = ['1h', '3h', '24h', '7d', '30d'];
const REFRESH_MS: { [r: string]: number } = { '1h': 10000, '3h': 30000, '24h': 60000, '7d': 300000, '30d': 600000 };
const C_TOTAL = '#f6f5f5', C_ASIC = '#e05a5a', C_VR = '#3fd0c9', C_REJ = '#ff6b5f';

@Component({
  selector: 'hc-chart',
  template: `
  <div class="hcc-card">
    <div class="hcc-head">
      <span class="hcc-ttl">Nerd<em>*</em> Chart</span>
      <span class="hcc-note" *ngIf="hist?.error">{{ hist?.error }}</span>
      <span class="hcc-note" *ngIf="!hist?.error && hist && !hist.timeValid">clock not synced: times relative to now</span>
      <span class="hcc-note" *ngIf="range === '30d'">hourly averages · total + temperatures (no per-pool split)</span>
      <span class="hcc-ranges">
        <button type="button" *ngFor="let r of ranges" class="hcc-range" [class.on]="r === range" (click)="setRange(r)">{{ r.toUpperCase() }}</button>
      </span>
    </div>
    <div class="hcc-plot" #plot (mousemove)="hover($event)" (mouseleave)="hoverX = -1; tip = undefined">
      <svg [attr.viewBox]="'0 0 ' + W + ' ' + H" [attr.width]="W" [attr.height]="H">
        <rect [attr.x]="L" [attr.y]="T" [attr.width]="pw" [attr.height]="ph" fill="#071525"></rect>
        <g stroke="#1a2a44" stroke-width="1">
          <line *ngFor="let g of yLeft" [attr.x1]="L" [attr.x2]="L + pw" [attr.y1]="g.y" [attr.y2]="g.y"></line>
        </g>
        <path *ngFor="let l of lines; trackBy: trackLine" [attr.d]="l.d" fill="none" [attr.stroke]="l.color" [attr.stroke-width]="l.width"
              [attr.stroke-dasharray]="l.dash || null" stroke-linejoin="round" stroke-linecap="round"></path>
        <ng-container *ngIf="isOn('rej')">
          <g *ngFor="let r of rejMarks">
            <line [attr.x1]="r.x" [attr.x2]="r.x" [attr.y1]="T + ph" [attr.y2]="T + ph - r.h" [attr.stroke]="cRej" stroke-width="3" stroke-linecap="round"></line>
            <circle [attr.cx]="r.x" [attr.cy]="T + ph - r.h" r="3.5" [attr.fill]="cRej"><title>{{ r.title }}</title></circle>
          </g>
        </ng-container>
        <ng-container *ngIf="last && isOn('total')">
          <circle [attr.cx]="last.x" [attr.cy]="last.y" r="4.5" [attr.fill]="cTotal"></circle>
          <rect [attr.x]="last.x - 92" [attr.y]="last.y - 28" width="86" height="20" rx="10" fill="#1a1030" [attr.stroke]="cTotal" stroke-width="1"></rect>
          <text [attr.x]="last.x - 49" [attr.y]="last.y - 14" [attr.fill]="cTotal" font-size="11" text-anchor="middle" font-weight="700">{{ last.label }}</text>
        </ng-container>
        <text *ngFor="let g of yLeft" x="8" [attr.y]="g.y + 4" fill="#8aa0b8" font-size="13">{{ g.label }}</text>
        <text *ngFor="let g of yRight" [attr.x]="W - 6" [attr.y]="g.y + 4" fill="#8aa0b8" font-size="13" text-anchor="end">{{ g.label }}</text>
        <text *ngFor="let g of xTicks" [attr.x]="g.x" [attr.y]="H - 10" fill="#8aa0b8" font-size="12" text-anchor="middle">{{ g.label }}</text>
        <line *ngIf="hoverX >= 0" [attr.x1]="hoverX" [attr.x2]="hoverX" [attr.y1]="T" [attr.y2]="T + ph" stroke="#a3b2cc" stroke-dasharray="3 3"></line>
        <text *ngIf="!points" [attr.x]="L + pw / 2" [attr.y]="T + ph / 2" fill="#8aa0b8" font-size="14" text-anchor="middle">{{ hist ? 'collecting data…' : 'loading…' }}</text>
      </svg>
      <div class="hcc-tip" *ngIf="tip" [style.left.px]="tip.left">
        <div class="hcc-tip-t">{{ tip.time }}</div>
        <div *ngFor="let r of tip.rows"><i [style.background]="r.color"></i>{{ r.label }} <b>{{ r.value }}</b></div>
      </div>
    </div>
    <div class="hcc-legend">
      <button type="button" *ngFor="let c of chips; trackBy: trackChip" class="hcc-chip" [class.off]="!c.on" [style.--cc]="c.color"
              (click)="toggle(c)" [title]="(c.on ? 'Hide ' : 'Show ') + c.label"><i></i>{{ c.label }}</button>
    </div>
  </div>`,
  styleUrls: ['./hcukos.scss'],
})
export class HcChartComponent implements OnInit, OnDestroy {
  /** pool numbers (1..6) in use: chips are shown for these */
  @Input() set pools(v: number[]) { this.poolNrs = (v || []).slice().sort(); this.buildChips(); this.render(); }
  @Input() poolNames: { [pool: number]: string } = {};
  @ViewChild('plot', { static: true }) plotRef!: ElementRef<HTMLDivElement>;

  ranges = RANGES;
  range = '1h';
  hist?: HcHistory;
  chips: Chip[] = [];
  lines: Line[] = [];
  rejMarks: { x: number; h: number; title: string }[] = [];
  yLeft: { y: number; label: string }[] = [];
  yRight: { y: number; label: string }[] = [];
  xTicks: { x: number; label: string }[] = [];
  last?: { x: number; y: number; label: string };
  points = 0;
  hoverX = -1;
  tip?: { left: number; time: string; rows: { label: string; value: string; color: string }[] };
  cTotal = C_TOTAL; cRej = C_REJ;
  W = 1200; H = 320; L = 64; R = 56; T = 16; B = 34;
  get pw() { return Math.max(10, this.W - this.L - this.R); }
  get ph() { return this.H - this.T - this.B; }

  private poolNrs: number[] = [];
  private off = new Set<string>();
  private prefsLoaded = false;
  private reload$ = new Subject<void>();
  private save$ = new Subject<void>();
  private subs: Subscription[] = [];
  private ro?: ResizeObserver;
  private xs: number[] = [];
  private maxGh = 1; private tMin = 0; private tMax = 1; private cMin = 40; private cMax = 80;

  constructor(private hc: HcService, private zone: NgZone) {}

  ngOnInit(): void {
    this.measure();
    if (typeof ResizeObserver !== 'undefined') {
      this.ro = new ResizeObserver(() => this.zone.run(() => { if (this.measure()) this.render(); }));
      this.ro.observe(this.plotRef.nativeElement);
    }
    this.subs.push(this.hc.getUi().pipe(catchError(() => of(null))).subscribe(p => {
      if (p) {
        if (RANGES.includes(p.range)) this.range = p.range;
        this.off = new Set((p.chart || '').replace(/^off=/, '').split(',').filter(x => !!x));
      }
      this.prefsLoaded = true;
      this.buildChips();
      this.reload$.next();
    }));
    this.subs.push(this.reload$.pipe(
      switchMap(() => timer(0, REFRESH_MS[this.range] || 10000).pipe(
        switchMap(() => this.hc.getHistory(this.range).pipe(catchError(() => of(null)))),
      )),
    ).subscribe(h => { if (h) { this.hist = h; this.render(); } }));
    this.subs.push(this.save$.pipe(debounceTime(1200), switchMap(() =>
      this.hc.saveUi('off=' + Array.from(this.off).join(','), this.range).pipe(catchError(() => of(null)))),
    ).subscribe());
  }
  ngOnDestroy(): void { this.subs.forEach(s => s.unsubscribe()); this.ro?.disconnect(); }

  private measure(): boolean {
    const w = Math.round(this.plotRef?.nativeElement?.clientWidth || 0);
    if (w > 100 && w !== this.W) { this.W = w; return true; }
    return false;
  }

  isOn(key: string) { return !this.off.has(key); }
  setRange(r: string) {
    if (r === this.range) return;
    this.range = r; this.hist = undefined; this.render();
    this.reload$.next(); this.save$.next();
  }
  toggle(c: Chip) {
    if (this.off.has(c.key)) this.off.delete(c.key); else this.off.add(c.key);
    c.on = !c.on; this.render(); this.save$.next();
  }
  trackChip(_: number, c: Chip) { return c.key; }
  trackLine(_: number, l: Line) { return l.key; }

  private buildChips() {
    const c: Chip[] = [{ key: 'total', label: 'Total', color: C_TOTAL, on: true }];
    for (const p of this.poolNrs) c.push({ key: 'p' + p, label: 'P' + p, color: SPLIT_COLORS[p - 1], on: true });
    c.push({ key: 'asic', label: 'ASIC °C', color: C_ASIC, on: true });
    c.push({ key: 'vr', label: 'VR °C', color: C_VR, on: true });
    c.push({ key: 'rej', label: 'Rejected', color: C_REJ, on: true });
    for (const x of c) x.on = !this.off.has(x.key);
    this.chips = c;
  }

  private x(t: number) { return this.L + (t - this.tMin) / Math.max(1, this.tMax - this.tMin) * this.pw; }
  private yGh(v: number) { return this.T + this.ph - Math.min(1, Math.max(0, v / this.maxGh)) * this.ph; }
  private yC(v: number) { return this.T + this.ph - Math.min(1, Math.max(0, (v - this.cMin) / (this.cMax - this.cMin))) * this.ph; }

  private path(ts: number[], vs: (number | null)[], y: (v: number) => number, gap: number): string {
    let d = '', pen = false, prevT = 0;
    for (let i = 0; i < ts.length; i++) {
      const v = vs[i];
      if (v === null || v === undefined || isNaN(v as number)) { pen = false; continue; }
      if (pen && ts[i] - prevT > gap) pen = false;
      d += (pen ? ' L ' : ' M ') + this.x(ts[i]).toFixed(1) + ',' + y(v as number).toFixed(1);
      pen = true; prevT = ts[i];
    }
    return d.trim();
  }

  private fmtGh(gh: number, axis = false): string {
    if (this.maxGh >= 1000) return (gh / 1000).toFixed(axis ? (gh % 1000 ? 1 : 0) : 2) + (axis ? ' TH' : ' TH/s');
    return gh.toFixed(0) + (axis ? ' GH' : ' GH/s');
  }
  private fmtTime(t: number, withDay: boolean, axis = false): string {
    const h = this.hist;
    if (!h || !h.timeValid) {
      const s = Math.round(-t);
      return s <= 0 ? 'now' : s >= 3600 ? `-${(s / 3600).toFixed(s % 3600 ? 1 : 0)}h` : `-${Math.round(s / 60)}m`;
    }
    const o: Intl.DateTimeFormatOptions = { timeZone: 'Europe/London', hour: '2-digit', minute: '2-digit', hour12: false };
    // 30d: axis ticks show the date only (alpha.2 printed a bare hour, "9 Nov, 14"); the tooltip shows date + hh:mm
    if (withDay && this.range === '30d') { o.day = 'numeric'; o.month = 'short'; if (axis) { delete o.hour; delete o.minute; delete o.hour12; } }
    else if (withDay) { o.weekday = 'short'; }
    return new Date(t * 1000).toLocaleString('en-GB', o);
  }

  render() {
    const h = this.hist;
    this.lines = []; this.rejMarks = []; this.last = undefined; this.points = 0; this.xs = [];
    const win = h?.windowS || { '1h': 3600, '3h': 10800, '24h': 86400, '7d': 604800, '30d': 2592000 }[this.range] || 3600;
    // v2: the 30 day view keeps total hashrate + temperatures per hour (no per-pool split)
    const poolsOn = this.range !== '30d';
    this.tMax = h && h.timeValid ? h.now : 0;
    this.tMin = this.tMax - win;
    const n = h && !h.error ? (h.t || []).length : 0;
    // scales
    let maxGh = 0, cmin = 1e9, cmax = -1e9;
    for (let i = 0; i < n; i++) {
      if (this.isOn('total')) maxGh = Math.max(maxGh, h!.total[i] || 0);
      if (poolsOn) for (const p of this.poolNrs) if (this.isOn('p' + p)) maxGh = Math.max(maxGh, h!.pools[p - 1]?.[i] || 0);
      for (const k of ['asic', 'vr'] as const) {
        const v = h![k][i];
        if (v !== null && v !== undefined && this.isOn(k) && v > 0) { cmin = Math.min(cmin, v); cmax = Math.max(cmax, v); }
      }
    }
    const nice = (v: number) => {
      if (v <= 0) return 1000;
      const e = Math.pow(10, Math.floor(Math.log10(v))); const m = v / e;
      return (m <= 1 ? 1 : m <= 2 ? 2 : m <= 2.5 ? 2.5 : m <= 3 ? 3 : m <= 4 ? 4 : m <= 5 ? 5 : m <= 6 ? 6 : m <= 8 ? 8 : 10) * e;
    };
    this.maxGh = nice(maxGh * 1.15 || 1000);
    this.cMin = cmin < 1e9 ? Math.min(40, Math.floor((cmin - 5) / 10) * 10) : 40;
    this.cMax = cmax > -1e9 ? Math.max(80, Math.ceil((cmax + 5) / 10) * 10) : 80;
    this.yLeft = [0, 1, 2, 3].map(i => { const v = this.maxGh * (3 - i) / 3; return { y: this.yGh(v), label: this.fmtGh(v, true) }; });
    const cs = (this.cMax - this.cMin) / 4;
    this.yRight = [0, 1, 2, 3, 4].map(i => { const v = this.cMax - cs * i; return { y: this.yC(v), label: v.toFixed(0) + ' °C' }; });
    const ticks = 5;
    this.xTicks = Array.from({ length: ticks }, (_, i) => {
      const t = this.tMin + (this.tMax - this.tMin) * i / (ticks - 1);
      return { x: this.x(t), label: this.fmtTime(t, this.range === '7d' || this.range === '30d', true) };
    });
    if (!h || h.error || !n) return;
    this.points = n;
    const ts = h.t;
    this.xs = ts.map(t => this.x(t));
    const gap = Math.max(60, (h.step || 10) * 3, this.range === '7d' || this.range === '30d' ? 3 * 3600 + 60 : 0);
    // pools first, total on top, temperatures dashed on the °C scale
    for (const p of this.poolNrs) {
      if (!poolsOn || !this.isOn('p' + p)) continue;
      const vs = (h.pools[p - 1] || []).map(v => v as number | null);
      this.lines.push({ key: 'p' + p, d: this.path(ts, vs, v => this.yGh(v), gap), color: SPLIT_COLORS[p - 1], width: 1.9 });
    }
    if (this.isOn('total')) this.lines.push({ key: 'total', d: this.path(ts, h.total, v => this.yGh(v), gap), color: C_TOTAL, width: 2.6 });
    if (this.isOn('asic')) this.lines.push({ key: 'asic', d: this.path(ts, h.asic, v => this.yC(v), gap), color: C_ASIC, width: 1.8, dash: '5 3' });
    if (this.isOn('vr')) this.lines.push({ key: 'vr', d: this.path(ts, h.vr, v => this.yC(v), gap), color: C_VR, width: 1.8, dash: '5 3' });
    // rejects: one stem per event (stacked when several land in the same pixel column)
    const cols = new Map<number, number>();
    for (const r of h.rejects || []) {
      if (r.t < this.tMin) continue;
      const x = Math.round(this.x(r.t) / 3) * 3;
      const c = (cols.get(x) || 0) + 1; cols.set(x, c);
      this.rejMarks.push({ x, h: Math.min(60, 10 + c * 6), title: `rejected share · P${r.pool} · ${this.fmtTime(r.t, true)}` });
    }
    const li = n - 1;
    this.last = { x: this.x(ts[li]), y: this.yGh(h.total[li] || 0), label: this.fmtGh(h.total[li] || 0) };
  }

  hover(ev: MouseEvent) {
    const h = this.hist;
    if (!h || !this.xs.length) { this.tip = undefined; return; }
    const rect = this.plotRef.nativeElement.getBoundingClientRect();
    const mx = ev.clientX - rect.left;
    let bi = 0, bd = 1e9;
    for (let i = 0; i < this.xs.length; i++) { const d = Math.abs(this.xs[i] - mx); if (d < bd) { bd = d; bi = i; } }
    if (bd > 40) { this.hoverX = -1; this.tip = undefined; return; }
    this.hoverX = this.xs[bi];
    const rows: { label: string; value: string; color: string }[] = [];
    if (this.isOn('total')) rows.push({ label: 'Total', value: this.fmtGh(h.total[bi] || 0), color: C_TOTAL });
    if (this.range !== '30d') for (const p of this.poolNrs) if (this.isOn('p' + p)) rows.push({ label: 'P' + p + (this.poolNames[p] ? ' ' + this.poolNames[p] : ''), value: this.fmtGh(h.pools[p - 1]?.[bi] || 0), color: SPLIT_COLORS[p - 1] });
    if (this.isOn('asic') && h.asic[bi] != null) rows.push({ label: 'ASIC', value: (h.asic[bi] as number).toFixed(1) + ' °C', color: C_ASIC });
    if (this.isOn('vr') && h.vr[bi] != null) rows.push({ label: 'VR', value: (h.vr[bi] as number).toFixed(1) + ' °C', color: C_VR });
    this.tip = { left: Math.min(this.W - 190, Math.max(0, this.hoverX + 12)), time: this.fmtTime(h.t[bi], this.range !== '1h'), rows };
  }
}
