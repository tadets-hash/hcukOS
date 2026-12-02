// hcukOS - pool profile editor (used by Pools base profile and each schedule)
import { Component, Input } from '@angular/core';
import { HcProfile, HcSlot } from './hc.service';

@Component({
  selector: 'hc-profile-editor',
  templateUrl: './hc-profile-editor.component.html',
  styleUrls: ['./hcukos.scss'],
})
export class HcProfileEditorComponent {
  @Input() profile!: HcProfile;
  @Input() slots: HcSlot[] = [];
  @Input() expectedStockGh = 0;

  get lockTh(): number { return +(this.profile.lockGh / 1000).toFixed(2); }
  set lockTh(v: number) { this.profile.lockGh = Math.max(0, (+v || 0) * 1000); }

  slotLabel(s: HcSlot): string {
    return `${s.slot}: ${s.name || s.url || '(empty)'}`;
  }

  isBackup(list: number[], slot: number): boolean { return list.includes(slot); }

  toggleBackup(list: number[], slot: number, on: boolean) {
    const i = list.indexOf(slot);
    if (on && i < 0) { list.push(slot); list.sort((a, b) => a - b); }
    if (!on && i >= 0) list.splice(i, 1);
    while (list.length > 4) list.pop();
  }
}
