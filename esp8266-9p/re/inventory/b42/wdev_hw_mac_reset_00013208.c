
void wdev_hw_mac_reset(void)

{
  int iVar1;
  uint *puVar2;
  uint *puVar3;
  uint *puVar4;
  uint uVar5;
  int iVar6;
  int iVar7;
  int iVar8;
  uint local_50 [8];
  int iStack_30;
  uint *puStack_2c;
  
  puVar4 = local_50;
  iVar1 = (*(code *)PTR__heap_caps_malloc_000131d4)(0x169,2,PTR_s_wdev_c_00013194,0xb91);
  if (iVar1 != 0) {
    memw();
    iVar7 = 0x1dc;
    memw();
    *0x3ff20004 = *0x3ff20004 & 0x7fffffff;
    (*(code *)PTR_wdev_reg_store_000131d8)(iVar1,0x3ff20000,0x77);
    iVar7 = iVar1 + iVar7;
    (*(code *)PTR_wdev_reg_store_000131dc)(iVar7,0x3ff20400,9);
    iVar8 = iVar1 + 0x200;
    (*(code *)PTR_wdev_reg_store_000131e0)(iVar8,0x3ff20800,0xc);
    iVar6 = iVar1 + 0x230;
    (*(code *)PTR_wdev_reg_store_000131e4)(iVar6,0x3ff20c00,0x96);
    iStack_30 = iVar1 + 0x488;
    (*(code *)PTR_wdev_reg_store_000131e8)(iStack_30,0x3ff21000,0x47);
    puVar3 = 0x60000d48;
    puVar2 = 0x3ff20158;
    do {
      memw();
      uVar5 = *puVar2;
      puVar2 = puVar2 + -6;
      *puVar4 = uVar5 >> 0x14;
      puVar4 = puVar4 + 1;
    } while (puVar2 != 0x3ff20098);
    memw();
    memw();
    *0x60000d48 = *0x60000d48 | 2;
    memw();
    memw();
    *puVar3 = *puVar3 & 0xfffffffd;
    memw();
    memw();
    *0x3ff20c70 = *0x3ff20c70 | 0xf0;
    puStack_2c = local_50;
    (*(code *)PTR_wdev_reg_restore_000131ec)(0x3ff20000,iVar1,0x77);
    (*(code *)PTR_wdev_reg_restore_000131f0)(0x3ff20400,iVar7,9);
    (*(code *)PTR_wdev_reg_restore_000131f4)(0x3ff20800,iVar8,0xc);
    (*(code *)PTR_wdev_reg_restore_000131f8)(0x3ff20c00,iVar6,0x96);
    (*(code *)PTR_wdev_reg_restore_000131fc)(0x3ff21000,iStack_30,0x47);
    uVar5 = 0xfffff000;
    puVar4 = 0x3ff20098;
    puVar3 = 0x3ff20158;
    puVar2 = puStack_2c;
    do {
      memw();
      memw();
      *puVar3 = *puVar2 & 0xfff | *puVar3 & uVar5;
      puVar3 = puVar3 + -6;
      puVar2 = puVar2 + 1;
    } while (puVar3 != puVar4);
    memw();
    *0x3ff20c78 = 0;
    memw();
    *0x3ff20178 = 2;
    memw();
    memw();
    *0x3ff20c70 = *0x3ff20c70 & 0xffffff0f;
    (*(code *)PTR_FUN_00013200)();
    (*(code *)PTR__heap_caps_free_00013204)(iVar1,PTR_s_wdev_c_00013194,0xbed);
    memw();
    memw();
    *0x3ff20004 = *0x3ff20004 | 0x80000000;
  }
  return;
}

