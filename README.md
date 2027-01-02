# m5-s-link

M5StickS3 を **S-LiNK 2.0 デバイス**にするファームウェアです。
これを入れた M5StickS3 は、USB でつなぐと MIDI 機器「M5StickS3 S-LiNK」として見え、S-LiNK 2.0 に対応したアプリから、ボタン、加速度・角速度のセンサー、電池の電圧、Grove 端子（G9・G10）を使えるようになります。

> **M5StickS3 の実機で、本体の機能を確かめました（2026-12-31）。**
> MIDI 機器として認識され、ブラウザ（Web MIDI）から接続して、ボタン・センサー・Grove 端子を使えます。
> Mac、Chromebook、iPad（ブラウザは Scrub）で確かめています（[確認の状況](#確認の状況)）。
> ビルド済みのファームウェアは、[Releases](https://github.com/s-link/m5-s-link/releases) にあります。書きこみ方は、下の「ビルド済みのファームウェアを書きこむ」を見てください。

- 準拠する規格: [S-LiNK 2.0 規格書・機能表](https://github.com/s-link/s-link-spec) 文書の版 0.6（`version_minor` 2、`function_table_revision` 1）
- 機種の識別子（`model_id`）: `education.s-link.m5-s-link.sticks3`
- ファームウェアの版: 0.1.0

このプロジェクトは M5Stack の公認ではありません。M5Stack、M5StickS3 は M5Stack Technology Co., Ltd. の商標です。

## 対応する機種

| 機種 | 対応 |
|---|---|
| M5StickS3（ESP32-S3） | ○ |
| M5StickC、M5StickC Plus、M5StickC Plus2 | × |

M5StickC・Plus・Plus2 は、USB をシリアル変換のチップで受けているので、USB-MIDI 機器にはなれません。このファームウェアは、USB を本体のチップ（ESP32-S3）で直接受ける M5StickS3 だけが対象です。

## 使えるもの（チャンネルの一覧）

| port | 名前（`PORT_NAME`） | 機能 | 向き | 値 |
|---|---|---|---|---|
| 0 | G9 | `ANALOG_IN` | 入力 | A/D 値。12 bit、基準 3300 mV |
| 0 | G9 | `DIGITAL_IN` | 入力 | 0 / 1（プルなし） |
| 0 | G9 | `DIGITAL_IN_PU` | 入力 | 0 / 1（内蔵プルアップ） |
| 0 | G9 | `LEVEL` | 出力 | 0〜100 %（0.01 % きざみ。PWM 1 kHz） |
| 0 | G9 | `SERVO` | 出力 | 0〜180 度（0.1 度きざみ。パルス幅 500〜2500 µs） |
| 1 | G10 | G9 と同じ 5 つ | | |
| 2 | ボタンA | `BUTTON` | 入力 | 0 = 離している、1 = 押している |
| 3 | ボタンB | `BUTTON` | 入力 | 同上 |
| 4 | 加速度 | `ACCEL` | 入力 | x / y / z。0.001 m/s² きざみ |
| 5 | 角速度 | `GYRO` | 入力 | x / y / z。0.01 度/秒きざみ |
| 6 | 電池の電圧 | `VOLT` | 入力 | 0.001 V きざみ |

- G9 と G10 は、本体下の Grove 端子（HY2.0-4P）の信号線です。黄色の線が G9、白の線が G10 です。端子の電源は 5 V ですが、**信号線は 3.3 V** です。5 V の信号を入れないでください。
- `ANALOG_IN` は、校正ずみの電圧を「12 bit・基準 3300 mV」の A/D 値に直して返します。ESP32-S3 の A/D は 3.1 V 付近で頭打ちになるので、上端の値（4095）までは届きません。
- **サーボの電源は、本体とは別に用意してください。** Grove 端子の 5 V からサーボ（FT90B）に給電すると、サーボの動きが途切れ、本体が再起動しました。サーボの電源を別に取ると、正しく動きます（GND は本体とつなぎます）。
- G9 と G10 の出力は、たがいに独立です。片方を `LEVEL`、もう片方を `SERVO` にしても、周波数が混ざらないように、PWM のタイマーを端子ごとに分けています。
- 同じ端子を、入力と出力に同時には使えません。出力にした端子を読むには、先に `PORT_RELEASE` で解放します（規格書 箇条 7）。
- ホストからのリクエストが 2 秒とだえると、出力にしている端子を解放します（規格書 箇条 8）。USB が切れたとき・休止したときも解放します。
- `DIGITAL_IN_PU` には、`CHANNEL_ELECTRICAL` で開放時電圧 3300 mV・等価抵抗 45 kΩ（ESP32-S3 の内蔵プルアップの代表値）を返します。

### 実装しているコマンド

`HELLO`、`MODEL_ID`、`DEVICE_ID`、`FIRMWARE_VERSION`、`CAPABILITY`、`CHANNEL_STATUS`、`CHANNEL_ELECTRICAL`、`PORT_NAME`、`KEEPALIVE`、`READ`、`WRITE`、`PORT_RELEASE` と、応答の `ACK`、`ERROR`。

実装していないもの:

- 入力値の変化通知（`INPUT_SUBSCRIBE`、`INPUT_UNSUBSCRIBE`、`INPUT_EVENT`）。リクエストには `ERROR(UNSUPPORTED_COMMAND)` を返します。
- `PENDING`。すべてのリクエストに 100 ms 以内で応答する前提です。

`device_id` は、チップに固有の番号（MAC アドレス）を 16 進数 12 文字にしたものです。

### 画面

「S-LiNK 2.0」の下に、通信の状態（USB 未接続 / USB 接続（待機中）/ 通信中）、G9・G10 の状態（入力 / 出力）、`device_id`、ファームウェアの版を表示します。

## ビルド済みのファームウェアを書きこむ

[Releases](https://github.com/s-link/m5-s-link/releases) から `m5-s-link-sticks3-v0.1.0.bin` を取ります。ブートローダーなども 1 つにまとめたファイルで、フラッシュの先頭（0x0）に書きこみます。

書きこみには [esptool](https://docs.espressif.com/projects/esptool/) を使います。

```sh
python3 -m pip install esptool
python3 -m esptool --chip esp32s3 write_flash 0x0 m5-s-link-sticks3-v0.1.0.bin
```

書きこむ前に、本体をダウンロードモードにします（下の「ビルドと書きこみ」の手順 1・2）。書きこみが終わったら、電源ボタンを 1 回押して再起動します。
ポートが自動で見つからないときは、`--port` で指定します（macOS の例: `--port /dev/cu.usbmodem13101`）。

> 配っているファイルそのものを実機に書きこむ確認は、まだ行っていません。実機で確かめたのは、同じソースから手元でビルドして書きこんだものです。

## ビルドと書きこみ

[PlatformIO](https://platformio.org/) を使います。

```sh
pip install platformio
pio run              # ビルド
pio run -t upload    # 書きこみ
```

書きこむ前に、本体を**ダウンロードモード**にします。

1. USB ケーブルでパソコンにつなぎます。
2. 側面の電源ボタンを、内部の緑の LED が点滅するまで（約 2 秒）押しつづけ、離します。
3. `pio run -t upload` を実行します。
4. 書きこみが終わったら、電源ボタンを 1 回押して再起動します。

このファームウェアは、USB を MIDI 機器としてだけ使い、シリアルポートを出しません。そのため、書きなおすときも、毎回ダウンロードモードにする必要があります。

### 元に戻す

同じ手順でダウンロードモードにし、ほかのファームウェア（M5Burner の出荷時ファームウェアなど）を書きこみます。

## 確認の状況

| 確かめたこと | 方法 | 結果 |
|---|---|---|
| 規格のテストベクタ（19 ステップ）と 1 byte も違わない | 模擬環境 | ○ |
| M5StickS3 の構成での応答（受信、エラーの判定順、読み書き、通信途絶） | 模擬環境 | ○ |
| ホスト側ライブラリ [s-link-js](https://github.com/s-link/s-link-js) から、探索・一覧・読み書きができる | 模擬環境 | ○ |
| ホスト側ライブラリ [s-link-py](https://github.com/s-link/s-link-py) から、同じことができる | 模擬環境 | ○ |
| G9 と G10 の PWM が、別々のタイマーに割り当たっている（画面のバックライトとも重ならない） | 割り当ての表をパソコンでコンパイルして照合 | ○ |
| 実機用のファームウェアがビルドできる | PlatformIO | ○ |
| パソコンに MIDI 機器として認識される | 実機 | ○ |
| ブラウザ（Chrome、Web MIDI）から接続して、値を読める | 実機 | ○ |
| ボタン、加速度、角速度、電池の電圧が読める | 実機 | ○ |
| G9・G10 の入力と出力（PWM、サーボ） | 実機 | ○（サーボは、電源を別に取ったとき） |
| G9 と G10 を、違う出力（片方が PWM、片方がサーボ）で同時に使える | 実機 | ○ |
| 画面の表示 | 実機 | ○ |
| Chromebook のブラウザ（Web MIDI）から使える | 実機 | ○ |
| iPad のブラウザ（Web MIDI に対応した Scrub）から使える | 実機 | ○ |

模擬環境は、プロトコルの処理（`lib/slink`）とチャンネルの定義（`lib/board`）について、実機と同じソースコードをパソコンでコンパイルして動かします。USB-MIDI の経路と、端子・センサー・画面に触る部分（`src/`）は、模擬環境では動かしていません。`src/` のうち、PWM のチャンネルの割り当て（`src/pin_ledc.h`）だけは、パソコンでコンパイルして確かめています。

## 試験

```sh
python3 -m unittest
```

Python 3 と C++ のコンパイラー（`c++`。環境変数 `CXX` で変えられます）があれば動きます。pip は使いません。

| ファイル | 内容 |
|---|---|
| `tests/test_vectors.py` | 規格のテストベクタ（`tools/spec/test-vectors.json`）の全ステップを、例の機器の構成で流す |
| `tests/test_firmware.py` | M5StickS3 の構成で、規格書の記載と照合する |
| `tests/test_pin_ledc.py` | G9 と G10 の PWM（LEDC）のチャンネルが、別々のタイマーに割り当たっていることを確かめる |
| `tests/test_with_hosts.py` | 隣のフォルダの `s-link-js`・`s-link-py` をつないで動かす。無ければ飛ばす |

ホスト側ライブラリの場所は、環境変数 `SLINK_JS_DIR`・`SLINK_PY_DIR` で指定できます。`s-link-js` の試験には Node.js 20 以降が要ります。

`tools/spec/test-vectors.json` は、[s-link-spec](https://github.com/s-link/s-link-spec) の `S-LiNK2.0/test-vectors.json` の複製です。規格が変わったら、複製を入れかえて試験を流します。

## 構成

| 場所 | 内容 |
|---|---|
| `lib/slink/` | S-LiNK 2.0 のデバイス側のプロトコル処理。機種にも Arduino にも依存しない |
| `lib/board/` | M5StickS3 のチャンネル一覧と、値の換算。端子とセンサーの操作は `Hardware` に切り出してある |
| `src/main.cpp` | 実機の端子・センサー・画面（M5Unified、Arduino） |
| `src/pin_ledc.h` | G9・G10 の出力に使う PWM（LEDC）のチャンネルの割り当て |
| `src/usb_midi.cpp` | USB-MIDI 機器としての入出力（TinyUSB） |
| `tools/host/sim.cpp` | パソコンの上で動かす模擬環境 |
| `tools/host/pin_ledc_dump.cpp` | `src/pin_ledc.h` の割り当てを書き出す（試験用） |
| `tools/test_with_s-link-js.mjs` | `s-link-js` を模擬環境につなぐ |

ほかの機種に移すときは、`lib/slink` はそのまま使い、`lib/board` にあたる部分（`slink::Board` を継承したクラス）を書きます。

## まだ決めていないこと

- USB の Vendor ID / Product ID は、ESP32-S3 の Arduino 環境の既定の値のままです。配布する前に決めます。
- Hat 端子（本体上の 16 ピン）は、まだ使えません。
- スピーカー、マイク、赤外線は、機能表に合う機能が無いので、対応していません。

## ライセンス

Apache License 2.0 です。全文は `LICENSE` にあります。
