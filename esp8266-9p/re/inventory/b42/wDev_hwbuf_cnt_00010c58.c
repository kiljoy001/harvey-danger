
char wDev_hwbuf_cnt(void)

{
  char cVar1;
  uint uVar2;
  
  cVar1 = '\0';
  for (uVar2 = *(uint *)0x0 <<
               0x20 - (0x20 - ((byte)PTR_g_wifi_menuconfig_00010c54[2] & 0x1f)) |
               *(uint *)0x0; uVar2 != 0; uVar2 = uVar2 & uVar2 >> 1) {
    cVar1 = cVar1 + '\x01';
  }
  return cVar1;
}

