# Lemonade Manager

用 C 和 [LVGL](https://lvgl.io) 寫的小工具，列出區域網路中所有的 [Lemonade](https://github.com/lemonade-sdk/lemonade) 伺服器，支援 Windows 和 Linux。

![Lemonade Manager 儀表板：左側是伺服器清單，右側是用量、推論速度和已載入的模型](docs/dashboard.png)

*畫面使用測試用的模擬伺服器。*

## 使用手冊

[PDF 版](docs/lemonade-manager-manual.pdf)可直接在 GitHub 閱讀；HTML 版（`docs/lemonade-manager-manual.html`）下載後用瀏覽器開啟，不需要網路。

## 下載

從 [Releases](https://github.com/marktsai0316/lemonade-manager/releases) 下載，解壓縮後就能執行，不需要安裝。

- **Windows 10/11（64 位元）**：執行 `lemonade_manager.exe`。程式沒有數位簽章，第一次執行時 Windows 可能會顯示警告。
- **Linux（x86-64，glibc 2.34 以上）**：先安裝 SDL2，再執行 `./lemonade_manager`。顯示中文需要中文字型。以 Ubuntu 為例：

```bash
sudo apt install libsdl2-2.0-0 fonts-noto-cjk libsecret-1-0
```

  `libsecret-1-0` 只用來儲存 API 金鑰，可以不裝。

## 介面

左側是伺服器清單，可依名稱或位址搜尋，並依連線狀態篩選；右側是所選伺服器的儀表板：

- **用量**：CPU、記憶體、GPU、NPU，以及最近 2 分鐘的走勢圖；達到 90% 時變成橘色
- **推論**：最近一次的生成速度與首字延遲、請求數
- **模型**：已載入的模型（類型、裝置、是否忙碌）和模型硬碟的剩餘空間
- **伺服器資訊**：版本、處理器、作業系統、API 網址

啟動後會自動選取一台連得上的伺服器，以本機優先。伺服器沒有提供的數值會顯示「伺服器未回報」。視窗較小時，儀表板會取代清單。

預設為深色模式，可切換成淺色，但設定不會保存。介面是繁體中文；系統沒有中文字型時改用英文。按鈕和輸入框可用 Tab 鍵切換，清單目前只能用滑鼠點選。

資料來自 `/v1/health`、`/v1/system-stats` 和 `/v1/stats`（每 2 秒），以及 `/v1/system-info`（約每分鐘），而且只查詢選取的伺服器。

## API 金鑰

伺服器設了 `LEMONADE_API_KEY` 時，儀表板會要求輸入金鑰，可用「貼上」按鈕或 Ctrl+V。

- **預設不儲存**：金鑰只放在記憶體，選擇其他伺服器、伺服器離線或關閉程式後就會忘記。
- **勾選「記住金鑰」**：伺服器接受金鑰後，才會存進系統的加密儲存區：Windows 是認證管理員，Linux 是桌面的金鑰圈（GNOME Keyring 或 KWallet）。程式不會把金鑰寫進自己的檔案或紀錄。
- **何時送出**：只有伺服器要求金鑰，而且位址和主機名稱都與儲存時相同，才會自動送出。
- **刪除**：按「伺服器資訊」裡的「清除」，或在 Windows 認證管理員、Linux 的「密碼和金鑰」刪除 `LemonadeManager:` 開頭的項目。
- **Linux 沒有金鑰圈時**：例如沒有桌面的主機或 WSL，不會顯示「記住金鑰」，每次都要輸入。金鑰圈鎖住時，桌面會要求解鎖，期間程式會暫停回應。

請注意：

- 連線是未加密的 HTTP，同網路的人可能看得到金鑰，請只在信任的網路使用。
- 廣播沒有驗證，位址和名稱都可能被偽造，名稱檢查只能防止送錯，擋不住刻意的攻擊。輸入前請先確認位址。
- 以你的帳號執行的其他程式，也能讀取認證管理員或已解鎖的金鑰圈中的金鑰。

## 運作方式

Lemonade 每 2 秒在 UDP 13305 廣播自己的主機名稱和連接埠。程式監聽廣播，並嘗試 TCP 連線：

| 狀態 | 意思 |
|---|---|
| Reachable | 連得上 |
| No connection | 收到廣播但連不上，通常是主機設成只接受本機連線，或被防火牆擋住 |
| Checking | 正在檢查 |

超過 10 秒沒收到廣播，伺服器就會從清單移除。本機的伺服器標示為 `this PC`，不論有幾張網路卡都只列一次。

## Windows

需要 Visual Studio 2022（含 C++ 桌面開發）和 CMake。在「Developer PowerShell for VS 2022」執行：

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release
.\build\Release\lemonade_manager.exe
```

## Linux

介面使用 SDL2。以 Ubuntu 為例：

```bash
sudo apt install build-essential cmake libsdl2-dev
cmake -S . -B build
cmake --build build --parallel
ctest --test-dir build
./build/lemonade_manager
```

中文介面需要中文字型，沒有的話會顯示英文，中文的伺服器名稱也會變成方框：

```bash
sudo apt install fonts-noto-cjk
```

也可以直接執行 `./build-linux.sh`，它會編譯、測試並產生 SBOM，輸出放在 `~/.cache/lemonade-manager/build`。

第一次設定會下載約 112 MB 的 LVGL 原始碼，並檢查 SHA-256。

## 只用文字模式

不需要 LVGL 和 SDL2：

```bash
cmake -S . -B build-core -DBUILD_GUI=OFF
cmake --build build-core --config Release
```

執行 `scan_cli 10` 會掃描 10 秒後列出結果。

## 沒有伺服器也能試

```bash
python tools/fake_servers.py
```

它會在本機模擬三台伺服器，不會送封包到網路上。其中 gpu-workstation 的測試金鑰是 `demo-key`。

## SBOM

完整建置時會產生 `build/sbom.cdx.json`（CycloneDX 1.5），列出：

- LVGL 的版本、授權和下載雜湊值
- LVGL 內含且這次有用到的字型和程式碼
- 平台的程式庫：Windows 的 Visual C++ 執行階段（已編入程式），或 Linux 的 SDL2（要另外安裝）和 libsecret（選用）

系統本身的 DLL、Linux 的 C 程式庫和中文字型不在清單中。

## 限制

- 只在 Windows 10 和 WSL 的 Ubuntu 26.04 上測試過，尚未在一般的 Linux 桌面或其他發行版驗證。金鑰圈只用 GNOME Keyring 測試過，還沒試過 KWallet 和解鎖視窗。
- 找不到其他網段或 VLAN 的伺服器，也找不到關閉廣播（`broadcast=false`）的伺服器。
- 接收端的防火牆要允許 UDP 13305 傳入。
- WSL2 預設使用 NAT，通常收不到區域網路上其他電腦的廣播。
- 遠端主機有多個位址時，可能會列出多次。
- 最多列出 64 台。
- 中文使用系統字型：Windows 是微軟正黑體；Linux 需要 Noto Sans CJK 或文泉驛正黑，Ubuntu 可執行 `sudo apt install fonts-noto-cjk`。

## 檔案

| 檔案 | 用途 |
|---|---|
| `src/scanner.c` | 掃描核心，不依賴 LVGL |
| `src/info.c` | 查詢版本、模型、效能與硬體 |
| `src/keystore.c` | 儲存 API 金鑰（Windows 認證管理員、Linux 金鑰圈） |
| `src/json.c`、`src/net.c` | 共用的 JSON 解析與連線功能 |
| `src/ui.c` | LVGL 介面 |
| `src/platform.c` | 視窗、剪貼簿和開啟網址：Windows 用 Win32，Linux 用 SDL2 |
| `src/main.c` | 程式進入點 |
| `src/scan_cli.c` | 文字模式 |
| `tests/` | 解析、連線與金鑰測試 |
| `sbom.cdx.json.in` | SBOM 範本 |
| `THIRD-PARTY-NOTICES.txt` | 第三方元件的授權全文 |
| `docs/dashboard.png` | README 和手冊的畫面截圖 |
| `docs/manual/` | 使用手冊的原稿和圖片，修改後執行 `python tools/build_manual.py` 產生 HTML 和 PDF |

## 授權

本專案採用 [MIT 授權](LICENSE)。使用到的第三方元件各有自己的授權，全文見 [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt)。
