
undefined4 esp_wifi_register_rfid_locp_recv_cb(int param_1)

{
  undefined4 uVar1;
  undefined4 uVar2;
  
  uVar2 = rsil(3);
  uVar1 = 0xffffffff;
  if (param_1 != 0) {
    *(int *)(PTR_g_ic_0001010c + 0x154) = param_1;
    uVar1 = 0;
  }
  wsr(0,uVar2);
  return uVar1;
}

