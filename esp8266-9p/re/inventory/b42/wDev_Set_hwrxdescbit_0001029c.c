
void wDev_Set_hwrxdescbit(int param_1)

{
  undefined *puVar1;
  uint uVar2;
  uint uVar3;
  int iVar4;
  
  iVar4 = *(int *)0x0;
  uVar2 = (*(code *)PTR___divsi3_00010298)(param_1 - iVar4,0xc);
  puVar1 = 0x0;
  uVar3 = uVar2 & 0xff;
  if ((uVar2 & 0xff) == 0) {
    uVar3 = (uint)(byte)PTR_g_wifi_menuconfig_00010290[2];
  }
  *(int *)((uVar3 - 1) * 0xc + iVar4 + 8) = param_1;
  *(uint *)puVar1 = 1 << 0x20 - (0x20 - (uVar2 & 0x1f)) | *(uint *)puVar1;
  return;
}

