
undefined1 * ieee80211_add_countryie(undefined1 *param_1)

{
  undefined1 *puVar1;
  
  puVar1 = (undefined1 *)(*(code *)PTR_ieee80211_regdomain_get_country_00010170)();
  *param_1 = 7;
  param_1[1] = 6;
  param_1[2] = *puVar1;
  param_1[3] = puVar1[1];
  param_1[4] = puVar1[2];
  param_1[5] = puVar1[3];
  param_1[6] = puVar1[4];
  param_1[7] = 0x14;
  return param_1 + 8;
}

