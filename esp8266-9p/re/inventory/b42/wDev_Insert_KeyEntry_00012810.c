
void wDev_Insert_KeyEntry
               (uint param_1,uint param_2,uint param_3,byte *param_4,uint param_5,undefined4 param_6
               ,undefined4 param_7)

{
  byte bVar1;
  byte bVar2;
  byte bVar3;
  byte bVar4;
  byte bVar5;
  byte bVar6;
  uint *puVar7;
  int iVar8;
  uint uVar9;
  int iVar10;
  uint uVar11;
  
  param_1 = param_1 & 0xff;
  bVar1 = param_4[3];
  bVar2 = param_4[2];
  bVar3 = param_4[1];
  bVar4 = param_4[5];
  bVar5 = *param_4;
  bVar6 = param_4[4];
  uVar9 = param_2 & 0xff;
  if (param_1 == 5) {
    param_1 = 1;
    iVar10 = 7;
    uVar11 = param_1;
    if (param_5 != 2) goto LAB_0001288a;
LAB_00012858:
    memw();
    if (*0x3ff2147c >> 0x1e == param_3) {
      (*(code *)PTR_wDev_remove_KeyEntry_00012808)(3);
    }
  }
  else {
    uVar11 = 0;
    if (param_5 == 2) goto LAB_00012858;
  }
  iVar10 = 7;
  if ((param_1 != 1) && (iVar10 = 2, (int)param_5 < 6)) {
    iVar10 = 6;
  }
LAB_0001288a:
  if ((uVar9 < 2 && 1 < (int)param_5) &&
     ((1 << 0x20 - (0x20 - (param_5 & 0x1f)) & *(uint *)(PTR_g_ic_000127f0 + uVar9 * 4 + 0x158)) !=
      0)) {
    iVar10 = 3;
  }
  iVar8 = param_5 * 0x28;
  memw();
  *(uint *)(iVar8 + 0x3ff21400) =
       (uint)bVar1 * 0x1000000 + (uint)bVar2 * 0x10000 + (uint)bVar3 * 0x100 + (uint)bVar5;
  puVar7 = 0x3ff2080c;
  memw();
  *(uint *)(iVar8 + 0x3ff21404) =
       (param_2 & 1) * 0x1000000 + param_3 * 0x40000000 + (uint)bVar4 * 0x100 + (uint)bVar6 +
       uVar11 * 0x10000 + (param_1 & 7) * 0x40000 + iVar10 * 0x200000;
  memw();
  uVar11 = 1 << 0x20 - (0x20 - (param_5 & 0x1f));
  memw();
  *puVar7 = *puVar7 | uVar11;
  if (uVar9 < 2 && 1 < (int)param_5) {
    *(uint *)(PTR_wDevCtrl_00012800 + (uVar9 + 8) * 4 + 4) =
         *(uint *)(PTR_wDevCtrl_00012800 + (uVar9 + 8) * 4 + 4) | uVar11;
  }
  (*(code *)PTR_memcpy_0001280c)(iVar8 + 0x3ff21408,param_6,param_7);
  return;
}

