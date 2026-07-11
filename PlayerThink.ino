//======================================================
// Wi-Fi Player が次の演奏を考える
//
// Wi-Fi情報から
// 「次に鳴らしたい音」などを決める
//======================================================
void thinkWiFiPlayer(Player& player) {
  // 次に鳴らしたい音
  player.mind.nextNote =
    channelToMidiNote(player.wifi.channel);

  // 音色
  player.mind.instrument =
    bssidToInstrument(player.wifi.bssid);

  // 演奏したい強さ
  player.mind.targetEnergy =
    rssiToVelocity(player.wifi.rssi);

  // まだ休まない
  player.mind.restLevel = 0;

  // 演奏担当パートを決める
  player.mind.role = (PlayerRole)(hashBSSID(player.wifi.bssid) % 5);

  // 現在のフレーズ位置を記録
  // player.state.phrase = phraseStep;
  player.state.lastThink = millis();
}


//======================================================
// Bluetooth Player が次の演奏を考える
//
// Bluetooth情報から
// 「次に鳴らしたい音」などを決める
//======================================================
void thinkBluetoothPlayer(BluetoothPlayer& player)
{
  // RSSIから音程を決める
  player.mind.nextNote =
      60 + (abs(player.bluetooth.rssi) % 24);

  // Bluetoothは今は共通音色
  player.mind.instrument = 0;

  // 演奏したい強さ
  player.mind.targetEnergy =
      map(player.bluetooth.rssi, -100, -30, 20, 127);

  // まだ休まない
  player.mind.restLevel = 0;

  // 最後に考えた時刻
  player.state.lastThink = millis();
}