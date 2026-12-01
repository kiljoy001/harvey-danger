
void ieee80211_rfid_locp_recv_reset(void)

{
  memw();
  memw();
  *DAT_3ff2006c = *DAT_3ff2006c & 0xffbfffff;
  *(undefined4 *)(PTR_g_ic_00010060 + 0x154) = 0;
  return;
}

