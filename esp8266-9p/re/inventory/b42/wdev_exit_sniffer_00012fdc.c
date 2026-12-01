
void wdev_exit_sniffer(void)

{
  uint *puVar1;
  uint uVar2;
  uint uVar3;
  undefined *puVar4;
  
  puVar4 = PTR_wDevCtrl_00012f84;
  if (*PTR_wDevCtrl_00012f84 != '\0') {
    memw();
    memw();
    *0x3ff20c94 = *0x3ff20c94 | 1;
    memw();
    memw();
    *0x60009d44 = *0x60009d44 | 0x24000000;
    (*(code *)PTR_vPortETSIntrLock_00012fd4)();
    uVar3 = *(uint *)PTR_WDEV_INTEREST_EVENT_00012f94;
    *(uint *)PTR_WDEV_INTEREST_EVENT_00012f94 = uVar3 & 0xfffffff3;
    memw();
    *0x3ff20c18 = uVar3 & 0xfffffff3;
    (*(code *)PTR_vPortETSIntrUnlock_00012fd8)();
    memw();
    *0x3ff20c58 = 0xffffffff;
    memw();
    *0x3ff20c5c = 0x1ffff;
    uVar3 = 0xfcffffff;
    memw();
    *0x3ff20c38 = 0xffffffff;
    memw();
    *0x3ff20c3c = 0xffff;
    puVar1 = 0x3ff20800;
    memw();
    memw();
    *0x3ff20800 = *0x3ff20800 & uVar3;
    uVar2 = DAT_00010000;
    memw();
    memw();
    *puVar1 = *puVar1 | DAT_00010000;
    puVar1 = 0x3ff20804;
    memw();
    memw();
    *0x3ff20804 = *0x3ff20804 & uVar3;
    memw();
    memw();
    *puVar1 = *puVar1 | uVar2;
    memw();
    memw();
    *0x3ff20c88 = *0x3ff20c88 & 0xfffbffff;
    memw();
    *0x3ff2000c = 0x0;
    *puVar4 = 0;
  }
  return;
}

