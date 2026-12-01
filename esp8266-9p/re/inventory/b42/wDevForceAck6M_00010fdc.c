
void wDevForceAck6M(char param_1)

{
  undefined4 uVar1;
  
  uVar1 = 0x70c07;
  if (param_1 != '\0') {
    uVar1 = 0x70b00;
  }
  memw();
  *0x3ff2040c = uVar1;
  return;
}

