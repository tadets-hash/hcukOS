// hcukOS - Pools page (6 slots, base pool profile, live split)
import { Component, OnDestroy, OnInit } from '@angular/core';
import { ActivatedRoute, Router } from '@angular/router';
import { NbToastrService } from '@nebular/theme';
import { Subscription, interval, switchMap } from 'rxjs';
import { OtpAuthService, EnsureOtpResult } from '../../services/otp-auth.service';
import { SystemService } from '../../services/system.service';
import { DONATION_B_USER, DONATION_B_SHORT, COIN_CHOICES, duplicateWorkers, HcPoolStatus, HcProfile, HcService, HcSlot, HcStatus, HcPreset, SPLIT_COLORS, STATUS_LABEL, formatGh, profileForSave, upgradeProfile } from './hc.service';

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
    this.loadPresets();
    this.loadBlockSwitch();
    this.sub = interval(5000).pipe(switchMap(() => this.hc.getStatus())).subscribe({
      next: r => { if (r.status?.busy && this.status?.pools) r.status.pools = this.status.pools; this.status = r.status; this.loadBlockSwitch(true); }, error: () => {},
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

  // ---- rc9: Block-Found Auto Pool Switch (per slot, off by default, confirmations default 1) ----
  bfSlots: any[] = [];
  bfLog: any[] = [];
  bfBusy = false;
  loadBlockSwitch(poll = false) {
    this.hc.getBlockSwitch().subscribe({
      next: r => {
        if (!this.bfBusy) {
          const incoming = (r.slots || []).slice(0, this.maxPools);
          // Periodic refresh keeps unsaved edits; only the live status fields are replaced.
          this.bfSlots = poll && this.bfSlots.length ? incoming.map((n: any) => {
            const cur = this.bfSlots.find(c => c.slot === n.slot);
            return cur ? { ...n, enabled: cur.enabled, confirmations: cur.confirmations } : n;
          }) : incoming;
        }
        this.bfLog = r.log || [];
      },
      error: () => {},
    });
  }
  saveBlockSwitch() {
    this.bfBusy = true;
    const slots = this.bfSlots.map(b => ({ slot: b.slot, enabled: !!b.enabled, confirmations: Math.max(1, Math.min(100, Math.round(+b.confirmations || 1))) }));
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.saveBlockSwitch(slots, totp)),
    ).subscribe({
      next: () => { this.bfBusy = false; this.loadBlockSwitch(); this.toastr.success('Auto switch settings saved', 'Block-Found Auto Pool Switch'); },
      error: e => { this.bfBusy = false; this.toastr.danger('Not saved: ' + (e?.error || e?.message || 'error'), 'Block-Found Auto Pool Switch'); },
    });
  }

  // ---- rc8: 8 editable pool presets (pool details only: name, host, port, coin, protocol, TLS; never wallet / worker) ----
  presets: HcPreset[] = [];
  presetsCustom = false;
  presetTarget: number[] = [0, 0, 0, 0, 0, 0, 0, 0];
  presetEdit = -1;
  presetDraft: HcPreset = { name: '', url: '', port: 3333, coin: 'Auto', protocol: 0, tls: false };
  presetBusy = false;

  loadPresets() {
    this.hc.getPresets().subscribe({
      next: r => { this.presets = (r.presets || []).slice(0, 8); while (this.presets.length < 8) this.presets.push({ empty: true, name: '', url: '', port: 0, coin: 'Auto', protocol: 0, tls: false }); this.presetsCustom = !!r.custom; },
      error: () => {},
    });
  }

  private storePresets(list: HcPreset[], msg: string) {
    this.presetBusy = true;
    const clean = list.map(p => p.empty || !p.url ? { name: '', url: '', port: 0, coin: 'Auto', protocol: 0, tls: false } as HcPreset
      : { name: p.name || '', url: p.url, port: +p.port, coin: p.coin || 'Auto', protocol: +p.protocol ? 1 : 0, tls: !!p.tls });
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.savePresets(clean, totp)),
    ).subscribe({
      next: () => { this.presetBusy = false; this.presetEdit = -1; this.loadPresets(); this.toastr.success(msg, 'Presets'); },
      error: e => { this.presetBusy = false; this.toastr.danger('Presets not saved: ' + (e?.error || e?.message || 'error'), 'Presets'); },
    });
  }

  applyPreset(i: number) {
    const p = this.presets[i];
    const slot = +this.presetTarget[i];
    const s: any = this.slots.find(x => x.slot === slot + 1);
    if (!p || p.empty || !s) return;
    s.name = p.name; s.url = p.url; s.port = p.port; s.coin = p.coin || 'Auto'; s.protocol = +p.protocol ? 1 : 0; s.tls = !!p.tls; s.enabled = true;
    this.toastr.info('Filled Pool ' + s.slot + ' with ' + (p.name || p.url) + '. Your Worker / user is unchanged: check it, then press Save pools.', 'Preset');
  }

  saveSlotAsPreset(i: number) {
    const slot = +this.presetTarget[i];
    const s: any = this.slots.find(x => x.slot === slot + 1);
    if (!s) return;
    if (!s.url) { this.toastr.warning('Pool ' + (slot + 1) + ' has no host to save', 'Presets'); return; }
    const list = this.presets.slice();
    list[i] = { name: s.name || s.url, url: s.url, port: +s.port, coin: s.coin || 'Auto', protocol: +s.protocol ? 1 : 0, tls: !!s.tls };
    this.storePresets(list, 'Preset ' + (i + 1) + ' saved from Pool ' + (slot + 1) + ' (without wallet / worker)');
  }

  editPreset(i: number) { this.presetEdit = i; this.presetDraft = { ...this.presets[i] }; if (this.presetDraft.empty) { this.presetDraft = { name: '', url: '', port: 3333, coin: 'Auto', protocol: 0, tls: false }; } }
  cancelPresetEdit() { this.presetEdit = -1; }
  savePresetEdit() {
    const d = this.presetDraft;
    if (!d.url || !(+d.port > 0)) { this.toastr.warning('Enter a host and port', 'Presets'); return; }
    const list = this.presets.slice();
    list[this.presetEdit] = { name: d.name || d.url, url: String(d.url).trim(), port: +d.port, coin: d.coin || 'Auto', protocol: +d.protocol ? 1 : 0, tls: !!d.tls };
    this.storePresets(list, 'Preset ' + (this.presetEdit + 1) + ' saved');
  }

  deletePreset(i: number) {
    const list = this.presets.slice();
    list[i] = { empty: true, name: '', url: '', port: 0, coin: 'Auto', protocol: 0, tls: false };
    this.storePresets(list, 'Preset ' + (i + 1) + ' deleted');
  }

  resetPresets() {
    this.presetBusy = true;
    this.otpAuth.ensureOtp$('', 'OTP', 'Enter your OTP code').pipe(
      switchMap(({ totp }: EnsureOtpResult) => this.hc.resetPresets(totp)),
    ).subscribe({
      next: () => { this.presetBusy = false; this.presetEdit = -1; this.loadPresets(); this.toastr.success('Presets reset to the defaults', 'Presets'); },
      error: e => { this.presetBusy = false; this.toastr.danger('Reset failed: ' + (e?.error || e?.message || 'error'), 'Presets'); },
    });
  }

  /** rc6 (X-06): pool slots that exist on this board */
  presetSlots(): number[] { return Array.from({ length: this.maxPools }, (_, i) => i); }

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
