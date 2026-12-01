
void esp_wifi_rfid_locp_recv_close(void)

{
  undefined4 uVar1;
  undefined1 uVar2;
  
  uVar1 = rsil(3);
  uVar2 = 0;
  (*(code *)PTR_ieee80211_rfid_locp_recv_close_000100ec)();
  wsr(uVar2,uVar1);
  return;
}

