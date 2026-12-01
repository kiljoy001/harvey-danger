
void wDev_AddRXBA(uint param_1,undefined4 *param_2,uint param_3,uint param_4,uint param_5)

{
  int iVar1;
  
  iVar1 = (param_1 & 0xff) * -0x18;
  memw();
  *(undefined4 *)(iVar1 + 0x3ff20154) = *param_2;
  memw();
  *(uint *)(iVar1 + 0x3ff20150) = (uint)*(ushort *)(param_2 + 1);
  memw();
  *(uint *)(iVar1 + 0x3ff20158) = (param_5 & 0x7f) << 0xd | param_4 & 0xfff;
  memw();
  *(uint *)(iVar1 + 0x3ff2014c) = (param_3 & 0xf) << 0xc | 0xc0000005;
  return;
}

