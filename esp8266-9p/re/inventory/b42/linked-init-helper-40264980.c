
void FUN_40264980(void)

{
  byte bVar1;
  void *pvVar2;
  int iVar3;
  int iVar4;
  undefined *puVar5;
  undefined *puVar6;
  int iVar7;
  int iVar8;
  size_t size;
  undefined4 *puVar9;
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
  
  piVar11 = (int *)PTR_DAT_4026491c;
  pcVar13 = PTR_g_wifi_menuconfig_40264920;
  if (*(int *)PTR_DAT_4026491c == 0) {
    size = ((uint)(byte)PTR_g_wifi_menuconfig_40264920[2] +
           (uint)(byte)PTR_g_wifi_menuconfig_40264920[1]) * 0xc +
           (uint)(byte)PTR_g_wifi_menuconfig_40264920[0x11] * 0x10 +
           (uint)(byte)PTR_g_wifi_menuconfig_40264920[2] *
           *(int *)(PTR_g_wifi_menuconfig_40264920 + 8) +
           (uint)(byte)PTR_g_wifi_menuconfig_40264920[1] *
           *(int *)(PTR_g_wifi_menuconfig_40264920 + 4) +
           *(int *)(PTR_g_wifi_menuconfig_40264920 + 0xc);
    puVar9 = (undefined4 *)PTR_DAT_4026491c;
    pvVar2 = _heap_caps_zalloc(size,4,PTR_s_wdev_c_40264924,0x47f);
    *puVar9 = pvVar2;
    if (pvVar2 == (void *)0x0) {
      esp_log_write(ESP_LOG_ERROR,PTR_DAT_4026492c,PTR_s_malloc_hwbuf_len__d_failed_40264928,size);
      return;
    }
  }
  puVar6 = PTR_DAT_40264934;
  iVar8 = *(int *)(pcVar13 + 8);
  iStack_40 = *piVar11;
  iVar4 = (uint)(byte)pcVar13[2] * 0xc;
  iVar7 = iVar8 * (uint)(byte)pcVar13[2];
  bVar1 = pcVar13[1];
  iVar10 = *(int *)(pcVar13 + 0xc);
  iVar12 = iStack_40 + iVar4;
  *(int *)PTR_DAT_40264930 = iVar12;
  iVar3 = iVar12 + iVar7;
  *(int *)puVar6 = iVar3;
  iVar3 = iVar3 + iVar10;
  iStack_3c = (uint)bVar1 * 0xc + iVar3;
  iStack_38 = iStack_3c + (uint)bVar1 * *(int *)(pcVar13 + 4);
  iStack_34 = (uint)(byte)pcVar13[0x11] * 0xc + iStack_38;
  (*(code *)PTR_lldesc_build_chain_40264978)
            (iStack_40,iVar4,iVar12,iVar7,iVar8,1,PTR_DAT_40264938,aiStack_50);
  puVar6 = PTR_wDevCtrl_4026493c;
  iVar4 = *(int *)(PTR_wDevCtrl_4026493c + 4);
  *(int *)(aiStack_50[0] + 8) = iVar4;
  do {
    iStack_30 = iVar4;
    (*(code *)PTR_wDev_Set_hwrxdescbit_4026497c)(iVar4);
    iVar4 = *(int *)(iStack_30 + 8);
  } while (iVar4 != *(int *)(puVar6 + 4));
  (*(code *)PTR_lldesc_build_chain_40264978)
            (iStack_38,(uint)(byte)pcVar13[0x11] * 0xc,iStack_34,(uint)(byte)pcVar13[0x11] << 2,4,0,
             PTR_DAT_40264944,PTR_DAT_40264940);
  *(undefined4 *)(puVar6 + 0x10) = 0;
  memw();
  *(undefined **)(puVar6 + 0xc) = PTR_DAT_40264948;
  memw();
  *(uint *)(puVar6 + 8) = *(uint *)(puVar6 + 8) & DAT_4025df20 | 4;
  memw();
  memw();
  *(uint *)(puVar6 + 8) = *(uint *)(puVar6 + 8) | DAT_4024d004;
  memw();
  memw();
  *(uint *)(puVar6 + 8) = *(uint *)(puVar6 + 8) & DAT_4025e114;
  memw();
  memw();
  *(uint *)(puVar6 + 8) = *(uint *)(puVar6 + 8) & DAT_4026494c;
  (*(code *)PTR_lldesc_build_chain_40264978)
            (iVar3,(uint)(byte)pcVar13[1] * 0xc,iStack_3c,
             *(int *)(pcVar13 + 4) * (uint)(byte)pcVar13[1],*(int *)(pcVar13 + 4),1,PTR_DAT_40264950
             ,aiStack_50);
  puVar5 = *(undefined **)(puVar6 + 0x20);
  *(undefined **)(aiStack_50[0] + 8) = puVar5;
  memw();
  *DAT_40264954 = iStack_40;
  memw();
  *DAT_40264958 = iVar12 + (uint)(byte)pcVar13[2] * *(int *)(pcVar13 + 8);
  memw();
  *DAT_4026495c = iVar3;
  memw();
  *DAT_40264960 = iStack_3c + (uint)(byte)pcVar13[1] * *(int *)(pcVar13 + 4);
  memw();
  memw();
  *DAT_40264964 = *DAT_40264964 & 0xffffff00;
  memw();
  *DAT_40264968 = *(undefined4 *)(puVar6 + 4);
  puVar6 = PTR_DAT_40264970;
  if (*pcVar13 != '\0') {
    puVar6 = puVar5;
  }
  memw();
  *DAT_4026496c = puVar6;
  *PTR_wDevCtrl_4026493c = 0;
  memw();
  *DAT_40264974 = 0;
  memw();
  memw();
  *DAT_40264964 = *DAT_40264964 & DAT_4026494c;
  return;
}

