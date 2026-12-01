
void wDev_Get_Next_TBTT(void)

{
  undefined *puVar1;
  int *piVar2;
  int iVar3;
  uint uVar4;
  
  piVar2 = 0x3ff21048;
  puVar1 = 0x0;
  uVar4 = *(uint *)0x0;
  do {
    iVar3 = uVar4 + *(int *)puVar1;
    *(int *)puVar1 = iVar3;
    memw();
  } while (uVar4 < (uint)(iVar3 - *piVar2));
  return;
}

