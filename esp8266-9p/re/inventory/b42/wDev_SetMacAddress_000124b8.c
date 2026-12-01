
void wDev_SetMacAddress(char param_1,undefined4 *param_2)

{
  uint *puVar1;
  
  if (param_1 == '\0') {
    memw();
    *0x3ff20c48 = *param_2;
    memw();
    *0x3ff20c4c = (uint)*(ushort *)(param_2 + 1);
    memw();
    *0x3ff20c58 = 0xffffffff;
    puVar1 = 0x3ff20c5c;
  }
  else {
    memw();
    *0x3ff20c50 = *param_2;
    memw();
    *0x3ff20c54 = (uint)*(ushort *)(param_2 + 1);
    memw();
    *0x3ff20c60 = 0xffffffff;
    puVar1 = 0x3ff20c64;
  }
  memw();
  *puVar1 = 0xffff;
  memw();
  memw();
  *puVar1 = *puVar1 | DAT_00010000;
  return;
}

