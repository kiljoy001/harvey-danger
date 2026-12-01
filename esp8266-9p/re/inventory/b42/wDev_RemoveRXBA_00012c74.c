
void wDev_RemoveRXBA(uint param_1)

{
  int iVar1;
  
  iVar1 = (param_1 & 0xff) * -0x18;
  memw();
  *(undefined4 *)(iVar1 + 0x3ff20154) = 0;
  memw();
  *(undefined4 *)(iVar1 + 0x3ff20150) = 0;
  memw();
  *(undefined4 *)(iVar1 + 0x3ff20158) = 0;
  memw();
  *(undefined4 *)(iVar1 + 0x3ff2014c) = 0;
  return;
}

