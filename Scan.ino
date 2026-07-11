//======================================================
// Scan.ino
//
// Wi-Fi / Bluetooth スキャン関係
//
// ・Bluetoothスキャン
// ・Wi-Fiスキャン（今後追加）
// ・スキャン結果更新
//
//======================================================

// ------------------------------------------------------
// Bluetoothスキャン関数
// ------------------------------------------------------
void scanBluetooth() {

  BLEDevice::init("");

  BLEScan* pBLEScan = BLEDevice::getScan();
  pBLEScan->setActiveScan(true);

  BLEScanResults* results = pBLEScan->start(2);

  btCount = results->getCount();
  if (btCount > 32) btCount = 32;

  for (int i = 0; i < btCount; i++) {

    BLEAdvertisedDevice dev = results->getDevice(i);

    if (dev.haveName()) {
      btList[i].name = dev.getName().c_str();
    } else {
      btList[i].name = "Unknown";
    }
    btList[i].mac = dev.getAddress().toString().c_str();
    btList[i].rssi = dev.getRSSI();
  }

  pBLEScan->clearResults();
}
