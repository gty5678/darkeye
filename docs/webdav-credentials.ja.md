# WebDAVシステム証明書 { #webdav }

C++版は,Python `keyring`版のデータに沿って,システムバックエンド保存証明書を使用し,約定する:

- service: `darkeye/webdav/<profile>`,profile 首尾空白を削除し,空值は `default`を使用します。
- アカウント/ユーザー名属性: `credentials`に固定された.
- secret: `username`と `password`を含む JSON;ユーザ名は先端空白を削除し,パスワードが元のままでします。

| プラットフォーム | 背面 | 建設・運用要求 |
| --- | --- | --- |
| Windows | Credential Manager | リンクシステム Advapi32;UTF-16LEに書き込み,古いC++ UTF-8データを読み取ります |
| macOS | Keychain，generic password | リンクシステム Security、CoreFoundation; システムに鍵串のアクセス権限が要求される可能性があります |


macOSは Pythonのデフォルト Keychain のバックエンドと同じ查询フィールドを使用し,そのバックエンドが保存した証明書を読み取ることができます.

テスト対象は`darkeye_webdav_credential_tests`です. ランダムなテストプロフィールを使用し,実際の WebDAV証明書を使わずにテスト後に削除します。 Windows のデフォルト実行システム アクセスと Python/旧 C++ のコードの兼容性テスト; MacOS がデスクトップセッションで `DARKEYE_TEST_SYSTEM_KEYRING=1` を設定した後に実行システム アクセステストを行います.
