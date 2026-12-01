
void wDev_Reset_TBTT(void)

{
  (*(code *)PTR_wDev_Disable_Beacon_Tsf_00010180)();
  *(undefined4 *)0x0 = 0;
  memw();
  *0x3ff2105c = 0;
  memw();
  *0x3ff21060 = 0;
  (*(code *)PTR_wDev_Enable_Beacon_Tsf_00010184)();
  return;
}

