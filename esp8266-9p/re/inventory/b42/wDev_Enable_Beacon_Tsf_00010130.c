
void wDev_Enable_Beacon_Tsf(void)

{
  memw();
  memw();
  *0x3ff21058 = *0x3ff21058 | 0xc4000000;
  return;
}

