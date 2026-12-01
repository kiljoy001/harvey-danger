
undefined4 ieee80211_recv_action_register(int param_1,uint param_2,undefined4 param_3)

{
  undefined4 *puVar1;
  
  puVar1 = (undefined4 *)PTR_PTR_00010110;
  if (param_1 != 7) {
    if (param_1 < 8) {
      puVar1 = (undefined4 *)PTR_PTR_0001010c;
      if (param_1 != 3) {
        return 0xffffffff;
      }
    }
    else {
      if (param_1 == 8) {
        if (1 < param_2) {
          return 0xffffffff;
        }
        *(undefined4 *)(PTR_PTR_00010114 + param_2 * 4) = param_3;
        return 0;
      }
      puVar1 = (undefined4 *)PTR_PTR_00010118;
      if (param_1 != 0x7f) {
        return 0xffffffff;
      }
    }
  }
  if (param_2 != 0) {
    return 0xffffffff;
  }
  *puVar1 = param_3;
  return 0;
}

