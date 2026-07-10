//======================================================
// Music.ino
//
// 音楽ロジック
//
// ・音階変換
// ・DNA生成
// ・リズム
// ・テンポ
// ・和音
//
//======================================================

// ------------------------------------------------------
// BSSID → 数値ハッシュ（決定論的）
// ------------------------------------------------------
int hashBSSID(String bssid) {
  int hash = 0;

  for (int i = 0; i < bssid.length(); i++) {
    hash += bssid[i];
    hash = hash * 31;
  }
  return abs(hash);
}


// ------------------------------------------------------
// Phase10：Wi-Fiごとの音楽DNA生成
// ------------------------------------------------------
void generateDNA(int index, String bssid) {

  if (wifiDNAList[index].initialized) return;

  int seed = hashBSSID(bssid);

  // モチーフ生成（スケール内）
  for (int i = 0; i < 8; i++) {
    wifiDNAList[index].motif[i] = (seed >> (i * 2)) % 5;
  }

  // 音域（低〜高）
  wifiDNAList[index].octaveShift = (seed % 3) - 1;  // -1,0,+1

  // リズム癖
  wifiDNAList[index].rhythmBias = (seed % 100);

  // ベロシティ癖
  wifiDNAList[index].velocityBias = (seed % 40) - 20;

  wifiDNAList[index].initialized = true;
  wifiDNAList[index].rhythmType = seed % 5;
}


// ------------------------------------------------------
// Wi-FiチャンネルをMIDIノート番号へ変換する
// ------------------------------------------------------
int channelToMidiNote(int channel) {
  // 範囲外なら真ん中のド(C4)
  if (channel < 1 || channel > 13) {
    return 60;
  }
  // テーブルから取得(配列の添字は0から始まり、Wi-Fiチャネルは1からのため-1を実施)
  return scaleTable[channel - 1];
}


// ------------------------------------------------------
// RSSIをMIDI音量(0〜127)に変換
// ------------------------------------------------------
int rssiToVelocity(int rssi) {
  // Wi-Fiの現実的な範囲を想定
  // -100 ～ -30 dBmくらい
  if (rssi <= -100) return 0;
  if (rssi >= -30) return 127;
  // 線形変換
  return map(rssi, -100, -30, 0, 127);
}


// ------------------------------------------------------
// WiFi密度→音楽パラメータ変換
// ------------------------------------------------------
void updateMusicParameters(int wifiCount) {
  if (wifiCount <= 0) {
    tempoMs = 400;
    chordSize = 1;
    playProbability = 60;
    return;
  }

  // テンポ変化を大きくする
  tempoMs = map(wifiCount, 1, MAX_PLAY_AP, 450, 120);

  // 安全保証
  tempoMs = max(120, tempoMs);

  // 和音をしっかり厚くする
  chordSize = map(wifiCount, 1, MAX_PLAY_AP, 1, 6);

  // ランダム性は抑える
  playProbability = map(wifiCount, 1, MAX_PLAY_AP, 70, 95);
}


// ------------------------------------------------------
// RSSIソート
// ------------------------------------------------------
void sortWiFiByRSSI(WiFiInfo* list, int count) {
  // バブルソート（簡単・安全・小規模向け）
  for (int i = 0; i < count - 1; i++) {
    for (int j = 0; j < count - i - 1; j++) {

      // RSSIは「0に近いほど強い」
      // 例: -40 > -80
      if (list[j].rssi < list[j + 1].rssi) {
        WiFiInfo temp = list[j];
        list[j] = list[j + 1];
        list[j + 1] = temp;
      }
    }
  }
}
