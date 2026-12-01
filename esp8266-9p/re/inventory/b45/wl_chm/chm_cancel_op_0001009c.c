
void chm_cancel_op(void)

{
  undefined *puVar1;
  
  puVar1 = DAT_000103b8;
  if (DAT_000103b8[0x18] != -1) {
    (*(code *)PTR_os_timer_disarm_00010090)(DAT_000103dc);
    (*(code *)PTR_os_timer_disarm_00010094)(DAT_000103f8);
    (*(code *)PTR_chm_end_op_00010098)(4);
  }
  if (*(code **)(puVar1 + 0x1c) != (code *)0x0) {
    (**(code **)(puVar1 + 0x1c))(*(undefined4 *)(puVar1 + 0x20),4);
  }
  return;
}

