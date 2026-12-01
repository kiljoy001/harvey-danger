
void wDev_recycle_hw_rx_buf(undefined4 *param_1)

{
  uint *puVar1;
  int iVar2;
  
  iVar2 = 0;
  (*(code *)PTR_vPortETSIntrLock_00010ca4)();
  puVar1 = (uint *)*param_1;
  for (; iVar2 < (int)(uint)*(ushort *)(param_1 + 2); iVar2 = iVar2 + 1) {
    memw();
    if ((*puVar1 >> 0x18 & 0x1f) != 0) {
      memw();
      memw();
      memw();
      *puVar1 = *puVar1 & 0xe0ffffff | ((*puVar1 >> 0x18 & 0x1f) + 0x1f & 0x1f) << 0x18;
    }
    memw();
    if ((*puVar1 >> 0x18 & 0x1f) == 0) {
      memw();
      memw();
      *puVar1 = *puVar1 & 0xbfffffff;
      memw();
      memw();
      *puVar1 = *puVar1 & 0xdfffffff;
      memw();
      memw();
      memw();
      *puVar1 = *puVar1 & 0xff000fff | (*puVar1 & 0xfff) << 0xc;
      memw();
      memw();
      *puVar1 = *puVar1 | 0x80000000;
      (*(code *)PTR_wDev_Set_hwrxdescbit_00010ca8)(puVar1);
    }
    puVar1 = puVar1 + 3;
    if (*(uint **)0x0 + (uint)(byte)PTR_g_wifi_menuconfig_00010c9c[2] * 3 <= puVar1) {
      puVar1 = *(uint **)0x0;
    }
  }
  if ((*(uint *)param_1[10] & 0x10) != 0) {
    (*(code *)PTR__heap_caps_free_00010cac)(param_1[4],PTR_s_wdev_c_00010ca0,0x45f);
  }
  (*(code *)PTR_wDev_Check_And_Move_hwbuf_00010cb0)();
  (*(code *)PTR_vPortETSIntrUnlock_00010cb4)();
  return;
}

