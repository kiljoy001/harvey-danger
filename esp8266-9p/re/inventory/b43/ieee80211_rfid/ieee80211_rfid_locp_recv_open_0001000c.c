
undefined4 ieee80211_rfid_locp_recv_open(void)

{
  undefined4 uVar1;
  
  uVar1 = 0xffffffff;
  if ((byte)(**(char **)PTR_g_wifi_nvs_00010000 - 2U) < 2) {
    memw();
    memw();
    *DAT_3ff2006c = *DAT_3ff2006c | 0x00400000;
    uVar1 = 0;
  }
  return uVar1;
}

