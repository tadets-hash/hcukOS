// hcukOS beta4 - hashrate split bar + legend: one labelled segment for EVERY pool in use
// (also pools at 0 % that are redistributed / offline / still connecting)
import { Component, Input } from '@angular/core';
import { HcPoolStatus, SPLIT_COLORS, STATUS_LABEL, formatGh } from './hc.service';

interface Seg { pool: number; name: string; pct: number; gh: number; status: string; dead: boolean; backup: boolean; grow: number; }

@Component({
  selector: 'hc-split',
  template: `
    <div class="hc-split hc-split-v4" *ngIf="segs.length">
      <div *ngFor="let s of segs; trackBy: trackPool" class="hc-split-seg" [class.hc-seg-dead]="s.dead" [class.hc-seg-bkp]="s.backup"
           [style.flex-grow]="s.grow" [style.background]="s.dead ? null : color(s.pool)"
           [style.color]="s.dead ? color(s.pool) : null"
           [title]="'Pool ' + s.pool + (s.name ? ' · ' + s.name : '') + ': ' + (s.pct | number:'1.2-2') + '% · ' + formatGh(s.gh) + ' · ' + label(s.status) + (s.backup ? ' (running on its backup)' : '')">
        <span class="hc-seg-lbl">P{{ s.pool }}<b *ngIf="!s.dead"> {{ s.pct | number:(s.pct >= 8 ? '1.2-2' : '1.0-0') }}%</b><b *ngIf="s.dead"> {{ s.status === 'offline' ? 'OFF' : 'REDIST' }}</b><i class="hc-seg-b" *ngIf="s.backup" title="Running on its backup pool">B</i></span>
      </div>
    </div>
    <div class="hc-split-legend" *ngIf="legend && segs.length">
      <span *ngFor="let s of segs; trackBy: trackPool" class="hc-leg" [class.hc-off]="s.dead">
        <i [style.background]="color(s.pool)"></i>
        <b [style.color]="color(s.pool)">P{{ s.pool }}</b>
        <span class="hc-leg-name" *ngIf="s.name" [title]="s.name">{{ s.name }}</span>
        <span>{{ s.pct | number:'1.2-2' }}% · {{ formatGh(s.gh) }}</span>
        <span class="hc-status hc-status-{{ s.status }}">{{ label(s.status) }}</span>
      </span>
    </div>
    <div class="hc-hint" *ngIf="!segs.length">No pool in use yet.</div>
  `,
  styleUrls: ['./hcukos.scss'],
})
export class HcSplitComponent {
  @Input() pools?: HcPoolStatus[];
  @Input() legend = true;
  formatGh = formatGh;

  get segs(): Seg[] {
    const pools = (this.pools || []).filter(p => p.connection > 0);
    return pools.map(p => {
      const dead = p.status === 'redistributed' || p.status === 'offline';
      const pct = (p.effectivePermille || 0) / 10;
      return { pool: p.pool, name: p.name || p.host || '', pct, gh: p.gh || 0, status: p.status, dead,
               backup: !!p.onBackup && !dead, grow: Math.max(0, p.effectivePermille || 0) + 60 };
    });
  }
  color(pool: number): string { return SPLIT_COLORS[(pool - 1 + 6) % 6]; }
  label(st: string): string { return STATUS_LABEL[st] || st; }
  trackPool(_: number, s: Seg) { return s.pool; }
}
