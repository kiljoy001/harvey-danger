
void wDev_debug_rx_buf(void)

{
  uint *puVar1;
  uint *puVar2;
  
  puVar1 = *(uint **)0x0;
  memw();
  (*(code *)PTR_printf_00010dd4)(PTR_s_WDEVRXTXOPTION___0x_08x_00010dc0,*0x3ff20c90);
  puVar2 = puVar1;
  (*(code *)PTR_printf_00010dd8)
            (PTR_s_head__0x_08x_00010dc8,*(undefined4 *)(PTR_wDevCtrl_00010dc4 + 4));
  do {
    memw();
    memw();
    memw();
    memw();
    memw();
    memw();
    (*(code *)PTR_printf_00010ddc)
              (PTR_s_size__d__len__d__off__d__sosf__d_00010dcc,*puVar1 & 0xfff,
               *puVar1 >> 0xc & 0xfff,*puVar1 >> 0x18 & 0x1f,*puVar1 >> 0x1d & 1,*puVar1 >> 0x1e & 1
               ,*puVar1 >> 0x1f,puVar1[1],puVar1[2]);
    puVar1 = puVar1 + 3;
  } while (puVar1 != puVar2 + (uint)(byte)PTR_g_wifi_menuconfig_00010dd0[2] * 3);
  return;
}

