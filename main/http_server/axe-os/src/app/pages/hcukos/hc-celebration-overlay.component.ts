// hcukOS v2.1.0-rc5: Lightweight CSS/Canvas celebration overlay (zero overhead when idle)
import { Component, ElementRef, OnDestroy, OnInit, ViewChild } from '@angular/core';
import { Subscription } from 'rxjs';
import { HcCelebrationEvent, HcCelebrationService, HcCelebrationStyle } from './hc-celebration.service';

interface Particle {
  x: number; y: number; vx: number; vy: number;
  size: number; color: string; rot: number; vrot: number;
  alpha: number; life: number; maxLife: number; shape: 'rect' | 'ember' | 'spark';
}

@Component({
  selector: 'hc-celebration-overlay',
  template: `
    <canvas #canvas class="hc-celeb-canvas" *ngIf="activeStyle && activeStyle !== 'gold_forcefield'"></canvas>
    <div class="hc-celeb-pulse-wrap" *ngIf="activeStyle === 'gold_forcefield'"
         [style.--px.px]="pulseX" [style.--py.px]="pulseY">
      <div class="hc-celeb-ring hc-celeb-ring-1"></div>
      <div class="hc-celeb-ring hc-celeb-ring-2"></div>
      <div class="hc-celeb-ring hc-celeb-ring-3"></div>
    </div>
  `,
  styles: [`
    .hc-celeb-canvas {
      position: fixed;
      inset: 0;
      width: 100vw;
      height: 100vh;
      pointer-events: none;
      z-index: 99998;
    }
    .hc-celeb-pulse-wrap {
      position: fixed;
      inset: 0;
      pointer-events: none;
      z-index: 99998;
      overflow: hidden;
    }
    .hc-celeb-ring {
      position: absolute;
      left: var(--px, 50vw);
      top: var(--py, 50vh);
      width: 36px;
      height: 36px;
      margin-left: -18px;
      margin-top: -18px;
      border-radius: 50%;
      border: 3px solid #ffd36b;
      box-shadow: 0 0 24px rgba(255, 211, 107, 0.85), inset 0 0 18px rgba(242, 106, 27, 0.55);
      opacity: 0;
      animation: hcGoldPulse 1.65s cubic-bezier(0.16, 1, 0.3, 1) forwards;
    }
    .hc-celeb-ring-2 {
      border-color: #f26a1b;
      border-width: 2px;
      animation-delay: 0.18s;
    }
    .hc-celeb-ring-3 {
      border-color: #2dd4bf;
      border-width: 1.5px;
      animation-delay: 0.36s;
    }
    @keyframes hcGoldPulse {
      0% { transform: scale(0.4); opacity: 0.95; }
      65% { opacity: 0.65; }
      100% { transform: scale(26); opacity: 0; }
    }
  `],
})
export class HcCelebrationOverlayComponent implements OnInit, OnDestroy {
  @ViewChild('canvas') canvasRef?: ElementRef<HTMLCanvasElement>;
  activeStyle: HcCelebrationStyle | null = null;
  pulseX = 0;
  pulseY = 0;

  private sub?: Subscription;
  private rafId = 0;
  private stopTimer: any;

  constructor(private celeb: HcCelebrationService) {}

  ngOnInit(): void {
    this.sub = this.celeb.events$.subscribe(ev => this.play(ev));
  }

  ngOnDestroy(): void {
    this.sub?.unsubscribe();
    this.stop();
  }

  private stop(): void {
    if (this.rafId) { cancelAnimationFrame(this.rafId); this.rafId = 0; }
    if (this.stopTimer) { clearTimeout(this.stopTimer); this.stopTimer = null; }
    this.activeStyle = null;
  }

  private play(ev: HcCelebrationEvent): void {
    if (ev.style === 'off') return;
    if (!ev.preview && typeof window !== 'undefined' && window.matchMedia?.('(prefers-reduced-motion: reduce)').matches) {
      return;
    }
    this.stop();
    this.activeStyle = ev.style;

    if (ev.style === 'gold_forcefield') {
      const target = document.querySelector('.hcd-best-card, .hcd-status, .hca-wrap') as HTMLElement | null;
      if (target) {
        const r = target.getBoundingClientRect();
        this.pulseX = Math.round(r.left + r.width / 2);
        this.pulseY = Math.round(r.top + r.height / 2);
      } else {
        this.pulseX = Math.round(window.innerWidth / 2);
        this.pulseY = Math.round(window.innerHeight / 2);
      }
      this.stopTimer = setTimeout(() => this.stop(), 2100);
      return;
    }

    // Canvas-based effects: wait one tick for *ngIf canvas to mount
    setTimeout(() => this.startCanvas(ev.style), 0);
  }

  private startCanvas(style: HcCelebrationStyle): void {
    const canvas = this.canvasRef?.nativeElement;
    if (!canvas) return;
    const ctx = canvas.getContext('2d');
    if (!ctx) return;

    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const w = window.innerWidth;
    const h = window.innerHeight;
    canvas.width = Math.floor(w * dpr);
    canvas.height = Math.floor(h * dpr);
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);

    const particles: Particle[] = [];
    const durationMs = style === 'shooting_star' ? 2100 : 3000;
    const startMs = performance.now();

    if (style === 'confetti') {
      const colors = ['#f26a1b', '#ffd36b', '#ef3b4d', '#2dd4bf', '#3d8bfd', '#ffffff'];
      for (let i = 0; i < 110; i++) {
        particles.push({
          x: Math.random() * w,
          y: -20 - Math.random() * h * 0.45,
          vx: (Math.random() - 0.5) * 3.2,
          vy: 2.2 + Math.random() * 3.8,
          size: 5 + Math.random() * 6,
          color: colors[i % colors.length],
          rot: Math.random() * Math.PI * 2,
          vrot: (Math.random() - 0.5) * 0.18,
          alpha: 1,
          life: 0,
          maxLife: 130 + Math.random() * 60,
          shape: 'rect',
        });
      }
    } else if (style === 'forge_sparks') {
      const colors = ['#f26a1b', '#ff8c2b', '#ffd36b', '#ef3b4d', '#fff0b8'];
      for (let i = 0; i < 95; i++) {
        particles.push({
          x: w * (0.1 + Math.random() * 0.8),
          y: h + 10 + Math.random() * 60,
          vx: (Math.random() - 0.5) * 2.6,
          vy: -(3.2 + Math.random() * 5.2),
          size: 2.2 + Math.random() * 3.6,
          color: colors[i % colors.length],
          rot: 0,
          vrot: 0,
          alpha: 1,
          life: 0,
          maxLife: 90 + Math.random() * 80,
          shape: 'ember',
        });
      }
    }

    const step = (now: number) => {
      const elapsed = now - startMs;
      if (elapsed >= durationMs) {
        this.stop();
        return;
      }
      ctx.clearRect(0, 0, w, h);

      if (style === 'shooting_star') {
        const t = Math.min(1, elapsed / (durationMs * 0.78));
        const ease = 1 - Math.pow(1 - t, 2);
        const sx = -80 + (w + 180) * ease;
        const sy = h * 0.18 + h * 0.34 * ease;
        if (t < 1) {
          // Comet tail
          const grad = ctx.createLinearGradient(sx, sy, sx - 160, sy - 58);
          grad.addColorStop(0, 'rgba(255, 240, 184, 0.98)');
          grad.addColorStop(0.28, 'rgba(255, 194, 71, 0.8)');
          grad.addColorStop(0.65, 'rgba(242, 106, 27, 0.38)');
          grad.addColorStop(1, 'rgba(242, 106, 27, 0)');
          ctx.strokeStyle = grad;
          ctx.lineWidth = 6;
          ctx.lineCap = 'round';
          ctx.beginPath();
          ctx.moveTo(sx, sy);
          ctx.lineTo(sx - 160, sy - 58);
          ctx.stroke();

          // Comet head glow
          ctx.fillStyle = '#fff5cc';
          ctx.beginPath();
          ctx.arc(sx, sy, 6.5, 0, Math.PI * 2);
          ctx.fill();

          // Spawn trailing sparkles
          for (let i = 0; i < 3; i++) {
            particles.push({
              x: sx - Math.random() * 24,
              y: sy - Math.random() * 12,
              vx: -(0.8 + Math.random() * 2.2),
              vy: (Math.random() - 0.5) * 1.8,
              size: 1.8 + Math.random() * 2.6,
              color: i % 2 === 0 ? '#ffd36b' : '#f26a1b',
              rot: 0,
              vrot: 0,
              alpha: 1,
              life: 0,
              maxLife: 30 + Math.random() * 24,
              shape: 'spark',
            });
          }
        }
      }

      for (let i = particles.length - 1; i >= 0; i--) {
        const p = particles[i];
        p.life++;
        if (p.life >= p.maxLife) { particles.splice(i, 1); continue; }
        p.x += p.vx;
        p.y += p.vy;
        if (p.shape === 'rect') {
          p.vy += 0.04;
          p.rot += p.vrot;
        } else if (p.shape === 'ember') {
          p.vx += (Math.random() - 0.5) * 0.14;
          p.vy *= 0.988;
        }
        const fade = 1 - p.life / p.maxLife;
        ctx.save();
        ctx.globalAlpha = Math.max(0, Math.min(1, fade));
        ctx.fillStyle = p.color;
        if (p.shape === 'rect') {
          ctx.translate(p.x, p.y);
          ctx.rotate(p.rot);
          ctx.fillRect(-p.size / 2, -p.size / 3, p.size, p.size * 0.62);
        } else {
          ctx.beginPath();
          ctx.arc(p.x, p.y, p.size * (0.4 + 0.6 * fade), 0, Math.PI * 2);
          ctx.fill();
        }
        ctx.restore();
      }

      this.rafId = requestAnimationFrame(step);
    };

    this.rafId = requestAnimationFrame(step);
  }
}
