# FABLE GateOpener

한국어 · [English](README.en.md)

**오즈시스템 IoT 시리즈 2 · 늙은 인터폰을 Apple 홈으로**

기존 인터폰의 문 열림 버튼을 ESP32-S3와 HomeSpan으로 제어합니다. Apple 홈에서 잠금을 해제하면 인터폰에 짧은 릴레이 펄스를 보냅니다. 별도 도어 센서를 연결하면 실제 개폐 상태도 읽을 수 있습니다.

**In English:** ESP32-S3 firmware that adds Apple Home control to an existing intercom through a momentary door-release pulse.

## 해설서와 소스

[공식 해설서 PDF](https://oz-sys.co.kr/books/FABLE_GateOpener_%ED%95%B4%EC%84%A4%EC%84%9C.pdf)를 읽으면서 관련 구현을 찾아볼 수 있습니다.

| 해설서의 주제 | 관련 소스 |
| --- | --- |
| HomeKit 잠금 상태와 릴레이 펄스 | [hap_lock.cpp](FABLE_GateOpener/hap_lock.cpp) |
| Wi-Fi 초기 설정과 캡티브 포털 | [wifi_portal.cpp](FABLE_GateOpener/wifi_portal.cpp) |
| 웹 콘솔과 이벤트 로그 | [web_console.cpp](FABLE_GateOpener/web_console.cpp), [log_ring.cpp](FABLE_GateOpener/log_ring.cpp) |

Arduino IDE에서 [FABLE_GateOpener.ino](FABLE_GateOpener/FABLE_GateOpener.ino)를 여세요. 보드 설정, 라이브러리, 핀 배치와 첫 부팅 절차는 [펌웨어 상세 README](FABLE_GateOpener/README.md)에 있습니다.

펌웨어 라이선스는 [CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/)입니다.
