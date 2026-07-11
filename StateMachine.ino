//======================================================
// StateMachine.ino
//
// システム状態管理
//
// ・IDLE
// ・SCAN_START
// ・SCAN_WAIT
// ・UPDATE
//
//======================================================

// ------------------------------------------------------
// 状態遷移
// ------------------------------------------------------
void updateStateMachine() {

  switch (systemState) {

    //------------------------------------
    // 普段の状態
    //------------------------------------
    case STATE_IDLE:

      if (millis() - lastScanTime >= SCAN_INTERVAL) {

        lastScanTime = millis();

        systemState = STATE_SCAN_START;
      }

      break;

    //------------------------------------
    // スキャン開始
    //------------------------------------
    case STATE_SCAN_START:

      startWifiScan();

      systemState = STATE_SCAN_WAIT;

      break;

    //------------------------------------
    // スキャン待ち
    //------------------------------------
    case STATE_SCAN_WAIT:

      if (WiFi.scanComplete() >= 0) {

        systemState = STATE_UPDATE;
      }

      break;

    //------------------------------------
    // 更新
    //------------------------------------
    case STATE_UPDATE:
      {

        int n = WiFi.scanComplete();

        if (n < 0) {

          wifiScanRunning = false;
          systemState = STATE_IDLE;
          break;
        }

        count = min(n, 32);

        updateMusicParameters(count);

        updateEnvironment();

        sortWiFiByRSSI(wifiList, count);

        drawScreen();

        WiFi.scanDelete();

        wifiScanRunning = false;

        systemState = STATE_IDLE;

        break;
      }
  }
}


//======================================================
// 環境情報更新
//
// スキャン結果を
// 音楽システムへ渡す
//
//======================================================
void updateEnvironment() {
  updateWiFiPlayers();
  scanBluetooth();
  updateBluetoothPlayers();
}


//======================================================
// 音楽プレイヤー更新
//
// 現在の環境情報から
// 音を決定してMIDIへ送る
//
//======================================================
void updateMusicPlayer() {
  // ----------------------------
  // 時間制御（テンポ）
  // ----------------------------
  if (millis() - lastPlayTime < tempoMs) {
    return;
  }

  lastPlayTime = millis();

  // ----------------------------
  // ステップ進行
  // ----------------------------
  // フレーズの中だけ進める（0〜3）
  phraseStep = (phraseStep + 1) % 4;
  if (phraseStep == 0) {

    // リズムを進める
    stepIndex = (stepIndex + 1) % RHYTHM_STEPS;

    // 次のWi-Fiへ交代
    phraseOwner++;

    if (count <= 0) return;
  }

  if (currentPlayIndex >= count) {
    currentPlayIndex = 0;
  }


  Serial.printf("A phrase=%d step=%d\n", phraseStep, stepIndex);

  // ----------------------------
  // リズム判定
  // ----------------------------
  WiFiDNA dna = wifiDNAList[phraseOwner];

  // 基本リズム（WiFiの個性）
  bool isRest = (rhythmPatterns[dna.rhythmType][stepIndex] == 0);

  if (isRest) {
    return;
  }

  // ----------------------------
  // ここが重要：和音生成
  // ----------------------------
  int notesPlayed = 0;

  for (int i = 0; i < 32 && notesPlayed < chordSize; i++) {

    int midiCh = assignChannel(notesPlayed);

    // ----------------------------
    // WiFiモード
    // ----------------------------
    if (mode == WIFI_ONLY && i < count) {
      renderPlayerMind(players[i].mind, midiCh);
    }

    // ----------------------------
    // Bluetoothモード
    // ----------------------------
    else if (mode == BT_ONLY && i < btCount) {
      renderPlayerMind(btPlayers[i].mind, midiCh);
    }

    // ----------------------------
    // MIXモード
    // ----------------------------
    else if (mode == MIXED) {
      if (i < count) {
        renderPlayerMind(players[i].mind, midiCh);
      } else if (i - count < btCount) {
        renderPlayerMind(btPlayers[i - count].mind, midiCh);
      } else {
        break;
      }
    } else {
      break;
    }
    notesPlayed++;
  }
}

//======================================================
// Wi-Fi Player更新
//
// スキャン結果から
// Player情報を作る
//
//======================================================
void updateWiFiPlayers() {
  for (int i = 0; i < count; i++) {

    players[i].wifi = WiFiInfo();

    players[i].wifi.ssid = WiFi.SSID(i);
    players[i].wifi.bssid = WiFi.BSSIDstr(i);
    players[i].wifi.rssi = WiFi.RSSI(i);
    players[i].wifi.channel = WiFi.channel(i);

    generateDNA(i, players[i].wifi.bssid);

    players[i].state.active = true;

    wifiList[i] = players[i].wifi;

    thinkWiFiPlayer(players[i]);
  }
}


//======================================================
// Bluetooth Player更新
//
// Bluetooth観測結果を
// Playerへ変換する
//
//======================================================
void updateBluetoothPlayers() {
  for (int i = 0; i < btCount; i++) {

    btPlayers[i].state.active = true;

    btPlayers[i].bluetooth = btList[i];

    btPlayers[i].lastSeen = millis();

    thinkBluetoothPlayer(btPlayers[i]);
  }
}


//======================================================
// Wi-Fiスキャン開始
//
// 非同期化の準備
//======================================================
void startWiFiScan() {
  // 前回結果を消す
  WiFi.scanDelete();

  // 非同期スキャン開始
  WiFi.scanNetworks(true);

  // スキャン中
  wifiScanRunning = true;
}


//======================================================
// Wi-Fiスキャン終了確認
//======================================================
bool isWiFiScanFinished() {
  if (!wifiScanRunning) {
    return false;
  }

  int result = WiFi.scanComplete();

  if (result >= 0) {
    wifiScanResult = result;
    wifiScanRunning = false;
    return true;
  }

  return false;
}


//======================================================
// Renderer
//
// PlayerMindだけを見て
// MIDIへ変換する
//
// Rendererは
// Wi-FiやBluetoothを知らない
//======================================================

void renderPlayerMind(
  PlayerMind& mind,
  int midiChannel) {
  // 休符なら何もしない
  if (mind.restLevel > 0) {
    return;
  }

  // 音量安全化
  int velocity = mind.targetEnergy;
  velocity = max(1, min(127, velocity));

  // 音色変更
  sendProgramChange(midiChannel, mind.instrument);

  // 発音
  sendNoteOn(midiChannel, mind.nextNote, velocity);

  // Note Off管理へ登録

  int idx = allocActiveNote();

  if (idx >= 0) {

    activeNotes[idx].used = true;

    activeNotes[idx].channel = midiChannel;

    activeNotes[idx].note = mind.nextNote;

    activeNotes[idx].offTime =
      millis() + GATE_TIME;
  }
}