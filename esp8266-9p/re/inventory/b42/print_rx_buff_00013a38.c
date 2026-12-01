
void print_rx_buff(void)

{
  uint *puVar1;
  int *piVar2;
  
  puVar1 = *(uint **)0x0;
  piVar2 = (int *)0x0;
  (*(code *)PTR_printf_00013a30)(PTR_s_r_h___p_00013a24,*(undefined4 *)(PTR_wDevCtrl_00013a20 + 4));
  do {
    memw();
    memw();
    memw();
    memw();
    memw();
    memw();
    (*(code *)PTR_printf_00013a34)
              (PTR_s__08x__s___04d_l___04d_of__d_so___00013a28,puVar1,*puVar1 & 0xfff,
               *puVar1 >> 0xc & 0xfff,*puVar1 >> 0x18 & 0x1f,*puVar1 >> 0x1d & 1,*puVar1 >> 0x1e & 1
               ,*puVar1 >> 0x1f,puVar1[1]);
    puVar1 = puVar1 + 3;
  } while (puVar1 < (uint *)((uint)(byte)PTR_g_wifi_menuconfig_00013a2c[2] * 0xc + *piVar2));
  return;
}

