
void wDev_MacTim1SetFunc(undefined4 param_1)

{
  memw();
  memw();
  *0x3ff21058 = *0x3ff21058 | 0x80000000;
  *(undefined4 *)(0x0 + 4) = param_1;
  return;
}

