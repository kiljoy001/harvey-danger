
void wDev_EnableTransmit(uint param_1,undefined4 param_2,uint param_3)

{
  int iVar1;
  uint *puVar2;
  
  iVar1 = (param_1 & 0xff) * -0x18;
  memw();
  *(uint *)(iVar1 + 0x3ff20dc0) = (param_3 & 0x3ff) << 0xc;
  puVar2 = (uint *)(iVar1 + 0x3ff20dc4);
  memw();
  memw();
  *puVar2 = *puVar2 | 0xc0000000;
  return;
}

