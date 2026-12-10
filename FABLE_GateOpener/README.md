# FABLE GateOpener

**Apple HomeKit Door Controller via Interphone Pulse**

오즈시스템 IoT 시리즈 #2 — ESP32-S3 + HomeSpan으로 만드는 HomeKit 인터폰 펄스 컨트롤러

---

## 시리즈

```
오즈시스템 IoT 시리즈
  #1 FABLE KEY        — iPhone BLE 근접 자동 도어락       (2026.04)
  #2 FABLE GateOpener — HomeKit 인터폰 펄스 컨트롤러       ← 본 프로젝트 (2026.05~)
```

## 빌드 환경

- **Arduino IDE 2.x** (또는 PlatformIO)
- **보드**: ESP32S3 Dev Module (N16R8 권장)
- **Flash**: 16MB
- **PSRAM**: OPI PSRAM
- **USB CDC On Boot**: Enabled
- **Partition Scheme**: Default 4MB with spiffs (16MB)

## 라이브러리 의존성

| 라이브러리 | 버전 | 용도 |
|-----------|------|------|
| HomeSpan | v2.1.8+ (PR #950 적용본) | Apple HAP 구현 |
| EMailSender | v3.0.13+ | Gmail SMTP 알림 |
| Adafruit NeoPixel | latest | 상태 표시 RGB LED |

## 파일 구조

```
FABLE_GateOpener.ino    — 메인 스케치 (setup/loop)

[설정 + 로그]
app_config.h/cpp        — 시스템 상수 + Settings(NVS 영속화)
app_log.h/cpp           — 로그 매크로 (LOGI/LOGE/LOGW/LOGD/LOGV)
log_ring.h/cpp          — 메모리 순환 로그 버퍼

[HomeKit]
hap_lock.h/cpp          — LockMechanism 8-state FSM
hap_contact.h           — ContactSensor (도어 개폐 노출)

[입출력 제어]
door_sensor.h/cpp       — 자석 reed 센서 입력
led_ctrl.h/cpp          — WS2812 RGB LED 9개 패턴
boot_button.h/cpp       — BOOT 버튼 멀티펑션
mail_notifier.h/cpp     — Gmail SMTP 알림 (별도 태스크)

[WiFi + Web]
wifi_config.h/cpp       — WiFi 자격증명 영속화
wifi_portal.h/cpp       — AP 모드 캡티브 포털
web_console.h/cpp       — STA 모드 5탭 SPA Web Console

[CLI + 시스템]
serial_cli.h/cpp        — CLI 명령 (시리얼 + 웹 공유)
sys_watchdog.h/cpp      — 진단형 와치독 + 부팅 사유 추적
```

## 첫 부팅 사용자 경험

1. 보드 전원 인가 → 자격증명 없음 감지
2. AP `GateOpener-XXXXXX` 띄움 (오픈 AP, MAC 끝 6자리)
3. iPhone WiFi 설정에서 해당 AP 선택 → 자동으로 캡티브 페이지 표시됨
4. 주변 WiFi 스캔 결과에서 가정 SSID 선택, PW 입력
5. 저장 → 자동 재부팅 → STA 모드 + HomeSpan 광고
6. iPhone 홈 앱 → 액세서리 추가 → Setup Code `466-37-726` 입력

## 운영 중 접근

| 인터페이스 | 접근 방법 |
|-----------|----------|
| Apple 홈 앱 | iPhone/iPad/Watch에서 자물쇠 아이콘 탭 |
| Web Console | `http://<디바이스 IP>:8080/` |
| Siri | "현관 열어" |
| 시리얼 CLI | USB-C 연결 후 115200 8N1, `help` |

## 핀 배치

| GPIO | 기능 |
|------|------|
| GPIO13 | RELAY_OUT (Active-HIGH, 인터폰 펄스) |
| GPIO12 | DOOR_SENSE (INPUT_PULLUP, 자석 reed) |
| GPIO48 | STATUS_LED (WS2812) |
| GPIO0  | BOOT 버튼 (수동 트리거 + 초기화) |

## 책

본 펌웨어를 해설하는 책: **"FABLE GateOpener — Apple 홈 통합 현관 도어"** (집필 중)

## 라이선스

CC BY-NC 4.0 (펌웨어 + 책 본문)

## 저자

우혁준 (오즈시스템 대표) · 30년차 임베디드 개발자
