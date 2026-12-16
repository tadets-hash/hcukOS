// hcukOS beta5 - web alert toast (every page): POSSIBLE BLOCK! (never "block found": the pool decides)
// and NEW BEST (all time / 24 hours). Polls /api/v2/hc/alerts?since=<seq>. Layout per the approved
// mockups web-possible-block.png / web-new-best.png.
import { Component, OnDestroy, OnInit } from '@angular/core';
import { Subscription, catchError, interval, of, startWith, switchMap, filter } from 'rxjs';
import { HcAlert, HcService, formatUptime } from './hc.service';

const SEEN_KEY = 'hcukos.alertsSeen';
const SHOW_WINDOW_S = 10 * 60; // alerts older than this are not popped up on page load

@Component({
  selector: 'hc-alert-toast',
  template: `
  <ng-container *ngIf="cur as a">
    <div class="hca-backdrop" (click)="close()"></div>
    <div class="hca-toast" [class.hca-best]="a.type !== 'possible_block'" role="alertdialog" aria-live="assertive">
      <div class="hca-head">
        <span class="hca-title">{{ title(a) }}</span>
        <span class="hca-pill" *ngIf="a.type === 'best_all_time'">All time</span>
        <span class="hca-pill" *ngIf="a.type === 'best_24h'">24 hours</span>
        <button type="button" class="hca-close" (click)="close()" aria-label="Close">×</button>
      </div>
      <ng-container *ngIf="a.type === 'possible_block' || a.type === 'test'; else bestTpl">
        <div class="hca-vals">
          <div><div class="hca-v">{{ num(a.diff) }}<small>{{ unit(a.diff) }}</small></div><div class="hca-k">Share</div></div>
          <div class="hca-gt">&gt;</div>
          <div><div class="hca-v">{{ num(a.other) }}<small>{{ unit(a.other) }}</small></div><div class="hca-k">Network</div></div>
        </div>
        <div class="hca-meta">
          <span class="hca-coin">{{ a.coin || 'BTC' }}</span>
          <span *ngIf="a.poolName">{{ a.poolName }}</span>
          <span>{{ host }}</span>
          <span *ngIf="a.worker">{{ a.worker }}</span>
          <span *ngIf="a.ts">{{ clock(a.ts) }}</span>
        </div>
        <div class="hca-box">{{ a.type === 'test' ? 'test alert · nothing was found' : 'check pool to confirm' }}</div>
      </ng-container>
      <ng-template #bestTpl>
        <div class="hca-vals hca-sep">
          <div><div class="hca-v">{{ num(a.diff) }}<small>{{ unit(a.diff) }}</small></div><div class="hca-k">Difficulty</div></div>
          <div></div>
          <div><div class="hca-v hca-dim">{{ num(a.other) }}<small>{{ unit(a.other) }}</small></div><div class="hca-k">Previous best</div></div>
        </div>
        <div class="hca-meta">
          <span *ngIf="a.worker">{{ a.worker }}</span>
          <span *ngIf="a.poolName">{{ a.poolName }}</span>
          <span>{{ host }}</span>
        </div>
        <div class="hca-box">session uptime {{ uptime(a.uptimeS) }}</div>
      </ng-template>
      <div class="hca-lcd" *ngIf="lcdLatched">
        <span>LCD is holding “{{ lcdTitle }}”</span>
        <button type="button" class="hca-dismiss" (click)="dismissLcd(); close()">Dismiss on LCD</button>
      </div>
      <div class="hca-more" *ngIf="queue.length > 1">+{{ queue.length - 1 }} more alert{{ queue.length > 2 ? 's' : '' }}</div>
    </div>
  </ng-container>
  <!-- rc.2 (item 9): latched LCD alert without a web toast -> small chip with Dismiss -->
  <div class="hca-chip" *ngIf="!cur && lcdLatched" role="status">
    <span class="hca-chip-dot" [class.hca-chip-block]="lcdAlert === 'possible_block'"></span>
    LCD: <b>{{ lcdTitle }}</b>
    <button type="button" class="hca-dismiss" (click)="dismissLcd()">Dismiss</button>
  </div>`,
  styleUrls: ['./hcukos.scss'],
})
export class HcAlertToastComponent implements OnInit, OnDestroy {
  queue: HcAlert[] = [];
  host = typeof location !== 'undefined' ? location.hostname : '';
  private seq = -1;
  private seen = new Set<string>();
  private sub?: Subscription;
  private hideTimer?: any;

  constructor(private hc: HcService) {}

  get cur(): HcAlert | undefined { return this.queue[0]; }

  /** rc.2 (item 9): alert latched on the LCD (Possible Block! / New All-Time Best) until dismissed */
  lcdAlert = 'none';
  get lcdLatched(): boolean { return this.lcdAlert === 'possible_block' || this.lcdAlert === 'best_all_time'; }
  get lcdTitle(): string { return this.lcdAlert === 'possible_block' ? 'Possible Block!' : 'New All-Time Best'; }
  dismissLcd() {
    this.lcdAlert = 'none';
    this.hc.dismissLcdAlert().subscribe({ error: () => {} });
  }

  ngOnInit(): void {
    try { (JSON.parse(localStorage.getItem(SEEN_KEY) || '[]') as string[]).forEach(k => this.seen.add(k)); } catch { /* ignore */ }
    this.sub = interval(5000).pipe(
      startWith(0),
      filter(() => typeof document === 'undefined' || !document.hidden),
      switchMap(() => this.hc.getAlerts(Math.max(0, this.seq)).pipe(catchError(() => of(null)))),
    ).subscribe(r => {
      if (!r) return;
      this.lcdAlert = r.lcdAlert || 'none';
      const first = this.seq < 0;
      if (r.seq < this.seq) this.seq = -1; // device restarted: sequence starts again
      const now = r.now || 0;
      for (const a of r.alerts || []) {
        const key = `${a.type}:${a.ts}:${a.diff}`;
        if (this.seen.has(key) || this.queue.some(q => q.seq === a.seq)) continue;
        // on page load only recent alerts pop up (needs the clock); later every new one does
        if (first && !(now && a.ts && now - a.ts <= SHOW_WINDOW_S)) { this.markSeen(key); continue; }
        if (!r.config?.web) { this.markSeen(key); continue; }
        this.queue.push(a);
      }
      this.seq = r.seq;
      this.queue.sort((x, y) => (y.type === 'possible_block' ? 1 : 0) - (x.type === 'possible_block' ? 1 : 0) || y.seq - x.seq);
      this.arm();
    });
  }
  ngOnDestroy(): void { this.sub?.unsubscribe(); clearTimeout(this.hideTimer); }

  private markSeen(key: string) {
    this.seen.add(key);
    const arr = Array.from(this.seen).slice(-40);
    try { localStorage.setItem(SEEN_KEY, JSON.stringify(arr)); } catch { /* ignore */ }
  }
  /** new-best alerts close by themselves after 30 s, a possible block stays until closed */
  private arm() {
    clearTimeout(this.hideTimer);
    const a = this.cur;
    if (a && a.type !== 'possible_block') this.hideTimer = setTimeout(() => this.close(), 30000);
  }
  close() {
    const a = this.queue.shift();
    if (a) this.markSeen(`${a.type}:${a.ts}:${a.diff}`);
    this.arm();
  }

  title(a: HcAlert): string {
    return a.type === 'possible_block' ? 'POSSIBLE BLOCK!' : a.type === 'test' ? 'TEST ALERT' : 'NEW BEST';
  }
  private split(d: number): [string, string] {
    if (!d || d <= 0) return ['—', ''];
    const u = ['', 'k', 'M', 'G', 'T', 'P', 'E'];
    let i = 0;
    while (d >= 1000 && i < u.length - 1) { d /= 1000; i++; }
    return [d >= 10 ? d.toFixed(1) : d.toFixed(2), u[i]];
  }
  num(d: number) { return this.split(d)[0]; }
  unit(d: number) { return this.split(d)[1]; }
  clock(ts: number) { return new Date(ts * 1000).toLocaleTimeString('en-GB', { timeZone: 'Europe/London', hour: '2-digit', minute: '2-digit' }); }
  uptime(s: number) { return formatUptime(s); }
}
