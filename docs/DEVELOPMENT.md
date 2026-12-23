# 開發說明

## 架構

```
應用程式 ──(TSF)── tip/ShunShouTip.dll ──(具名管道)── server/ShunShou.exe
                    只送按鍵、寫字                     選字引擎、候選窗、灰字、AI、學習、設定
```

| 資料夾 | 內容 |
|---|---|
| `engine/` | 選字引擎（C++17，不依賴 Windows，可在 Linux 直接測試） |
| `server/` | 背景程式：候選窗、灰字、AI、英文修正、學習、設定、試打視窗 |
| `tip/` | Windows 輸入法元件（TSF），x64 與 x86 各一份 |
| `common/` | 兩邊共用的通訊格式與鍵盤對照 |
| `installer/` | NSIS 安裝程式：`setup.nsi` 完整版、`update.nsi` 免管理員更新包、`try.nsi` 免安裝試打版 |
| `tests/` | 引擎測試、模擬輸入法宿主、假的 AI API |
| `tools/` | 詞庫與標點模型的訓練、評測工具 |
| `data/` | 補充詞、多音字、常見念法、英文字典 |

幾個設計重點：

- DLL 會載入每個應用程式，所以盡量小而簡單。所有判斷都在背景程式，背景程式可以單獨更新。
- `common/ipc.h` 的格式從第一版起沒有改過，所以新版背景程式可以搭配舊版 DLL。更新包就是靠這點做到不需要管理者權限。
- 英文修正（`server/english.cpp`）全部在背景程式完成：用系統快捷鍵觸發，以模擬按鍵和剪貼簿讀取、貼上，不使用鍵盤掛鉤。貼上前會重新選取並核對內容，不一致就不改。
- 兩份背景程式同時存在時，版本較新的會請較舊的存檔結束，再接手（`server/main.cpp`）。

## 編譯

在 Linux 上交叉編譯，需要 `g++-mingw-w64` 和 `nsis`：

```bash
sudo apt install g++-mingw-w64 nsis
./build.sh all        # 產生 out/ShunShou.exe、out/x64/ShunShouTip.dll、out/x86/ShunShouTip.dll

cd installer
export LC_ALL=C.UTF-8
makensis "-DOUT=/絕對路徑/setup.exe"  "-DMODEL=/絕對路徑/model.dat" setup.nsi
makensis "-DOUT=/絕對路徑/update.exe" "-DMODEL=/絕對路徑/model.dat" update.nsi
```

`model.dat` 是選字詞庫（約 68 MB），沒有放進儲存庫。可以從安裝後的資料夾取得，或照下面的方式重建。

## 測試

```bash
# 引擎：第三個參數是亂數壓力測試的次數
g++ -std=c++17 -O2 -g -fsanitize=address,undefined -o /tmp/t tests/test_composer.cpp engine/*.cpp
/tmp/t model.dat 300

# AI 提示詞與回應解析
g++ -std=c++17 -O1 -o /tmp/a tests/test_ai.cpp engine/*.cpp && /tmp/a model.dat
```

`tests/tsf_host.cpp` 是模擬的輸入法宿主，可以在 Wine 或 Windows 載入真正的 DLL，搭配背景程式做端對端測試。`tests/en_host.cpp` 會開一個真的編輯框，測試英文修正的整個流程，並模擬不同程式的脾氣。`tests/mock_api.py` 是假的 Claude／Gemini API，可以模擬限流、逾時、亂回等狀況。

## 英文字典

`data/enwords.bin` 只用來找出可能拼錯的字，附在請求裡提醒 AI 多看一眼，不會自己改字。改了 `data/enwords_extra.txt` 之後這樣重建：

```bash
npm pack dictionary-en dictionary-en-gb      # 解開後各有一個 package/ 資料夾
pip download symspellpy --no-deps            # 解開後取 frequency_dictionary_en_82_765.txt
python3 tools/enwords.py en_US資料夾 en_GB資料夾 frequency_dictionary_en_82_765.txt data/enwords_extra.txt data/enwords.bin
```

## 準確率評測

```bash
g++ -std=c++17 -O2 -o /tmp/bench tools/bench.cpp engine/*.cpp
/tmp/bench model.dat 測試句.tsv -f tone notone
```

測試句每行是「句子＋Tab＋音節代碼」，代碼的算法在 `tools/zhuyin.py`。

## 重建詞庫

1. `tools/clean_corpus.py`：把原始語料清成一行一句。
2. `tools/build_lexicon.py`、`tools/opengram_to_tw.py`：產生詞典與輔助統計。
3. `tools/build_all.sh`：斷詞、訓練語言模型、混合、加入遠距離搭配並縮小檔案。需要 [KenLM](https://github.com/kpu/kenlm) 的 `lmplz`。

語料來源與授權見 [installer/credits.txt](../installer/credits.txt)。
常見念法的對照表在 `data/altreads.txt`，標點判斷模型由 `tools/marktrain.cpp` 訓練。
