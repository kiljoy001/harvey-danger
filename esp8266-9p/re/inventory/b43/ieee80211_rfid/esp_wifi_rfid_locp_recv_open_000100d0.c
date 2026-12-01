
void esp_wifi_rfid_locp_recv_open(void)

{
  undefined4 uVar1;
  undefined1 uVar2;
  
  uVar1 = rsil(3);
  uVar2 = 0;
  (*(code *)PTR_ieee80211_rfid_locp_recv_open_000100cc)();
  wsr(uVar2,uVar1);
  return;
}

