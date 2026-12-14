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
// Constants
// =====================================================================
#define NOTIFIER_QUEUE_DEPTH       8
#define NOTIFIER_TASK_STACK        8192
#define NOTIFIER_TASK_PRIORITY     1
#define NOTIFIER_TASK_CORE         0

#define RATE_LIMIT_MS              (30UL * 60UL * 1000UL)   // 30 min
#define RETRY_INTERVAL_MS          30000UL                   // 30 s
#define MAX_RETRIES                3

#define MAIL_SUBJECT_MAX           120
#define MAIL_BODY_MAX              1024

// =====================================================================
// Queue message struct - not exposed in the header
// =====================================================================
struct MailMsg {
  Notifier::Event evt;
  char subject[MAIL_SUBJECT_MAX];
  char body[MAIL_BODY_MAX];
};

// =====================================================================
// Internal state
// =====================================================================
static QueueHandle_t s_queue = nullptr;
static TaskHandle_t  s_taskHandle = nullptr;

// Last send time per event (rate limit)
static uint32_t s_lastSendMs[Notifier::EVT_COUNT] = {0};

// =====================================================================
// Event names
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
// Whether an event is enabled (user toggle)
// =====================================================================
bool Notifier::isEventEnabled(Event evt) {
  if (!settings.mailEnabled()) return false;
  return (settings.mailEventMask() >> (uint8_t)evt) & 0x01;
}

// =====================================================================
// Rate-limit check - true means blocked
// =====================================================================
bool Notifier::isRateLimited(Event evt) {
  // IP_BOOT, IP_CHANGED and TEST are always allowed (the user's intent is clear)
  if (evt == EVT_IP_BOOT || evt == EVT_IP_CHANGED || evt == EVT_TEST) return false;

  uint32_t now = millis();
  uint32_t last = s_lastSendMs[evt];
  if (last == 0) return false;
  return (now - last) < RATE_LIMIT_MS;
}

// =====================================================================
// Actual SMTP send (blocks 5~10 s)
// =====================================================================
bool Notifier::sendNow(Event evt, const String& subject, const String& body) {
  if (WiFi.status() != WL_CONNECTED) {
    LOGE("MAIL", "Cannot send: WiFi not connected");
    return false;
  }

  // Temporary copy of the credentials (safe even if an NVS change happens in between)
  String from = settings.mailFrom();
  String pass = settings.mailPass();
  String to   = settings.mailTo();
  if (to.length() == 0) to = from;   // if the recipient is empty, send to the sender

  if (from.length() == 0 || pass.length() == 0) {
    LOGE("MAIL", "Cannot send: missing credentials");
    return false;
  }

  // Diagnosis - metadata of the password passed to SMTP (no plain text)
  //
  // [The last stage of the 3-point sum comparison]
  //   The mail password's sum is printed at the following three points to verify the NVS flow:
  //     1) at user input          : the save handler of the portal/web console
  //     2) NVS load at boot       : Notifier::begin()
  //     3) right before SMTP send (here) : the value actually passed to EMailSender
  //   If the sums at all three points match, both NVS persistence and the memory flow are fine.
  //   If they do not, the stage at which the value was altered can be isolated.
  //
  // [Gmail app password check points]
  //   - if len is not exactly 16 chars, spaces were not removed at input or there is an NVS storage problem
  //   - a space/control character at the first/last position means contaminated input
  {
    uint32_t sum = 0;
    for (size_t i = 0; i < pass.length(); i++) sum += (uint8_t)pass[i];
    LOGI("MAIL", "SMTP creds: from='%s' pass_len=%u first='%c' last='%c' sum=0x%X",
         from.c_str(), (unsigned)pass.length(),
         pass[0], pass[pass.length() - 1], sum);
  }

  // EMailSender instance - created anew for each send
  //   When the credentials change, it takes effect from the next send. (if the instance were
  //   kept static, changed credentials might not take effect and authentication could keep failing)
  //   The creation cost is negligible next to the SMTP connection itself.
  EMailSender sender(from.c_str(), pass.c_str());

  EMailSender::EMailMessage msg;
  msg.subject = subject;
  msg.message = body;
  // The default is HTML, so \r\n would be ignored. Specify plain text so line breaks work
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
// Task main loop - take a message from the queue and send it + retry
// =====================================================================
void Notifier::taskLoop(void* arg) {
  for (;;) {
    MailMsg msg;
    // wait on the queue (indefinitely) - sleep until a message arrives
    if (xQueueReceive(s_queue, &msg, portMAX_DELAY) != pdTRUE) continue;

    // send attempt (including retries)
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

    // Diagnosis - state of the mail credentials loaded from NVS at boot
    //
    // [The middle stage of the 3-point sum comparison]
    //   The sum is printed at three points to verify the NVS flow:
    //     1) when the input is saved   : portal/web console
    //     2) NVS load at boot (here)   : whether persistent data is restored correctly from NVS
    //     3) right before SMTP send    : the value actually used
    //
    //   If the sums at all three points match, it is strong evidence that NVS persistence is fine.
    //   If 1 and 2 differ, it is an NVS storage problem. If 2 and 3 differ, it can be
    //   isolated as a memory-flow problem.
    //
    // [Output information]
    //   - from : an email address is not very sensitive, so it is printed in plain text (debugging convenience)
    //   - pass : only length/first-last/checksum (no plain text)
    //            a Gmail app password is fixed at 16 chars. A different len means contaminated input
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
  // safe copy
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
  // automatic subject
  String subject = "[FABLE GateOpener] ";
  subject += eventName(evt);
  return send(evt, subject, body);
}

uint8_t Notifier::queueDepth() {
  if (!s_queue) return 0;
  return uxQueueMessagesWaiting(s_queue);
}

// =====================================================================
// First IP notice / IP change detection
//   - always sent at boot (whether or not the IP changed)
//   - EVT_IP_BOOT for the same IP, EVT_IP_CHANGED for a different IP
//   - serves as a "the device is alive" heartbeat + IP notice + Web Console link
// =====================================================================
void Notifier::notifyIpAvailable(const IPAddress& ip) {
  if (!settings.mailEnabled()) return;

  String ipStr = ip.toString();
  String last = settings.mailLastIp();

  // record this IP in NVS (for comparison on the next boot)
  settings.setMailLastIp(ipStr);

  // decide the event type - first boot, IP changed, or reboot with the same IP
  Event evt;
  String subject;
  bool ipChanged = (last.length() > 0 && last != ipStr);
  bool firstBoot = (last.length() == 0);

  if (ipChanged) {
    evt = EVT_IP_CHANGED;
    subject = "[FABLE GateOpener] IP change notice";
  } else {
    // first boot or reboot with the same IP - both as IP_BOOT
    evt = EVT_IP_BOOT;
    subject = "[FABLE GateOpener] Boot complete - IP notice";
  }

  String body;
  body.reserve(512);
  body += "The FABLE GateOpener accessory has booted normally.\r\n\r\n";
  body += "IP address  : ";  body += ipStr; body += "\r\n";
  body += "Web Console : http://"; body += ipStr; body += ":8080/\r\n";
  if (ipChanged) {
    body += "Previous IP : "; body += last; body += "\r\n";
  } else if (firstBoot) {
    body += "Previous IP : (first boot)\r\n";
  } else {
    body += "Previous IP : "; body += last; body += " (unchanged)\r\n";
  }
  body += "WiFi SSID   : "; body += WiFi.SSID(); body += "\r\n";
  body += "RSSI        : "; body += String(WiFi.RSSI()); body += " dBm\r\n";
  body += "Firmware    : " FW_VERSION " (" FW_BUILD_DATE ")\r\n";
  body += "Last boot   : "; body += Watchdog::reasonName(Watchdog::lastBootReason()); body += "\r\n";
  body += "\r\n";
  body += "This mail was sent automatically by the GateOpener accessory.\r\n";
  body += "To stop receiving it, turn it off in Web Console > Settings > Email notifications.\r\n";

  send(evt, subject, body);
}

// =====================================================================
// Abnormal boot reason check
// =====================================================================
void Notifier::notifyBootReasonIfAbnormal() {
  Watchdog::Reason r = Watchdog::lastBootReason();

  // ignore normal reasons
  if (r == Watchdog::REASON_POWER_ON ||
      r == Watchdog::REASON_USER_REBOOT ||
      r == Watchdog::REASON_OTA) {
    return;
  }

  // abnormal or special reasons
  String subject = "[FABLE GateOpener] ⚠️ Abnormal reboot - ";
  subject += Watchdog::reasonName(r);

  String body;
  body.reserve(400);
  body += "The FABLE GateOpener accessory rebooted for an abnormal reason.\r\n\r\n";
  body += "Reason      : "; body += Watchdog::reasonName(r); body += "\r\n";

  // extra guidance per reason
  if (r == Watchdog::REASON_HW_WDT) {
    body += "Details     : the hardware watchdog was triggered.\r\n";
    body += "              The main loop was detected not responding.\r\n";
  } else if (r == Watchdog::REASON_SW_WDT_HANG) {
    body += "Details     : the software watchdog detected a hang.\r\n";
    body += "              Both the LED and HomeSpan had stopped.\r\n";
  } else if (r == Watchdog::REASON_BROWNOUT) {
    body += "Details     : the supply voltage dropped briefly.\r\n";
    body += "              Check for intercom noise or the USB cable/adapter.\r\n";
  } else if (r == Watchdog::REASON_PANIC || r == Watchdog::REASON_EXCEPTION) {
    body += "Details     : a firmware exception/panic occurred.\r\n";
    body += "              Possibly a firmware bug - check the Web Console log.\r\n";
  } else if (r == Watchdog::REASON_WIFI_FAIL) {
    body += "Details     : the Wi-Fi connection failed permanently.\r\n";
  } else if (r == Watchdog::REASON_FACTORY) {
    subject = "[FABLE GateOpener] Factory reset complete";
    body = "The FABLE GateOpener accessory has been factory reset.\r\n\r\n";
    body += "To set it up again, configure it from scratch in captive portal mode.\r\n";
    body += "WiFi: GateOpener-XXXXXX (open AP)\r\n";
    send(EVT_FACTORY_RESET, subject, body);
    return;
  }

  body += "\r\n";
  body += "Recommended actions:\r\n";
  body += "1. Check the system log in Web Console > Log tab\r\n";
  body += "2. Check the last 5 reboot reasons with the wdt history command\r\n";
  body += "3. If it keeps happening, update the firmware or inspect the hardware\r\n";

  send(EVT_BOOT_ABNORMAL, subject, body);
}
