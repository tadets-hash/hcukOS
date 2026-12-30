// hcukOS - Pools page (6 slots, base pool profile, live split)
import { Component, OnDestroy, OnInit } from '@angular/core';
import { ActivatedRoute, Router } from '@angular/router';
import { NbToastrService } from '@nebular/theme';
import { Subscription, interval, switchMap } from 'rxjs';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';
import { SystemService } from '../../services/system.service';
import { DONATION_B_USER, DONATION_B_SHORT, COIN_CHOICES, duplicateWorkers, HcPoolStatus, HcProfile, HcService, HcSlot, HcStatus, SPLIT_COLORS, STATUS_LABEL, formatGh, profileForSave, upgradeProfile } from './hc.service';

@Component({
  selector: 'hc-pools',
  templateUrl: './hc-pools.component.html',
  styleUrls: ['./hcukos.scss'],
})
export class HcPoolsComponent implements OnInit, OnDestroy {
  loaded = false;
  enabled = false;
  originalEnabled = false;
  slots: HcSlot[] = [];
  /** item 11: 4 on the NerdQAxe++, 6 on the NerdQX (from the status, additive field) */
  get maxPools(): number { return this.status?.maxPools || 6; }
  base!: HcProfile;
  status?: HcStatus;
  saving = false;
  restartRequired = false;
  recheckMin = 15;
  formatGh = formatGh;
  coinChoices = COIN_CHOICES;
  coinNow(slot: number): string { return this.live(slot)?.coin || '—'; }
  dupWorkers() { return duplicateWorkers(this.slots); }
  statusLabel = STATUS_LABEL;
  readonly splitColors = SPLIT_COLORS;
  private sub?: Subscription;

  constructor(private hc: HcService, private toastr: NbToastrService, private otpAuth: OtpAuthService,
              private systemService: SystemService, private route: ActivatedRoute, private router: Router) {}

  /** rc.3 (item 6): "turn it on" on the dashboard opens this page with ?enable=1: switch the manager on and save
   *  (the restart box below then offers the restart). Done once; the query parameter is removed. */
  private enableRequested = false;

  ngOnInit(): void {
    this.enableRequested = this.route.snapshot.queryParamMap.get('enable') === '1';
    if (this.enableRequested) this.router.navigate([], { relativeTo: this.route, queryParams: {}, replaceUrl: true });
    this.load();
    this.sub = interval(5000).pipe(switchMap(() => this.hc.getStatus())).subscribe({
      next: r => { if (r.status?.busy && this.status?.pools) r.status.pools = this.status.pools; this.status = r.status; }, error: () => {},
    });
  }
  ngOnDestroy(): void { this.sub?.unsubscribe(); }

  load() {
    this.hc.getPools().subscribe({
      next: r => {
        this.enabled = this.originalEnabled = r.enabled;
        // v2: older firmware / missing fields -> verification off, 3.0 % fee limit (the firmware defaults)
        const vdef = { verifyMode: 0, verifyMaxFee: 30, verifyForce: false, enonceSubscribe: false };
        this.slots = r.slots.map(s => {
          const o: any = { ...vdef, suggestDiff: 0, ...s, password: '',
            backup: { enabled: false, url: '', port: 3333, user: '', tls: false, ...vdef, ...(s.backup || {}), password: '' } };
          // rc.4 (item 5): the Pools input boxes show the stored user as it is (like pool 1). The shortened
          // Justice for Fury address stays in the donation banner only.
          return o as HcSlot;
        });
        this.base = upgradeProfile(r.base);
        this.recheckMin = r.recheckMin || 15;
        this.status = r.status;
        this.loaded = true;
        if (this.enableRequested) {
          this.enableRequested = false;
          if (!this.enabled) { this.enabled = true; this.save(false); }
        }
      },
      error: e => this.toastr.danger('Could not load pools: ' + e.message, 'Error'),
    });
  }

  /** rc.2 (item 14): placeholder for a masked donation user */
  readonly maskedUser = DONATION_B_SHORT + '.SortemVenor (unchanged)';

  role(slot: number): string {
    const p = this.base;
    if (!p) return '';
    const s = this.slots.find(x => x.slot === slot);
    if (s && (!s.enabled || !s.url)) return 'unused';
    return p.poolOn[slot - 1] && p.percent[slot - 1] > 0 ? 'split' : 'spare';
  }

  roleLabel(slot: number): string {
    const r = this.role(slot);
    if (r === 'split') return (+this.base.percent[slot - 1]).toFixed(2) + '%';
    return r;
  }

  live(slot: number): HcPoolStatus | undefined {
    return this.status?.pools?.find(p => p.pool === slot);
  }

  /** live split bar: effective share per pool (after redistribution) */
  get split(): { pool: number; pct: number; gh: number; status: string }[] {
    const pools = this.status?.pools;
    if (!pools) return [];
    return pools.filter(p => p.effectivePermille > 0)
      .map(p => ({ pool: p.pool, pct: p.effectivePermille / 10, gh: p.gh, status: p.status }));
  }

  get modeLabel(): string {
    const p = this.base;
    const n = p ? p.poolOn.filter((on, i) => on && p.percent[i] > 0).length : 0;
    return n <= 1 ? 'Single pool (100 %)' : `Percentage split · ${n} pools`;
  }

  secs(s?: number): string {
    if (s === undefined || s === null) return '';
    return s >= 60 ? Math.round(s / 60) + ' min' : s + ' s';
  }

  /** beta4: manager checkbox changed -> save, then restart with the existing restart API */
  saveAndRestart() { this.save(true); }

  save(thenRestart = false) {
    const slots = this.slots.map(s => {
      const o: any = { slot: s.slot, name: s.name, url: s.url, port: +s.port, user: s.user, tls: !!s.tls,
                       suggestDiff: Math.max(0, Math.min(4294967295, Math.round(+(s.suggestDiff || 0)))),
                       enonceSubscribe: !!s.enonceSubscribe, enabled: !!s.enabled, coin: s.coin || 'Auto',
                       verifyMode: +(s.verifyMode || 0), verifyMaxFee: Math.round(+(s.verifyMaxFee ?? 30)), verifyForce: !!s.verifyForce ,
                       protocol: +s.protocol === 1 ? 1 : 0, sv2AuthorityPubkey: (s.sv2AuthorityPubkey || '').trim(),
                       sv2RequireAuth: !!s.sv2RequireAuth };
      if (s.password) o.password = s.password;
      if (s.userMasked && !s.user) delete o.user;   // rc.2: masked donation user stays as stored
      const b = s.backup;
      o.backup = { enabled: !!b.enabled, url: (b.url || '').trim(), port: +b.port || 3333, user: b.user || '', tls: !!b.tls,
                   enonceSubscribe: !!b.enonceSubscribe, verifyMode: +(b.verifyMode || 0), verifyMaxFee: Math.round(+(b.verifyMaxFee ?? 30)),
                   verifyForce: !!b.verifyForce, protocol: +b.protocol === 1 ? 1 : 0,
                   sv2AuthorityPubkey: (b.sv2AuthorityPubkey || '').trim(), sv2RequireAuth: !!b.sv2RequireAuth };
      if (b.password) o.backup.password = b.password;
      if ((b as any).userMasked && !b.user) delete o.backup.user;
      return o;
    });
    const rc = Math.max(1, Math.min(240, Math.round(+this.recheckMin || 15)));
    const body = { enabled: this.enabled, recheckMin: rc, slots, base: profileForSave(this.base) };
    this.saving = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.savePools(body, totp)),
    ).subscribe({
      next: r => {
        this.saving = false;
        this.restartRequired = this.restartRequired || !!r?.restartRequired;
        if (thenRestart) {
          this.toastr.success('Saved — restarting…', 'Pools');
          this.restart();
          return;
        }
        this.toastr.success(this.restartRequired ? 'Saved — restart required to switch the pool manager' : 'Saved', 'Pools');
        this.load();
      },
      error: e => {
        // v2.0.0-alpha.3: nothing is reloaded or restarted: your form keeps what you typed so you can save again
        this.saving = false;
        this.toastr.danger('NOT saved: ' + e.message + '. Your changes are still in the form (not on the miner). Press Save again; if it keeps failing see System → Storage.', 'Pools', { duration: 0 });
      },
    });
  }

  safeText(): string {
    switch (this.status?.safe?.reason) {
      case 'boot-loop': return 'the miner reset or hung 3 times in a row without running 60 s';
      case 'hang': return 'start-up hung and the miner restarted itself';
      case 'deadlock': return 'the stratum manager stopped responding and the miner restarted itself';
      case 'button': return 'button 1 was held at power-up';
      case 'recovery': return 'it was reset from the recovery page';
      default: return 'a safety check tripped';
    }
  }

  recover() {
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.recover(totp)),
    ).subscribe({
      next: () => {
        this.restartRequired = true;
        this.toastr.success('Multi-pool manager and schedules reset — restart to boot stock-like', 'Pools');
        this.load();
      },
      error: e => this.toastr.danger('Reset failed: ' + e.message, 'Error'),
    });
  }

  restart() {
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code', { disableOtp: true }).pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.systemService.restart('', totp)),
    ).subscribe({
      next: () => this.toastr.success('Restarting…', 'System'),
      error: () => this.toastr.danger('Restart failed', 'Error'),
    });
  }
  /** v2: max pool fee shown in % (stored in 0.1 % steps) */
  feePct(v?: number): number { return (v ?? 30) / 10; }
  setFee(o: { verifyMaxFee?: number }, pct: any) { o.verifyMaxFee = Math.max(0, Math.min(1000, Math.round((+pct || 0) * 10))); }

  /** rc6 (X-06): pool slots that exist on this board */
  presetSlots(): number[] { return Array.from({ length: this.maxPools }, (_, i) => i); }

  /** rc6 (X-06): Rabid Mining z0 (SHA-256 lane, z0.rabidmining.com:23333). Fills the form only; Save pools stores it. */
  applyRabidZ0(i: number) {
    const s: any = this.slots[i];
    if (!s) return;
    s.name = 'Rabid z0';
    s.url = 'z0.rabidmining.com';
    s.port = 23333;
    s.coin = 'Auto';
    s.protocol = 0;
    s.tls = false;
    s.enabled = true;
    this.toastr.info('Filled Pool ' + (i + 1) + ' with Rabid Mining z0 (z0.rabidmining.com:23333). Enter your worker ID and press Save pools.', 'Preset');
  }

  /** rc6 (X-03): note when more endpoints ask for SV2 than the SV2 session budget allows */
  sv2Note(): string {
    const lim = +(this.status as any)?.sv2MaxSessions || 6;
    let n = 0;
    for (const s of this.slots as any[]) {
      if (s.slot > this.maxPools) continue;
      if (+s.protocol === 1) n++;
    }
    if (n > lim) return n + ' pools are set to SV2, but this firmware runs at most ' + lim + ' SV2 sessions at once; the extra pools connect with SV1.';
    return '';
  }
}
