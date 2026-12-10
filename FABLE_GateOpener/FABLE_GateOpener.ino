// =============================================================================
// FABLE_GateOpener.ino — 메인 스케치
//
//   FABLE GateOpener
//   Apple HomeKit Door Controller via Interphone Pulse
//
//   ─────────────────────────────────────────────────────────────────────
//   오즈시스템 IoT 시리즈 #2
//     #1 FABLE KEY        — iPhone BLE 근접 자동 도어락 (2026.04)
//     #2 FABLE GateOpener — HomeKit 인터폰 펄스 컨트롤러   ← 본 프로젝트
//
//   Author : 우혁준 / OZ-Systems
//   License: CC BY-NC 4.0
//   책     : "FABLE GateOpener — Apple 홈 통합 현관 도어"
//   ─────────────────────────────────────────────────────────────────────
//
//   [부팅 흐름]
//     1) 시리얼/Settings/WifiManager 로드
//     2) 자격증명 보유 여부에 따라 분기
//        - 있으면: STA 모드 + HomeSpan 시작 (정상 운영)
//        - 없으면: AP 모드 + Captive Portal (WiFi 초기 설정)
//     3) 각 모드별 loop()
//
//   [빌드 환경]
//     - Arduino IDE 2.x or PlatformIO
//     - ESP32-S3 보드: "ESP32S3 Dev Module"
//     - 라이브러리: HomeSpan v2.1.8 이상 (PR #950 적용본)
//                   EMailSender v3.0.13 이상
//                   Adafruit NeoPixel
//     - Partition Scheme: 16M Flash 권장
//     - PSRAM: OPI PSRAM
//     - USB CDC On Boot: Enabled
//
//   [첫 부팅 사용자 경험]
//     1. 보드 전원 인가 → 자격증명 없음 감지
//     2. AP 'GateOpener-XXXXXX' 띄움 (오픈 AP, MAC 끝 6자리)
//     3. iPhone WiFi 설정에서 해당 AP 선택 → 자동으로 캡티브 페이지 표시됨
//     4. 주변 WiFi 스캔 결과에서 가정 SSID 선택, PW 입력
//     5. 저장 → 자동 재부팅 → STA 모드 + HomeSpan 광고
//     6. iPhone 홈 앱 → 액세서리 추가 → Setup Code 입력 (466-37-726)
//
//   [관련 챕터]
//     - Ch 5  전체 설계 (이 파일의 setup/loop 13단계 초기화)
//     - Ch 11 WifiManager + Captive Portal
//     - Ch 7  hap_lock의 8-state FSM
//     - 부록 G 메시 WiFi 환경 대응 (setScanMethod + enableWiFiRescan 2단 적용)
//     - 부록 H NVS flush 가이드라인 (재부팅 전 안전 대기 시간)
// =============================================================================
#include "HomeSpan.h"
#include "app_config.h"
#include "app_log.h"
#include "hap_lock.h"
#include "hap_contact.h"
#include "door_sensor.h"
#include "serial_cli.h"
#include "boot_button.h"
#include "wifi_config.h"
#include "wifi_portal.h"
#include "led_ctrl.h"
#include "sys_watchdog.h"
#include "log_ring.h"
#include "web_console.h"
#include "mail_notifier.h"
#include "time_provider.h"

// 부팅 모드
static WifiManager::Mode g_mode    = WifiManager::MODE_UNKNOWN;
static DevDoorLock*      g_lock    = nullptr;
static DevContactSensor* g_contact = nullptr;

// 도어 센서 변경 → DevDoorLock + DevContactSensor 양쪽으로 라우팅
static void onDoorSensorChange(bool isOpen) {
  if (g_lock) g_lock->onSensorChange(isOpen);
  if (g_contact) g_contact->update(isOpen);
}

// =====================================================================
// STA 모드 setup - HomeSpan + LockMechanism 정상 운영
// =====================================================================
static void setupStation() {
  LOGI("BOOT", "Starting STA mode with HomeSpan");

  // 릴레이 핀 안전 초기화 (HomeSpan 시작 전 미리)
  pinMode(PIN_RELAY, OUTPUT);
  digitalWrite(PIN_RELAY, RELAY_OFF);

  // ===================================================================
  // [메시 WiFi 환경 대응 1/2] 부팅 시 — 모든 채널 스캔 + RSSI 정렬
  // ===================================================================
  //
  // 가정에 mesh 라우터(ASUS AiMesh, ipTIME mesh, Google Nest WiFi 등)가 있어
  // 동일 SSID를 여러 AP가 broadcast하는 환경의 첫 번째 함정.
  //
  // [문제 상황]
  //   ESP32 Arduino 기본 스캔 방식은 WIFI_FAST_SCAN.
  //   매칭되는 첫 번째 AP를 발견하는 즉시 스캔을 멈추고 그 AP에 연결 시도.
  //   → 채널 1의 약한 AP가 먼저 응답하면 거기 연결 시도하다 association 실패
  //     같은 SSID의 채널 6 강한 AP는 시도조차 안 함.
  //   현관처럼 거실과 다른 위치에 두면 전혀 다른 AP가 가까이 있는데도
  //   먼저 스캔된 멀리 있는 AP를 잡으려고 시도하다 부팅이 hang됨.
  //
  // [해결]
  //   WIFI_ALL_CHANNEL_SCAN: 모든 채널을 끝까지 스캔
  //   sort method 기본값 WIFI_CONNECT_AP_BY_SIGNAL: 결과를 RSSI 강도순 정렬
  //   → 동일 SSID 매칭 AP 중 가장 강한 BSSID에 연결 시도
  //
  // [BSSID 직접 지정 방식과의 차이]
  //   직접 scanNetworks() 후 BSSID를 명시한 begin()을 호출하는 방법도 있으나,
  //   그 방식은 BSSID에 묶여서 fallback이 안 됨 (1순위 실패 시 그대로 정지).
  //   여기서 쓰는 setScanMethod 방식은 ESP-IDF가 내부적으로 1순위 실패 시
  //   2순위 BSSID로 자동 재시도해주므로 메시 환경에서 훨씬 견고함.
  //
  // [트레이드오프]
  //   부팅 시 connect까지 약 2~3초 추가 소요 (모든 채널 스캔 비용).
  //   대신 약한 AP에 묶여 무한 재시도하는 함정을 회피.
  //
  //   부록 G "메시 WiFi 환경 대응" 참고
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);

  // HomeSpan에 WiFi 자격증명 전달
  // 이렇게 하면 HomeSpan이 시리얼 'W' 안내 없이 바로 STA 시작
  homeSpan.setWifiCredentials(
    WifiManager::ssid().c_str(),
    WifiManager::pass().c_str()
  );

  // ===================================================================
  // [메시 WiFi 환경 대응 2/2] 운용 중 — 자동 roaming
  // ===================================================================
  //
  // 위의 setScanMethod로 첫 연결은 가장 강한 AP에 잡히지만, 한 번 연결되면
  // ESP32는 그 AP에 계속 묶여있다. 일반 가전과 달리 IoT 디바이스는 보통
  // 24/7 켜져 있으므로 시간이 지나면 다음 상황이 발생할 수 있다:
  //   - mesh node 중 하나가 재부팅되어 일시적으로 더 약한 node에 잡혔다가
  //     원래 강한 node가 돌아와도 그대로 유지됨
  //   - 가구 배치/문 개폐 등 환경 변화로 신호 강도 패턴이 바뀜
  //   - 특히 인터폰 박스 안 매립 환경에서 RSSI 변동성이 큼
  //
  // [enableWiFiRescan 동작]
  //   주기적으로 모든 채널을 백그라운드 스캔하여 동일 SSID의 다른 AP를 탐색
  //   현재 연결된 AP보다 thresh(dBm) 이상 강한 AP 발견 시:
  //     기존 연결을 끊고 → 새 AP에 reconnect (수 초간 통신 끊김)
  //
  // [파라미터 선택 근거]
  //   iTime  = 1   : 첫 재스캔까지 1분
  //                  부팅 직후엔 HomeKit pairing 등 안정화 시간이 필요
  //   pTime  = 60  : 이후 60분 주기
  //                  너무 짧으면(예: 5분) 매번 통신 끊김으로 사용성 저하
  //                  60분이면 하루 24회 정도, 환경 변화 추적엔 충분
  //   thresh = 5   : 5 dBm 이상 차이 시만 전환
  //                  거실 vs 현관처럼 위치가 명확히 다르면 보통 10+ dBm 차이
  //                  3 dBm 이하는 noise 영역이라 잦은 roaming 유발하므로 회피
  //
  // [HomeKit 영향]
  //   roaming 발생 시 수 초간 mDNS 광고가 끊겼다가 새 BSSID로 재광고.
  //   iPhone 홈 앱은 이를 자동으로 따라가므로 사용자에겐 거의 투명.
  //   단, roaming 직후 첫 명령은 약간의 지연이 있을 수 있음.
  homeSpan.enableWiFiRescan(1, 60, 5);

  // HomeSpan 자체 로그 레벨 - NVS에서 로드된 값 사용 (기본 0)
  // Web Console / CLI에서 동적 변경 가능
  homeSpan.setLogLevel(settings.hsLogLevel());
  homeSpan.setSketchVersion(FW_VERSION);
  // setStatusPin 사용 안 함 - LedManager가 직접 WS2812 픽셀 제어
  homeSpan.setPairingCode(HK_DEFAULT_SETUP_CODE);

  homeSpan.begin(HK_CATEGORY, HK_DISPLAY_NAME, HK_DISPLAY_NAME);

  // 액세서리 등록
  new SpanAccessory();
    new Service::AccessoryInformation();
      new Characteristic::Identify();
      new Characteristic::Manufacturer(HK_MANUFACTURER);
      new Characteristic::Model(HK_MODEL);
      new Characteristic::Name(HK_DISPLAY_NAME);
      new Characteristic::SerialNumber(FW_NAME "-001");
      new Characteristic::FirmwareRevision(FW_VERSION);

    g_lock = new DevDoorLock();

    // 센서 사용 모드일 때만 ContactSensor 서비스 추가
    // → HAP DB 변경되므로 토글 변경 시 재부팅 필요
    if (settings.sensorEnabled()) {
      g_contact = new DevContactSensor();
      LOGI("BOOT", "ContactSensor service registered with HAP");
    }

  // 도어 센서 초기화 (settings.sensorEnabled() 내부에서 분기)
  DoorSensor::begin();
  DoorSensor::onChange(onDoorSensorChange);

  // CLI / 버튼
  Cli::begin(g_lock);
  BootButton::begin(g_lock);

  // NTP 시간 동기화 시작 — STA 모드에서만 의미 있음
  //   별도 task에서 WiFi 연결 대기 → NTP 동기화 → 24시간마다 재동기화
  //   동기화 전엔 로그가 millis() 경과시간, 동기화 후엔 "YYMMDD-HH:MM:SS.mmm"
  //   부록 J "NTP 시간 동기화" 참조
  TimeProvider::begin();

  // STA 연결 시도 중 표시 (WiFi 연결 + HAP 광고까지 노랑 깜빡)
  // DevDoorLock 생성자가 이미 IDLE로 한 번 바꿨지만, 여기서 다시 STA_CONN으로 덮음
  // → 실제 연결 완료 후 첫 loop()에서 STA 상태 보면서 IDLE로 자연스럽게 복귀시켜야 함
  LedManager::setState(LedManager::STATE_STA_CONN);

  LOGI("BOOT", "STA setup complete");
}

// =====================================================================
// AP 모드 setup - Captive Portal로 WiFi 초기 설정
// =====================================================================
static void setupAccessPoint() {
  LOGI("BOOT", "Starting AP mode (no WiFi credentials)");

  // 릴레이는 어떤 모드에서도 안전하게
  pinMode(PIN_RELAY, OUTPUT);
  digitalWrite(PIN_RELAY, RELAY_OFF);

  if (!WifiManager::startAP()) {
    LOGE("BOOT", "Failed to start AP mode, rebooting in 5s");
    delay(5000);
    ESP.restart();
  }

  CaptivePortal::begin();
  LedManager::setState(LedManager::STATE_AP);

  // BOOT 버튼은 AP 모드에서도 동작 (10초 길게 = factory reset 가능)
  BootButton::begin(nullptr);   // lock=null → 짧게 누름은 무시됨

  LOGI("BOOT", "AP setup complete. Connect to WiFi 'GateOpener-XXXXXX' and open any URL.");
}

// =====================================================================
// setup
// =====================================================================
void setup() {
  Serial.begin(115200);
  delay(200);

  // 부팅 배너 - FABLE 시리즈 정체성 표시
  Serial.println();
  Serial.println("==============================================");
  Serial.println("  FABLE GateOpener");
  Serial.printf ("  v%s  (Build: %s)\r\n", FW_VERSION, FW_BUILD_DATE);
  Serial.println("  Apple HomeKit Door Controller");
  Serial.println("  via Interphone Pulse");
  Serial.println("");
  Serial.println("  Author : 우혁준 (OZ-Systems)");
  Serial.println("  Series : 오즈시스템 IoT 시리즈 #2");
  Serial.println("  License: CC BY-NC 4.0");
  Serial.println("==============================================");

  // 로그 ring buffer 가장 먼저 (Logger가 첫 호출되기 전)
  RingLog::begin();

  // NVS 설정 로드 - LedManager가 NVS의 LED 밝기를 사용하므로 먼저
  settings.begin();
  WifiManager::begin();

  // LED 매니저 - settings.ledBrightness() 적용
  LedManager::begin();
  LedManager::setState(LedManager::STATE_BOOT);

  // 와치독 - NVS 사용하므로 settings.begin() 후에
  Watchdog::begin();

  // Notifier - 큐/태스크 시작. 실제 발송은 WiFi 연결 후
  Notifier::begin();

  LOGI("BOOT", "Settings loaded: pulse=%ums relock=%ums log=%u",
       (unsigned)settings.pulseMs(),
       (unsigned)settings.relockMs(),
       (unsigned)settings.logLevel());

  // 부팅 모드 결정
  g_mode = WifiManager::resolveBootMode();

  if (g_mode == WifiManager::MODE_STA) {
    setupStation();
  } else {
    setupAccessPoint();
  }
}

// =====================================================================
// loop - 모드별 분기
// =====================================================================
// =====================================================================
// STA 모드 첫 연결 타임아웃 - WiFi가 영속적으로 안 잡히면 AP fallback
// =====================================================================
// 90초 안에 첫 WiFi 연결 못하면 자격증명 보존 채로 AP 강제 진입
// 한 번이라도 연결됐던 경우는 Watchdog의 5분 + 5회 재시도 정책에 위임
#define STA_FIRST_CONNECT_TIMEOUT_MS  90000UL

void loop() {
  // 와치독: 매 loop iteration마다 호출 (HW WDT 키킹 + hang 감지)
  Watchdog::poll();

  if (g_mode == WifiManager::MODE_STA) {
    homeSpan.poll();
    Watchdog::heartbeatHomeSpan();   // homeSpan.poll()이 정상 리턴함 = 살아있음

    BootButton::poll();
    DoorSensor::poll();   // 도어 센서 디바운스 처리 (미사용 시 즉시 리턴)

    // WebConsole 폴링 - 단, 시작은 WiFi 연결 후
    static bool s_webStarted = false;
    if (s_webStarted) {
      WebConsole::poll();
    }

    // STA 첫 연결 타임아웃 감시 — 90초 내 한 번도 연결 못 하면 AP fallback
    //
    // [목적]
    //   원래 SSID/PW가 변경됐거나 라우터가 죽은 상황을 감지.
    //   AP 모드로 강제 진입하여 사용자가 captive portal로 새 자격증명 입력 가능.
    //
    // [중요: NVS flush 보호]
    //   setForceApFallback(true)는 NVS putBool() 호출 → flash write 발생.
    //   ESP-IDF NVS는 commit 후에도 page rotation 등 비동기 작업이 이어짐.
    //   너무 빨리 ESP.restart()를 부르면 partial write로 NVS가 깨질 수 있고,
    //   최악의 경우 인접한 PHY/WiFi calibration 영역까지 영향받아
    //   다음 부팅 시 AP가 broadcasting되지 않는 등 RF 이상이 발생할 수 있음.
    //   1초 대기는 page rotation 완료까지의 안전 마진.
    //   부록 H "NVS flush 가이드라인" 참고
    static bool     s_everConnected = false;
    static uint32_t s_staBootMs     = millis();
    if (!s_everConnected) {
      uint32_t elapsed = millis() - s_staBootMs;
      if (elapsed > STA_FIRST_CONNECT_TIMEOUT_MS) {
        LOGE("BOOT", "STA failed to connect within %us, switching to AP fallback",
             (unsigned)(STA_FIRST_CONNECT_TIMEOUT_MS / 1000));
        WifiManager::setForceApFallback(true);
        delay(1000);                      // NVS flush 대기 (setForceApFallback이 NVS write)
        Watchdog::requestReboot(Watchdog::REASON_WIFI_FAIL);
      }
    }

    // WiFi 연결 상태 변화 감지 - LED 표시 자동 전환
    static bool s_wasConnected = false;
    static uint32_t s_lastCheckMs = 0;
    uint32_t now = millis();
    if (now - s_lastCheckMs >= 500) {
      s_lastCheckMs = now;
      bool connected = (WiFi.status() == WL_CONNECTED);
      if (connected != s_wasConnected) {
        s_wasConnected = connected;
        if (connected) {
          s_everConnected = true;   // 첫 연결 성공 → 타임아웃 감시 해제
          // 연결됨 - 도어가 펄스 중이 아니라면 IDLE로
          if (g_lock && g_lock->currentState() == DevDoorLock::ST_SECURED) {
            LedManager::setState(LedManager::STATE_IDLE);
          }
          LOGI("WIFI", "Connected, IP=%s RSSI=%d", WiFi.localIP().toString().c_str(), WiFi.RSSI());

          // 첫 연결 시 WebConsole 시작 (한 번만)
          if (!s_webStarted) {
            WebConsole::begin(g_lock);
            s_webStarted = true;

            // Notifier - IP 통보 + 비정상 부팅 시 알림
            Notifier::notifyIpAvailable(WiFi.localIP());
            Notifier::notifyBootReasonIfAbnormal();
          }
        } else {
          // 연결 끊김 - 재연결 시도 표시
          LedManager::setState(LedManager::STATE_STA_CONN);
          LOGI("WIFI", "Disconnected, reconnecting...");
        }
      }
    }
  } else {
    CaptivePortal::poll();
    BootButton::poll();
    // AP 모드에서는 HomeSpan 안 쓰니 heartbeat 명시적으로
    Watchdog::heartbeatHomeSpan();
  }
}
