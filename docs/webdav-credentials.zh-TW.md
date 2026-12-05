# WebDAV 系統憑據 { #webdav }

C++ 版本使用系統後端儲存憑據，沿用 Python `keyring` 版本的資料約定：

- service：`darkeye/webdav/<profile>`，profile 去除首尾空白，空值使用 `default`。
- account / username 屬性：固定為 `credentials`。
- secret：包含 `username` 和 `password` 的 JSON；使用者名稱去除首尾空白，密碼保持原樣。

| 平臺 | 後端 | 構建及執行要求 |
| --- | --- | --- |
| Windows | Credential Manager | 連結系統 Advapi32；寫入 UTF-16LE，同時讀取舊 C++ UTF-8 資料 |
| macOS | Keychain，generic password | 連結系統 Security、CoreFoundation；系統可能要求授予鑰匙串訪問許可權 |


macOS 使用與 Python 預設 Keychain 後端相同的查詢欄位，可讀取該後端儲存的憑據。Python 配置的第三方後端不在此相容範圍內。

測試目標為 `darkeye_webdav_credential_tests`。使用隨機測試 profile 並在測試後清除，不使用真實 WebDAV 憑據。Windows 預設執行系統存取及 Python/舊 C++ 編碼相容測試；macOS 在桌面會話中設定 `DARKEYE_TEST_SYSTEM_KEYRING=1` 後執行系統存取測試。
