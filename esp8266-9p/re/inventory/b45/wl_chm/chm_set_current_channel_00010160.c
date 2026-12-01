
void chm_set_current_channel(uint param_1)

{
  int iVar1;
  uint uVar2;
  undefined1 uVar3;
  undefined *puVar4;
  
  param_1 = param_1 & 0xff;
  if ((byte)DAT_000103b8[0x5c] != param_1) {
    if (param_1 < 0xe) {
      uVar2 = param_1 * 5 + 0x00000967;
      iVar1 = 0x00000967;
    }
    else {
      uVar2 = (param_1 - 0xf) * 0x14 + 0x000009d0;
      iVar1 = 0x000009d0;
    }
    uVar2 = uVar2 & 0xffff;
    puVar4 = DAT_000103b8;
    iVar1 = (*(code *)PTR_pm_rf_is_closed_0001013c)(iVar1);
    uVar3 = (undefined1)param_1;
    if (iVar1 == 0) {
      (*(code *)PTR_phy_change_channel_00010154)(uVar2,1,0);
    }
    else {
      (*(code *)PTR___wifi_task_suspend_all_00010140)();
      (*(code *)PTR_wifi_pm_open_rf_00010144)();
      (*(code *)PTR_phy_change_channel_00010148)(uVar2,1,0);
      (*(code *)PTR_wifi_pm_close_rf_0001014c)();
      (*(code *)PTR___wifi_task_resume_all_00010150)();
    }
    (*(code *)PTR_vPortETSIntrLock_00010158)();
    puVar4[0x5c] = uVar3;
    (*(code *)PTR_vPortETSIntrUnlock_0001015c)();
  }
  return;
}

