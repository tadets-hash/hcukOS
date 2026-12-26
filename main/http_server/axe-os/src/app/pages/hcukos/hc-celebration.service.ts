// hcukOS v2.1.0-rc5: Interchangeable Web UI Celebrations (New All-Time Best & Possible Block)
import { Injectable } from '@angular/core';
import { Subject } from 'rxjs';

export type HcCelebrationStyle = 'confetti' | 'forge_sparks' | 'shooting_star' | 'gold_forcefield' | 'off';

export interface HcCelebrationConfig {
  bestStyle: HcCelebrationStyle;
  blockStyle: HcCelebrationStyle;
}

export interface HcCelebrationEvent {
  style: HcCelebrationStyle;
  kind: 'best' | 'block';
  preview: boolean;
}

export const HC_CELEBRATION_OPTIONS: { value: HcCelebrationStyle; label: string }[] = [
  { value: 'confetti', label: 'Confetti' },
  { value: 'forge_sparks', label: 'Forge Sparks' },
  { value: 'shooting_star', label: 'Shooting Star' },
  { value: 'gold_forcefield', label: 'Gold Forcefield Pulse' },
  { value: 'off', label: 'Off' },
];

export const DEFAULT_CELEBRATION_CONFIG: HcCelebrationConfig = {
  bestStyle: 'forge_sparks',
  blockStyle: 'confetti',
};

const STORAGE_KEY = 'hcukos_celebrations';
const VALID_STYLES = new Set<HcCelebrationStyle>(['confetti', 'forge_sparks', 'shooting_star', 'gold_forcefield', 'off']);

@Injectable({ providedIn: 'root' })
export class HcCelebrationService {
  private readonly eventsSubject = new Subject<HcCelebrationEvent>();
  readonly events$ = this.eventsSubject.asObservable();

  getConfig(): HcCelebrationConfig {
    try {
      const raw = localStorage.getItem(STORAGE_KEY);
      if (raw) {
        const parsed = JSON.parse(raw);
        const bestStyle: HcCelebrationStyle = VALID_STYLES.has(parsed?.bestStyle)
          ? parsed.bestStyle
          : DEFAULT_CELEBRATION_CONFIG.bestStyle;
        const blockStyle: HcCelebrationStyle = VALID_STYLES.has(parsed?.blockStyle)
          ? parsed.blockStyle
          : DEFAULT_CELEBRATION_CONFIG.blockStyle;
        return { bestStyle, blockStyle };
      }
    } catch {}
    return { ...DEFAULT_CELEBRATION_CONFIG };
  }

  saveConfig(cfg: Partial<HcCelebrationConfig>): HcCelebrationConfig {
    const cur = this.getConfig();
    const next: HcCelebrationConfig = {
      bestStyle: cfg.bestStyle && VALID_STYLES.has(cfg.bestStyle) ? cfg.bestStyle : cur.bestStyle,
      blockStyle: cfg.blockStyle && VALID_STYLES.has(cfg.blockStyle) ? cfg.blockStyle : cur.blockStyle,
    };
    try {
      localStorage.setItem(STORAGE_KEY, JSON.stringify(next));
    } catch {}
    return next;
  }

  trigger(kind: 'best' | 'block'): void {
    const cfg = this.getConfig();
    const style = kind === 'block' ? cfg.blockStyle : cfg.bestStyle;
    if (style === 'off') return;
    this.eventsSubject.next({ style, kind, preview: false });
  }

  preview(style: HcCelebrationStyle, kind: 'best' | 'block'): void {
    if (style === 'off') return;
    this.eventsSubject.next({ style, kind, preview: true });
  }
}
