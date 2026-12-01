
void wdev_set_sniffer_addr(undefined4 param_1)

{
  uint *puVar1;
  
  puVar1 = 0x3ff2006c;
  memw();
  memw();
  *0x3ff2006c = *0x3ff2006c | 1;
  memw();
  memw();
  *puVar1 = *puVar1 | 2;
  memw();
  memw();
  *puVar1 = *puVar1 | 4;
  (*(code *)PTR_wDev_SetMacAddress_00012f38)(0,param_1);
  return;
}

