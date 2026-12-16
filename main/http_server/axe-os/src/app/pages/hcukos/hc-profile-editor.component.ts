// hcukOS - pool profile editor (used by the Pools base profile and each schedule)
// beta3: one mode only - percentage split across pools 1-6 with per-pool on/off.
// (Each pool's dedicated backup is set up in the pool table on the Pools page.)
import { Component, Input } from '@angular/core';
import { HcProfile, HcPoolStatus, HcSlot, NUM_POOLS, normalizeCentiPct, upgradeProfile } from './hc.service';

@Component({
  selector: 'hc-profile-editor',
  templateUrl: './hc-profile-editor.component.html',
  styleUrls: ['./hcukos.scss'],
})
export class HcProfileEditorComponent {
  private _profile!: HcProfile;
  @Input() set profile(p: HcProfile) { this._profile = upgradeProfile(p); }
  get profile(): HcProfile { return this._profile; }
  @Input() slots: HcSlot[] = [];
  @Input() live?: HcPoolStatus[];   // live status (base profile on the Pools page only)

  /** item 11: rows shown = board limit (4 on the NerdQAxe++, 6 on the NerdQX); hidden pools keep their stored values */
  @Input() maxPools = NUM_POOLS;
  get pools(): number[] { return Array.from({ length: Math.max(1, Math.min(NUM_POOLS, this.maxPools || NUM_POOLS)) }, (_, i) => i); }

  slot(i: number): HcSlot | undefined { return this.slots.find(s => s.slot === i + 1); }
  usable(i: number): boolean { const s = this.slot(i); return !!s && s.enabled && !!s.url; }
  hasBackup(i: number): boolean { const b = this.slot(i)?.backup; return !!b && b.enabled && !!b.url; }

  /** v2: hundredths of a percent */
  get sum(): number {
    const c = this.pools.reduce((a, i) => a + (this.profile.poolOn[i] ? Math.round((+this.profile.percent[i] || 0) * 100) : 0), 0);
    return c / 100;
  }
  get sumOk(): boolean { return Math.round(this.sum * 100) === 10000; }
  get normalized(): number[] { return normalizeCentiPct(this.profile.percent, this.profile.poolOn); }
  get normalizedText(): string { return this.normalized.filter((_, i) => this.profile.poolOn[i]).map(v => v.toFixed(2)).join(' / '); }
  get enabledCount(): number { return this.profile.poolOn.filter(x => x).length; }
  /** rc.3 (item 8): pools without a host (empty / placeholder) are switched off and get no share */
  private dropUnusable() {
    if (!this.slots?.length) return;
    this.pools.forEach(i => { if (this.profile.poolOn[i] && !this.usable(i)) { this.profile.poolOn[i] = false; this.profile.percent[i] = 0; } });
  }
  normalize() { this.dropUnusable(); this.profile.percent = this.normalized; }
  equal() {
    this.dropUnusable();
    const on = this.profile.poolOn;
    const n = on.filter(x => x).length || 1;
    this.profile.percent = normalizeCentiPct(this.pools.map(i => on[i] ? Math.floor(10000 / n) / 100 : 0), on);
  }
  setPct(i: number, v: any) {
    this.profile.percent[i] = Math.max(0, Math.min(100, Math.round((+v || 0) * 100) / 100));
  }
  toggle(i: number, on: boolean) {
    this.profile.poolOn[i] = on;
    if (on && !this.profile.percent[i]) this.profile.percent[i] = 10;
  }

  liveOf(i: number): HcPoolStatus | undefined { return this.live?.find(p => p.pool === i + 1); }
}
