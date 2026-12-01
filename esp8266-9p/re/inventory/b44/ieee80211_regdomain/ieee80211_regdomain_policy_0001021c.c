
undefined4 ieee80211_regdomain_policy(void)

{
  int iVar1;
  
  iVar1 = (*(code *)PTR_ieee80211_regdomain_get_country_00010218)();
  return *(undefined4 *)(iVar1 + 8);
}

