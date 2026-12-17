import { HttpClient } from '@angular/common/http';
import { Component, OnDestroy, OnInit } from '@angular/core';
import { FormBuilder, FormGroup, Validators, FormControl } from '@angular/forms';
import { catchError, forkJoin, from, map, mergeMap, of, take, timeout, timer, toArray } from 'rxjs';
import { LocalStorageService } from '../../services/local-storage.service';
import { SystemService } from 'src/app/services/system.service';
import { NbToastrService } from '@nebular/theme';
import { LoadingService } from '../../services/loading.service';
import { IPool } from '../../models/IStratum';
import { HcService, HcSwarmStore } from '../hcukos/hc.service';

/** rc.2 (item 8): one pool cluster of the Pool Swarms star map */
interface SwarmStar { axe: any; x: number; y: number; r: number; online: boolean; name: string; ths: string; }
interface SwarmCluster { host: string; label: string; x: number; y: number; stars: SwarmStar[]; ths: number; online: number; lines: { x1: number; y1: number; x2: number; y2: number }[]; }

const SWARM_DATA = 'SWARM_DATA';
const SWARM_REFRESH_TIME = 'SWARM_REFRESH_TIME';

@Component({
  selector: 'app-swarm',
  templateUrl: './swarm.component.html',
  styleUrls: ['./swarm.component.scss']
})
export class SwarmComponent implements OnInit, OnDestroy {

  public swarm: any[] = [];

  public selectedAxeOs: any = null;
  public showEdit = false;

  public form: FormGroup;

  public scanning = false;

  public refreshIntervalRef!: number;
  public refreshIntervalTime = 30;
  public refreshTimeSet = 30;

  public totals: { hashRate: number, power: number, bestDiff: number } = { hashRate: 0, power: 0, bestDiff: 0 };

  public isRefreshing = false;

  public refreshIntervalControl: FormControl;

  public ipAddress: string;

  // Legende
  public colorLegend: { color: string; label: string; count: number }[] = [];

  constructor(
    private fb: FormBuilder,
    private systemService: SystemService,
    private toastrService: NbToastrService,
    private loadingService: LoadingService,
    private localStorageService: LocalStorageService,
    private httpClient: HttpClient,
    private hc: HcService,
  ) {
    this.form = this.fb.group({
      manualAddIp: [null, [
        Validators.required,
        Validators.pattern('(?:(?:25[0-5]|2[0-4][0-9]|[01]?[0-9][0-9]?)\\.){3}(?:25[0-5]|2[0-4][0-9]|[01]?[0-9][0-9]?)')
      ]]
    });

    const storedRefreshTime = this.localStorageService.getNumber(SWARM_REFRESH_TIME) ?? 30;
    this.refreshIntervalTime = storedRefreshTime;
    this.refreshTimeSet = storedRefreshTime;
    this.refreshIntervalControl = new FormControl(storedRefreshTime);

    this.refreshIntervalControl.valueChanges.subscribe(value => {
      this.refreshIntervalTime = value;
      this.refreshTimeSet = value;
      this.localStorageService.setNumber(SWARM_REFRESH_TIME, value);
    });
  }

  ngOnInit(): void {
    this.systemService.getInfo()
      .pipe(this.loadingService.lockUIUntilComplete())
      .subscribe({
        next: (info) => {
          this.ipAddress = info.hostip;
          // rc.2 (item 8): the list, groups and view live on the miner (/api/v2/hc/swarm, in the settings backup);
          // the browser cache (SWARM_DATA) only keeps the last readings. Old browser-only lists are moved to the miner.
          this.hc.getSwarm().pipe(catchError(() => of(null))).subscribe(r => {
            const cachedRaw = this.localStorageService.getObject(SWARM_DATA);
            const cached: any[] = Array.isArray(cachedRaw) ? cachedRaw : [];
            const dev = r?.swarm;
            if (dev && Array.isArray(dev.miners)) {
              this.view = (['table', 'cards', 'pools'] as const).includes(dev.view as any) ? dev.view : 'table';
              this.groups = Array.isArray(dev.groups) ? dev.groups.filter(g => typeof g === 'string').slice(0, 32) : [];
              this.groupOf.clear();
              const seen = new Set<string>();
              this.swarm = dev.miners.filter(m => m && typeof m.ip === 'string' && !seen.has(m.ip) && (seen.add(m.ip), true)).map(m => {
                if (typeof m.g === 'number' && m.g >= 0 && m.g < this.groups.length) this.groupOf.set(m.ip, m.g);
                return cached.find(c => c?.IP === m.ip) || { IP: m.ip, swarmColor: 'blue' };
              });
              this.lastSavedSig = this.swarmSig();
            } else {
              this.swarm = cached;
            }
            this.calculateTotals();
            this.rebuildColorLegend();
            if (!this.swarm.length) {
              this.scanNetwork();         // empty list -> scan automatically
            } else {
              this.refreshList();
              this.persistSwarm();        // migration of a browser-only list (no write when nothing changed)
            }
            this.startRefreshInterval();
          });
        },
        error: () => {
          this.startRefreshInterval(); // Start periodic refresh even if info request fails
        }
      });
  }

  ngOnDestroy(): void {
    window.clearInterval(this.refreshIntervalRef);
    clearTimeout(this.persistTimer);
    this.form.reset();
  }

  private startRefreshInterval(): void {
    this.refreshIntervalRef = window.setInterval(() => {
      if (!this.scanning && !this.isRefreshing) {
        this.refreshIntervalTime--;
        if (this.refreshIntervalTime <= 0) {
          this.refreshList();
        }
      }
    }, 1000);
  }

  private ipToInt(ip: string): number {
    return ip.split('.').reduce((acc, octet) => (acc << 8) + parseInt(octet, 10), 0) >>> 0;
  }

  private intToIp(int: number): string {
    return `${(int >>> 24) & 255}.${(int >>> 16) & 255}.${(int >>> 8) & 255}.${int & 255}`;
  }

  private calculateIpRange(ip: string, netmask: string): { start: number, end: number } {
    const ipInt = this.ipToInt(ip);
    const netmaskInt = this.ipToInt(netmask);
    const network = ipInt & netmaskInt;
    const broadcast = network | ~netmaskInt;
    return { start: network + 1, end: broadcast - 1 };
  }

  private isMinerInfo(info: any): boolean {
    return typeof info?.ASICModel === 'string' && info.ASICModel.trim().length > 0
      && Number.isFinite(info.hashRate) && info.hashRate >= 0
      && Number.isFinite(info.sharesAccepted) && info.sharesAccepted >= 0;
  }

  // check if  /asic returns the expected fields
  private isValidAsicPayload(asic: any): boolean {
    return !!asic
      && typeof asic === 'object'
      && Array.isArray(asic.frequencyOptions)
      && Array.isArray(asic.voltageOptions)
      && ('deviceModel' in asic || 'ASICModel' in asic);
  }

  scanNetwork() {
    this.scanning = true;

    const { start, end } = this.calculateIpRange(this.ipAddress, '255.255.255.0');
    const ips = Array.from({ length: end - start + 1 }, (_, i) => this.intToIp(start + i));

    // rc.3 (item 11): 128 parallel hosts x 2 requests (256 browser connections, the browser's global limit)
    // queued real miners behind the connect timeouts of empty addresses, so slow ESP32 miners (hcukOS / NerdOS /
    // ForgeOS) hit the 5 s timeout while still waiting in the browser queue. Now: 32 hosts at a time, /info
    // first (8 s), /asic only for hosts that answered as a miner.
    from(ips).pipe(
      mergeMap(ipAddr =>
        this.httpClient.get<any>(`http://${ipAddr}/api/system/info`).pipe(timeout(3500),
          mergeMap(info => !this.isMinerInfo(info) ? of({ info, asic: null as any }) :
            this.httpClient.get<any>(`http://${ipAddr}/api/system/asic`).pipe(
              timeout(3000),
              catchError(() => of(null)), // /asic can be missing (302 etc.)
              map(asic => ({ info, asic }))
            ))
        ).pipe(
          map(({ info, asic }) => {
            if (this.isMinerInfo(info)) {
              const supportsAsicApi = this.isValidAsicPayload(asic);
              const merged = {
                IP: ipAddr,
                ...info,
                ...(supportsAsicApi ? {
                  ASICModel: asic.ASICModel ?? info.ASICModel,
                  asicCount: asic.asicCount ?? info.asicCount,
                  deviceModel: asic.deviceModel ?? info.deviceModel,
                  swarmColor: asic.swarmColor ?? 'blue',
                } : {}),
                supportsAsicApi,
              };

              merged["bestDiff"] = this.convertBestDiffToNumber(merged["bestDiff"]);
              merged["bestSessionDiff"] = this.convertBestDiffToNumber(merged["bestSessionDiff"]);

              if (!merged['swarmColor']) merged['swarmColor'] = 'blue';
              return merged;
            }
            return null;
          }),
          catchError(() => of(null))
        ),
        32
      ),
    ).subscribe({
      // rc.4 (item 4): each miner is added the moment it answers (live streaming), saved once at the end
      next: (item) => {
        if (!item || this.swarm.some(axe => axe.IP === item.IP)) return;
        this.swarm = [...this.swarm, item].sort(this.sortByIp.bind(this));
        this.localStorageService.setObject(SWARM_DATA, this.swarm);
        this.calculateTotals();
        this.rebuildColorLegend();
      },
      complete: () => {
        this.persistSwarm();
        this.scanning = false;
      }
    });
  }

  public add() {
    const newIp = this.form.value.manualAddIp;

    if (this.swarm.some(item => item.IP === newIp)) {
      this.toastrService.warning('This IP address already exists in the swarm', 'Duplicate Entry');
      return;
    }

    forkJoin({
      info: this.systemService.getInfo(0, 0, `http://${newIp}`),
      asic: this.httpClient.get<any>(`http://${newIp}/api/system/asic`).pipe(
        timeout(5000),
        catchError(() => of(null))
      )
    }).subscribe(({ info, asic }) => {
      if (this.isMinerInfo(info)) {
        const supportsAsicApi = this.isValidAsicPayload(asic);
        const merged = {
          IP: newIp,
          ...info,
          ...(supportsAsicApi ? {
            ASICModel: asic.ASICModel ?? info.ASICModel,
            asicCount: asic.asicCount ?? info.asicCount,
            deviceModel: asic.deviceModel ?? info.deviceModel,
            swarmColor: asic.swarmColor ?? 'blue'
          } : {}),
          supportsAsicApi,
        };
        if (!merged['swarmColor']) merged['swarmColor'] = 'blue';

        merged["bestDiff"] = this.convertBestDiffToNumber(merged["bestDiff"]);
        merged["bestSessionDiff"] = this.convertBestDiffToNumber(merged["bestSessionDiff"]);

        this.swarm.push(merged);
        this.swarm = this.swarm.sort(this.sortByIp.bind(this));
        this.localStorageService.setObject(SWARM_DATA, this.swarm);
        this.persistSwarm();
        this.calculateTotals();
        this.rebuildColorLegend();
      }
    });
  }

  public edit(axe: any) {
    if (!axe?.supportsAsicApi) {
      this.toastrService.warning(
        'To edit settings from the Swarm page, please update this device’s firmware.',
        'Firmware Update Needed'
      );
      return;
    }
    this.selectedAxeOs = axe;
    this.showEdit = true;
  }

  public restart(axe: any) {
    this.systemService.restart(`http://${axe.IP}`).pipe(
      catchError(error => {
        this.toastrService.danger(`Failed to restart device at ${axe.IP}`, 'Error');
        return of(null);
      })
    ).subscribe(res => {
      if (res !== null) {
        this.toastrService.success(`Nerd*Axe at ${axe.IP} restarted`, 'Success');
      }
    });
  }

  public remove(axeOs: any) {
    this.swarm = this.swarm.filter(axe => axe.IP != axeOs.IP);
    this.groupOf.delete(axeOs.IP);
    if (this.selected?.IP === axeOs.IP) this.selected = null;
    this.localStorageService.setObject(SWARM_DATA, this.swarm);
    this.persistSwarm();
    this.calculateTotals();
    this.rebuildColorLegend();
  }

  // Swarm mismatch fix: miners are small ESP32 web servers (10 sockets, LRU purge). Refreshing every miner at
  // once (2 requests each) made busy miners drop or delay answers, and a single failed poll marked the miner
  // offline. Now: at most 4 miners at a time, one retry after a short pause, and a miner is only shown offline
  // after 3 failed refreshes in a row (until then it keeps its last good reading).
  private refreshFails = new Map<string, number>();
  private static readonly OFFLINE_AFTER_FAILS = 3;

  public refreshList() {
    if (this.scanning || this.isRefreshing) {
      return;
    }

    this.refreshIntervalTime = this.refreshTimeSet;
    const ips = this.swarm.map(axeOs => axeOs.IP);
    this.isRefreshing = true;

    from(ips).pipe(
      mergeMap(ipAddr =>
        this.fetchMiner(ipAddr).pipe(
          catchError(() => timer(700).pipe(mergeMap(() => this.fetchMiner(ipAddr)))),
          map(({ info, asic }) => {
            this.refreshFails.delete(ipAddr);
            const existingDevice = this.swarm.find(axeOs => axeOs.IP === ipAddr);
            const supportsAsicApi = this.isValidAsicPayload(asic) || !!existingDevice?.supportsAsicApi;
            const merged = {
              IP: ipAddr,
              ...existingDevice,
              ...info,
              ...(this.isValidAsicPayload(asic) ? {
                ASICModel: asic.ASICModel ?? info?.ASICModel ?? existingDevice?.ASICModel,
                asicCount: asic.asicCount ?? info?.asicCount ?? existingDevice?.asicCount,
                deviceModel: asic.deviceModel ?? info?.deviceModel ?? existingDevice?.deviceModel,
                swarmColor: asic.swarmColor ?? info?.swarmColor ?? existingDevice?.swarmColor
              } : {}),
              supportsAsicApi,
            };
            if (!merged['swarmColor']) merged['swarmColor'] = existingDevice?.swarmColor ?? 'blue';
            merged["bestDiff"] = this.convertBestDiffToNumber(merged["bestDiff"]);
            merged["bestSessionDiff"] = this.convertBestDiffToNumber(merged["bestSessionDiff"]);
            return merged;
          }),
          catchError(() => {
            const fails = (this.refreshFails.get(ipAddr) || 0) + 1;
            this.refreshFails.set(ipAddr, fails);
            const existingDevice = this.swarm.find(axeOs => axeOs.IP === ipAddr);
            if (fails < SwarmComponent.OFFLINE_AFTER_FAILS && existingDevice && this.isOnline(existingDevice)) {
              return of({ ...existingDevice, IP: ipAddr }); // keep the last good reading for now
            }
            return of({
              ...existingDevice,
              IP: ipAddr,
              hashRate: 0,
              sharesAccepted: 0,
              power: 0,
              voltage: 0,
              temp: 0,
              bestDiff: 0,
              version: 0,
              uptimeSeconds: 0,
              poolDifficulty: 0,
              swarmColor: existingDevice?.swarmColor ?? 'blue',
              supportsAsicApi: existingDevice?.supportsAsicApi ?? false,
            });
          })
        ),
        4
      ),
      toArray()
    ).pipe(take(1)).subscribe({
      next: (result) => {
        // keep miners added (scan / manual) while this refresh was running
        const got = new Set(result.map(r => r.IP));
        const added = this.swarm.filter(a => !got.has(a.IP));
        this.swarm = [...result, ...added].sort(this.sortByIp.bind(this));
        this.localStorageService.setObject(SWARM_DATA, this.swarm);
        this.calculateTotals();
        this.rebuildColorLegend();
        this.isRefreshing = false;
      },
      complete: () => {
        this.isRefreshing = false;
      }
    });
  }

  /** /info (6 s) and, only if it answered, /asic (4 s; optional) */
  private fetchMiner(ipAddr: string) {
    return this.httpClient.get<any>(`http://${ipAddr}/api/system/info`).pipe(
      timeout(6000),
      mergeMap(info => this.httpClient.get<any>(`http://${ipAddr}/api/system/asic`).pipe(
        timeout(4000),
        catchError(() => of(null)),
        map(asic => ({ info, asic }))
      ))
    );
  }

  // ---------------- rc.2 (item 8): views, groups, device storage ----------------
  public view: 'table' | 'cards' | 'pools' = 'table';
  public groups: string[] = [];
  private groupOf = new Map<string, number>();
  private lastSavedSig = '';
  private persistTimer?: any;
  public selected: any = null;
  public hovered: any = null;
  public cardGroups: { idx: number; name: string; axes: any[]; ths: number; watts: number; offline: number }[] = [];
  public clusters: SwarmCluster[] = [];
  public bgStars: { x: number; y: number; r: number; o: number }[] = [];
  public onlineCount = 0;

  private swarmSig(): string {
    const s: HcSwarmStore = { v: 1, view: this.view, groups: this.groups,
      miners: this.swarm.map(a => ({ ip: a.IP, g: this.groupOf.get(a.IP) ?? -1 })) };
    return JSON.stringify(s);
  }
  /** writes to the miner only when the list / groups / view really changed (refreshes never write flash) */
  public persistSwarm() {
    clearTimeout(this.persistTimer);
    this.persistTimer = setTimeout(() => {
      const sig = this.swarmSig();
      if (sig === this.lastSavedSig) return;
      if (sig.length > 4000) { this.toastrService.warning('The Swarm list is too large to store on the miner', 'Swarm'); return; }
      this.hc.saveSwarm(JSON.parse(sig)).subscribe({
        next: () => { this.lastSavedSig = sig; },
        error: () => { /* older firmware: the browser cache still has the list */ },
      });
    }, 1200);
  }
  public setView(v: 'table' | 'cards' | 'pools') {
    if (this.view === v) return;
    this.view = v;
    this.rebuildViews();
    this.persistSwarm();
  }
  public groupIdx(axe: any): number { return this.groupOf.get(axe?.IP) ?? -1; }
  public groupName(axe: any): string { const g = this.groupIdx(axe); return g >= 0 ? this.groups[g] : ''; }
  public setGroup(axe: any, g: number | string) {
    const n = +g;
    if (n >= 0 && n < this.groups.length) this.groupOf.set(axe.IP, n); else this.groupOf.delete(axe.IP);
    this.rebuildViews();
    this.persistSwarm();
  }
  public newGroup() {
    const name = (window.prompt('Name of the new group (e.g. Orion Constellation)') || '').trim().slice(0, 40);
    if (!name) return;
    if (this.groups.length >= 32) { this.toastrService.warning('Up to 32 groups', 'Swarm'); return; }
    this.groups = [...this.groups, name];
    this.rebuildViews();
    this.persistSwarm();
  }
  public renameGroup(idx: number) {
    const name = (window.prompt('Rename group', this.groups[idx]) || '').trim().slice(0, 40);
    if (!name) return;
    this.groups = this.groups.map((g, i) => i === idx ? name : g);
    this.rebuildViews();
    this.persistSwarm();
  }
  public deleteGroup(idx: number) {
    if (!window.confirm('Delete the group "' + this.groups[idx] + '"? Its miners stay in the list (ungrouped).')) return;
    const next = new Map<string, number>();
    this.groupOf.forEach((g, ip) => { if (g < idx) next.set(ip, g); else if (g > idx) next.set(ip, g - 1); });
    this.groupOf = next;
    this.groups = this.groups.filter((_, i) => i !== idx);
    this.rebuildViews();
    this.persistSwarm();
  }
  public isOnline(axe: any): boolean { return (axe?.uptimeSeconds || 0) > 0 || (axe?.hashRate || 0) > 0; }
  public fmtHash(gh: number): { v: string; u: string } {
    const g = +gh || 0;
    if (g >= 1000) return { v: (g / 1000).toFixed(2), u: 'TH/s' };
    return { v: g.toFixed(g >= 100 ? 0 : 1), u: 'GH/s' };
  }
  public fmtUptime(s: number): string {
    s = +s || 0;
    const d = Math.floor(s / 86400), h = Math.floor((s % 86400) / 3600), m = Math.floor((s % 3600) / 60);
    return d ? d + 'd ' + String(h).padStart(2, '0') + 'h' : h ? h + 'h ' + String(m).padStart(2, '0') + 'm' : m + 'm';
  }
  /** pool host the miner is mining on (stock info: primary / fallback in use) */
  public poolHost(axe: any): string {
    let url: string = axe?.isUsingFallbackStratum ? axe?.fallbackStratumURL : axe?.stratumURL;
    if (!url && axe?.stratum?.pools?.length) url = axe.stratum.pools[0]?.url || axe.stratum.pools[0]?.host || '';
    url = String(url || '').replace(/^[a-z+]+:\/\//i, '').split('/')[0].split(':')[0].trim().toLowerCase();
    return url || 'unknown pool';
  }
  public firmware(axe: any): string { return String(axe?.version || '').replace(/^v(?=\d)/, '') || '—'; }

  /** recomputes the cards and the star map (after every refresh / change, not on every change detection) */
  public rebuildViews() {
    this.onlineCount = this.swarm.filter(a => this.isOnline(a)).length;
    const cg: { idx: number; name: string; axes: any[]; ths: number; watts: number; offline: number }[] =
      this.groups.map((name, idx) => ({ idx, name, axes: [] as any[], ths: 0, watts: 0, offline: 0 }));
    const ungrouped = { idx: -1, name: 'Ungrouped', axes: [] as any[], ths: 0, watts: 0, offline: 0 };
    for (const a of [...this.swarm].sort((x, y) => (y.hashRate || 0) - (x.hashRate || 0))) {
      const g = this.groupIdx(a);
      const grp = g >= 0 ? cg[g] : ungrouped;
      grp.axes.push(a);
      grp.ths += (a.hashRate || 0) / 1000;
      grp.watts += a.power || 0;
      if (!this.isOnline(a)) grp.offline++;
    }
    this.cardGroups = [...cg, ...(ungrouped.axes.length ? [ungrouped] : [])];
    // Pool Swarms: one constellation per pool host the miners are mining on
    const byHost = new Map<string, any[]>();
    for (const a of this.swarm) {
      const h = this.isOnline(a) ? this.poolHost(a) : 'offline';
      byHost.set(h, [...(byHost.get(h) || []), a]);
    }
    const sumGh = (h: string) => byHost.get(h)!.reduce((s, a) => s + (a.hashRate || 0), 0);
    const hosts = Array.from(byHost.keys()).sort((x, y) => (x === 'offline' ? 1 : 0) - (y === 'offline' ? 1 : 0) || sumGh(y) - sumGh(x));
    const k = Math.max(1, hosts.length);
    const cols = k <= 3 ? k : k === 4 ? 2 : 3;
    const rows = Math.ceil(k / cols);
    const VW = 1000, VH = 600, cw = VW / cols, ch = (VH - 56) / rows;
    const maxGh = Math.max(1, ...this.swarm.map(a => a.hashRate || 0));
    this.clusters = hosts.map((host, i) => {
      const axes = byHost.get(host)!.sort((x, y) => (y.hashRate || 0) - (x.hashRate || 0));
      const col = i % cols, row = Math.floor(i / cols);
      const cx = cw * (col + .5), cy = 10 + ch * (row + .44);
      const rad = Math.min(cw * .3, ch * .3);
      const stars: SwarmStar[] = axes.map((a, j) => {
        let x = cx, y = cy;
        if (j > 0) {
          const ang = j * 2.399963 + i;            // golden-angle spiral, strongest miner in the middle
          const rr = rad * (0.45 + 0.55 * Math.sqrt(j / Math.max(1, axes.length - 1)));
          x = cx + Math.cos(ang) * rr * 1.3; y = cy + Math.sin(ang) * rr;
        }
        const on = this.isOnline(a);
        const hs = this.fmtHash(a.hashRate || 0);
        return { axe: a, x, y, r: on ? 3 + 9 * Math.sqrt((a.hashRate || 0) / maxGh) : 3, online: on,
                 name: a.hostname || a.IP, ths: on ? hs.v + ' ' + hs.u : 'offline' };
      });
      const lines = stars.slice(1).map((s, j) => {
        const prev = stars[Math.floor(j / 2)];    // light tree: every star joins an earlier, stronger one
        return { x1: prev.x, y1: prev.y, x2: s.x, y2: s.y };
      });
      const ths = axes.reduce((s, a) => s + (a.hashRate || 0), 0) / 1000;
      // rc.3 (item 11): the pool label sits below the lowest star's name + hashrate text (3-miner clusters overlapped)
      const lowest = Math.max(...stars.map(s => s.y + s.r + 24));
      return { host, label: host === 'offline' ? 'Offline' : (host.length > 26 ? host.slice(0, 25) + '…' : host), x: cx, y: Math.min(VH - 24, Math.max(cy + rad + 36, lowest + 20)), stars, ths,
               online: stars.filter(s => s.online).length, lines };
    });
    if (!this.bgStars.length) {
      let seed = 1337;
      const rnd = () => (seed = (seed * 16807) % 2147483647) / 2147483647;
      this.bgStars = Array.from({ length: 140 }, () => ({ x: rnd() * 1000, y: rnd() * 600, r: rnd() * 1.1 + .2, o: rnd() * .6 + .15 }));
    }
    if (this.selected) this.selected = this.swarm.find(a => a.IP === this.selected.IP) || null;
  }
  public get detail(): any { return this.hovered || this.selected || this.clusters[0]?.stars[0]?.axe || null; }

  private sortByIp(a: any, b: any): number {
    return this.ipToInt(a.IP) - this.ipToInt(b.IP);
  }


  private convertBestDiffToNumber(bestDiff: string | number): number {
    if (typeof bestDiff === 'number') {
      return bestDiff;
    }
    if (!bestDiff || typeof bestDiff !== 'string') return 0;
    const value = parseFloat(bestDiff);
    if (isNaN(value)) return 0;
    const unit = bestDiff.slice(-1).toUpperCase();
    switch (unit) {
      case 'T': return value * 1_000_000_000_000;
      case 'G': return value * 1_000_000_000;
      case 'M': return value * 1_000_000;
      case 'K': return value * 1_000;
      default: return value;
    }
  }

  private calculateTotals() {
    this.totals.hashRate = this.swarm.reduce((sum, axe) => sum + (axe.hashRate || 0), 0);
    this.totals.power = this.swarm.reduce((sum, axe) => sum + (axe.power || 0), 0);

    const numericDiffs = this.swarm
      .map(axe => this.convertBestDiffToNumber(axe.bestDiff))
      .filter(v => !isNaN(v) && isFinite(v));

    this.totals.bestDiff = numericDiffs.length > 0 ? Math.max(...numericDiffs) : 0;
    this.rebuildViews();
  }

  hasModel(model: string): string {
    return this.swarm.some(axe => axe.ASICModel === model) ? '1' : '0.5';
  }

  hasMultipleChips(): string {
    return this.swarm.some(axe => axe.asicCount > 1) ? '1' : '0.5';
  }

  // Swarm color for the template
  public getSwarmColor(axe: any): string {
    return axe?.swarmColor || 'blue';
  }

  // build legend
  private rebuildColorLegend(): void {
    const mapLegend = new Map<string, { count: number; names: Set<string> }>();
    for (const axe of this.swarm) {
      const color = (axe?.swarmColor || '#007DB4').toString().trim();
      const name  = (axe?.deviceModel || axe?.ASICModel || 'Device').toString().trim();
      const entry = mapLegend.get(color) ?? { count: 0, names: new Set<string>() };
      entry.count++;
      if (name) entry.names.add(name);
      mapLegend.set(color, entry);
    }

    this.colorLegend = [...mapLegend.entries()].map(([color, { count, names }]) => {
      const labels = [...names];
      let label: string;
      if (labels.length === 1) label = labels[0];
      else if (labels.length === 2) label = `${labels[0]} + ${labels[1]}`;
      else label = `${labels[0]} + ${labels[1]} + ${labels.length - 2} more`;
      return { color, label, count };
    })
    .sort((a, b) => a.label.localeCompare(b.label));
  }

  public isDualPoolEntry(axe: any): boolean {
    return !!axe?.stratum
      && axe.stratum.poolMode === 1
      && Array.isArray(axe.stratum.pools)
      && axe.stratum.pools.length >= 2;
  }

  public hasDualPoolRows(): boolean {
    for (const axe of this.swarm) {
      if (axe.stratum !== undefined) {
        return true;
      }
    }
    return false;
  }

  public getActivePoolHashrate(axe, i: 0 | 1) {
    const balance = this.getActiveBalance(axe, i);
    return axe.hashRate * balance * 10000000;
  }

  public getActiveBalance(axe, i: 0 | 1) {
    const stratum = axe.stratum;
    const active = stratum.pools.map((p: IPool) => p.connected && !p.verifyBlocked);
    const balance = stratum.poolBalance;

    // If neither pool is active
    if (!active[0] && !active[1]) return 0;

    // If both pools are active
    if (active[0] && active[1]) return i === 0 ? balance : 100 - balance;

    // Only one pool is active → return 100 for that pool, 0 for the other
    return active[i] ? 100 : 0;
  }

  public isPoolConnected(axe, i: 0 | 1) {
    return axe.stratum.pools[i].connected;
  }
}
