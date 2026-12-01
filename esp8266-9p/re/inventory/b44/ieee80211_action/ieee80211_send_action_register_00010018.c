
undefined4 ieee80211_send_action_register(int param_1,uint param_2,undefined4 param_3)

{
  undefined *puVar1;
  
  if (param_1 == 7) {
    if (param_2 != 0) {
      return 0xffffffff;
    }
    *(undefined4 *)PTR_PTR_0001000c = param_3;
  }
  else {
    if (param_1 < 8) {
      puVar1 = PTR_PTR_00010008;
      if (param_1 != 3) {
        return 0xffffffff;
      }
    }
    else {
      puVar1 = PTR_PTR_00010014;
      if (param_1 != 8) {
        if (param_1 != 0x7f) {
          return 0xffffffff;
        }
        if (param_2 != 0) {
          return 0xffffffff;
        }
        *(undefined4 *)PTR_PTR_00010010 = param_3;
        return 0;
      }
    }
    if (1 < param_2) {
      return 0xffffffff;
    }
    *(undefined4 *)(puVar1 + param_2 * 4) = param_3;
  }
  return 0;
}

