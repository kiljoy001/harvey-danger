
void wDev_MacTimArm(int param_1)

{
  int iVar1;
  uint uVar2;
  
  (*(code *)PTR_vPortETSIntrLock_00010eb0)();
  memw();
  memw();
  uVar2 = *0x3ff21004;
  memw();
  iVar1 = *0x3ff21008;
  if (*0x3ff21008 != iVar1) {
    memw();
    uVar2 = *0x3ff21004;
  }
  if (uVar2 + param_1 <= uVar2) {
    iVar1 = iVar1 + 1;
  }
  memw();
  *0x3ff2109c = uVar2 + param_1;
  memw();
  *0x3ff210a0 = iVar1;
  memw();
  memw();
  *0x3ff21098 = *0x3ff21098 | 0x80000000;
  (*(code *)PTR_vPortETSIntrUnlock_00010eb4)();
  return;
}

