
void FUN_00010950(void)

{
  byte bVar1;
  int iVar2;
  undefined4 uVar3;
  undefined4 uVar4;
  int iVar5;
  int iVar6;
  int iVar7;
  undefined *puVar8;
  int *piVar9;
  int iVar10;
  int *piVar11;
  int iVar12;
  char *pcVar13;
  int aiStack_50 [4];
  int iStack_40;
  int iStack_3c;
  int iStack_38;
  int iStack_34;
  int iStack_30;
  
  piVar11 = (int *)0x0;
  pcVar13 = PTR_g_wifi_menuconfig_000108d4;
  if (*(int *)0x0 == 0) {
    iVar7 = ((uint)(byte)PTR_g_wifi_menuconfig_000108d4[2] +
            (uint)(byte)PTR_g_wifi_menuconfig_000108d4[1]) * 0xc +
            (uint)(byte)PTR_g_wifi_menuconfig_000108d4[0x11] * 0x10 +
            (uint)(byte)PTR_g_wifi_menuconfig_000108d4[2] *
            *(int *)(PTR_g_wifi_menuconfig_000108d4 + 8) +
            (uint)(byte)PTR_g_wifi_menuconfig_000108d4[1] *
            *(int *)(PTR_g_wifi_menuconfig_000108d4 + 4) +
            *(int *)(PTR_g_wifi_menuconfig_000108d4 + 0xc);
    piVar9 = (int *)0x0;
    iVar2 = (*(code *)PTR__heap_caps_zalloc_00010938)(iVar7,4,PTR_s_wdev_c_000108d8,0x47f);
    *piVar9 = iVar2;
    if (iVar2 == 0) {
      (*(code *)PTR_esp_log_write_0001093c)
                (1,0x23,PTR_s_malloc_hwbuf_len__d_failed_000108dc,iVar7);
      return;
    }
  }
  puVar8 = 0x0;
  iVar6 = *(int *)(pcVar13 + 8);
  iStack_40 = *piVar11;
  iVar7 = (uint)(byte)pcVar13[2] * 0xc;
  iVar5 = iVar6 * (uint)(byte)pcVar13[2];
  bVar1 = pcVar13[1];
  iVar10 = *(int *)(pcVar13 + 0xc);
  iVar12 = iStack_40 + iVar7;
  *(int *)0x0 = iVar12;
  iVar2 = iVar12 + iVar5;
  *(int *)puVar8 = iVar2;
  iVar2 = iVar2 + iVar10;
  iStack_3c = (uint)bVar1 * 0xc + iVar2;
  iStack_38 = iStack_3c + (uint)bVar1 * *(int *)(pcVar13 + 4);
  iStack_34 = (uint)(byte)pcVar13[0x11] * 0xc + iStack_38;
  (*(code *)PTR_lldesc_build_chain_00010940)
            (iStack_40,iVar7,iVar12,iVar5,iVar6,1,0x0,aiStack_50);
  puVar8 = PTR_wDevCtrl_000108f0;
  iVar7 = *(int *)(PTR_wDevCtrl_000108f0 + 4);
  *(int *)(aiStack_50[0] + 8) = iVar7;
  do {
    iStack_30 = iVar7;
    (*(code *)PTR_wDev_Set_hwrxdescbit_00010944)(iVar7);
    iVar7 = *(int *)(iStack_30 + 8);
  } while (iVar7 != *(int *)(puVar8 + 4));
  (*(code *)PTR_lldesc_build_chain_00010948)
            (iStack_38,(uint)(byte)pcVar13[0x11] * 0xc,iStack_34,(uint)(byte)pcVar13[0x11] << 2,4,0,
             0x0,0x0);
  *(undefined4 *)(puVar8 + 0x10) = 0;
  memw();
  *(undefined4 *)(puVar8 + 0xc) = 0x0;
  memw();
  *(uint *)(puVar8 + 8) = *(uint *)(puVar8 + 8) & 0xfffff000 | 4;
  memw();
  memw();
  *(uint *)(puVar8 + 8) = *(uint *)(puVar8 + 8) | 0x80000000;
  memw();
  memw();
  *(uint *)(puVar8 + 8) = *(uint *)(puVar8 + 8) & 0xbfffffff;
  memw();
  memw();
  *(uint *)(puVar8 + 8) = *(uint *)(puVar8 + 8) & 0xdfffffff;
  (*(code *)PTR_lldesc_build_chain_0001094c)
            (iVar2,(uint)(byte)pcVar13[1] * 0xc,iStack_3c,
             *(int *)(pcVar13 + 4) * (uint)(byte)pcVar13[1],*(int *)(pcVar13 + 4),1,0x0,
             aiStack_50);
  uVar3 = *(undefined4 *)(puVar8 + 0x20);
  *(undefined4 *)(aiStack_50[0] + 8) = uVar3;
  memw();
  *0x3ff20080 = iStack_40;
  memw();
  *0x3ff2007c = iVar12 + (uint)(byte)pcVar13[2] * *(int *)(pcVar13 + 8);
  memw();
  *0x3ff20088 = iVar2;
  memw();
  *0x3ff20084 = iStack_3c + (uint)(byte)pcVar13[1] * *(int *)(pcVar13 + 4);
  memw();
  memw();
  *0x3ff20000 = *0x3ff20000 & 0xffffff00;
  memw();
  *0x3ff20008 = *(undefined4 *)(puVar8 + 4);
  uVar4 = 0x0;
  if (*pcVar13 != '\0') {
    uVar4 = uVar3;
  }
  memw();
  *0x3ff2000c = uVar4;
  *PTR_wDevCtrl_000108f0 = 0;
  memw();
  *0x3ff20010 = 0;
  memw();
  memw();
  *0x3ff20000 = *0x3ff20000 & 0xdfffffff;
  return;
}

