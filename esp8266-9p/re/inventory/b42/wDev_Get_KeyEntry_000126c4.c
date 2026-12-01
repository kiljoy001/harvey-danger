
undefined4
wDev_Get_KeyEntry(uint *param_1,byte *param_2,uint *param_3,undefined1 *param_4,int param_5,
                 undefined4 param_6,undefined4 param_7)

{
  uint uVar1;
  uint uVar2;
  undefined4 uVar3;
  
  param_5 = param_5 * 0x28;
  memw();
  uVar3 = *(undefined4 *)(param_5 + 0x3ff21400);
  memw();
  uVar2 = *(uint *)(param_5 + 0x3ff21404);
  *param_4 = (char)uVar3;
  param_4[1] = (char)((uint)uVar3 >> 8);
  param_4[3] = (char)((uint)uVar3 >> 0x18);
  param_4[4] = (char)uVar2;
  param_4[2] = (char)((uint)uVar3 >> 0x10);
  param_4[5] = (char)(uVar2 >> 8);
  *param_2 = (byte)(uVar2 >> 0x18) & 1;
  *param_3 = uVar2 >> 0x1e;
  uVar1 = uVar2 >> 0x12 & 7;
  if (((uVar2 >> 0x10 & 3) == 1) && (uVar1 == 1)) {
    uVar1 = 5;
  }
  *param_1 = uVar1;
  (*(code *)PTR_memcpy_000126c0)(param_6,param_5 + 0x3ff21408,param_7);
  return 0;
}

