
void wdev_print_mac(void)

{
  int iVar1;
  undefined *puVar2;
  
  puVar2 = PTR_s_wdev_c_000133c8;
  iVar1 = (*(code *)PTR__heap_caps_malloc_000133e4)(0x169,2,PTR_s_wdev_c_000133c8,0xc01);
  if (iVar1 != 0) {
    (*(code *)PTR_wdev_reg_store_000133e8)(iVar1,0x3ff20000,0x77);
    (*(code *)PTR_wdev_reg_store_000133ec)(iVar1 + 0x1dc,0x3ff20400,9);
    (*(code *)PTR_wdev_reg_store_000133f0)(iVar1 + 0x200,0x3ff20800,0xc);
    (*(code *)PTR_wdev_reg_store_000133f4)(iVar1 + 0x230,0x3ff20c00,0x96);
    (*(code *)PTR_wdev_reg_store_000133f8)(iVar1 + 0x488,0x3ff21000,0x47);
    (*(code *)PTR__heap_caps_free_000133fc)(iVar1,puVar2,0xc12);
  }
  return;
}

