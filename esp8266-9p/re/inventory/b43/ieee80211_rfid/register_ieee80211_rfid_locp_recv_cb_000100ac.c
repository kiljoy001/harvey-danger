
undefined4 register_ieee80211_rfid_locp_recv_cb(int param_1)

{
  undefined4 uVar1;
  
  uVar1 = 0xffffffff;
  if (param_1 != 0) {
    *(int *)(PTR_g_ic_000100a8 + 0x154) = param_1;
    uVar1 = 0;
  }
  return uVar1;
}

