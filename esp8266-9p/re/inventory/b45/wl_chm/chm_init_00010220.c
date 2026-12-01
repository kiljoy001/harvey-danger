
void chm_init(int param_1)

{
  uint uVar1;
  undefined *puVar2;
  
  puVar2 = DAT_000103b8;
  uVar1 = 1;
  if (**(char **)PTR_g_wifi_nvs_000101f4 != '\x01') {
    uVar1 = (uint)(byte)(*(char **)PTR_g_wifi_nvs_000101f4)[0x3ef];
  }
  *(int *)DAT_000103b8 = param_1;
  puVar2[0x18] = 0xff;
  (*(code *)PTR_vPortETSIntrLock_0001020c)();
  puVar2 = PTR_BcnEb_update_000101fc;
  *(char *)(param_1 + 0x68) = (char)uVar1;
  *puVar2 = 1;
  (*(code *)PTR_vPortETSIntrUnlock_00010210)();
  (*(code *)PTR_chm_set_current_channel_00010214)(uVar1);
  puVar2 = PTR_FUN_00010200;
  (*(code *)PTR_os_timer_setfn_00010218)(DAT_000103dc,PTR_FUN_00010200,0);
  (*(code *)PTR_os_timer_setfn_0001021c)(DAT_000103f8,puVar2,1);
  return;
}

