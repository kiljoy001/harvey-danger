
undefined4 ieee80211_send_action(int param_1,int param_2,uint param_3)

{
  undefined4 *puVar1;
  undefined *puVar2;
  undefined4 uVar3;
  code *pcVar4;
  
  puVar1 = (undefined4 *)PTR_PTR_00010094;
  pcVar4 = (code *)PTR_FUN_0001008c;
  if (param_2 == 7) {
joined_r0x000100d2:
    if (param_3 == 0) {
      pcVar4 = (code *)*puVar1;
    }
  }
  else {
    if (param_2 < 8) {
      puVar2 = PTR_PTR_00010090;
      if (param_2 != 3) goto LAB_000100f9;
    }
    else {
      puVar2 = PTR_PTR_0001009c;
      if (param_2 != 8) {
        puVar1 = (undefined4 *)PTR_PTR_00010098;
        if (param_2 != 0x7f) goto LAB_000100f9;
        goto joined_r0x000100d2;
      }
    }
    if (param_3 < 2) {
      pcVar4 = *(code **)(puVar2 + param_3 * 4);
    }
  }
LAB_000100f9:
  uVar3 = 1;
  if (param_1 != 0) {
    uVar3 = (*pcVar4)(param_1);
  }
  return uVar3;
}

