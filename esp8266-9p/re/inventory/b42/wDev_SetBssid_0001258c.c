
void wDev_SetBssid(char param_1,undefined4 *param_2)

{
  uint *puVar1;
  undefined4 *puVar2;
  uint *puVar3;
  
  puVar3 = 0x3ff20c44;
  puVar1 = 0x3ff20c3c;
  if (param_1 == '\0') {
    memw();
    memw();
    *0x3ff20c3c = *0x3ff20c3c & 0xfffeffff;
    memw();
    *0x3ff20c28 = *param_2;
    memw();
    *0x3ff20c2c = (uint)*(ushort *)(param_2 + 1);
    puVar2 = 0x3ff20c38;
    puVar3 = puVar1;
  }
  else {
    memw();
    memw();
    *0x3ff20c44 = *0x3ff20c44 & 0xfffeffff;
    memw();
    *0x3ff20c30 = *param_2;
    memw();
    *0x3ff20c34 = (uint)*(ushort *)(param_2 + 1);
    puVar2 = 0x3ff20c40;
  }
  memw();
  *puVar2 = 0xffffffff;
  memw();
  *puVar3 = 0xffff;
  memw();
  memw();
  *puVar3 = *puVar3 | DAT_00010000;
  return;
}

