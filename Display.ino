//======================================================
// Display.ino
//
// LCD表示関係
//
// ・画面描画
// ・メッセージ表示
//
//======================================================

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
      M5.Display.printf("%s , ", btList[i].name.c_str());
      M5.Display.printf("%s\n", btList[i].mac.c_str());

      M5.Display.setTextColor(CYAN);
      M5.Display.printf("%d dBm\n", btList[i].rssi);

      M5.Display.println();
    }
  }
}
