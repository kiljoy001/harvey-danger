
void wDev_remove_KeyEntry(uint param_1)

{
  int iVar1;
  int iVar2;
  
  iVar1 = 0x3ff21400;
  memw();
  iVar2 = param_1 * 0x28;
  memw();
  *0x3ff2080c = (uint)(0xfffffffefffffffe >> 0x20 - (param_1 & 0x1f)) & *0x3ff2080c;
  memw();
  *(undefined4 *)(iVar2 + iVar1) = 0;
  memw();
  *(undefined4 *)(iVar2 + 0x3ff21404) = 0;
  memw();
  *(undefined4 *)(iVar2 + 0x3ff21408) = 0;
  memw();
  *(undefined4 *)(iVar2 + 0x3ff2140c) = 0;
  memw();
  *(undefined4 *)(iVar2 + 0x3ff21410) = 0;
  memw();
  *(undefined4 *)(iVar2 + 0x3ff21414) = 0;
  memw();
  *(undefined4 *)(iVar2 + 0x3ff21418) = 0;
  memw();
  *(undefined4 *)(iVar2 + 0x3ff2141c) = 0;
  memw();
  *(undefined4 *)(iVar2 + 0x3ff21420) = 0;
  memw();
  *(undefined4 *)(iVar2 + 0x3ff21424) = 0;
  return;
}

