
void wDev_Disable_Beacon_Tsf(void)

{
  memw();
  memw();
  *0x3ff21058 = *0x3ff21058 & 0x3bffffff;
  return;
}

