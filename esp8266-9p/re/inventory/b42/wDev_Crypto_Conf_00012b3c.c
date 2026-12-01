
void wDev_Crypto_Conf(char param_1,uint param_2,char param_3)

{
  uint *puVar1;
  
  puVar1 = 0x3ff20804;
  if (param_1 == '\0') {
    puVar1 = 0x3ff20800;
  }
  memw();
  *puVar1 = s_buf_len:%d_failed_000102fa+9;
  if ((param_2 & 0xfb) == 1) {
    memw();
    memw();
    *puVar1 = *puVar1 | 0x10000000;
  }
  if (param_3 != '\0') {
    memw();
    memw();
    *puVar1 = *puVar1 | 0x20000;
  }
  return;
}

