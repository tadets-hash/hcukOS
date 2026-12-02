// hcukOS - REST client for /api/v2/hc/*
import { Injectable } from '@angular/core';
import { HttpClient, HttpHeaders } from '@angular/common/http';
import { Observable } from 'rxjs';

export interface HcSlot {
  slot: number; name: string; url: string; port: number; user: string; password?: string;
  tls: boolean; enonceSubscribe: boolean; protocol: number; enabled: boolean; stock: boolean;
}
export interface HcProfile {
  mode: number; lockGh: number; primary: number; primaryBackups: number[];
  overflow: number; overflowBackups: number[];
}
export interface HcSchedule {
  name: string; enabled: boolean; days: number; start: number; end: number;
  frequency: number; coreVoltage: number; profile: HcProfile;
}
export interface HcStatus {
  enabled: boolean; managerActive: boolean; timeValid: boolean; localTime?: string; weekday?: number;
  activeSchedule: number; activeScheduleName: string;
  frequency: number; coreVoltage: number; baseFrequency: number; baseCoreVoltage: number;
  maxFrequency: number; minCoreVoltage: number; maxCoreVoltage: number;
  hashrateGh: number; expectedStockGh: number;
  lockedMode?: boolean; lockGh?: number; pool1Permille?: number; activeSlots?: number[];
  pool1Gh?: number; pool2Gh?: number;
}
export interface HcShare { diff: number; ts: number; pool: number; slot: number; }
export interface HcBest {
  now: number; timeValid: boolean;
  windows: { day: HcShare; week: HcShare; month: HcShare; year: HcShare; allTime: HcShare; };
  top: HcShare[]; daily: HcShare[];
}

@Injectable({ providedIn: 'root' })
export class HcService {
  constructor(private http: HttpClient) {}

  private headers(totp?: string) {
    let h = new HttpHeaders();
    if (totp) h = h.set('X-TOTP', totp);
    return h;
  }

  getStatus(): Observable<{ status: HcStatus }> { return this.http.get<any>('/api/v2/hc/status'); }
  getPools(): Observable<{ enabled: boolean; slots: HcSlot[]; base: HcProfile; status: HcStatus }> {
    return this.http.get<any>('/api/v2/hc/pools');
  }
  getSchedules(): Observable<{ schedules: HcSchedule[]; maxSchedules: number; status: HcStatus }> {
    return this.http.get<any>('/api/v2/hc/schedules');
  }
  getBest(): Observable<HcBest> { return this.http.get<HcBest>('/api/v2/hc/best'); }

  savePools(body: any, totp?: string) {
    return this.http.post<any>('/api/v2/hc/pools', body, { headers: this.headers(totp) });
  }
  saveSchedules(body: any, totp?: string) {
    return this.http.post<any>('/api/v2/hc/schedules', body, { headers: this.headers(totp) });
  }
  resetBest(totp?: string) {
    return this.http.post<any>('/api/v2/hc/best/reset', {}, { headers: this.headers(totp) });
  }
}

export function formatDiff(d: number): string {
  if (!d || d <= 0) return '—';
  const units = ['', 'k', 'M', 'G', 'T', 'P', 'E'];
  let i = 0;
  while (d >= 1000 && i < units.length - 1) { d /= 1000; i++; }
  return (d >= 100 ? d.toFixed(0) : d >= 10 ? d.toFixed(1) : d.toFixed(2)) + units[i];
}

export function formatTs(ts: number): string {
  if (!ts) return 'time unknown';
  return new Date(ts * 1000).toLocaleString('en-GB', {
    timeZone: 'Europe/London', day: 'numeric', month: 'short', year: 'numeric', hour: '2-digit', minute: '2-digit',
  });
}

export function formatGh(gh: number | undefined): string {
  if (gh === undefined || gh === null || isNaN(gh)) return '—';
  return gh >= 1000 ? (gh / 1000).toFixed(2) + ' TH/s' : gh.toFixed(0) + ' GH/s';
}

export const DAY_NAMES = ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'];

export function minToHHMM(m: number): string {
  const h = Math.floor(m / 60), mm = m % 60;
  return `${h.toString().padStart(2, '0')}:${mm.toString().padStart(2, '0')}`;
}
export function hhmmToMin(s: string): number {
  const [h, m] = (s || '0:0').split(':').map(x => parseInt(x, 10) || 0);
  return Math.min(1439, Math.max(0, h * 60 + m));
}
