import { HcBackupPromptComponent } from './hc-backup-prompt.component';
import { HcConfirmComponent } from './hc-confirm.component';
import { HttpClientModule } from '@angular/common/http';
// hcukOS pages module (Pools, Schedules, Best Shares, Splash images)
import { NgModule } from '@angular/core';
import { CommonModule } from '@angular/common';
import { FormsModule } from '@angular/forms';
import { NbButtonModule, NbCardModule, NbCheckboxModule, NbInputModule, NbSelectModule, NbToggleModule } from '@nebular/theme';
import { HcChartComponent } from './hc-chart.component';
import { HcClockComponent, HcGraphsComponent, HcHeartbeatComponent } from './hc-graphs.component';
import { HcAlertToastComponent } from './hc-alert-toast.component';
import { HcCelebrationOverlayComponent } from './hc-celebration-overlay.component';
import { HcAlertsCardComponent } from './hc-alerts-card.component';
import { HcQuietCardComponent } from './hc-quiet-card.component';
import { HcLogosCardComponent } from './hc-logos-card.component';
import { HcHeaderLogoCardComponent } from './hc-header-logo-card.component';
import { HcBackupCardComponent } from './hc-backup-card.component';
import { HcStorageCardComponent } from './hc-storage-card.component';
import { HcPoolsComponent } from './hc-pools.component';
import { HcSchedulesComponent } from './hc-schedules.component';
import { HcBestComponent } from './hc-best.component';
import { HcProfileEditorComponent } from './hc-profile-editor.component';
import { HcSplashComponent } from './hc-splash.component';
import { HcSplitComponent } from './hc-split.component';
import { HcDashboardComponent } from './hc-dashboard.component';
import { HcBrandFooterComponent } from './hc-brand-footer.component';

import { RouterModule } from '@angular/router';
import { HcDonateBannerComponent } from './hc-donate-banner.component';
import { HcStratumCardComponent } from './hc-stratum-card.component';
import { HcCoffeeCardComponent, HcLcdRotateComponent, HcV2SettingsComponent } from './hc-v2-settings.component';
@NgModule({
  declarations: [HcConfirmComponent, HcBackupPromptComponent, HcPoolsComponent, HcSchedulesComponent, HcBestComponent, HcProfileEditorComponent, HcSplashComponent,
                 HcSplitComponent, HcDashboardComponent, HcBrandFooterComponent,
                 HcChartComponent, HcGraphsComponent, HcClockComponent, HcHeartbeatComponent, HcAlertToastComponent, HcCelebrationOverlayComponent, HcAlertsCardComponent, HcQuietCardComponent, HcBackupCardComponent, HcLogosCardComponent, HcHeaderLogoCardComponent,
                 HcV2SettingsComponent, HcLcdRotateComponent, HcCoffeeCardComponent, HcStorageCardComponent, HcDonateBannerComponent, HcStratumCardComponent],
  imports: [RouterModule, CommonModule, FormsModule, NbCardModule, NbButtonModule, NbCheckboxModule, NbInputModule, NbSelectModule, NbToggleModule, HttpClientModule],
  exports: [HcPoolsComponent, HcSchedulesComponent, HcBestComponent, HcSplashComponent, HcSplitComponent, HcDashboardComponent, HcBrandFooterComponent,
            HcChartComponent, HcGraphsComponent, HcClockComponent, HcHeartbeatComponent, HcAlertToastComponent, HcCelebrationOverlayComponent, HcAlertsCardComponent, HcQuietCardComponent, HcBackupCardComponent, HcLogosCardComponent, HcHeaderLogoCardComponent,
                 HcV2SettingsComponent, HcLcdRotateComponent, HcCoffeeCardComponent, HcStorageCardComponent, HcDonateBannerComponent, HcStratumCardComponent],
})
export class HcukosModule {}
