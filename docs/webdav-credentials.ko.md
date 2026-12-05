# WebDAV 시스템 인증자 { #webdav }

C++ 버전은 시스템 뒷면으로 저장된 자격증을 사용하여 Python `keyring` 버전의 데이터에 따라 합의합니다.

- service: `darkeye/webdav/<profile>`, profile 윗부분의 빈 공간을 제거하고 `default`를 사용한다.
- 계정 / 사용자 이름 속성: `credentials`로 고정되어 있습니다.
- 비밀: `username`와 `password`의 JSON를 포함하고, 사용자 이름을 제거하여 암호가 그대로 유지됩니다.

| 플랫폼 | 뒷면 | 구축 및 운영 요구 사항 |
| --- | --- | --- |
| Windows | Credential Manager | 링크 시스템 Advapi32; UTF-16LE로 작성하고 오래된 C++ UTF-8 데이터를 읽습니다. |
| macOS | Keychain，generic password | 링크 시스템 보안, 코어Foundation; 시스템에서 키줄에 대한 접근 권한을 요구할 수 있습니다. |


macOS는 Python의 기본 Keychain 뒷면과 동일한 쿼리 필드를 사용하여 그 뒷면에 저장된 자격증을 읽을 수 있습니다.

테스트 목표는 `darkeye_webdav_credential_tests`이다. 랜덤 테스트 프로필을 사용하여 실제 WebDAV 자격증을 사용하지 않고 테스트 후 삭제합니다. Windows 기본 실행 시스템 액세스 및 Python/옛 C++ 코딩 호환성 테스트; macOS은 데스크톱 세션에서 `DARKEYE_TEST_SYSTEM_KEYRING=1`를 설정한 후에 시스템 액세스 테스트를 수행합니다.
