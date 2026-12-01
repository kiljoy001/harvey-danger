
void wDev_Crypto_Disable(uint param_1)

{
  uint *puVar1;
  undefined4 *puVar2;
  uint uVar3;
  
  puVar1 = 0x3ff2080c;
  uVar3 = *(uint *)(PTR_wDevCtrl_00012b88 + (param_1 & 0xff) * 4 + 0x24);
  puVar2 = 0x3ff20804;
  if ((param_1 & 0xff) == 0) {
    puVar2 = 0x3ff20800;
  }
  memw();
  *puVar2 = 0x30000;
  memw();
  memw();
  *puVar1 = (uVar3 ^ 0xffffffff) & *puVar1;
  return;
}

