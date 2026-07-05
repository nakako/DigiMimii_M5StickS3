// ======================================================
// デジみみぃ
// 周囲のWi-Fiアクセスポイントを検出して表示する
// M5StickS3 + M5Unified
// ======================================================

// M5StickS3制御ライブラリ
#include <M5Unified.h>

// ESP32 Wi-Fiライブラリ
#include <WiFi.h>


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

// 最大32件保存
WiFiInfo wifiList[32];

int count = 0;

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

WiFiDNA wifiDNAList[32];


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


// void playChord(int baseCh, WiFiInfo* apList, int count) {

//   for (int i = 0; i < count; i++) {

//     int ch = assignChannel(i);
//     int note = channelToMidiNote(apList[i].channel);
//     int vel = rssiToVelocity(apList[i].rssi);
//     int inst = bssidToInstrument(apList[i].bssid);

//     sendProgramChange(ch, inst);  // ★追加
//     sendNoteOn(ch, note, vel);
//   }

//   delay(GATE_TIME);

//   for (int i = 0; i < count; i++) {
//     int ch = assignChannel(i);
//     int note = channelToMidiNote(apList[i].channel);

//     sendNoteOff(ch, note);
//   }
// }

// ------------------------------------------------------
// 発音確率
// | RSSI | threshold | 発音確率 |
// | ---- | --------- | ------- |
// | -90  | 20        | 20%     |
// | -60  | 60        | 60%     |
// | -30  | 90        | 90%     |
// ------------------------------------------------------
// bool shouldPlay(int rssi) {
//   int threshold = map(rssi, -90, -30, 20, 90);
//   int roll = random(0, 100);
//   return roll < threshold;
// }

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
// 1音演奏する
//
// instrument : GM音色番号(0～127)
// note       : MIDIノート番号
// velocity   : 音量
// ------------------------------------------------------
// void playNote(int channel, int note, int velocity) {
//   sendNoteOn(channel, note, velocity);
//   // delay(GATE_TIME);
//   sendNoteOff(channel, note);
// }


// ------------------------------------------------------
// 和音を作る関数
// ------------------------------------------------------
void buildChord(int count) {
  chordCount = 0;

  for (int i = 0; i < count && chordCount < 16; i++) {

    WiFiInfo ap = wifiList[i];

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
      wifiList[i] = WiFiInfo();  // 初期化
      wifiList[i].ssid = WiFi.SSID(i);
      wifiList[i].bssid = WiFi.BSSIDstr(i);
      wifiList[i].rssi = WiFi.RSSI(i);
      wifiList[i].channel = WiFi.channel(i);

      // WiFiごとのDNA生成
      generateDNA(i, wifiList[i].bssid);
    }

    // ----------------------------------------------------
    // LCD表示
    // ----------------------------------------------------
    // 画面クリア
    M5.Display.fillScreen(BLACK);
    // カーソルを左上へ移動
    M5.Display.setCursor(0, 0);
    // 検出数表示
    M5.Display.setTextColor(YELLOW);
    M5.Display.printf("%d AP Found\n", count);

    sortWiFiByRSSI(wifiList, count);
  }

  // 最大5件まで表示
  for (int i = 0; i < count && i < MAX_PLAY_AP; i++) {
    // SSID取得
    String ssid = wifiList[i].ssid;
    // RSSI取得
    int rssi = wifiList[i].rssi;
    // BSSID取得
    String bssid = wifiList[i].bssid;
    // Channnel取得
    int channel = wifiList[i].channel;
    // Wi-FiチャンネルからMIDIノート番号へ変換
    int note = channelToMidiNote(channel);
    // MIDIノート番号を音名へ変換
    String noteName = midiNoteToName(note);
    // RSSIをMIDI音量(0〜127)に変換
    int velocity = rssiToVelocity(rssi);
    // BSSIDから音色IDを作る（簡易版）
    int instrument = bssidToInstrument(bssid);
    // SSID・RSSI表示
    M5.Display.setTextColor(WHITE);
    M5.Display.printf("%s : %d dBm\n", ssid.c_str(), rssi);
    // BSSID表示
    M5.Display.setTextColor(CYAN);
    M5.Display.printf("%s, ", bssid.c_str());
    // チャンネルとMIDIノート番号を表示
    M5.Display.setTextColor(GREEN);
    M5.Display.printf("CH=%2d NOTE=%2d(%s)\n", channel, note, noteName.c_str());
    // 音量と音色IDを表示
    M5.Display.setTextColor(MAGENTA);
    M5.Display.printf("VEL=%3d INST=%d\n", velocity, instrument);
  }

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

    if (phraseOwner >= count) {
      phraseOwner = 0;
    }
  }

  // ★4回に1回だけリズムを進める
  if (phraseStep == 0) {
    stepIndex = (stepIndex + 1) % RHYTHM_STEPS;
  }

  if (currentPlayIndex >= count) {
    currentPlayIndex = 0;
  }


  Serial.printf("A phrase=%d step=%d\n", phraseStep, stepIndex);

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

  // 軽い揺らぎ（崩しすぎない）
  // if (dna.rhythmBias > 80 && random(100) < 10) {
  //   isRest = true;
  // }
  // Wi-Fiごとの“揺らぎ”を追加
  // WiFiDNA dna = wifiDNAList[currentPlayIndex];

  // bool isRest =
  //   (MASTER_BEAT[stepIndex] == 0) || (random(100) < (100 - playProbability));

  // if (dna.rhythmBias > 80) {
  //   isRest = (random(100) < 20);
  // }

  if (isRest) {
    // currentPlayIndex++;
    return;
  }

  // ----------------------------
  // ここが重要：和音生成
  // ----------------------------
  int notesPlayed = 0;

  for (int i = 0; i < count && notesPlayed < chordSize; i++) {

    WiFiInfo ap = wifiList[(phraseOwner + i) % count];
    WiFiDNA dna2 = wifiDNAList[(phraseOwner + i) % count];

    // モチーフ（固定）
    int motifStep = stepIndex % 8;

    // DNAベースの音
    int note = 60 + (dna2.motif[motifStep] * 2);

    // 音域補正
    note += dna2.octaveShift * 12;

    int velocity = rssiToVelocity(ap.rssi);

    // DNAによる癖
    velocity += dna2.velocityBias;

    // 範囲制限
    if (velocity < 1) velocity = 1;
    if (velocity > 127) velocity = 127;

    // アクセント判定
    bool isAccent = (stepIndex % 4 == 0);
    if (isAccent) {
      velocity = min(127, (int)(velocity * 1.3));
    }

    // 音量調整
    // 音量調整
    velocity = (int)(velocity * MASTER_VOLUME);

    // フレーズ内のアクセント
    switch (phraseStep) {

      case 0:  // フレーズ開始
        velocity = min(127, (int)(velocity * 1.30));
        break;

      case 1:  // 通常
        break;

      case 2:  // 少し弱く
        velocity = (int)(velocity * 0.85);
        break;

      case 3:  // フレーズ終わり
        velocity = (int)(velocity * 0.70);
        break;
    }
    // デバッグ用の表示
    Serial.printf("phrase=%d velocity=%d\n", phraseStep, velocity);

    // チャンネル決定
    int midiCh = assignChannel(notesPlayed);

    // 発音確率（弱すぎると音が消えるので下限保証）
    // int prob = max(playProbability, 60);
    // フレーズの頭は必ず鳴らす
    int prob = (phraseStep == 0) ? 100 : playProbability;

    if (random(100) < prob) {
      sendNoteOn(midiCh, note, velocity);

      // 鳴らした記録を残す
      int idx = allocActiveNote();

      if (idx >= 0) {
        activeNotes[idx].used = true;
        activeNotes[idx].channel = midiCh;
        activeNotes[idx].note = note;
        activeNotes[idx].offTime = millis() + GATE_TIME;
      }
      // delay(GATE_TIME);
      // // 即時OFF予約（配列管理）
      // sendNoteOff(midiCh, note);
      notesPlayed++;
    }
  }

  // ----------------------------
  // 音の長さ
  // ----------------------------
  delay(GATE_TIME);

  // ----------------------------
  // NoteOff（同じ構造で消す）
  // ----------------------------
  // notesPlayed = 0;

  // for (int i = 0; i < count && notesPlayed < chordSize; i++) {

  // WiFiInfo ap = wifiList[(currentPlayIndex + i) % count];
  // WiFiDNA dna = wifiDNAList[(currentPlayIndex + i) % count];

  //   int motifIndex = getMotifIndex(ap.bssid);
  // int motifStep = stepIndex % 8;

  // int note = 60 + MOTIF[dna.rhythmType % 5][motifStep];
  // int midiCh = assignChannel(notesPlayed);
  //   int note = 60 + MOTIF[motifIndex][motifStep];
  //   int midiCh = assignChannel(notesPlayed);

  // sendNoteOff(midiCh, note);
  // notesPlayed++;

  // ----------------------------
  // 次へ
  // ----------------------------
  currentPlayIndex++;

  // デバッグ用の表示
  // Serial.printf("B phrase=%d step=%d\n", phraseStep, stepIndex);
}