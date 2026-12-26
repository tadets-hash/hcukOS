// hcukOS beta5 + v2.1 - floating toast + clickable latched LCD alert details modal (mounted once in PagesComponent)
import { Component, OnDestroy, OnInit } from '@angular/core';
import { Subscription, interval, startWith, switchMap } from 'rxjs';
import { HcAlert, HcService, formatDiff, formatTs, formatUptime } from './hc.service';
import { HcCelebrationService } from './hc-celebration.service';

@Component({
  selector: 'hc-alert-toast',
  template: `
    <div class="hca-wrap" *ngIf="shown as a" [class.hca-block]="a.type === 'possible_block'" (click)="close()">
      <div class="hca-bar"></div>
      <div class="hca-body">
        <div class="hca-top">
          <span class="hca-tag">{{ title(a) }}</span>
          <span class="hca-x" title="Dismiss">×</span>
        </div>
        <div class="hca-val">{{ formatDiff(a.diff) }}</div>
        <div class="hca-meta">
          <span *ngIf="a.poolName">{{ a.poolName }}</span>
          <span *ngIf="a.coin && a.coin !== '?'">· {{ a.coin }}</span>
          <span *ngIf="a.worker">· {{ a.worker }}</span>
          <span *ngIf="a.ts">· {{ formatTs(a.ts) }}</span>
          <span *ngIf="a.uptimeS">· up {{ formatUptime(a.uptimeS) }}</span>
        </div>
        <div class="hca-sub" *ngIf="a.type === 'possible_block'">Share met the job network difficulty ({{ formatDiff(a.other) }})</div>
        <div class="hca-sub" *ngIf="a.type !== 'possible_block' && a.other">Previous best {{ formatDiff(a.other) }}</div>
        <div class="hca-actions" *ngIf="lcdLatched" (click)="$event.stopPropagation()">
          <button type="button" class="hca-dismiss" (click)="dismissLcd(); close()">Dismiss on LCD</button>
        </div>
      </div>
    </div>

    <!-- v2.1: clickable LCD: New All-Time Best / Possible Block! chip opens detail modal before dismissing -->
    <div class="hca-chip" *ngIf="!shown && lcdLatched" (click)="openLcdModal()" title="Click to view share details before dismissing">
      <span class="hca-chip-dot" [class.hca-chip-block]="lcdAlert === 'possible_block'"></span>
      <span>LCD: <b>{{ lcdTitle }}</b></span>
      <span class="hca-chip-view">Details</span>
    </div>

    <div class="hca-modal-bg" *ngIf="lcdModalOpen && lcdLatched" (click)="lcdModalOpen = false">
      <div class="hca-modal" [class.hca-modal-block]="lcdAlert === 'possible_block'" (click)="$event.stopPropagation()">
        <div class="hca-modal-head">
          <span>LCD: {{ lcdTitle }}</span>
          <button type="button" class="hca-modal-x" (click)="lcdModalOpen = false">×</button>
        </div>
        <div class="hca-modal-val" *ngIf="lcdDetail?.diff">{{ formatDiff(lcdDetail!.diff) }}</div>
        <div class="hca-modal-grid" *ngIf="lcdDetail as d; else noDetail">
          <div class="hca-m-row"><span>Share value</span><b>{{ formatDiff(d.diff) }}</b></div>
          <div class="hca-m-row"><span>Pool</span><b>{{ d.poolName || (d.pool ? 'Pool ' + d.pool : '—') }}<small *ngIf="d.coin && d.coin !== '?'"> · {{ d.coin }}</small></b></div>
          <div class="hca-m-row"><span>Time</span><b>{{ d.ts ? formatTs(d.ts) : 'Clock not synced' }}</b></div>
          <div class="hca-m-row" *ngIf="d.worker"><span>Worker</span><b>{{ d.worker }}</b></div>
          <div class="hca-m-row" *ngIf="d.other && d.type !== 'possible_block'"><span>Previous best</span><b>{{ formatDiff(d.other) }}</b></div>
          <div class="hca-m-row" *ngIf="d.other && d.type === 'possible_block'"><span>Network diff</span><b>{{ formatDiff(d.other) }}</b></div>
        </div>
        <ng-template #noDetail>
          <div class="hca-modal-note">This alert is currently latched on the miner's LCD screen.</div>
        </ng-template>
        <div class="hca-modal-foot">
          <button type="button" class="hca-btn-sec" (click)="lcdModalOpen = false">Close</button>
          <button type="button" class="hca-dismiss" (click)="dismissLcd()">Dismiss on LCD</button>
        </div>
      </div>
    </div>
  `,
  styleUrls: ['./hcukos.scss'],
})
export class HcAlertToastComponent implements OnInit, OnDestroy {
  shown: HcAlert | null = null;
  private queue: HcAlert[] = [];
  private seq = -1;
  private sub?: Subscription;
  private timer: any;
  formatDiff = formatDiff;
  formatTs = formatTs;
  formatUptime = formatUptime;

  lcdAlert = 'none';
  lcdDetail: HcAlert | null = null;
  lcdModalOpen = false;
  get lcdLatched(): boolean { return this.lcdAlert === 'possible_block' || this.lcdAlert === 'best_all_time'; }
  get lcdTitle(): string { return this.lcdAlert === 'possible_block' ? 'Possible Block!' : 'New All-Time Best'; }

  openLcdModal() { this.lcdModalOpen = true; }
  dismissLcd() {
    this.lcdAlert = 'none';
    this.lcdDetail = null;
    this.lcdModalOpen = false;
    this.hc.dismissLcdAlert().subscribe({ error: () => {} });
  }

  constructor(private hc: HcService, private celeb: HcCelebrationService) {}

  ngOnInit(): void {
    this.sub = interval(5000).pipe(startWith(0), switchMap(() => this.hc.getAlerts(this.seq < 0 ? 0 : this.seq))).subscribe({
      next: r => {
        this.lcdAlert = r.lcdAlert || 'none';
        this.lcdDetail = r.lcdAlertDetail || (this.lcdLatched ? this.lcdDetail : null);
        if (!this.lcdLatched) this.lcdModalOpen = false;
        if (this.seq < 0) { this.seq = r.seq || 0; return; }
        if (r.seq > this.seq) this.seq = r.seq;
        if (!r.config?.web) return;
        for (const a of (r.alerts || [])) {
          if (a.type === 'best_all_time' || a.type === 'possible_block') this.lcdDetail = a;
          this.queue.push(a);
        }
        if (!this.shown) this.next();
      },
      error: () => {},
    });
  }
  ngOnDestroy(): void { this.sub?.unsubscribe(); clearTimeout(this.timer); }

  title(a: HcAlert): string {
    if (a.type === 'possible_block') return 'POSSIBLE BLOCK!';
    if (a.type === 'best_all_time') return 'New All-Time Best';
    if (a.type === 'best_24h') return 'New 24h Best';
    return 'Test Alert';
  }
  close() { clearTimeout(this.timer); this.shown = null; this.next(); }
  private next() {
    this.shown = this.queue.shift() || null;
    if (!this.shown) return;
    if (this.shown.type === 'possible_block') this.celeb.trigger('block');
    else if (this.shown.type === 'best_all_time') this.celeb.trigger('best');
    clearTimeout(this.timer);
    if (this.shown.type !== 'possible_block') this.timer = setTimeout(() => this.close(), 15000);
  }
}
