
void ieee80211_mlme_connect_bss(undefined4 param_1,uint param_2,uint param_3)

{
  undefined4 uVar1;
  undefined4 uVar2;
  int iVar3;
  undefined *puVar4;
  
  puVar4 = PTR_g_ic_000100cc;
  iVar3 = *(int *)(PTR_g_ic_000100cc + 8);
  *(undefined4 *)(iVar3 + 0xc0) = param_1;
  param_2 = param_2 & 0xff;
  param_3 = param_3 & 0xff;
  (*(code *)PTR_memcpy_000100d8)(iVar3 + 0x7c,param_1,6);
  uVar2 = 0xb0;
  uVar1 = 2;
  if (param_3 == 0) {
    uVar2 = 0x20;
    if (param_2 == 0) {
      uVar2 = 0;
    }
    uVar1 = 3;
  }
  (*(code *)PTR_ieee80211_sta_new_state_000100dc)(puVar4,uVar1,uVar2);
  iVar3 = iVar3 + 4;
  (*(code *)PTR_os_timer_disarm_000100e0)(iVar3);
  (*(code *)PTR_os_timer_setfn_000100e4)(iVar3,PTR_cnx_auth_timeout_000100d0,0);
  uVar2 = 0x00001f40;
  if (puVar4[0x18a] != '\x06') {
    uVar2 = 1000;
  }
  (*(code *)PTR_os_timer_arm_000100e8)(iVar3,uVar2,0);
  return;
}

