// hcukOS - pool profile editor (used by Pools base profile and each schedule)
// Overflow toggle ON  -> mode 1: pool 1 locked hashrate + overflow pool
// Overflow toggle OFF -> mode 2: percentage split across pools 1-6 (or mode 0: single pool, legacy)
import { Component, Input } from '@angular/core';
import { HcProfile, HcPoolStatus, HcSlot, NUM_POOLS, normalizePercents, upgradeProfile } from './hc.service';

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
  @Input() expectedStockGh = 0;
  @Input() live?: HcPoolStatus[];   // live status (base profile on the Pools page only)

  readonly pools = Array.from({ length: NUM_POOLS }, (_, i) => i);

  get lockTh(): number { return +(this.profile.lockGh / 1000).toFixed(2); }
  set lockTh(v: number) { this.profile.lockGh = Math.max(0, (+v || 0) * 1000); }

  get overflowOn(): boolean { return this.profile.mode === 1; }
  set overflowOn(on: boolean) {
    this.profile.mode = on ? 1 : 2;
    if (!on) this.seedPercentFromLocked();
  }
  get singleMode(): boolean { return this.profile.mode === 0; }
  set singleMode(on: boolean) { this.profile.mode = on ? 0 : 2; }

  private seedPercentFromLocked() {
    // first switch to percentage mode: keep pool 1 if nothing configured yet
    if (!this.profile.poolOn.some(x => x)) { this.profile.poolOn[0] = true; this.profile.percent[0] = 100; }
  }

  slotLabel(s: HcSlot): string { return `${s.slot}: ${s.name || s.url || '(empty)'}`; }
  slot(i: number): HcSlot | undefined { return this.slots.find(s => s.slot === i + 1); }
  usable(i: number): boolean { const s = this.slot(i); return !!s && s.enabled && !!s.url; }

  get sum(): number {
    return this.pools.reduce((a, i) => a + (this.profile.poolOn[i] ? (+this.profile.percent[i] || 0) : 0), 0);
  }
  get normalized(): number[] { return normalizePercents(this.profile.percent, this.profile.poolOn); }
  normalize() { this.profile.percent = this.normalized; }
  equal() {
    const on = this.profile.poolOn;
    const n = on.filter(x => x).length || 1;
    this.profile.percent = normalizePercents(this.pools.map(i => on[i] ? 100 / n : 0), on);
  }
  setPct(i: number, v: any) {
    this.profile.percent[i] = Math.max(0, Math.min(100, Math.round(+v || 0)));
  }
  toggle(i: number, on: boolean) {
    this.profile.poolOn[i] = on;
    if (on && !this.profile.percent[i]) this.profile.percent[i] = 10;
  }

  liveOf(i: number): HcPoolStatus | undefined { return this.live?.find(p => p.pool === i + 1); }

  isBackup(list: number[], slot: number): boolean { return list.includes(slot); }
  toggleBackup(list: number[], slot: number, on: boolean) {
    const i = list.indexOf(slot);
    if (on && i < 0) { list.push(slot); list.sort((a, b) => a - b); }
    if (!on && i >= 0) list.splice(i, 1);
    while (list.length > 4) list.pop();
  }
}
