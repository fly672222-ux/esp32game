# ESP32 雙遊戲機

ESP32 NodeMCU-32S、MSP4031（ST7796S）4 吋 SPI 螢幕、兩軸搖桿、三個按鈕和無源蜂鳴器的範例。螢幕觸控不接；I²C OLED 腳位保留供未來擴充。

## 操作

開機選單按 **B** 切換太空射擊和貪食蛇，按 **C** 開始。遊戲結束後按 C 重玩，或按 B 回選單；遊戲中按 C 可暫停與繼續。

### 太空射擊

| 操作 | 功能 |
|---|---|
| 搖桿 | 移動飛船；開機時放在中央以校準 |
| A | 按住連續射擊 |
| B 或按下搖桿 | 短暫加速衝刺，之後有冷卻時間 |
| C | 開始、暫停、繼續；遊戲結束後重新開始 |

擊中敵機可得分，碰撞會損失一條生命。右上方 `DASH READY/WAIT` 表示衝刺狀態。搖桿模組安裝方向不同時，X／Y 方向可能相反；可調整模組安裝方向，或在 `src/main.cpp` 的移動計算中反轉相應軸。

### 貪食蛇

搖桿控制方向，吃到紅色食物加分並變長；碰到邊界或自己的身體就結束。按 C 暫停或繼續。蛇不接受直接反向；食物填滿整個畫面時獲勝。

## 接線

**先看 [完整接線圖](docs/wiring.md)。** 以下為 GPIO 摘要：

| 裝置 | 腳位 |
|---|---|
| TFT CS／RST／RS(DC) | GPIO14／GPIO22／GPIO21 |
| TFT MOSI／SCK／MISO | GPIO23／GPIO18／GPIO19（MISO 選接） |
| 搖桿 VRx／VRy／SW | GPIO34／GPIO35／GPIO25 |
| 按鈕 A／B／C | GPIO26／GPIO27／GPIO33 |
| 無源蜂鳴器驅動 | GPIO13 |
| OLED 預留 SDA／SCL | GPIO32／GPIO17 |

TFT 模組接 5V，搖桿及預留 OLED 接 3.3V，所有裝置共地；蜂鳴器透過電晶體驅動。請依圖核對元件極性和模組版本。

## Windows 安裝與燒錄

1. 安裝 [Python 3](https://www.python.org/downloads/windows/)，安裝時勾選加入 PATH。開啟命令提示字元，執行：

   ```bat
   py -m pip install -U platformio
   ```

2. 將專案下載並解壓縮，用可傳資料的 USB 線接上 NodeMCU-32S。如電腦看不到序列埠，依板上 USB 轉序列晶片安裝對應驅動；可在 Windows 裝置管理員查看 COM 埠。
3. 雙擊 `flash.bat`，輸入例如 `COM3`，或直接按 Enter 讓 PlatformIO 自動偵測。首次執行會下載本專案指定版本的 ESP32 平台與 TFT_eSPI 函式庫，需要網路。
4. 顯示 `Upload complete` 後，必要時按一下板上的 EN／RESET。開機期間保持搖桿置中。

也可在專案根目錄執行 `py -m platformio run -e nodemcu-32s -t upload --upload-port COM3`，將 COM3 換成實際埠號。此程序會先編譯再透過 USB 燒錄，不需要預先提供 `.bin`。使用者資料與其他 Flash 分割區不會由批次檔主動執行全片清除。

## 常見問題

- **找不到 COM 埠或連線逾時：**確認資料線、驅動及正確埠號，關閉其他佔用序列埠的程式；部分板子需要在開始連線時按住 BOOT，連線後放開。
- **背光亮但畫面空白：**核對模組確實是 ST7796S、SPI 腳位和 GND；本專案使用 LCDWIKI MSP4031 的 14P 接口。不同廠商的同型控制器模組，腳位和初始化可能不同。
- **方向不對或自行移動：**開機時將搖桿放中央；確認搖桿使用 3.3V 供電及共地。
- **沒有聲音：**確認是無源蜂鳴器及電晶體腳位，蜂鳴器供電應符合其額定值。

## 專案檔案

- `src/main.cpp`：遊戲與控制程式。
- `platformio.ini`：指定 ESP32 板型、平台、TFT_eSPI 版本與螢幕腳位。
- `docs/wiring.md`：完整接線圖。
- `flash.bat`：Windows 編譯及燒錄批次檔。

程式與接線依所列硬體設計，實際畫面、供電及操作仍需在手上的板子與螢幕上確認。
