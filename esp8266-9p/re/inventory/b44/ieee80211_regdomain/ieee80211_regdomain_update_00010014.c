
undefined4 ieee80211_regdomain_update(int param_1,int param_2)

{
  uint uVar1;
  byte *pbVar2;
  int iVar3;
  uint uVar4;
  byte bVar5;
  uint uVar6;
  uint uVar7;
  uint uVar8;
  uint uVar9;
  uint uVar10;
  undefined4 uVar11;
  undefined1 local_30;
  undefined1 uStack_2f;
  undefined1 uStack_2e;
  byte bStack_2d;
  byte bStack_2c;
  byte bStack_2b;
  
  uVar9 = (uint)(param_1 == 0 || param_2 == 0);
  if ((uVar9 == 0) &&
     (uVar1 = (*(code *)PTR___divsi3_00010004)(*(byte *)(param_2 + 1) - 3,3), (uVar1 & 0xff) < 0x55)
     ) {
    (*(code *)PTR_memset_00010008)(&local_30,uVar9,0xc);
    local_30 = *(undefined1 *)(param_2 + 2);
    uStack_2f = *(undefined1 *)(param_2 + 3);
    uStack_2e = *(undefined1 *)(param_2 + 4);
    uVar8 = (uint)bStack_2d;
    uVar6 = (uint)bStack_2c;
    uVar7 = uVar9;
    uVar10 = uVar9;
    bVar5 = bStack_2b;
    for (pbVar2 = (byte *)(param_2 + 5); pbVar2 != (byte *)(param_2 + uVar1 * 3 + 5);
        pbVar2 = pbVar2 + 3) {
      uVar4 = (uint)*pbVar2;
      if ((uVar4 < 0xf) && (pbVar2[1] + uVar4 < 0x10)) {
        uVar9 = 1;
        bVar5 = pbVar2[2];
        uVar7 = 1;
        uVar10 = 1;
        uVar6 = (uint)pbVar2[1];
        uVar8 = uVar4;
      }
    }
    if (uVar10 != 0) {
      bStack_2d = (byte)uVar8;
    }
    if (uVar7 != 0) {
      bStack_2c = (byte)uVar6;
    }
    if (uVar9 != 0) {
      bStack_2b = bVar5;
    }
    if (bStack_2d != 0) {
      iVar3 = (*(code *)PTR_memcmp_0001000c)(param_1,&local_30,0xc);
      uVar11 = 1;
      if (iVar3 == 0) {
        return 1;
      }
      (*(code *)PTR_memcpy_00010010)(param_1,&local_30,0xc);
      *PTR_BcnEb_update_00010000 = (char)uVar11;
      return uVar11;
    }
  }
  return 0;
}

