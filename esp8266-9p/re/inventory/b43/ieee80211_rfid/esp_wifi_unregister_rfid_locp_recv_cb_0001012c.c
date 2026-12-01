
undefined4 esp_wifi_unregister_rfid_locp_recv_cb(void)

{
  undefined4 uVar1;
  
  uVar1 = rsil(3);
  *(undefined4 *)(PTR_g_ic_00010128 + 0x154) = 0;
  wsr(0,uVar1);
  return uVar1;
}

