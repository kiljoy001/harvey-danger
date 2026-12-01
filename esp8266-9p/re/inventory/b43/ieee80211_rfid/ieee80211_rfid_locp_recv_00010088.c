
void ieee80211_rfid_locp_recv(int param_1)

{
  if (((*(byte *)(param_1 + 4) & 1) != 0) && (*(code **)(PTR_g_ic_00010084 + 0x154) != (code *)0x0))
  {
    (**(code **)(PTR_g_ic_00010084 + 0x154))();
  }
  return;
}

