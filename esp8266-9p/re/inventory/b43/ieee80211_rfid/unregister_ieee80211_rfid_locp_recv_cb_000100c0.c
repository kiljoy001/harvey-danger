
void unregister_ieee80211_rfid_locp_recv_cb(void)

{
  *(undefined4 *)(PTR_g_ic_000100bc + 0x154) = 0;
  return;
}

