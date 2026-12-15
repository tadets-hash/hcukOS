// v2 final (item 8): one-click settings backup prompt before an OTA update or a restart.
import { Component, Injectable, Input } from '@angular/core';
import { NbDialogRef, NbDialogService, NbToastrService } from '@nebular/theme';
import { Observable, map, switchMap } from 'rxjs';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';
import { HcService } from './hc.service';

@Component({
  selector: 'hc-backup-prompt',
  template: `
    <div class="hc-confirm hc-bkp" role="dialog" aria-modal="true">
      <div class="hc-confirm-title">Back up your settings first?</div>
      <div class="hc-confirm-text">Before you {{ action }}, download a settings backup (pools, schedules, theme and LCD, alerts, WiFi).
If anything goes wrong you can restore it from System → Settings backup. The file contains passwords, keep it private.</div>
      <div class="hc-bkp-state" *ngIf="downloaded">✓ Backup downloaded.</div>
      <div class="hc-confirm-btns hc-bkp-btns">
        <button nbButton size="small" status="basic" (click)="close(false)">Cancel</button>
        <button nbButton size="small" status="info" [disabled]="busy" (click)="download()">{{ downloaded ? 'Download again' : 'Download backup' }}</button>
        <button nbButton size="small" status="warning" (click)="close(true)">Continue</button>
      </div>
    </div>
  `,
  styleUrls: ['./hcukos.scss'],
})
export class HcBackupPromptComponent {
  @Input() action = 'continue';
  busy = false;
  downloaded = false;
  constructor(private ref: NbDialogRef<HcBackupPromptComponent>, private hc: HcService,
              private otpAuth: OtpAuthService, private toastr: NbToastrService) {}
  close(v: boolean) { this.ref.close(v); }
  download() {
    this.busy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.backup(totp)),
    ).subscribe({
      next: doc => {
        this.busy = false;
        this.downloaded = true;
        const blob = new Blob([JSON.stringify(doc, null, 1)], { type: 'application/json' });
        const stamp = new Date().toISOString().slice(0, 10);
        const host = String(doc?.hostname || doc?.config?.hostname || location.hostname || 'miner').replace(/[^A-Za-z0-9-]+/g, '-').replace(/^-+|-+$/g, '') || 'miner';
        const a = document.createElement('a');
        a.href = URL.createObjectURL(blob);
        a.download = `hcukos-settings-${host}-${stamp}.json`;
        document.body.appendChild(a); a.click(); a.remove();
        setTimeout(() => URL.revokeObjectURL(a.href), 2000);
      },
      error: e => { this.busy = false; this.toastr.danger('Backup failed: ' + e.message, 'Error'); },
    });
  }
}

@Injectable({ providedIn: 'root' })
export class HcBackupPromptService {
  constructor(private dialogs: NbDialogService) {}
  /** emits true when the user presses Continue */
  ask(action: string): Observable<boolean> {
    return this.dialogs.open(HcBackupPromptComponent, { context: { action }, closeOnBackdropClick: false })
      .onClose.pipe(map(v => v === true));
  }
}
