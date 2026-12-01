
int ieee80211_regdomain_get_country(void)

{
  int iVar1;
  int iVar2;
  
  iVar1 = *(int *)PTR_g_wifi_nvs_00010138 + 0x3fc;
  if ((((*(int *)(*(int *)PTR_g_wifi_nvs_00010138 + 0x404) == 0) &&
       (iVar2 = *(int *)(PTR_g_ic_0001013c + 8), iVar2 != 0)) && (*(int *)(iVar2 + 0x78) == 5)) &&
     ((iVar2 = *(int *)(iVar2 + 0xc0), iVar2 != 0 && (*(char *)(iVar2 + 0x13f) != '\0')))) {
    iVar1 = iVar2 + 0x13c;
  }
  return iVar1;
}

