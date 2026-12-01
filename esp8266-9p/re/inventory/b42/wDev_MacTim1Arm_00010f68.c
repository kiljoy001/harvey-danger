
void wDev_MacTim1Arm(int param_1)

{
  int iVar1;
  uint uVar2;
  
  (*(code *)PTR_vPortETSIntrLock_00010f60)();
  memw();
  memw();
  uVar2 = *0x3ff21048;
  memw();
  iVar1 = *0x3ff2104c;
  if (*0x3ff2104c != iVar1) {
    memw();
    uVar2 = *0x3ff21048;
  }
  if (uVar2 + param_1 <= uVar2) {
    iVar1 = iVar1 + 1;
  }
  memw();
  *0x3ff210cc = uVar2 + param_1;
  memw();
  *0x3ff210d0 = iVar1;
  memw();
  memw();
  *0x3ff210c8 = *0x3ff210c8 | 0x80000000;
  (*(code *)PTR_vPortETSIntrUnlock_00010f64)();
  return;
}

