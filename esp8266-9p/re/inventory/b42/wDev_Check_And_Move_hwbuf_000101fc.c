
void wDev_Check_And_Move_hwbuf(void)

{
  int *piVar1;
  int *piVar2;
  uint uVar3;
  int iVar4;
  uint uVar5;
  int *piVar6;
  
  piVar1 = 0x3ff20008;
  piVar6 = *(int **)(PTR_wDevCtrl_000101e4 + 4);
  if ((((piVar6 == (int *)0x0) || (memw(), -1 < *piVar6)) ||
      (piVar2 = (int *)piVar6[2], piVar2 == (int *)0x0)) ||
     (((memw(), -1 < *piVar2 || ((int *)piVar2[2] == (int *)0x0)) ||
      (memw(), -1 < *(int *)piVar2[2])))) {
    uVar3 = *(uint *)0x0 <<
            0x20 - (0x20 - ((byte)PTR_g_wifi_menuconfig_000101ec[2] & 0x1f)) |
            *(uint *)0x0;
    do {
      uVar5 = uVar3;
      uVar3 = uVar5 & uVar5 >> 1;
    } while (uVar3 != 0);
    uVar3 = 0;
    for (uVar5 = 0xffffffffU >> (-(uint)(byte)PTR_g_wifi_menuconfig_000101ec[2] & 0x1f) & uVar5;
        uVar5 != 0; uVar5 = uVar5 >> 1) {
      uVar3 = uVar3 + 1 & 0xff;
    }
    if (uVar3 != 0) {
      iVar4 = (uVar3 - 1) * 0xc + *(int *)0x0;
      memw();
      if (piVar6 != (int *)*0x3ff2001c) {
        *(int *)(PTR_wDevCtrl_000101e4 + 4) = iVar4;
        memw();
        *piVar1 = iVar4;
      }
    }
  }
  return;
}

