
void ieee80211_proto_attach(int param_1)

{
  *(uint *)(param_1 + 0x10) = *(uint *)(param_1 + 0x10) | 0x00040000;
  (*(code *)PTR_ppRegisterTxCallback_00010008)(PTR_ieee80211_tx_mgt_cb_00010004,2);
  return;
}

