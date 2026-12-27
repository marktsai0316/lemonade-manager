# Lemonade Manager 支援 Ollama：問題與設計紀錄

狀態：**設計階段，尚未寫程式**（2026-12-27）。Ollama 的資訊依當天 `main` 分支的文件和原始碼整理，還沒用實際的 Ollama 測試。

## 可以支援 Ollama 嗎？

可以，但目前的版本（v0.2.0）只認得 Lemonade。Ollama 也有 HTTP API，只是提供的資訊比較少：

| 項目 | Lemonade | Ollama |
|---|---|---|
| 預設連接埠 | 13305 | 11434 |
| 自動發現 | UDP 廣播 | 沒有廣播，要主動連線尋找 |
| 主機名稱 | 有 | 沒有 |
| 版本 | 有 | `/api/version` |
| 已載入的模型 | 有 | `/api/ps`，含顯示記憶體用量 |
| 已安裝的模型 | 有，Manager 目前沒有顯示 | `/api/tags` |
| CPU、GPU、記憶體使用率 | 有 | 沒有 |
| 生成速度 | 有 | 只附在每次請求的回應裡，Manager 看不到別人的請求 |
| API 金鑰 | 可設定 | 本機伺服器沒有內建，要靠反向代理 |

另一個方向是 **Lemonade 伺服器支援 Ollama 的 API**：這已經有了，支援 Ollama 的程式通常可以改連 Lemonade。

## 模擬畫面

圖中的主機、模型和數字都是虛構的。

![Ollama 儀表板模擬圖](ollama-dashboard-mock.png)

## 畫面設計

**左側清單**

- 和 Lemonade 列在一起，位址後面標示「• Ollama」，本機再加上「• 本機」。
- 底部新增「掃描 Ollama」按鈕和上次掃描的結果。
- 離線時顯示「無法連線」，保留到程式關閉。Lemonade 則維持沒有廣播 10 秒後移除。

**右側儀表板**

| 現有區塊 | Ollama 的畫面 |
|---|---|
| CPU、記憶體、GPU、NPU、使用率圖表 | 隱藏 |
| 生成速度、首字延遲、請求數、模型硬碟 | 換成已載入模型數、顯示記憶體、已安裝模型數 |
| 已載入的模型 | 保留，加上記憶體、GPU 比例和卸載時間 |
| （沒有） | 新增已安裝的模型 |
| 處理器、作業系統、API 金鑰 | 隱藏 |
| API 網址、首次發現、最後出現 | 保留，網址為 `http://IP:11434/v1` |
| 「開啟網頁介面」 | 隱藏，因為 Ollama 的首頁只有一行文字 |

Ollama 沒有提供的項目直接隱藏，不標示「不提供」，避免一大片空白卡片。

## 欄位來源

| 畫面 | API 欄位 |
|---|---|
| 版本 | `/api/version` 的 `version` |
| 參數量、量化 | `details.parameter_size`、`details.quantization_level` |
| 模型記憶體 | `/api/ps` 的 `size` |
| 顯示記憶體、GPU 比例 | `/api/ps` 的 `size_vram`、`size_vram ÷ size` |
| 卸載時間 | `/api/ps` 的 `expires_at` |
| 已安裝模型 | `/api/tags` 的 `name`、`size` |

- 顯示記憶體只計算 Ollama 已載入的模型，不是整張顯示卡的用量。
- 兩台電腦的時鐘不同步時，卸載時間會不準。

## 如何尋找 Ollama

| 方式 | 優點 | 缺點 |
|---|---|---|
| **自動檢查本機，按按鈕才掃描區域網路**（建議） | 不用輸入位址，由使用者決定何時掃描 | 公司的資安系統仍可能發出警告 |
| 只檢查本機 | 最簡單 | 看不到其他電腦 |
| 手動輸入 IP | 不需要掃描 | 要自己知道位址 |

- 掃描範圍是同網段的 254 個位址，只連 11434 埠。
- 不自動掃描，因為可能被當成攻擊。

## 其他電腦的 Ollama 要先開放連線

Ollama 預設只接受本機連線（`127.0.0.1:11434`）。要從其他電腦看到它，那台主機必須：

1. 設定環境變數 `OLLAMA_HOST=0.0.0.0:11434`，再重新啟動 Ollama。
2. 在防火牆允許 TCP 11434 傳入。

它沒有內建金鑰，連得到的人都能使用、下載或刪除模型，所以只適合信任的區域網路。

## 已知問題

- **名稱重複**：每台都叫「Ollama」，只能靠 IP 分辨。之後可以考慮自訂名稱。
- **留白較多**：模型少時清單會空一大塊，實作時改成依內容調整高度。
- **可能認錯**：Lemonade 可以改用 11434 埠並提供 Ollama 相容 API，掃描時可能被當成 Ollama。確認方法要實測，例如先查 `/v1/health`。

## 程式需要的修改

- `src/scanner.c`、`.h`：伺服器加上種類；新增主動尋找；Ollama 不套用 10 秒移除的規則。
- `src/info.c`、`.h`：依種類查詢不同的路徑，並解析新欄位。目前最多保留 8 個模型，已安裝的模型需要更高的上限。
- `src/ui.c`：依種類切換儀表板內容，新增掃描按鈕。
- `tools/fake_servers.py`、`tests/`：新增模擬的 Ollama 和測試。
- 發佈前要用實際的 Ollama 驗證，並更新 README 和使用者手冊。

## 第一版不做

- 載入、卸載、下載或刪除模型
- 需要金鑰的反向代理、HTTPS
- 11434 以外的連接埠
- 記住掃描結果

## 待決定

1. 用哪種方式尋找 Ollama？建議自動檢查本機，按按鈕才掃描。
2. 是否照模擬圖開始實作？

## 參考資料

- [Ollama API 文件](https://github.com/ollama/ollama/blob/main/docs/api.md)
- [Ollama 常見問題](https://github.com/ollama/ollama/blob/main/docs/faq.mdx)
- [Lemonade 的 Ollama 相容 API](https://lemonade-server.ai/docs/api/ollama/)
