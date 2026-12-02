// hcukOS pages module (Pools, Schedules, Best Shares)
import { NgModule } from '@angular/core';
import { CommonModule } from '@angular/common';
import { FormsModule } from '@angular/forms';
import { NbButtonModule, NbCardModule, NbCheckboxModule, NbInputModule, NbSelectModule } from '@nebular/theme';
import { HcPoolsComponent } from './hc-pools.component';
import { HcSchedulesComponent } from './hc-schedules.component';
import { HcBestComponent } from './hc-best.component';
import { HcProfileEditorComponent } from './hc-profile-editor.component';

@NgModule({
  declarations: [HcPoolsComponent, HcSchedulesComponent, HcBestComponent, HcProfileEditorComponent],
  imports: [CommonModule, FormsModule, NbCardModule, NbButtonModule, NbCheckboxModule, NbInputModule, NbSelectModule],
  exports: [HcPoolsComponent, HcSchedulesComponent, HcBestComponent],
})
export class HcukosModule {}
