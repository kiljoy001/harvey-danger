
void wdev_go_sniffer(void)

{
  undefined *puVar1;
  uint *puVar2;
  uint uVar3;
  uint uVar4;
  
  puVar1 = PTR_wDevCtrl_00012d3c;
  *PTR_wDevCtrl_00012d3c = 1;
  memw();
  *0x3ff2000c = *(undefined4 *)(puVar1 + 0x20);
  memw();
  memw();
  *0x3ff20c88 = *0x3ff20c88 | 0x40000;
  uVar4 = 0x3000000;
  puVar2 = 0x3ff20800;
  memw();
  memw();
  *0x3ff20800 = *0x3ff20800 | 0x3000000;
  uVar3 = 0xfffeffff;
  memw();
  memw();
  *puVar2 = *puVar2 & 0xfffeffff;
  puVar2 = 0x3ff20804;
  memw();
  memw();
  *0x3ff20804 = *0x3ff20804 | uVar4;
  memw();
  memw();
  *puVar2 = *puVar2 & uVar3;
  puVar2 = 0x3ff20c5c;
  if (*0x0 == '\0') {
    memw();
    *0x3ff20c58 = 0;
    uVar3 = DAT_00010000;
    memw();
    *puVar2 = DAT_00010000;
    memw();
    *0x3ff20c38 = 0;
  }
  else {
    memw();
    memw();
    *0x3ff20c5c = *0x3ff20c5c & uVar3;
    memw();
    uVar3 = *0x3ff20c3c & uVar3;
  }
  memw();
  *0x3ff20c3c = uVar3;
  (*(code *)PTR_vPortETSIntrLock_00012d8c)();
  uVar4 = *(uint *)PTR_WDEV_INTEREST_EVENT_00012d74;
  *(uint *)PTR_WDEV_INTEREST_EVENT_00012d74 = uVar4 | 0xc;
  memw();
  *0x3ff20c18 = uVar4 | 0xc;
  (*(code *)PTR_vPortETSIntrUnlock_00012d90)();
  memw();
  memw();
  *0x60009d44 = *0x60009d44 & 0xdbffffff;
  (*(code *)PTR_ets_delay_us_00012d94)(0x3a98);
  memw();
  memw();
  *0x3ff20c94 = *0x3ff20c94 & 0xfffffffe;
  return;
}

