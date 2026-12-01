
void wDev_Initialize(void)

{
  undefined4 *puVar1;
  undefined4 uVar2;
  uint *puVar3;
  undefined4 uVar4;
  undefined *puVar5;
  undefined4 *puVar6;
  undefined4 uVar7;
  
  puVar1 = 0x3ff20c24;
  puVar6 = 0x3ff20c18;
  uVar4 = 0;
  memw();
  *0x3ff20c18 = 0;
  memw();
  *puVar1 = 0xffffffff;
  (*(code *)PTR_wDev_Option_Init_00012998)();
  puVar5 = PTR_ieee80211_ethbroadcast_00012964;
  uVar2 = 0x30000;
  memw();
  *0x3ff20800 = 0x30000;
  uVar7 = 6;
  memw();
  *0x3ff20804 = uVar2;
  (*(code *)PTR_wDev_Insert_KeyEntry_0001299c)(3,uVar4,uVar4,puVar5,uVar4,puVar5,6);
  (*(code *)PTR_wDev_Insert_KeyEntry_000129a0)(3,1,uVar4,puVar5,1,puVar5,uVar7);
  memw();
  *0x3ff20808 = uVar4;
  (*(code *)PTR_FUN_000129a4)();
  memw();
  *0x3ff20400 = 0x76503210;
  uVar2 = 0xbbbbbbbb;
  memw();
  *0x3ff20404 = 0xbbbbbbbb;
  memw();
  *0x3ff20408 = uVar2;
  puVar3 = 0x3ff2006c;
  memw();
  memw();
  *0x3ff2006c = *0x3ff2006c | 0x707;
  memw();
  memw();
  *puVar3 = *puVar3 & 0xffffffef;
  memw();
  memw();
  *puVar3 = *puVar3 & 0xffffefff;
  (*(code *)PTR_wDev_SetRxPolicy_000129a8)(uVar4,uVar4,uVar4);
  (*(code *)PTR_wDev_SetRxPolicy_000129ac)(uVar4,1,uVar4);
  puVar3 = 0x3ff20178;
  memw();
  *puVar6 = *(undefined4 *)PTR_WDEV_INTEREST_EVENT_00012988;
  memw();
  memw();
  *puVar3 = *puVar3 | 2;
  memw();
  memw();
  *0x3ff20004 = *0x3ff20004 & 0x7fffffff;
  return;
}

