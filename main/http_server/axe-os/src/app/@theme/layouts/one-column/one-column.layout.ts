import { HttpClient } from '@angular/common/http';
import { Component, OnDestroy, OnInit } from '@angular/core';
import { NbMediaBreakpointsService, NbMenuService, NbSidebarService } from '@nebular/theme';
import { Subject, takeUntil } from 'rxjs';

@Component({
  selector: 'ngx-one-column-layout',
  styleUrls: ['./one-column.layout.scss'],
  template: `
    <nb-layout>
      <nb-layout-header fixed>
        <ngx-header></ngx-header>
      </nb-layout-header>

      <nb-sidebar class="menu-sidebar" tag="menu-sidebar" fixed responsive>
        <div class="hc-sb-wrap">
          <div class="hc-sb-menu">
            <ng-content select="nb-menu"></ng-content>
          </div>
          <div [class]="'hc-sb-emblem hc-sb-size-' + emblemSize" *ngIf="emblemSrc"
               [style.justify-content]="emblemPos === 'center' ? 'center' : (emblemPos === 'right' ? 'flex-end' : 'flex-start')">
            <img [src]="emblemSrc" alt="" [style.opacity]="emblemOpacity / 100" />
          </div>
        </div>
      </nb-sidebar>

      <nb-layout-column>
        <ng-content select="router-outlet"></ng-content>
      </nb-layout-column>
    </nb-layout>
  `,
})
export class OneColumnLayoutComponent implements OnInit, OnDestroy {
  $destroy = new Subject<void>();
  emblemSrc: string | null = null;
  emblemOpacity = 35;
  emblemPos: 'left' | 'center' | 'right' = 'left';
  emblemSize: 'small' | 'medium' | 'large' = 'medium';
  private onEmblemEv = () => this.loadEmblem();

  constructor(
    private menuService: NbMenuService,
    private sidebarService: NbSidebarService,
    private breakpointService: NbMediaBreakpointsService,
    private http: HttpClient) {}

  ngOnInit(): void {
    this.loadEmblem();
    window.addEventListener('hc-sidebar-emblem', this.onEmblemEv);
    this.menuService.onItemClick().pipe(takeUntil(this.$destroy)).subscribe({
      next: () => {
        setTimeout(() => {
          const { sm, lg } = this.breakpointService.getBreakpointsMap();
          const width = document.documentElement.clientWidth;
          if (width < sm) {
            this.sidebarService.collapse('menu-sidebar');
          } else if (width < lg) {
            this.sidebarService.compact('menu-sidebar');
          }
        }, 30);
      },
    });
  }

  private loadEmblem() {
    this.http.get<any>('/api/v2/hc/splash').subscribe({
      next: r => {
        if (r?.logos?.sidebarCustom) {
          this.emblemSrc = '/api/v2/hc/logo/sidebar?k=' + (r.logos.sidebarKey || 1);
        } else {
          this.emblemSrc = null;
        }
      },
      error: () => {},
    });
    this.http.get<any>('/api/v2/hc/ui').subscribe({
      next: p => {
        if (typeof p?.sidebarEmblemOpacity === 'number') this.emblemOpacity = p.sidebarEmblemOpacity;
        if (p?.sidebarEmblemPos === 'left' || p?.sidebarEmblemPos === 'center' || p?.sidebarEmblemPos === 'right') {
          this.emblemPos = p.sidebarEmblemPos;
        }
        this.emblemSize = (p?.sidebarEmblemSize === 'small' || p?.sidebarEmblemSize === 'large') ? p.sidebarEmblemSize : 'medium';
      },
      error: () => {},
    });
  }

  ngOnDestroy(): void {
    window.removeEventListener('hc-sidebar-emblem', this.onEmblemEv);
    this.$destroy.next();
    this.$destroy.complete();
  }
}
