import { NgModule } from '@angular/core';
import { RouterModule, Routes } from '@angular/router';

import { PagesComponent } from './pages.component';
import { NotFoundComponent } from '../@theme/components';
import { HomeShellComponent } from './home/home-shell.component';
import { SettingsComponent } from './settings/settings.component';
import { InfluxdbComponent } from './influxdb/influxdb.component';
import { SystemComponent } from './system/system.component';
import { SwarmComponent } from './swarm/swarm.component';
import { AlertComponent } from './alert/alert.component';
import { SecurityComponent } from './security/security.component';
import { CanSwarmComponent } from './can-swarm/can-swarm.component';
import { HcPoolsComponent } from './hcukos/hc-pools.component';
import { HcSchedulesComponent } from './hcukos/hc-schedules.component';
import { HcBestComponent } from './hcukos/hc-best.component';
import { HcSplashComponent } from './hcukos/hc-splash.component';

const routes: Routes = [{
  path: '',
  component: PagesComponent,
  children: [
    {
      path: '',
      redirectTo: 'home',
      pathMatch: 'full',
    },
    {
      path: 'home',
      component: HomeShellComponent
    },
    {
      path: 'settings',
      component: SettingsComponent
    },
    {
      path: 'influxdb',
      component: InfluxdbComponent
    },
    {
      path: 'system',
      component: SystemComponent
    },
    {
      path: 'swarm',
      component: SwarmComponent
    },
    {
      path: 'alert',
      component: AlertComponent
    },
    {
      path: 'security',
      component: SecurityComponent
    },
    {
      path: 'can-fleet',
      component: CanSwarmComponent
    },
    { path: 'hc-pools', component: HcPoolsComponent },
    { path: 'hc-schedules', component: HcSchedulesComponent },
    { path: 'hc-best', component: HcBestComponent },
    { path: 'hc-splash', component: HcSplashComponent },
    {
      path: '**',
      component: NotFoundComponent,
    },

  ],
}];

@NgModule({
  imports: [RouterModule.forChild(routes)],
  exports: [RouterModule],
})
export class PagesRoutingModule {
}
