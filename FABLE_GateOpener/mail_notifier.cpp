// =============================================================================
// mail_notifier.cpp
// =============================================================================
#include "mail_notifier.h"
#include "app_config.h"
#include "app_log.h"
#include "sys_watchdog.h"

#include <WiFi.h>
#include <EMailSender.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

// =====================================================================
// 상수
// =====================================================================
#define NOTIFIER_QUEUE_DEPTH       8
#define NOTIFIER_TASK_STACK        8192
#define NOTIFIER_TASK_PRIORITY     1
#define NOTIFIER_TASK_CORE         0

#define RATE_LIMIT_MS              (30UL * 60UL * 1000UL)   // 30분
#define RETRY_INTERVAL_MS          30000UL                   // 30초
#define MAX_RETRIES                3

#define MAIL_SUBJECT_MAX           120
#define MAIL_BODY_MAX              1024

// =====================================================================
// 큐 메시지 구조체 - 헤더에 노출 안 함
// =====================================================================
struct MailMsg {
  Notifier::Event evt;
  char subject[MAIL_SUBJECT_MAX];
  char body[MAIL_BODY_MAX];
};

// =====================================================================
// 내부 상태
// =====================================================================
static QueueHandle_t s_queue = nullptr;
static TaskHandle_t  s_taskHandle = nullptr;

// 이벤트별 마지막 발송 시각 (rate limit)
static uint32_t s_lastSendMs[Notifier::EVT_COUNT] = {0};

// =====================================================================
// 이벤트 이름
// =====================================================================
const char* Notifier::eventName(Event evt) {
  switch (evt) {
    case EVT_IP_BOOT:       return "IP_BOOT";
    case EVT_IP_CHANGED:    return "IP_CHANGED";
    case EVT_BOOT_ABNORMAL: return "BOOT_ABNORMAL";
    case EVT_FACTORY_RESET: return "FACTORY_RESET";
    case EVT_HAP_UNPAIR:    return "HAP_UNPAIR";
    case EVT_DOOR_STUCK:    return "DOOR_STUCK";
    case EVT_WEB_PASS_CHG:  return "WEB_PASS_CHG";
    case EVT_TEST:          return "TEST";
    default:                return "?";
  }
}

// =====================================================================
// 이벤트 활성화 여부 (사용자 토글)
// =====================================================================
bool Notifier::isEventEnabled(Event evt) {
  if (!settings.mailEnabled()) return false;
  return (settings.mailEventMask() >> (uint8_t)evt) & 0x01;
}

// =====================================================================
// Rate limit 검사 - true면 차단됨
// =====================================================================
bool Notifier::isRateLimited(Event evt) {
  // IP_BOOT, IP_CHANGED, TEST는 항상 허용 (사용자 의도 명확)
  if (evt == EVT_IP_BOOT || evt == EVT_IP_CHANGED || evt == EVT_TEST) return false;

  uint32_t now = millis();
  uint32_t last = s_lastSendMs[evt];
  if (last == 0) return false;
  return (now - last) < RATE_LIMIT_MS;
}

// =====================================================================
// SMTP 실제 발송 (블록 5~10초)
// =====================================================================
bool Notifier::sendNow(Event evt, const String& subject, const String& body) {
  if (WiFi.status() != WL_CONNECTED) {
    LOGE("MAIL", "Cannot send: WiFi not connected");
    return false;
  }

  // 자격증명 임시 복사 (NVS 변경 중간에 끼면 안전하게)
  String from = settings.mailFrom();
  String pass = settings.mailPass();
  String to   = settings.mailTo();
  if (to.length() == 0) to = from;   // 수신자 비어있으면 발신자에게

  if (from.length() == 0 || pass.length() == 0) {
    LOGE("MAIL", "Cannot send: missing credentials");
    return false;
  }

  // 진단 - SMTP에 전달되는 비밀번호 메타정보 (평문 금지)
  //
  // [3시점 sum 비교의 마지막 단계]
  //   메일 비밀번호는 다음 세 시점에서 sum을 출력하여 NVS 흐름을 검증:
  //     1) 사용자 입력 시점     : portal/web console의 저장 핸들러
  //     2) 부팅 시 NVS 로드      : Notifier::begin()
  //     3) SMTP 발송 직전 (여기) : 실제 EMailSender에 전달되는 값
  //   세 시점의 sum이 모두 일치하면 NVS 영속과 메모리 흐름이 모두 정상.
  //   불일치하면 어느 단계에서 값이 변형됐는지 격리 가능.
  //
  // [Gmail 앱 비밀번호 검증 포인트]
  //   - len이 정확히 16자가 아니면 입력 단계의 공백 미제거 또는 NVS 저장 문제
  //   - first/last 문자가 공백/제어문자면 입력 오염
  {
    uint32_t sum = 0;
    for (size_t i = 0; i < pass.length(); i++) sum += (uint8_t)pass[i];
    LOGI("MAIL", "SMTP creds: from='%s' pass_len=%u first='%c' last='%c' sum=0x%X",
         from.c_str(), (unsigned)pass.length(),
         pass[0], pass[pass.length() - 1], sum);
  }

  // EMailSender 인스턴스 - 발송마다 새로 생성
  //   자격증명을 변경하면 다음 발송부터 즉시 반영. (인스턴스를 static으로 유지하면
  //   변경된 자격증명이 반영 안 되어 인증 실패가 계속될 수 있음)
  //   생성 비용은 SMTP 연결 자체에 비하면 무시할 수준.
  EMailSender sender(from.c_str(), pass.c_str());

  EMailSender::EMailMessage msg;
  msg.subject = subject;
  msg.message = body;
  // 기본값이 HTML이라 \r\n이 무시됨. plain text로 명시하여 줄바꿈 정상 처리
  msg.mime = MIME_TEXT_PLAIN;

  LOGI("MAIL", "Sending event=%s to=%s (subj=%s)",
       eventName(evt), to.c_str(), subject.c_str());

  EMailSender::Response resp = sender.send(to.c_str(), msg);

  if (resp.status) {
    LOGI("MAIL", "Sent OK: %s", resp.desc.c_str());
    s_lastSendMs[evt] = millis();
    return true;
  } else {
    LOGE("MAIL", "Failed: code=%s desc=%s",
         resp.code.c_str(), resp.desc.c_str());
    return false;
  }
}

// =====================================================================
// 태스크 메인 루프 - 큐에서 메시지 꺼내 발송 + 재시도
// =====================================================================
void Notifier::taskLoop(void* arg) {
  for (;;) {
    MailMsg msg;
    // 큐 대기 (무한정) - 메시지 도착 시까지 sleep
    if (xQueueReceive(s_queue, &msg, portMAX_DELAY) != pdTRUE) continue;

    // 발송 시도 (재시도 포함)
    bool ok = false;
    for (uint8_t attempt = 1; attempt <= MAX_RETRIES; attempt++) {
      ok = sendNow(msg.evt, String(msg.subject), String(msg.body));
      if (ok) break;
      if (attempt < MAX_RETRIES) {
        LOGI("MAIL", "Retry %u/%u in %us", attempt, MAX_RETRIES,
             (unsigned)(RETRY_INTERVAL_MS / 1000));
        vTaskDelay(pdMS_TO_TICKS(RETRY_INTERVAL_MS));
      }
    }
    if (!ok) {
      LOGE("MAIL", "Permanently failed: event=%s (after %u retries)",
           eventName(msg.evt), MAX_RETRIES);
    }
  }
}

// =====================================================================
// Public API
// =====================================================================
void Notifier::begin() {
  if (s_taskHandle) return;

  s_queue = xQueueCreate(NOTIFIER_QUEUE_DEPTH, sizeof(MailMsg));
  if (!s_queue) {
    LOGE("MAIL", "Failed to create queue");
    return;
  }

  BaseType_t ok = xTaskCreatePinnedToCore(
    taskLoop, "NotifierTask",
    NOTIFIER_TASK_STACK, nullptr,
    NOTIFIER_TASK_PRIORITY, &s_taskHandle,
    NOTIFIER_TASK_CORE
  );
  if (ok != pdPASS) {
    LOGE("MAIL", "Failed to create notifier task");
  } else {
    LOGI("MAIL", "Notifier started (mail %s)",
         settings.mailEnabled() ? "ENABLED" : "DISABLED");

    // 진단 - 부팅 시 NVS에서 로드된 메일 자격증명 상태
    //
    // [3시점 sum 비교의 중간 단계]
    //   세 시점에서 sum을 출력하여 NVS 흐름 검증:
    //     1) 입력 저장 시점        : portal/web console
    //     2) 부팅 시 NVS 로드 (여기): NVS에서 영속 데이터 정상 복원되는지
    //     3) SMTP 발송 직전        : 실제 사용되는 값
    //
    //   세 시점의 sum이 모두 일치하면 NVS 영속이 정상이라는 강한 증거.
    //   1번과 2번이 다르면 NVS 저장 단계 문제. 2번과 3번이 다르면 메모리
    //   흐름 문제로 격리 가능.
    //
    // [출력 정보]
    //   - from : 이메일 주소는 민감도가 낮으므로 평문 출력 (디버깅 편의)
    //   - pass : 길이/첫끝/체크섬만 (평문 금지)
    //            Gmail 앱 비밀번호는 16자 고정. len이 다르면 입력 단계 오염
    String from = settings.mailFrom();
    String pass = settings.mailPass();
    LOGI("MAIL", "  from: \"%s\" (len=%u)",
         from.c_str(), (unsigned)from.length());
    if (pass.length() == 0) {
      LOGI("MAIL", "  pass: (empty)");
    } else {
      uint32_t sum = 0;
      for (size_t i = 0; i < pass.length(); i++) sum += (uint8_t)pass[i];
      LOGI("MAIL", "  pass: len=%u first='%c'(0x%02X) last='%c'(0x%02X) sum=0x%X",
           (unsigned)pass.length(),
           pass[0], (uint8_t)pass[0],
           pass[pass.length() - 1], (uint8_t)pass[pass.length() - 1],
           sum);
    }
  }
}

bool Notifier::send(Event evt, const String& subject, const String& body) {
  if (!s_queue) return false;

  if (!isEventEnabled(evt)) {
    LOGD("MAIL", "Event %s skipped (disabled)", eventName(evt));
    return false;
  }
  if (isRateLimited(evt)) {
    LOGI("MAIL", "Event %s skipped (rate limited, 30min)", eventName(evt));
    return false;
  }

  MailMsg msg;
  msg.evt = evt;
  // 안전 복사
  strlcpy(msg.subject, subject.c_str(), sizeof(msg.subject));
  strlcpy(msg.body,    body.c_str(),    sizeof(msg.body));

  if (xQueueSend(s_queue, &msg, 0) != pdTRUE) {
    LOGE("MAIL", "Queue full, dropping event=%s", eventName(evt));
    return false;
  }
  LOGI("MAIL", "Queued event=%s", eventName(evt));
  return true;
}

bool Notifier::send(Event evt, const String& body) {
  // 자동 제목 생성
  String subject = "[FABLE GateOpener] ";
  subject += eventName(evt);
  return send(evt, subject, body);
}

uint8_t Notifier::queueDepth() {
  if (!s_queue) return 0;
  return uxQueueMessagesWaiting(s_queue);
}

// =====================================================================
// 첫 IP 통보 / IP 변경 감지
//   - 부팅 시 항상 발송 (IP 변경 여부 무관)
//   - 같은 IP면 EVT_IP_BOOT, 다른 IP면 EVT_IP_CHANGED
//   - "기기가 살아있다"는 하트비트 + IP 안내 + Web Console 링크 역할
// =====================================================================
void Notifier::notifyIpAvailable(const IPAddress& ip) {
  if (!settings.mailEnabled()) return;

  String ipStr = ip.toString();
  String last = settings.mailLastIp();

  // 이번 IP를 NVS에 기록 (다음 부팅 비교용)
  settings.setMailLastIp(ipStr);

  // 이벤트 종류 결정 - 첫 부팅인지, IP 변경됐는지, 같은 IP 재부팅인지
  Event evt;
  String subject;
  bool ipChanged = (last.length() > 0 && last != ipStr);
  bool firstBoot = (last.length() == 0);

  if (ipChanged) {
    evt = EVT_IP_CHANGED;
    subject = "[FABLE GateOpener] IP 변경 알림";
  } else {
    // 첫 부팅이거나 같은 IP 재부팅 - 모두 IP_BOOT로
    evt = EVT_IP_BOOT;
    subject = "[FABLE GateOpener] 부팅 완료 - IP 통보";
  }

  String body;
  body.reserve(512);
  body += "FABLE GateOpener 액세서리가 정상 부팅되었습니다.\r\n\r\n";
  body += "IP 주소     : ";  body += ipStr; body += "\r\n";
  body += "Web Console : http://"; body += ipStr; body += ":8080/\r\n";
  if (ipChanged) {
    body += "이전 IP     : "; body += last; body += "\r\n";
  } else if (firstBoot) {
    body += "이전 IP     : (첫 부팅)\r\n";
  } else {
    body += "이전 IP     : "; body += last; body += " (변경 없음)\r\n";
  }
  body += "WiFi SSID   : "; body += WiFi.SSID(); body += "\r\n";
  body += "RSSI        : "; body += String(WiFi.RSSI()); body += " dBm\r\n";
  body += "펌웨어      : " FW_VERSION " (" FW_BUILD_DATE ")\r\n";
  body += "마지막 부팅 : "; body += Watchdog::reasonName(Watchdog::lastBootReason()); body += "\r\n";
  body += "\r\n";
  body += "이 메일은 GateOpener 액세서리가 자동 발송했습니다.\r\n";
  body += "수신을 원치 않으시면 Web Console > 설정 > 알림 설정에서 끌 수 있습니다.\r\n";

  send(evt, subject, body);
}

// =====================================================================
// 비정상 부팅 사유 검사
// =====================================================================
void Notifier::notifyBootReasonIfAbnormal() {
  Watchdog::Reason r = Watchdog::lastBootReason();

  // 정상 사유는 무시
  if (r == Watchdog::REASON_POWER_ON ||
      r == Watchdog::REASON_USER_REBOOT ||
      r == Watchdog::REASON_OTA) {
    return;
  }

  // 비정상 또는 특수 사유
  String subject = "[FABLE GateOpener] ⚠️ 비정상 재부팅 - ";
  subject += Watchdog::reasonName(r);

  String body;
  body.reserve(400);
  body += "FABLE GateOpener 액세서리가 비정상 사유로 재부팅되었습니다.\r\n\r\n";
  body += "재부팅 사유 : "; body += Watchdog::reasonName(r); body += "\r\n";

  // 사유별 추가 안내
  if (r == Watchdog::REASON_HW_WDT) {
    body += "설명        : 하드웨어 와치독이 트리거되었습니다.\r\n";
    body += "              메인 loop이 응답하지 않은 상태가 감지되었습니다.\r\n";
  } else if (r == Watchdog::REASON_SW_WDT_HANG) {
    body += "설명        : 소프트웨어 와치독이 hang을 감지했습니다.\r\n";
    body += "              LED + HomeSpan 둘 다 정지 상태였습니다.\r\n";
  } else if (r == Watchdog::REASON_BROWNOUT) {
    body += "설명        : 전원 전압이 일시적으로 떨어졌습니다.\r\n";
    body += "              인터폰 노이즈 또는 USB 케이블/어댑터 점검 권장.\r\n";
  } else if (r == Watchdog::REASON_PANIC || r == Watchdog::REASON_EXCEPTION) {
    body += "설명        : 펌웨어 예외/패닉이 발생했습니다.\r\n";
    body += "              펌웨어 버그 가능성 - Web Console 로그 확인.\r\n";
  } else if (r == Watchdog::REASON_WIFI_FAIL) {
    body += "설명        : WiFi 연결이 영속적으로 실패했습니다.\r\n";
  } else if (r == Watchdog::REASON_FACTORY) {
    subject = "[FABLE GateOpener] 공장 초기화 완료";
    body = "FABLE GateOpener 액세서리가 공장 초기화되었습니다.\r\n\r\n";
    body += "재설정이 필요하면 캡티브 포털 모드에서 새로 설정하세요.\r\n";
    body += "WiFi: GateOpener-XXXXXX (오픈 AP)\r\n";
    send(EVT_FACTORY_RESET, subject, body);
    return;
  }

  body += "\r\n";
  body += "조치 권장:\r\n";
  body += "1. Web Console > 로그 탭에서 시스템 로그 확인\r\n";
  body += "2. wdt history 명령으로 최근 재부팅 사유 5건 확인\r\n";
  body += "3. 반복 발생 시 펌웨어 업데이트 또는 HW 점검\r\n";

  send(EVT_BOOT_ABNORMAL, subject, body);
}
