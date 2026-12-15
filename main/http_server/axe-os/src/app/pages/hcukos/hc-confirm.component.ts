// v2 final (item 6): in-page Yes / No confirmation for the reset buttons (instead of the browser's OK / Cancel box).
import { Component, Injectable, Input } from '@angular/core';
import { NbDialogRef, NbDialogService } from '@nebular/theme';
import { Observable, map } from 'rxjs';

@Component({
  selector: 'hc-confirm',
  template: `
    <div class="hc-confirm" role="dialog" aria-modal="true">
      <div class="hc-confirm-title">{{ title }}</div>
      <div class="hc-confirm-text">{{ text }}</div>
      <div class="hc-confirm-btns">
        <button nbButton size="small" status="basic" (click)="close(false)">No</button>
        <button nbButton size="small" [status]="danger ? 'danger' : 'warning'" (click)="close(true)">Yes</button>
      </div>
    </div>
  `,
  styleUrls: ['./hcukos.scss'],
})
export class HcConfirmComponent {
  @Input() title = 'Are you sure?';
  @Input() text = '';
  @Input() danger = false;
  constructor(private ref: NbDialogRef<HcConfirmComponent>) {}
  close(v: boolean) { this.ref.close(v); }
}

@Injectable({ providedIn: 'root' })
export class HcConfirmService {
  constructor(private dialogs: NbDialogService) {}
  /** emits true only when the user presses Yes */
  ask(title: string, text: string, danger = false): Observable<boolean> {
    return this.dialogs.open(HcConfirmComponent, { context: { title, text, danger }, closeOnBackdropClick: true })
      .onClose.pipe(map(v => v === true));
  }
}
