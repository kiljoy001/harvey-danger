
char ieee80211_regdomain_max_chan(void)

{
  int iVar1;
  
  iVar1 = (*(code *)PTR_ieee80211_regdomain_get_country_000101bc)();
  return *(char *)(iVar1 + 3) + *(char *)(iVar1 + 4) + -1;
}

