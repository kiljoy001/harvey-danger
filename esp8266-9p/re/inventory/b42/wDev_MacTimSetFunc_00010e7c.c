
void wDev_MacTimSetFunc(undefined4 param_1)

{
  memw();
  memw();
  *0x3ff21014 = *0x3ff21014 | 0x80000000;
  *(undefined4 *)0x0 = param_1;
  return;
}

