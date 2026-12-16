// hcukOS v2.0.0-alpha.3 - System page: settings storage diagnostics (NVS used / free entries, settings store, last write)
import { Component, OnInit } from '@angular/core';
import { HcService } from './hc.service';

@Component({
  selector: 'hc-storage-card',
  template: `
  <nb-card class="hc-card">
    <nb-card-header class="hc-title">Storage <span class="hc-badge hc-badge-gold">hcukOS</span></nb-card-header>
    <nb-card-body>
      <div *ngIf="!cfg" class="hc-hint">{{ err || 'Loading…' }}</div>
      <ng-container *ngIf="cfg">
        <div class="hc-hint" *ngIf="cfg.nvs">
          <b>NVS (flash key/value area):</b> {{ cfg.nvs.used }} used · {{ cfg.nvs.free }} free · {{ cfg.nvs.total }} entries
          ({{ pct(cfg.nvs.used, cfg.nvs.total) }}% full)
        </div>
        <div class="hc-hint" *ngIf="cfg.settings as s">
          <b>Settings store:</b> {{ s.store }} · {{ s.bytes }} of {{ s.capacity }} bytes ({{ pct(s.bytes, s.capacity) }}%)
          · slot {{ s.slot }} · save #{{ s.seq }}<br>
          NVS safety copy: {{ s.nvsCopyBytes }} bytes {{ s.nvsCopyOk ? '(ok)' : '(not written)' }}<br>
          Writes: {{ s.writes }} · failures: <b [style.color]="s.failures ? '#ff6b6b' : ''">{{ s.failures }}</b>
          <span *ngIf="!s.lastWriteOk"> · <b style="color:#ff6b6b">last write FAILED: {{ s.lastError }}</b></span>
        </div>
      </ng-container>
      <div class="hc-actions"><button nbButton size="tiny" ghost (click)="load()">Refresh</button></div>
    </nb-card-body>
  </nb-card>`,
  styleUrls: ['./hcukos.scss'],
})
export class HcStorageCardComponent implements OnInit {
  cfg: any = null;
  err = '';
  constructor(private hc: HcService) {}
  ngOnInit() { this.load(); }
  pct(a: number, b: number) { return b ? ((100 * a) / b).toFixed(2) : '0.00'; }
  load() {
    this.hc.getMem().subscribe({
      next: m => { this.cfg = m && m.config ? m.config : null; if (!this.cfg) this.err = 'No storage data from this firmware'; },
      error: e => { this.err = 'Could not read storage data: ' + e.message; },
    });
  }
}
