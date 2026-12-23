# Third-party notices

Platformoryta 라이브러리 (배포 패키지의 `lib/` · `bin/` · `include/`) 에는 서드파티 코드가 들어 있지 않다.
라이브러리가 링크하는 것은 C++ 표준 라이브러리, Axiontela (별도 패키지 — 자체 라이선스 · 고지 파일), 운영체제 시스템 라이브러리뿐이다.

빌드 · 테스트에만 쓰는 코드 (배포 패키지에 포함되지 않음):

| 구성 요소 | 위치 | 라이선스 | 용도 |
|---|---|---|---|
| doctest 2.4.x | `tests/third_party/doctest/` | MIT (`tests/third_party/doctest/LICENSE.txt`) | 단위 · 통합 · 플랫폼 테스트 |

실행 시 선택적으로 실행하는 외부 프로그램 (링크하지 않음 — Linux 데스크톱 모듈이 있으면 쓰고, 없으면 Unavailable):
zenity · kdialog (다이얼로그), wl-clipboard · xclip · xsel (클립보드), xdg-utils · gio · gdbus · notify-send · 터미널 에뮬레이터 (시스템 연동).
