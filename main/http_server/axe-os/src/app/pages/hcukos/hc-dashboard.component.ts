// hcukOS beta4 - dashboard block (v1 mockup): total hashrate, split of every pool + schedule pill,
// one card per enabled pool (share %, hashrate, status online / backup / offline / redistributed)
// and a status column. Shown on the stock dashboard when the multi-pool manager is running.
import { Component, EventEmitter, Input, OnDestroy, OnInit, Output } from '@angular/core';
import { Subscription, catchError, interval, of, startWith, switchMap } from 'rxjs';
import { HcPoolStatus, HcService, HcStatus, SPLIT_COLORS, STATUS_LABEL, formatGh } from './hc.service';

@Component({
  selector: 'hc-dashboard',
  templateUrl: './hc-dashboard.component.html',
  styleUrls: ['./hcukos.scss'],
})
export class HcDashboardComponent implements OnInit, OnDestroy {
  /** stock dashboard data (IDashboardV2) for temperatures / power / shares */
  @Input() info: any;
  @Output() activeChange = new EventEmitter<boolean>();
  status?: HcStatus;
  active = false;
  formatGh = formatGh;
  private sub?: Subscription;

  constructor(private hc: HcService) {}

  ngOnInit(): void {
    this.sub = interval(5000).pipe(
      startWith(0),
      switchMap(() => this.hc.getStatus().pipe(catchError(() => of(null)))),
    ).subscribe(r => {
      if (!r) return;
      const st = r.status;
      if (st?.busy && this.status?.pools) st.pools = this.status.pools; // manager busy: keep the last list
      this.status = st;
      const a = !!st?.managerActive;
      if (a !== this.active) { this.active = a; this.activeChange.emit(a); }
    });
  }
  ngOnDestroy(): void { this.sub?.unsubscribe(); }

  get pools(): HcPoolStatus[] { return (this.status?.pools || []).filter(p => p.connection > 0); }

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
}
