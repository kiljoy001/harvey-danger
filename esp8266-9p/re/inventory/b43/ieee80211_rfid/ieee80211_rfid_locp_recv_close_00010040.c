
void ieee80211_rfid_locp_recv_close(void)

{
  memw();
  memw();
  *DAT_3ff2006c = *DAT_3ff2006c & 0xffbfffff;
  return;
}

