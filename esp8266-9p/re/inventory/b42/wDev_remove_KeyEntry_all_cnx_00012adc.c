
void wDev_remove_KeyEntry_all_cnx(uint param_1)

{
  int iVar1;
  uint uVar2;
  int iVar3;
  
  uVar2 = (*(uint *)(PTR_g_ic_00012ad0 + (param_1 & 0xff) * 4 + 0x158) ^ 0xffffffff) &
          *(uint *)(PTR_wDevCtrl_00012ad4 + (param_1 & 0xff) * 4 + 0x24);
  iVar1 = 0;
  iVar3 = 0x19;
  do {
    if ((uVar2 & 1 << ((byte)iVar1 & 0x1f)) != 0) {
      (*(code *)PTR_wDev_remove_KeyEntry_00012ad8)(iVar1);
    }
    iVar1 = iVar1 + 1;
  } while (iVar1 != iVar3);
  return;
}

