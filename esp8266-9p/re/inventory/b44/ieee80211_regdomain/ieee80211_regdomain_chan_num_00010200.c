
undefined1 ieee80211_regdomain_chan_num(void)

{
  int iVar1;
  
  iVar1 = (*(code *)PTR_ieee80211_regdomain_get_country_000101fc)();
  return *(undefined1 *)(iVar1 + 4);
}

