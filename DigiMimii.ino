// ======================================================
// デジみみぃ
// 周囲のWi-Fiアクセスポイントを検出して表示する
// M5StickS3 + M5Unified
// ======================================================

// M5StickS3制御ライブラリ
#include <M5Unified.h>

// ESP32 Wi-Fiライブラリ
#include <WiFi.h>


// ESP32 Bluetoothライブラリ
#include <BLEDevice.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>

// ------------------------------------------------------
// MIDI Unit接続UART
//
// TX(GPIO1) → MIDI Unit RX
// 31250bpsはMIDIの標準通信速度
// ------------------------------------------------------
HardwareSerial MidiSerial(1);
const int MIDI_TX_PIN = 9;
const int MIDI_BAUD = 31250;


// ------------------------------------------------------
// 演奏設定
// ------------------------------------------------------
// 120BPMの4分音符 ≒ 500ms
const int NOTE_LENGTH = 500;
// 一度のスキャンで演奏する最大Wi-Fi数
const int MAX_PLAY_AP = 5;
const int MIDI_CHANNELS = 16;
const int GATE_TIME = 120;

// デバッグ用：音量調整パラメータ(通常１)
const float MASTER_VOLUME = 0.5f;

// ------------------------------------------------------
// 音楽制御パラメータ
// ------------------------------------------------------
int tempoMs = NOTE_LENGTH;  // テンポ（WiFi密度で変化）
int chordSize = 1;          // 和音数
int playProbability = 50;   // 発音確率


// ------------------------------------------------------
// モード
// ------------------------------------------------------
// 演奏モード
enum PlayMode {
  WIFI_ONLY,
  BT_ONLY,
  MIXED
};

PlayMode mode = MIXED;


// 表示モード
enum DisplayMode {
  SHOW_WIFI,
  SHOW_BT
};

DisplayMode displayMode = SHOW_WIFI;

// ------------------------------------------------------
// リズムパターン
// ------------------------------------------------------
const int RHYTHM_STEPS = 8;

// 1 = 発音 / 0 = 休符
// const int MASTER_BEAT[8] = {
//   1, 0, 1, 0, 1, 0, 1, 0
//   // 1, 0, 1, 0, 1, 1, 0, 1   // お試し用
// };

const int rhythmPatterns[5][RHYTHM_STEPS] = {
  // Type0：ストレート
  { 1, 0, 1, 0, 1, 0, 1, 0 },
  // Type1：8ビート
  { 1, 1, 0, 1, 1, 0, 1, 0 },
  // Type2：シンコペーション
  { 0, 1, 1, 0, 1, 0, 1, 1 },
  // Type3：ゆったり
  { 1, 0, 0, 1, 0, 0, 1, 0 },
  // Type4：細かい
  { 1, 1, 1, 0, 1, 1, 0, 1 }
};

int stepIndex = 0;
int phraseStep = 0;   // フレーズの中の位置（0〜3）
int phraseOwner = 0;  // 今フレーズを担当しているWi-Fi


// ------------------------------------------------------
// WiFiごとのメロディパターン
// ------------------------------------------------------
const int MOTIF[5][8] = {
  { 0, 2, 4, 7, 4, 2, 0, 2 },
  { 4, 2, 0, 2, 4, 7, 4, 2 },
  { 0, 4, 7, 9, 7, 4, 2, 0 },
  { 2, 4, 2, 0, 2, 4, 7, 9 },
  { 7, 4, 2, 0, 2, 4, 2, 0 }
};

// ------------------------------------------------------
// 状態　演奏制御
// ------------------------------------------------------
// 最後に演奏した時刻
unsigned long lastPlayTime = 0;
int currentPlayIndex = 0;
// 最後にWi-Fiをスキャンした時刻
unsigned long lastScanTime = 0;
// Wi-Fiスキャン間隔（5秒）
const unsigned long SCAN_INTERVAL = 5000;


// ------------------------------------------------------
// Wi-Fi情報
// ------------------------------------------------------
struct WiFiInfo {
  String ssid;   // Wi-Fi名
  String bssid;  // 固有ID
  int rssi;      // 電波強度
  int channel;   // チャンネル
};

// ------------------------------------------------------
// Bluetooth情報
// ------------------------------------------------------
struct BtInfo {
  String mac;
  int rssi;
};

// ------------------------------------------------------
// Phase10：Wi-Fi音楽DNA
// ------------------------------------------------------
struct WiFiDNA {
  int motif[8];      // メロディパターン
  int octaveShift;   // 音域
  int rhythmBias;    // リズム傾向
  int velocityBias;  // 強さ傾向
  int rhythmType;
  bool initialized;
};


// ------------------------------------------------------
// 演奏者情報
// ------------------------------------------------------
struct Player {
  bool active;
  WiFiInfo wifi;
  WiFiDNA dna;
  // 演奏状態
  int currentNote;   // 今鳴っている音
  int previousNote;  // 1つ前の音
  int phrase;        // フレーズ位置
  int energy;        // 演奏の勢い
  // タイマー
  unsigned long nextTick;
};

//　最大32件保存
WiFiInfo wifiList[32];    // WiFi一覧
BtInfo btList[32];        // Bluetooth一覧
WiFiDNA wifiDNAList[32];  // 個性一覧
Player players[32];       // プレイヤー一覧

int count = 0;
int btCount = 0;


struct ChordNote {
  int ch;
  int note;
  int vel;
};

ChordNote chordBuffer[16];
int chordCount = 0;

// ------------------------------------------------------
// ActiveNote
// ------------------------------------------------------
struct ActiveNote {
  bool used;
  int channel;
  int note;
  unsigned long offTime;
};

ActiveNote activeNotes[32];

// 空きスロットを確保する
int allocActiveNote() {
  for (int i = 0; i < 32; i++) {
    if (!activeNotes[i].used) {
      return i;
    }
  }
  return -1;  // 空きなし
}


// ------------------------------------------------------
// ペンタトニックスケール
//
// Wi-Fiチャンネル(CH1～CH13)を
// MIDIノート番号へ変換するテーブル
//
// 60 = ド(C4)
// 62 = レ(D4)
// 64 = ミ(E4)
// 67 = ソ(G4)
// 69 = ラ(A4)
// ------------------------------------------------------
const int scaleTable[13] = {
  60,  // CH1  → ド(C4)
  62,  // CH2  → レ(D4)
  64,  // CH3  → ミ(E4)
  67,  // CH4  → ソ(G4)
  69,  // CH5  → ラ(A4)

  72,  // CH6  → ド(C5)
  74,  // CH7  → レ(D5)
  76,  // CH8  → ミ(E5)
  79,  // CH9  → ソ(G5)
  81,  // CH10 → ラ(A5)

  84,  // CH11 → ド(C6)
  86,  // CH12 → レ(D6)
  88   // CH13 → ミ(E6)
};

// メジャーペンタトニックの度数（C基準）
// 絶対に外れ音を出さないための制約
const int scaleMask[5] = { 0, 2, 4, 7, 9 };

// ------------------------------------------------------
// MIDIノート番号を音名へ変換する
//
// 引数
//   note : MIDIノート番号
//
// 戻り値
//   音名（C4, D4など）
// ------------------------------------------------------
String midiNoteToName(int note) {
  switch (note) {
    case 60: return "C4";
    case 62: return "D4";
    case 64: return "E4";
    case 67: return "G4";
    case 69: return "A4";

    case 72: return "C5";
    case 74: return "D5";
    case 76: return "E5";
    case 79: return "G5";
    case 81: return "A5";

    case 84: return "C6";
    case 86: return "D6";
    case 88: return "E6";

    default: return "---";
  }
}

// ------------------------------------------------------
// 音色初期化
// ------------------------------------------------------
void initInstruments() {
  sendProgramChange(0, 0);   // Piano
  sendProgramChange(1, 48);  // Strings
  sendProgramChange(2, 32);  // Bass
  sendProgramChange(3, 89);  // Pad
  sendProgramChange(4, 12);  // Marimba
}

// ------------------------------------------------------
// MIDI関数
// ------------------------------------------------------
void sendNoteOn(byte channel, byte note, byte velocity) {
  MidiSerial.write(0x90 + channel);  // Note On
  MidiSerial.write(note);
  MidiSerial.write(velocity);
}

void sendNoteOff(byte channel, byte note) {
  MidiSerial.write(0x80 + channel);  // Note Off
  MidiSerial.write(note);
  MidiSerial.write(0);
}

void sendProgramChange(byte channel, byte program) {
  MidiSerial.write(0xC0 + channel);  // Program Change
  MidiSerial.write(program);         // 音色番号
}

// ------------------------------------------------------
// チャンネル割り当て
// Wi-Fi → 音変換
// ------------------------------------------------------
int assignChannel(int index) {
  return (index * 3) % MIDI_CHANNELS;
}

// RSSIをMIDI音量(0〜127)に変換
int rssiToVelocity(int rssi) {
  // Wi-Fiの現実的な範囲を想定
  // -100 ～ -30 dBmくらい
  if (rssi <= -100) return 0;
  if (rssi >= -30) return 127;
  // 線形変換
  return map(rssi, -100, -30, 0, 127);
}

// Wi-FiチャンネルをMIDIノート番号へ変換する
int channelToMidiNote(int channel) {
  // 範囲外なら真ん中のド(C4)
  if (channel < 1 || channel > 13) {
    return 60;
  }
  // テーブルから取得(配列の添字は0から始まり、Wi-Fiチャネルは1からのため-1を実施)
  return scaleTable[channel - 1];
}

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


// チャンネル→音階変換関数
int channelToScaleNote(int channel, int baseNote = 60) {
  int degree = channel % 5;
  int octave = channel / 5;
  return baseNote + scaleMask[degree] + (octave * 12);
}

// BSSIDからGM音色番号(0～127)を作る
int bssidToInstrument(String bssid) {
  int value = (int)strtol(bssid.substring(bssid.length() - 2).c_str(), NULL, 16);

  // 安定した音色マップ（音楽用）
  const int instruments[5] = { 0, 12, 32, 48, 89 };

  return instruments[value % 5];
}



// ------------------------------------------------------
// WiFi → モチーフ番号
// ------------------------------------------------------
int getMotifIndex(String bssid) {
  return bssidToInstrument(bssid) % 5;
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

    btList[i].mac = dev.getAddress().toString().c_str();
    btList[i].rssi = dev.getRSSI();
  }

  pBLEScan->clearResults();
}



// ------------------------------------------------------
// WiFiとBluetoothを切り替える関数
// ------------------------------------------------------
int getActiveCount() {
  if (mode == WIFI_ONLY) return count;
  if (mode == BT_ONLY) return btCount;
  return count + btCount;
}



// ------------------------------------------------------
// 和音を作る関数
// ------------------------------------------------------
void buildChord(int count) {
  chordCount = 0;

  for (int i = 0; i < count && chordCount < 16; i++) {

    WiFiInfo ap = players[i].wifi;

    int note = channelToMidiNote(ap.channel);
    int vel = rssiToVelocity(ap.rssi);

    chordBuffer[chordCount].ch = assignChannel(i);
    chordBuffer[chordCount].note = note;
    chordBuffer[chordCount].vel = vel;

    chordCount++;
  }
}


// ------------------------------------------------------
// 同時に鳴らす関数
// ------------------------------------------------------
void playChord() {
  // 音を全部鳴らす
  for (int i = 0; i < chordCount; i++) {
    sendNoteOn(
      chordBuffer[i].ch,
      chordBuffer[i].note,
      chordBuffer[i].vel);
  }
  delay(GATE_TIME);

  // 音を全部止める
  for (int i = 0; i < chordCount; i++) {
    sendNoteOff(
      chordBuffer[i].ch,
      chordBuffer[i].note);
  }
}


// ------------------------------------------------------
// 画面表示
// ------------------------------------------------------
void drawScreen() {

  // 画面を全部消す
  M5.Display.fillScreen(BLACK);

  // 左上から書く
  M5.Display.setCursor(0, 0);

  // タイトル
  M5.Display.setTextColor(YELLOW);

  if (displayMode == SHOW_WIFI) {
    M5.Display.printf("WiFi : %d AP Found\n", count);

    for (int i = 0; i < count && i < MAX_PLAY_AP; i++) {

      M5.Display.setTextColor(WHITE);
      M5.Display.printf("%s\n", wifiList[i].ssid.c_str());

      M5.Display.setTextColor(CYAN);
      M5.Display.printf("%d dBm\n", wifiList[i].rssi);

      M5.Display.println();
    }

  } else {

    M5.Display.printf("Bluetooth : %d Device\n", btCount);

    for (int i = 0; i < btCount && i < MAX_PLAY_AP; i++) {

      M5.Display.setTextColor(WHITE);
      M5.Display.printf("%s\n", btList[i].mac.c_str());

      M5.Display.setTextColor(CYAN);
      M5.Display.printf("%d dBm\n", btList[i].rssi);

      M5.Display.println();
    }
  }
}


// ------------------------------------------------------
// 初期化処理
// 電源投入時に1回だけ実行される
// ------------------------------------------------------
void setup() {

  // M5StickS3の設定を取得
  auto cfg = M5.config();

  // M5StickS3初期化
  M5.begin(cfg);

  // LCDを横向き表示
  M5.Display.setRotation(3);
  // 文字サイズ設定
  M5.Display.setTextSize(1);
  // 画面初期化
  M5.Display.fillScreen(BLACK);
  M5.Display.setCursor(0, 0);

  // Wi-Fiをステーションモードに設定
  // （アクセスポイントにはしない）
  WiFi.mode(WIFI_STA);
  // 念のため接続状態を解除
  WiFi.disconnect();
  delay(100);

  // MIDI UART開始
  MidiSerial.begin(MIDI_BAUD, SERIAL_8N1, -1, MIDI_TX_PIN);

  // 音色の設定
  // initInstruments();

  for (int i = 0; i < 32; i++) {
    activeNotes[i].used = false;
  }

  // PCとの通信開始
  Serial.begin(115200);

  // タイトル表示
  M5.Display.println("DIGIMIMII");
  M5.Display.println("WiFi Scanner");

  // 起動画面を2秒表示
  delay(2000);
}

// ------------------------------------------------------
// メインループ
// setup()終了後に繰り返し実行される
// ------------------------------------------------------
void loop() {
  // 本体ボタンやタッチ画面などの入力デバイスの現在の状態を読み取り、更新するための関数
  M5.update();

  // ボタンが押されたか調べる
  if (M5.BtnA.wasPressed()) {
    // Wifi表示の時
    if (displayMode == SHOW_WIFI) {
      // ディスプレイモード：Bluetooth表示に変更
      displayMode = SHOW_BT;
    } else {
      // ディスプレイモード：Wifi表示に変更
      displayMode = SHOW_WIFI;
    }
    // LCDに描画
    drawScreen();
  }

  // 常時NoteOff監視
  for (int i = 0; i < 32; i++) {
    if (activeNotes[i].used && (long)(millis() - activeNotes[i].offTime) >= 0) {
      sendNoteOff(activeNotes[i].channel, activeNotes[i].note);
      activeNotes[i].used = false;
    }
  }

  // Wi-Fiスキャンの時間になったか？
  bool needScan = false;

  if (millis() - lastScanTime >= SCAN_INTERVAL) {
    lastScanTime = millis();
    needScan = true;
  }

  // ----------------------------
  // WiFiスキャン
  // ----------------------------
  if (needScan) {
    WiFi.scanDelete();
    delay(50);

    int n = WiFi.scanNetworks();
    scanBluetooth();

    if (n < 0) {
      M5.Display.fillScreen(BLACK);
      M5.Display.setCursor(0, 0);
      M5.Display.setTextColor(RED);
      M5.Display.println("Scan Error");
      delay(500);
      return;
    }

    count = min(n, 32);

    updateMusicParameters(count);

    for (int i = 0; i < count; i++) {
      players[i].wifi = WiFiInfo();  // 初期化
      players[i].wifi.ssid = WiFi.SSID(i);
      players[i].wifi.bssid = WiFi.BSSIDstr(i);
      players[i].wifi.rssi = WiFi.RSSI(i);
      players[i].wifi.channel = WiFi.channel(i);

      // WiFiごとのDNA生成
      generateDNA(i, players[i].wifi.bssid);

      // WiFi情報をPlayerへコピー
      players[i].active = true;
      wifiList[i] = players[i].wifi;
    }

    // ----------------------------------------------------
    // LCD表示
    // ----------------------------------------------------
    sortWiFiByRSSI(wifiList, count);
    drawScreen();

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
    // stepIndex = (stepIndex + 1) % RHYTHM_STEPS;
    // ★フレーズの中だけ進める（0〜3）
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

    if (Serial.available()) {
      char c = Serial.read();

      if (c == 'w') mode = WIFI_ONLY;
      if (c == 'b') mode = BT_ONLY;
      if (c == 'm') mode = MIXED;
    }

    // ----------------------------
    // ベースWiFi
    // ----------------------------
    // WiFiInfo baseAp = wifiList[currentPlayIndex];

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

      int note;
      int velocity;

      // ----------------------------
      // WiFiモード
      // ----------------------------
      if (mode == WIFI_ONLY && i < count) {

        WiFiInfo ap = wifiList[i];

        note = channelToMidiNote(ap.channel);
        velocity = rssiToVelocity(ap.rssi);

      }

      // ----------------------------
      // Bluetoothモード
      // ----------------------------
      else if (mode == BT_ONLY && i < btCount) {

        BtInfo bt = btList[i];

        note = 60 + (abs(bt.rssi) % 24);  // シンプル変換
        velocity = map(bt.rssi, -100, -30, 20, 127);

      }

      // ----------------------------
      // MIXモード
      // ----------------------------
      else if (mode == MIXED) {

        if (i < count) {
          WiFiInfo ap = wifiList[i];
          note = channelToMidiNote(ap.channel);
          velocity = rssiToVelocity(ap.rssi);
        } else if (i - count < btCount) {
          BtInfo bt = btList[i - count];
          note = 60 + (abs(bt.rssi) % 24);
          velocity = map(bt.rssi, -100, -30, 20, 127);
        } else {
          break;
        }
      } else {
        break;
      }

      // 音量安全化
      velocity = max(1, min(127, velocity));

      sendNoteOn(midiCh, note, velocity);

      int idx = allocActiveNote();
      if (idx >= 0) {
        activeNotes[idx].used = true;
        activeNotes[idx].channel = midiCh;
        activeNotes[idx].note = note;
        activeNotes[idx].offTime = millis() + GATE_TIME;
      }
      notesPlayed++;
    }
  }
}