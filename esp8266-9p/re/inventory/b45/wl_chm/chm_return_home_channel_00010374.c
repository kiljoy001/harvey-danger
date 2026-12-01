
void chm_return_home_channel(void)

{
  if (DAT_000103b8[0x5c] != PTR_g_ic_00010368[0x68]) {
    (*(code *)PTR_chm_set_current_channel_00010370)();
  }
  return;
}

