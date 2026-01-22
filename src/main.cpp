/*
 * Stack-chan-tester
 * 
 * @author TakaoAkaki
 * Copyright (c) 2021-2024 Takao Akaki. All right reserved
 */

// ------------------------
// ヘッダファイルのinclude
// 
#include <Arduino.h>                         // Arduinoフレームワークを使用する場合は必ず必要
#include <SD.h>                              // SDカードを使うためのライブラリです。
#include <Update.h>                          // 定義しないとエラーが出るため追加。
#include <Ticker.h>                          // 定義しないとエラーが出るため追加。
#include <M5StackUpdater.h>                  // M5Stack SDUpdaterライブラリ
#include <M5Unified.h>                       // M5Unifiedライブラリ
#include <Stackchan_system_config.h>         // stack-chanの初期設定ファイルを扱うライブラリ
#include <Stackchan_servo.h>                 // stack-chanのサーボを動かすためのライブラリ
#include <Avatar.h>                          // 顔を表示するためのライブラリ https://github.com/meganetaaan/m5stack-avatar
#include "formatString.hpp"                  // 文字列に変数の値を組み込むために使うライブラリ https://gist.github.com/GOB52/e158b689273569357b04736b78f050d6
// ヘッダファイルのinclude end 
// ================================== End

// ---------------------------------------------
// グローバル変数の定義エリア
// プログラム全体で利用する変数やクラスを決める
int servo_offset_x = 0;  // X軸サーボのオフセット（サーボの初期位置からの+-で設定）
int servo_offset_y = 0;  // Y軸サーボのオフセット（サーボの初期位置からの+-で設定）

using namespace m5avatar;     // (Avatar.h)avatarのnamespaceを使う宣言（こうするとm5avatar::???と書かなくて済む。)
Avatar avatar;                // (Avatar.h)avatarのクラスを定義
ColorPalette *cps[2];

#define SDU_APP_PATH "/stackchan_tester.bin"  // (SDUpdater.h)SDUpdaterで使用する変数
#define TFCARD_CS_PIN 4                       // SDカードスロットのCSPIN番号

StackchanSERVO servo;                         // (Stackchan_servo.h) サーボを扱うためのクラス
StackchanSystemConfig system_config;          // (Stackchan_system_config.h) プログラム内で使用するパラメータをYAMLから読み込むクラスを定義

uint32_t mouth_wait = 2000;       // 通常時のセリフ入れ替え時間（msec）
uint32_t last_mouth_millis = 0;   // セリフを入れ替えた時間
bool core_port_a = false;         // Core1のPortAを使っているかどうか

// タッチボタンの可視化用変数
int touch_button_height = 40;     // タッチボタンの高さ
bool show_touch_debug = true;     // タッチデバッグ情報を表示するかどうか
uint32_t last_touch_update = 0;   // 最後にタッチ情報を更新した時間
uint32_t touch_update_interval = 100; // タッチ情報の更新間隔（ミリ秒）
std::string active_function = ""; // 現在動作中の機能名

// 現在のサーボ位置を追跡（表示用）
int current_servo_x = 90;
int current_servo_y = 90;

const char* lyrics[] = { "BtnA:MoveTo90  ", "BtnB:ServoTest  ", "BtnC:RandomMode  ", "BtnALong:AdjustMode"};  // 通常モード時に表示するセリフ
const int lyrics_size = sizeof(lyrics) / sizeof(char*);  // セリフの数
int lyrics_idx = 0;                                      // 表示するセリフ数用の変数
// ================================== End

// ------------------------------------------------
// 関数の前方宣言
void displayFunctionStatus();
void updateCoordinateDisplay(bool is_adjusting = false, bool adjusting_x = true);
void drawTouchButtonAreas();
void drawAdjustModeButtonAreas();
void drawRandomModeButtonAreas();
void drawDisabledButtonAreas();

// タッチデバッグモード用：タッチからボタンを判定する関数
// 戻り値：'A', 'B', 'C', または '\0'（ボタンエリア外）
char getTouchedButton() {
  auto touch = M5.Touch.getDetail();
  if (!touch.isPressed() && !touch.wasPressed()) {
    return '\0';
  }

  int screen_height = M5.Display.height();
  int button_width = M5.Display.width() / 3;

  // Y座標がタッチ領域内かチェック
  if (touch.y < (screen_height - touch_button_height)) {
    return '\0';
  }

  // X座標でボタンを判定
  if (touch.x < button_width) {
    return 'A';
  } else if (touch.x < button_width * 2) {
    return 'B';
  } else {
    return 'C';
  }
}

// ------------------------------------------------
// Stack-chan-testerの各モードを定義するエリア
// adjustOffset(): オフセットを調べるモード
// moveRandom()  : ランダムでStack-chanが動くモード
// testServo()   : サーボをテストするときのモード

// オフセットの設定モード(loop()でBtnAが押されると実行されます。)
void adjustOffset() {
  // サーボの位置を直接調整するモード（常に表示されている値をプラス・マイナス）
  active_function = "AdjustMode";

  // 現在のサーボ位置から調整を開始（current_servo_x, current_servo_yをそのまま使う）
  bool adjustX = true; // X軸とY軸のモードを切り替えるためのフラグ

  if (show_touch_debug) {
    displayFunctionStatus();
    drawAdjustModeButtonAreas();
    // 初期表示：X軸が選択されていることを示す
    updateCoordinateDisplay(true, adjustX);
  }

  for (;;) { // 無限ループ(BtnBが長押しされるまで繰り返します。)
    M5.update();

    bool value_changed = false;

    // タッチデバッグモード
    if (show_touch_debug) {
      char btn = getTouchedButton();
      static char last_btn = '\0';
      static uint32_t btn_press_time = 0;

      // ボタンが新しく押された
      if (btn != '\0' && last_btn == '\0') {
        btn_press_time = millis();
      }

      // ボタンB長押しで終了
      if (btn == 'B' && last_btn == 'B') {
        if (millis() - btn_press_time >= 2000) {
          break;
        }
      }

      // ボタンが離された
      if (btn == '\0' && last_btn != '\0') {
        if (last_btn == 'A') {
          // マイナス
          if (adjustX) {
            current_servo_x--;
          } else {
            current_servo_y--;
          }
          value_changed = true;
        } else if (last_btn == 'B') {
          // X/Y切り替え
          adjustX = !adjustX;
          // 切り替え時は座標表示を更新（色を変えるため）
          if (show_touch_debug) {
            updateCoordinateDisplay(true, adjustX);
          }
        } else if (last_btn == 'C') {
          // プラス
          if (adjustX) {
            current_servo_x++;
          } else {
            current_servo_y++;
          }
          value_changed = true;
        }
      }

      last_btn = btn;

    } else {
      // 通常モード（物理ボタン）
      if (M5.BtnA.wasPressed()) {
        if (adjustX) {
          current_servo_x--;
        } else {
          current_servo_y--;
        }
        value_changed = true;
      }
      if (M5.BtnB.pressedFor(2000)) {
        break;
      }
      if (M5.BtnB.wasPressed()) {
        adjustX = !adjustX;
        // 切り替え時は座標表示を更新（色を変えるため）
        if (show_touch_debug) {
          updateCoordinateDisplay(true, adjustX);
        }
      }
      if (M5.BtnC.wasPressed()) {
        if (adjustX) {
          current_servo_x++;
        } else {
          current_servo_y++;
        }
        value_changed = true;
      }
    }

    // 値が変更された場合
    if (value_changed) {
      // サーボを移動
      servo.moveXY(current_servo_x, current_servo_y, 10);

      if (show_touch_debug) {
        // 座標表示のみ更新（調整モード中なので、調整中の軸を黄色に）
        updateCoordinateDisplay(true, adjustX);
      } else {
        std::string avatar_text = formatString("X:%d Y:%d", current_servo_x, current_servo_y);
        avatar.setSpeechText(avatar_text.c_str());
      }
    }
  }

  active_function = "";
  if (show_touch_debug) displayFunctionStatus();
}

// ランダムモード(loop()でBtnCが押されると実行されます。)
void moveRandom() {
  active_function = "RandomMode";
  if (show_touch_debug) {
    displayFunctionStatus();
    drawRandomModeButtonAreas();  // RandomMode用のボタン表示
  }

  for (;;) { // 無限ループ（BtnCが押されるまでランダムモードを繰り返します。
    // ランダムモード
    current_servo_x = random(system_config.getServoInfo(AXIS_X)->lower_limit + 45, system_config.getServoInfo(AXIS_X)->upper_limit - 45);  // 可動範囲の下限+45〜上限-45 でランダム
    current_servo_y = random(system_config.getServoInfo(AXIS_Y)->lower_limit, system_config.getServoInfo(AXIS_Y)->upper_limit);            // 可動範囲の下限〜上限 でランダム

    // 座標表示のみ更新（ボタンは再描画しない）
    if (show_touch_debug) {
      updateCoordinateDisplay();
    }

    uint16_t base_delay_time = 0;
    if (system_config.getServoType() == ServoType::SCS || system_config.getServoType() == ServoType::DYN_XL330) {
      base_delay_time = 500;
    }
    int delay_time = random(10);
    servo.moveXY(current_servo_x, current_servo_y, 1000 + (100 + base_delay_time) * delay_time);

    // delay中もタッチ検出できるように100msごとにチェック
    uint32_t wait_time = 2000 + 500 * delay_time;
    uint32_t start_time = millis();
    bool should_exit = false;

    while (millis() - start_time < wait_time) {
      M5.update();

      // タッチデバッグモードではタッチイベントを直接チェック
      if (show_touch_debug) {
        if (getTouchedButton() == 'C') {
          should_exit = true;
          break;
        }
      } else {
        if (M5.BtnC.wasPressed()) {
          should_exit = true;
          break;
        }
      }

      delay(50);  // 50msごとにチェック
    }

    if (should_exit) {
      // ランダムモードを抜ける処理。(loop()に戻ります。)
      break;
    }
    if (!core_port_a) {
      // Basic/M5Stack Fireの場合はバッテリー情報が取得できないので表示しない
      avatar.setBatteryStatus(M5.Power.isCharging(), M5.Power.getBatteryLevel());
    }
    //avatar.setSpeechText("Stop BtnC");
    avatar.setSpeechText("");
  }
  active_function = "";
  if (show_touch_debug) displayFunctionStatus();
}
void testServo() {
  active_function = "ServoTest";
  if (show_touch_debug) {
    displayFunctionStatus();
    drawDisabledButtonAreas();  // すべてのボタンを灰色に
  }
  // サーボのテストの動き
  for (int i=0; i<2; i++) { // 同じ動きを2回繰り返す。
    avatar.setSpeechText("X center -> left  ");
    current_servo_x = system_config.getServoInfo(AXIS_X)->lower_limit;
    if (show_touch_debug) updateCoordinateDisplay();
    servo.moveX(current_servo_x, 1000); // 初期位置から左へ向く

    avatar.setSpeechText("X left -> right  ");
    current_servo_x = system_config.getServoInfo(AXIS_X)->upper_limit;
    if (show_touch_debug) updateCoordinateDisplay();
    servo.moveX(current_servo_x, 3000); // 左へ向いたあと右へ向く

    avatar.setSpeechText("X right -> center  ");
    current_servo_x = system_config.getServoInfo(AXIS_X)->start_degree;
    if (show_touch_debug) updateCoordinateDisplay();
    servo.moveX(current_servo_x, 1000); // 前を向く

    avatar.setSpeechText("Y center -> lower  ");
    current_servo_y = system_config.getServoInfo(AXIS_Y)->lower_limit;
    if (show_touch_debug) updateCoordinateDisplay();
    servo.moveY(current_servo_y, 1000); // 上を向く

    avatar.setSpeechText("Y lower -> upper  ");
    current_servo_y = system_config.getServoInfo(AXIS_Y)->upper_limit;
    if (show_touch_debug) updateCoordinateDisplay();
    servo.moveY(current_servo_y, 1000); // 下を向く

    avatar.setSpeechText("Initial Pos.");
    current_servo_x = system_config.getServoInfo(AXIS_X)->start_degree;
    current_servo_y = system_config.getServoInfo(AXIS_Y)->start_degree;
    if (show_touch_debug) updateCoordinateDisplay();
    servo.moveXY(current_servo_x, current_servo_y, 1000); // 初期位置に戻る（正面を向く)
  }
  active_function = "";
  if (show_touch_debug) displayFunctionStatus();
}

// ぼっちちゃんのむむむを再現するために遊びで作った関数。
// 使わないでください。
void mumumuServo() {
  for (int i=0; i<30; i++) {
    servo.moveX(120, 250);
    servo.moveX(240, 250);
  }
}

// 機能ステータスを表示する関数
void displayFunctionStatus() {
  int screen_height = M5.Display.height();
  int display_height = screen_height - touch_button_height;

  // 上部エリアをクリア
  M5.Display.fillRect(0, 0, M5.Display.width(), display_height, TFT_BLACK);

  // 機能リスト
  const char* functions[] = {"MoveTo90", "ServoTest", "RandomMode", "AdjustMode"};
  const char* buttons[] = {"A", "B", "C", "A Long"};
  int num_functions = 4;

  M5.Display.setTextSize(2);  // 文字サイズを2に拡大
  M5.Display.setTextDatum(TL_DATUM);

  int y_start = 10;
  int line_height = 30;  // 行の高さも拡大

  for (int i = 0; i < num_functions; i++) {
    // 動作中の機能は黄色、それ以外は白
    if (active_function == functions[i]) {
      M5.Display.setTextColor(TFT_YELLOW);
    } else {
      M5.Display.setTextColor(TFT_WHITE);
    }

    std::string line = formatString("[%s] %s", buttons[i], functions[i]);
    M5.Display.drawString(line.c_str(), 10, y_start + i * line_height);
  }

  // 現在のサーボ位置を表示（通常時は白色）
  int coord_y = y_start + num_functions * line_height + 20;
  M5.Display.setTextSize(2);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.setTextDatum(TL_DATUM);
  std::string coord_line = formatString("X:%d Y:%d", current_servo_x, current_servo_y);
  M5.Display.drawString(coord_line.c_str(), 10, coord_y);

  // タッチボタン領域を再描画
  drawTouchButtonAreas();
}

// 座標表示だけを更新する関数（ボタンエリアは再描画しない）
void updateCoordinateDisplay(bool is_adjusting, bool adjusting_x) {
  int screen_height = M5.Display.height();
  int display_height = screen_height - touch_button_height;

  // 機能リスト
  const char* functions[] = {"MoveTo90", "ServoTest", "RandomMode", "AdjustMode"};
  int num_functions = 4;
  int y_start = 10;
  int line_height = 30;

  // 座標表示エリアだけをクリア（黒で塗りつぶし）
  int coord_y = y_start + num_functions * line_height + 20;
  M5.Display.fillRect(0, coord_y, M5.Display.width(), display_height - coord_y, TFT_BLACK);

  // 座標を表示（XとYを別々に描画）
  M5.Display.setTextSize(2);
  M5.Display.setTextDatum(TL_DATUM);

  // X座標を表示
  if (is_adjusting && adjusting_x) {
    M5.Display.setTextColor(TFT_YELLOW);  // 調整中のX軸は黄色
  } else {
    M5.Display.setTextColor(TFT_WHITE);   // 通常は白色
  }
  std::string x_str = formatString("X:%d ", current_servo_x);
  M5.Display.drawString(x_str.c_str(), 10, coord_y);

  // Y座標を表示
  if (is_adjusting && !adjusting_x) {
    M5.Display.setTextColor(TFT_YELLOW);  // 調整中のY軸は黄色
  } else {
    M5.Display.setTextColor(TFT_WHITE);   // 通常は白色
  }
  // X座標の幅を計算してY座標を右に配置
  int x_width = M5.Display.textWidth(x_str.c_str());
  std::string y_str = formatString("Y:%d", current_servo_y);
  M5.Display.drawString(y_str.c_str(), 10 + x_width, coord_y);
}

// タッチボタン領域を可視化する関数
void drawTouchButtonAreas() {
  int screen_width = M5.Display.width();
  int screen_height = M5.Display.height();
  int button_width = screen_width / 3;
  int button_y = screen_height - touch_button_height;

  // BtnA領域（左）- 青色
  M5.Display.fillRect(0, button_y, button_width, touch_button_height, TFT_BLUE);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.setTextDatum(MC_DATUM);
  M5.Display.drawString("A", button_width / 2, button_y + touch_button_height / 2);

  // BtnB領域（中央）- 緑色
  M5.Display.fillRect(button_width, button_y, button_width, touch_button_height, TFT_GREEN);
  M5.Display.setTextColor(TFT_BLACK);
  M5.Display.drawString("B", button_width + button_width / 2, button_y + touch_button_height / 2);

  // BtnC領域（右）- 赤色
  M5.Display.fillRect(button_width * 2, button_y, button_width, touch_button_height, TFT_RED);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.drawString("C", button_width * 2 + button_width / 2, button_y + touch_button_height / 2);
}

// AdjustMode用のタッチボタン領域を可視化する関数
void drawAdjustModeButtonAreas() {
  int screen_width = M5.Display.width();
  int screen_height = M5.Display.height();
  int button_width = screen_width / 3;
  int button_y = screen_height - touch_button_height;

  M5.Display.setTextSize(2);

  // BtnA領域（左）- 青色：マイナス
  M5.Display.fillRect(0, button_y, button_width, touch_button_height, TFT_BLUE);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.setTextDatum(MC_DATUM);
  M5.Display.drawString("-", button_width / 2, button_y + touch_button_height / 2);

  // BtnB領域（中央）- 緑色：X/Y切替 + 長押終了
  M5.Display.fillRect(button_width, button_y, button_width, touch_button_height, TFT_GREEN);
  M5.Display.setTextColor(TFT_BLACK);
  M5.Display.setTextSize(1);
  M5.Display.drawString("X/Y", button_width + button_width / 2, button_y + 8);
  M5.Display.drawString("Long:Exit", button_width + button_width / 2, button_y + 24);

  // BtnC領域（右）- 赤色：プラス
  M5.Display.fillRect(button_width * 2, button_y, button_width, touch_button_height, TFT_RED);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.setTextSize(2);
  M5.Display.drawString("+", button_width * 2 + button_width / 2, button_y + touch_button_height / 2);
}

// RandomMode用のタッチボタン領域を可視化する関数
// すべてのボタンを灰色（無効）で表示
void drawDisabledButtonAreas() {
  int screen_width = M5.Display.width();
  int screen_height = M5.Display.height();
  int button_width = screen_width / 3;
  int button_y = screen_height - touch_button_height;

  // BtnA領域（左）- グレー（無効）
  M5.Display.fillRect(0, button_y, button_width, touch_button_height, TFT_DARKGREY);

  // BtnB領域（中央）- グレー（無効）
  M5.Display.fillRect(button_width, button_y, button_width, touch_button_height, TFT_DARKGREY);

  // BtnC領域（右）- グレー（無効）
  M5.Display.fillRect(button_width * 2, button_y, button_width, touch_button_height, TFT_DARKGREY);
}

void drawRandomModeButtonAreas() {
  int screen_width = M5.Display.width();
  int screen_height = M5.Display.height();
  int button_width = screen_width / 3;
  int button_y = screen_height - touch_button_height;

  // BtnA領域（左）- グレー（無効）
  M5.Display.fillRect(0, button_y, button_width, touch_button_height, TFT_DARKGREY);

  // BtnB領域（中央）- グレー（無効）
  M5.Display.fillRect(button_width, button_y, button_width, touch_button_height, TFT_DARKGREY);

  // BtnC領域（右）- 赤色：STOP
  M5.Display.fillRect(button_width * 2, button_y, button_width, touch_button_height, TFT_RED);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.setTextSize(2);
  M5.Display.setTextDatum(MC_DATUM);
  M5.Display.drawString("STOP", button_width * 2 + button_width / 2, button_y + touch_button_height / 2);
}

// ============================================== End


// ------------------------------------------------------------------
// Arduinoフレームワークで一番最初に実行される関数の定義
// void setup()とvoid loop()は必ず必要です。
// void setup()は、最初に1回だけ実行します。
void setup() {
  auto cfg = M5.config();       // 設定用の情報を抽出
  cfg.serial_baudrate = 115200;
  M5.begin(cfg);                // M5Stackをcfgの設定で初期化
  M5.setTouchButtonHeight(touch_button_height); // タッチボタンの画面下部から設定
  M5.Log.setLogLevel(m5::log_target_display, ESP_LOG_NONE);    // M5Unifiedのログ初期化（画面には表示しない。)
  M5.Log.setLogLevel(m5::log_target_serial, ESP_LOG_INFO);     // M5Unifiedのログ初期化（シリアルモニターにESP_LOG_INFOのレベルのみ表示する)
  M5.Log.setEnableColor(m5::log_target_serial, false);         // M5Unifiedのログ初期化（ログをカラー化しない。）
  M5_LOGI("Hello World");                                      // logにHello Worldと表示
  SD.begin(GPIO_NUM_4, SPI, 25000000);                         // SDカードの初期化
  delay(2000);                                                 // SDカードの初期化を少し待ちます。
 
  system_config.loadConfig(SD, "");                            // SDカードから初期設定ファイルを読み込む
  if (M5.getBoard() == m5::board_t::board_M5Stack) {           // Core1かどうかの判断
    if (system_config.getServoInfo(AXIS_X)->pin == 22) {       // サーボのGPIOが22であるか確認（本当は21も確認してもいいかもしれないが省略）
      // M5Stack Coreの場合、Port.Aを使う場合は内部I2CをOffにする必要がある。バッテリー表示は不可。
      M5_LOGI("I2CRelease");              // ログに出力
      avatar.setBatteryIcon(false);       // avatarのバッテリーアイコンを表示しないモードに設定
      M5.In_I2C.release();                // I2Cを使わないように設定(IMUやIP5306との通信をしないようにします。)※設定しないとサーボの動きがおかしくなります。
      core_port_a = true;                 // Core1でポートAを使用しているフラグをtrueに設定
    }
  } else {
    avatar.setBatteryIcon(true);          // Core2以降の場合は、バッテリーアイコンを表示する。
  }
  // servoの初期化
  M5_LOGI("attach servo"); // ログへ出力
  // サーボの初期化を行います。（このとき、初期位置（正面）を向きます。）
  servo.begin(system_config.getServoInfo(AXIS_X)->pin, system_config.getServoInfo(AXIS_X)->start_degree,
              system_config.getServoInfo(AXIS_X)->offset,
              system_config.getServoInfo(AXIS_Y)->pin, system_config.getServoInfo(AXIS_Y)->start_degree,
              system_config.getServoInfo(AXIS_Y)->offset,
              (ServoType)system_config.getServoType());

  // 現在のサーボ位置を初期化
  current_servo_x = system_config.getServoInfo(AXIS_X)->start_degree;
  current_servo_y = system_config.getServoInfo(AXIS_Y)->start_degree;

  M5.Power.setExtOutput(!system_config.getUseTakaoBase());       // 設定ファイルのTakaoBaseがtrueの場合は、Groveポートの5V出力をONにする。

  M5_LOGI("ServoType: %d\n", system_config.getServoType());      // サーボのタイプをログに出力
  //USBSerial.println("HelloWorldUSBSerial");

  // タッチデバッグモードではavatarを無効化
  if (!show_touch_debug) {
    avatar.init();                   // avatarを初期化して実行開始します。(このときに顔が表示されます。)
    cps[0] = new ColorPalette();
    cps[0]->set(COLOR_PRIMARY, TFT_BLACK);
    cps[0]->set(COLOR_BACKGROUND, TFT_WHITE);
    avatar.setColorPalette(*cps[0]);
  } else {
    // タッチデバッグモード：画面をクリアして準備
    M5.Display.clear();
  }

  last_mouth_millis = millis();    // loop内で使用するのですが、処理を止めずにタイマーを実行するための変数です。一定時間で口を開くのとセリフを切り替えるのに利用します。

  // タッチボタン領域を可視化
  if (show_touch_debug) {
    displayFunctionStatus();
    drawTouchButtonAreas();
  }

  //moveRandom();
  //testServo();
}


// メインのloop処理。（必ず定義が必要。）
// 基本的にはずっと繰り返し実行されます。
// stack-chan-testerの場合は、ボタンを押して、各モードの関数が実行されると一時停止します。
void loop() {
  M5.update();  // M5Stackのボタン状態を更新します。

  // タッチデバッグモードでのボタン処理
  if (show_touch_debug) {
    char btn = getTouchedButton();
    static char last_btn = '\0';
    static uint32_t btn_press_time = 0;
    static bool long_press_handled = false;

    // デバッグログ：ボタン状態を常に出力
    static uint32_t last_log_time = 0;
    if (millis() - last_log_time > 100 && (btn != '\0' || last_btn != '\0')) {
      M5_LOGI("btn='%c' last_btn='%c' long_press_handled=%d", btn, last_btn, long_press_handled);
      last_log_time = millis();
    }

    // ボタンが新しく押された
    if (btn != '\0' && last_btn == '\0') {
      btn_press_time = millis();
      long_press_handled = false;
      M5_LOGI("Button %c touched (new press)", btn);
    }

    // ボタンA長押し処理（2秒以上押されている場合）
    if (btn == 'A' && last_btn == 'A' && !long_press_handled) {
      uint32_t hold_time = millis() - btn_press_time;
      if (hold_time >= 2000) {
        // 長押し：AdjustMode
        M5_LOGI("BtnA long press detected, entering AdjustMode");
        long_press_handled = true;
        adjustOffset();
        // adjustOffset終了後、状態をリセット
        last_btn = '\0';
        btn = '\0';
      }
    }

    // ボタンが離された
    if (btn == '\0' && last_btn != '\0') {
      uint32_t hold_time = millis() - btn_press_time;
      M5_LOGI("Button %c released after %d ms", last_btn, hold_time);

      if (last_btn == 'A' && !long_press_handled) {
        // ボタンA短押し：MoveTo90
        M5_LOGI("BtnA pressed (short) - executing MoveTo90");
        current_servo_x = system_config.getServoInfo(AXIS_X)->start_degree;
        current_servo_y = system_config.getServoInfo(AXIS_Y)->start_degree;
        M5_LOGI("Moving servo to X=%d Y=%d", current_servo_x, current_servo_y);
        active_function = "MoveTo90";
        displayFunctionStatus();
        drawDisabledButtonAreas();  // すべてのボタンを灰色に
        servo.moveXY(current_servo_x, current_servo_y, 2000);
        M5_LOGI("Servo move command sent");
        active_function = "";
        displayFunctionStatus();
      } else if (last_btn == 'B') {
        // ボタンB：ServoTest
        M5_LOGI("BtnB clicked");
        testServo();
      } else if (last_btn == 'C') {
        // ボタンC：RandomMode
        M5_LOGI("BtnC pressed");
        moveRandom();
      }
    }

    last_btn = btn;
  } else {
    // 通常モード（avatar有効時）
    if (M5.BtnA.pressedFor(2000)) {                // ボタンAを2秒長押しを検出したら。
      adjustOffset();                              // サーボのオフセットを調整するモードへ
    } else if (M5.BtnA.wasPressed()) {             // ボタンAが押された場合
      M5_LOGI("BtnA pressed");
      active_function = "MoveTo90";
      current_servo_x = system_config.getServoInfo(AXIS_X)->start_degree;
      current_servo_y = system_config.getServoInfo(AXIS_Y)->start_degree;
      servo.moveXY(current_servo_x, current_servo_y, 2000);  // サーボを初期位置へ変更
      active_function = "";
    }

    if (M5.BtnB.wasSingleClicked()) {               // ボタンBが1回クリックされたとき
      M5_LOGI("BtnB single clicked");
      testServo();                                  // サーボのテストを実行します。
    } else if (M5.BtnB.wasDoubleClicked()) {        // ボタンBをダブルクリックしたとき
      // Groveポートの出力を切り替えます。
      if (M5.Power.getExtOutput() == true) {
        M5.Power.setExtOutput(false);
        avatar.setSpeechText("ExtOutput Off");
      } else {
        M5.Power.setExtOutput(true);
        avatar.setSpeechText("ExtOutput On");
      }
      delay(2000);                  // 2秒待ちます。(吹き出しをしばらく表示させるため)
      avatar.setSpeechText("");     // 吹き出しの表示を消します。
    }
    if (M5.BtnC.pressedFor(5000)) {                                    // ボタンCを5秒長押しした場合(この処理はあまり使わないでしょう。)
      M5_LOGI("Will copy this sketch to filesystem");                  // ログへ出力
      if (saveSketchToFS( SD, SDU_APP_PATH, TFCARD_CS_PIN )) {         // SDUpdater用のbinファイルをSDカードに書き込みます。
        M5_LOGI("Copy Successful!");
      } else {
        M5_LOGI("Copy failed!");
      }
    } else if (M5.BtnC.wasPressed()) {     // ボタンCが押された場合
      M5_LOGI("BtnC pressed");
      //mumumuServo();                     // 左右に高速で首を振ります。（サーボが壊れるのであまり使わないでください。）コメントなので実行されません。
      moveRandom();                        // ランダムモードになります。
    }
  }

  if ((millis() - last_mouth_millis) > mouth_wait) {             // 口を開けるタイミングを待ちます。時間を図ってmouth_waitで設定した時間が経つと繰り返します。
    const char* l = lyrics[lyrics_idx++ % lyrics_size];          // セリフを取り出します。
    avatar.setSpeechText(l);                                     // 吹き出しにセリフを表示します。
    avatar.setMouthOpenRatio(0.7);                               // アバターの口を70%開きます。(70%=0.7)
    delay(200);                                                  // 200ミリ秒口を開いたまま
    avatar.setMouthOpenRatio(0.0);                               // 口を閉じます。(0%=0.0)
    last_mouth_millis = millis();                                // 実行時間を更新。（この時点からまたmouth_wait分待ちます。）
    if (!core_port_a) {                                                              // Core1でポートA「以外」のとき（!はnot）
      avatar.setBatteryStatus(M5.Power.isCharging(), M5.Power.getBatteryLevel());    // バッテリー表示を更新します。
    }
  }

}
