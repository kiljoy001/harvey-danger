
undefined1 ieee80211_regdomain_min_chan(void)

{
  int iVar1;
  
  iVar1 = (*(code *)PTR_ieee80211_regdomain_get_country_000101e0)();
  return *(undefined1 *)(iVar1 + 3);
}

