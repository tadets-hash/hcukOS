import { HttpClient } from '@angular/common/http';
import { Component, OnDestroy, OnInit, TemplateRef, inject } from '@angular/core';
import { NbDialogService, NbMediaBreakpointsService, NbMenuService, NbSidebarService, NbThemeService } from '@nebular/theme';
import { LayoutService } from '../../../@core/utils.ts';
import { SystemService } from '../../../services/system.service';
import { OtpAuthService } from '../../../services/otp-auth.service';
import { HcService } from '../../../pages/hcukos/hc.service';
import { TranslateService } from '@ngx-translate/core';
import { map, switchMap, takeUntil } from 'rxjs/operators';
import { Subject, Observable, interval } from 'rxjs';
import { formatTabTitle } from '../../../pages/hcukos/hc-pool-link';
import { IIdentifyV2 } from 'src/app/models/IIdentifyV2';

@Component({
  selector: 'ngx-header',
  styleUrls: ['./header.component.scss'],
  templateUrl: './header.component.html',
})
export class HeaderComponent implements OnInit, OnDestroy {

  private destroy$: Subject<void> = new Subject<void>();
  private bootstrapping = true; // Prevents theme events from clobbering the logo while initializing

  userPictureOnly = false;
  user: any;

  // Sidebar state: expanded → compact → collapsed → expanded
  private sidebarState: 'expanded' | 'compact' | 'collapsed' = 'expanded';

  themes = [
    { value: 'hcukos',       name: 'hcukOS' },
    { value: 'hcukos-dark',  name: 'hcukOS Dark' },
    { value: 'hcukos-cyber', name: 'hcukOS Cyberpunk' },
    { value: 'cosmic',    name: 'Default' },
    { value: 'default',   name: 'Light' },
    { value: 'dark',      name: 'Dark' },
    { value: 'gaia', name: 'Gaia' },
    { value: 'gaia-dark', name: 'Gaia-Dark' },
  ];

  currentTheme = 'hcukos';  // Default theme if none is found in localStorage (hcukOS brand)
  logoPath: string = '';    // Resolved logo path for the template
  logoFailed: boolean = false;
  deviceModel: string = 'default'; // Fallback device model

  logoBaseName: string | null = null;

  // Transparent 16x16 placeholder (must exist in /assets)
  private static readonly PLACEHOLDER_LOGO = '/assets/default_dark.png';

  userMenu = [{ title: 'Profile' }, { title: 'Log out' }];
  info$: Observable<IIdentifyV2>;

  constructor(
    private sidebarService: NbSidebarService,
    private menuService: NbMenuService,
    private themeService: NbThemeService,
    private layoutService: LayoutService,
    private breakpointService: NbMediaBreakpointsService,
    private infoService: SystemService,
    private dialogService: NbDialogService,
    private http: HttpClient
  ) {
    this.setPlaceholderLogo();
  }

  /** beta6: custom header logo (uploaded under Settings); null = the default HashChaserUK banner */
  headerLogoSrc: string | null = null;
  /** rc8: header logo hidden by the user */
  headerLogoHidden = false;
  private onHeaderLogo = (e: Event) => {
    const d: any = (e as CustomEvent).detail;
    if (d && typeof d === 'object') {
      this.headerLogoHidden = !!d.hidden;
      this.headerLogoSrc = d.key ? '/api/v2/hc/logo/header?v=' + d.key : null;
      return;
    }
    this.headerLogoSrc = d ? '/api/v2/hc/logo/header?v=' + d : null;
  };

  /** v2: miner name shown in the banner (empty = hidden) */
  minerName = '';
  private onMinerName = (e: Event) => { this.minerName = String((e as CustomEvent).detail || ''); this.setTabTitle(); };

  /** v2 final (items 4, 8): IP + hostname / miner name in the header, browser tab "hcukOS · <name>" */
  hostIp = '';
  hostName = '';
  liveHashGh = 0;
  private onLiveHashrate = (e: Event) => {
    const gh = Number((e as CustomEvent).detail || 0);
    if (isFinite(gh) && gh >= 0) {
      this.liveHashGh = gh;
      this.setTabTitle();
    }
  };
  private setTabTitle() {
    const n = this.minerName || this.hostName;
    document.title = formatTabTitle(n, this.liveHashGh);
  }

  ngOnInit() {
    this.loadSidebarStateFromLocalStorage();
    window.addEventListener('hc-miner-name', this.onMinerName);
    window.addEventListener('hc-live-hashrate', this.onLiveHashrate);
    this.http.get<any>('/api/v2/hc/v2').subscribe({
      next: r => { this.minerName = String(r?.minerNameClean || ''); this.setTabTitle(); },
      error: () => {},
    });
    window.addEventListener('hc-header-logo', this.onHeaderLogo);
    this.http.get<any>('/api/system/info').subscribe({
      // rc.3 (item 9): in setup (AP) mode the station IP is 0.0.0.0: show the address this page was opened on
      next: r => {
        const ip = String(r?.hostip || '');
        this.hostIp = ip && ip !== '0.0.0.0' ? ip : (/^\d+\.\d+\.\d+\.\d+$/.test(location.hostname) ? location.hostname : '');
        this.hostName = String(r?.hostname || '');
        const gh = Number(r?.hashRate ?? r?.performance?.hashRate ?? 0);
        if (isFinite(gh) && gh > 0) this.liveHashGh = gh;
        this.setTabTitle();
      },
      error: () => this.setTabTitle(),
    });
    interval(10000).pipe(takeUntil(this.destroy$)).subscribe(() => {
      this.http.get<any>('/api/system/info').subscribe({
        next: r => {
          const gh = Number(r?.hashRate ?? r?.performance?.hashRate ?? 0);
          if (isFinite(gh) && gh > 0) { this.liveHashGh = gh; this.setTabTitle(); }
        },
        error: () => {},
      });
    });
    this.http.get<any>('/api/v2/hc/splash').subscribe({
      next: r => { this.headerLogoHidden = !!r?.logos?.headerHidden; if (r?.logos?.headerCustom) this.headerLogoSrc = '/api/v2/hc/logo/header?v=' + r.logos.headerKey; },
      error: () => {},
    });

    // Responsive behavior
    const { xl } = this.breakpointService.getBreakpointsMap();
    this.themeService.onMediaQueryChange()
      .pipe(
        map(([, bp]) => bp.width < xl),
        takeUntil(this.destroy$),
      )
      .subscribe(isLessThanXl => this.userPictureOnly = isLessThanXl);

    // Persist theme changes - but not during bootstrapping
    this.themeService.onThemeChange()
      .pipe(
        map(({ name }) => name),
        takeUntil(this.destroy$),
      )
      .subscribe(themeName => {
        this.currentTheme = themeName;

        if (!this.bootstrapping) {
          this.updateLogo();
          this.saveThemeToLocalStorage(themeName);
        }
      });

    // hcukOS beta2: switch once to the brand theme (later choices in the theme picker are kept)
    if (!localStorage.getItem('hcukosThemeV2')) {
      localStorage.setItem('hcukosThemeV2', '1');
      localStorage.setItem('selectedTheme', 'hcukos');
    }

    // 1) If available, use saved theme
    const savedTheme = localStorage.getItem('selectedTheme');
    if (savedTheme && this.isThemeValid(savedTheme)) {
      this.applyTheme(savedTheme); // no saving here
    }

    // 2) Always load backend info (device name/model + default theme)
    this.infoService.getIdentifyV2().subscribe(info => {
      if (info?.deviceModel) {
        // Replace gamma symbol with "Gamma" to match asset filenames if needed
        this.deviceModel = String(info.deviceModel).replace('γ', 'Gamma');
        this.logoBaseName = String(info.deviceModel).trim();
      }

      // Prefer backend default theme if no valid saved theme is present
      const backendTheme = info?.defaultTheme ?? '';
      if ((!savedTheme || !this.isThemeValid(savedTheme)) && this.isThemeValid(backendTheme)) {
        this.applyTheme(backendTheme);
      } else if (!savedTheme) {
        // 3) Final fallback
        this.applyTheme('hcukos');
      }

      // Finalize bootstrap: now we can safely set logo and persist theme (once)
      this.bootstrapping = false;
      this.updateLogo();
      if (!savedTheme) {
        this.saveThemeToLocalStorage(this.currentTheme);
      }
      // rc2: keep the miner''s stored web theme in step with the theme this browser shows (LCD follows web theme)
      this.hcService.saveUiPrefs({ webTheme: this.currentTheme }).subscribe({ error: () => {} });
    }, _err => {
      // Backend not responding, use fallback theme and try legacy logo scheme
      if (!savedTheme) {
        this.applyTheme('hcukos');
      }
      this.bootstrapping = false;
      this.updateLogo();
      if (!savedTheme) this.saveThemeToLocalStorage(this.currentTheme);
    });
  }

  private readonly hcService = inject(HcService);

  changeTheme(themeName: string) {
    // Trigger Nebular theme change; saving happens in onThemeChange() after bootstrapping
    this.themeService.changeTheme(themeName);
    // rc2: store the chosen web theme on the miner so the LCD (LCD follows web theme) switches live and keeps it after reboot
    this.hcService.saveUiPrefs({ webTheme: themeName }).subscribe({ error: () => {} });
    // Keep logo in sync (if bootstrapping is false this will be the effective update)
    this.updateLogo();
  }

  private readonly otpAuth = inject(OtpAuthService);
  private readonly translateService = inject(TranslateService);

  /** Reset-stats dialog: also reset the persisted all-time stats. */
  resetAllTime = false;

  /** Open the reset-stats confirmation dialog (button lives next to the theme selector). */
  openResetStats(dialog: TemplateRef<any>) {
    this.resetAllTime = false;
    this.dialogService.open(dialog);
  }

  /** Confirmed: reset mining statistics on the device, then close the dialog. */
  confirmResetStats(ref: any) {
    ref.close();
    // all-time reset is permanent: the backend requires OTP (when enabled) for it
    const reset$ = this.resetAllTime
      ? this.otpAuth
          .ensureOtp$('', this.translateService.instant('SECURITY.OTP_TITLE'), this.translateService.instant('SECURITY.OTP_HINT'))
          .pipe(switchMap(({ totp }) => this.infoService.resetStats('', true, totp)))
      : this.infoService.resetStats('');
    reset$.subscribe({ next: () => {}, error: () => {} });
  }

  ngOnDestroy() {
    window.removeEventListener('hc-miner-name', this.onMinerName);
    window.removeEventListener('hc-live-hashrate', this.onLiveHashrate);
    window.removeEventListener('hc-header-logo', this.onHeaderLogo);
    this.destroy$.next();
    this.destroy$.complete();
  }

  //  Sidebar 3-state toggle logic
  toggleSidebar(): boolean {
    const isMobile = window.innerWidth < 768;

    switch (this.sidebarState) {
      case 'expanded':
        if (isMobile) {
          this.sidebarService.collapse('menu-sidebar');
          this.sidebarState = 'collapsed';
        } else {
          this.sidebarService.compact('menu-sidebar');
          this.sidebarState = 'compact';
        }
        break;

      case 'compact':
        this.sidebarService.collapse('menu-sidebar');
        this.sidebarState = 'collapsed';
        break;

      case 'collapsed':
        this.sidebarService.expand('menu-sidebar');
        this.sidebarState = 'expanded';
        break;
    }

    this.layoutService.changeLayoutSize();

    // Save the new state
    localStorage.setItem('sidebarState', this.sidebarState);

    return false;
  }

  navigateHome() {
    this.menuService.navigateHome();
    return false;
  }

  private setPlaceholderLogo() {
    // Always set the placeholder, regardless of theme or device
    this.logoPath = HeaderComponent.PLACEHOLDER_LOGO;
  }

  onLogoError() {
    this.logoFailed = true;
  }

  private updateLogo() {
    // While bootstrapping, force the placeholder
    if (this.bootstrapping) {
      this.setPlaceholderLogo();
      return;
    }

    this.logoFailed = false;
    // Choose logo variant based on theme ("default" is the light theme in Nebular).
    const logoVariant = this.currentTheme === 'default' ? 'light' : 'dark';
    // Board-specific device logo (NerdAxeGaia, NerdQAxe+, …) from the device model.
    this.logoPath = `/assets/${this.deviceModel}_${logoVariant}.png`;
  }

  // --- Helpers for theme resolution ---

  /** Check if a theme value exists in the configured theme options. */
  private isThemeValid(value: string): boolean {
    return this.themes.some(t => t.value === value);
  }

  /** Apply theme through NbThemeService and keep local state. */
  private applyTheme(theme: string) {
    // Update current theme and broadcast to Nebular
    this.currentTheme = theme;
    this.themeService.changeTheme(theme);
    // Do not update the logo here; we call updateLogo() explicitly after bootstrapping
  }

  private saveThemeToLocalStorage(theme: string) {
    localStorage.setItem('selectedTheme', theme);
  }

  private loadSidebarStateFromLocalStorage() {
    const savedState = localStorage.getItem('sidebarState') as 'expanded' | 'compact' | 'collapsed' | null;
    // on mobile the default is collapsed, otherwise expanded
    const isMobile = window.innerWidth < 768;
    this.sidebarState = savedState ?? (isMobile ? 'collapsed' : 'expanded');
  }

  ngAfterViewInit() {
    this.applySidebarState();
  }

  private applySidebarState() {
    switch (this.sidebarState) {
      case 'compact':
        this.sidebarService.compact('menu-sidebar');
        break;
      case 'collapsed':
        this.sidebarService.collapse('menu-sidebar');
        break;
      default:
        this.sidebarService.expand('menu-sidebar');
    }
  }
}
