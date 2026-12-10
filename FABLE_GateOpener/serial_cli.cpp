// =============================================================================
// serial_cli.cpp
//   CLI 명령 디스패처 + 개별 명령 구현
// =============================================================================
#include "serial_cli.h"
#include "app_config.h"
#include "app_log.h"
#include "hap_lock.h"
#include "door_sensor.h"
#include "wifi_config.h"
#include "sys_watchdog.h"
#include "mail_notifier.h"
#include "time_provider.h"
#include "HomeSpan.h"
#include <WiFi.h>

// =====================================================================
// 내부 상태
// =====================================================================
static DevDoorLock* g_lock = nullptr;

// 시리얼 입력 누적 버퍼
static char     g_lineBuf[128];
static size_t   g_lineLen = 0;

// 토큰화 최대 인자 수
#define MAX_ARGV  8

// =====================================================================
// 토큰화 - 공백 분리, in-place 변경
// =====================================================================
// line은 mutable 이어야 함 (' ' → '\0' 치환). argv는 line 내부 포인터.
// 따옴표 처리는 v1.0에서 미지원 (필요 시 set web_pass 등은 마지막 인자를
// 통째로 받는 명령에서 별도 처리)
static int tokenize(char* line, const char** argv, int maxArgv) {
  int argc = 0;
  char* p = line;
  while (*p && argc < maxArgv) {
    while (*p == ' ' || *p == '\t') p++;   // 선두 공백 스킵
    if (!*p) break;
    argv[argc++] = p;
    while (*p && *p != ' ' && *p != '\t') p++;
    if (!*p) break;
    *p++ = '\0';
  }
  return argc;
}

// =====================================================================
// 개별 명령 구현
// =====================================================================
static int cli_help(int argc, const char** argv, Print& out);
static int cli_status(int argc, const char** argv, Print& out);
static int cli_unlock(int argc, const char** argv, Print& out);
static int cli_relock(int argc, const char** argv, Print& out);
static int cli_set(int argc, const char** argv, Print& out);
static int cli_get(int argc, const char** argv, Print& out);
static int cli_log(int argc, const char** argv, Print& out);
static int cli_reboot(int argc, const char** argv, Print& out);
static int cli_factory(int argc, const char** argv, Print& out);
static int cli_test(int argc, const char** argv, Print& out);
static int cli_hap(int argc, const char** argv, Print& out);
static int cli_wifi(int argc, const char** argv, Print& out);
static int cli_wdt(int argc, const char** argv, Print& out);
static int cli_time(int argc, const char** argv, Print& out);
static int cli_sensor(int argc, const char** argv, Print& out);
static int cli_mail(int argc, const char** argv, Print& out);

// =====================================================================
// 명령 테이블 - 오즈시스템 표준 패턴
// =====================================================================
static const CliCommand CLI_TABLE[] = {
  {"help",    cli_help,    "Show command list or specific help: help [cmd]"},
  {"status",  cli_status,  "Show system status summary"},
  {"unlock",  cli_unlock,  "Manual pulse trigger: unlock [ms]"},
  {"relock",  cli_relock,  "Force immediate relock"},
  {"set",     cli_set,     "Set value: set <pulse_ms|relock_ms|log_level|web_user|web_pass> <val>"},
  {"get",     cli_get,     "Get value: get <key|all>"},
  {"log",     cli_log,     "Set log level: log <0-5>"},
  {"reboot",  cli_reboot,  "Soft reboot device"},
  {"factory", cli_factory, "Factory reset: factory <settings|all>"},
  {"test",    cli_test,    "Hardware self-test: test <relay|led>"},
  {"hap",     cli_hap,     "HomeKit pairing info: hap <status|unpair>"},
  {"wifi",    cli_wifi,    "WiFi: wifi <status|reset|portal>"},
  {"wdt",     cli_wdt,     "Watchdog: wdt <status|history>"},
  {"time",    cli_time,    "Show NTP sync status and current time (UTC/local)"},
  {"sensor",  cli_sensor,  "Door sensor: sensor <status|enable on/off>"},
  {"mail",    cli_mail,    "Email: mail <status|enable on/off|test>"},
};
static const size_t CLI_TABLE_SIZE = sizeof(CLI_TABLE) / sizeof(CLI_TABLE[0]);

const CliCommand* Cli::table() { return CLI_TABLE; }
size_t Cli::tableSize() { return CLI_TABLE_SIZE; }

// =====================================================================
// 디스패처
// =====================================================================
void Cli::begin(DevDoorLock* lock) {
  g_lock = lock;
  g_lineLen = 0;
  g_lineBuf[0] = '\0';
}

int Cli::dispatch(int argc, const char** argv, Print& out) {
  if (argc == 0) return -1;
  for (size_t i = 0; i < CLI_TABLE_SIZE; ++i) {
    if (strcmp(argv[0], CLI_TABLE[i].cmd) == 0) {
      return CLI_TABLE[i].func(argc, argv, out);
    }
  }
  out.printf("Unknown command: %s (try 'help')\r\n", argv[0]);
  return -1;
}

int Cli::parseAndDispatch(const char* line, Print& out) {
  if (!line || !*line) return 0;

  // 토큰화 위해 mutable copy 생성
  char buf[128];
  strncpy(buf, line, sizeof(buf) - 1);
  buf[sizeof(buf) - 1] = '\0';

  const char* argv[MAX_ARGV];
  int argc = tokenize(buf, argv, MAX_ARGV);
  if (argc == 0) return 0;
  return dispatch(argc, argv, out);
}

void Cli::handleSerial() {
  // HomeSpan은 자체적으로 시리얼 입력을 폴링한다.
  // 우리 CLI는 별도 라인 누적 후 처리하는데, HomeSpan과 시리얼을 공유하므로
  // 충돌 방지를 위해 다음 규칙을 적용:
  //   - HomeSpan이 우선 (homeSpan.poll() 안에서 시리얼 처리)
  //   - 우리 CLI는 시리얼 대신 Web Console에서 명령을 받음
  //
  // 시리얼은 HomeSpan 전용, 우리 CLI는 Web Console에서만 동작.
  // (HomeSpan과 라인 누적 입력이 동시에 시리얼 read 하면 양쪽 다 깨짐)
  //
  // 만약 시리얼에서 우리 명령도 쓰고 싶으면 향후 다른 UART 포트로 분리 예정.
  (void)0;
}

// =====================================================================
// 명령 구현
// =====================================================================
static int cli_help(int argc, const char** argv, Print& out) {
  if (argc >= 2) {
    // 개별 명령 도움말
    for (size_t i = 0; i < CLI_TABLE_SIZE; ++i) {
      if (strcmp(argv[1], CLI_TABLE[i].cmd) == 0) {
        out.printf("%-8s  %s\r\n", CLI_TABLE[i].cmd, CLI_TABLE[i].help);
        return 0;
      }
    }
    out.printf("Unknown command: %s\r\n", argv[1]);
    return -1;
  }
  // 전체 목록
  out.println("Available commands:");
  for (size_t i = 0; i < CLI_TABLE_SIZE; ++i) {
    out.printf("  %-8s  %s\r\n", CLI_TABLE[i].cmd, CLI_TABLE[i].help);
  }
  return 0;
}

static int cli_status(int argc, const char** argv, Print& out) {
  out.printf("=== %s %s ===\r\n", FW_NAME, FW_VERSION);
  out.printf("  Build      : %s\r\n", FW_BUILD_DATE);
  out.printf("  Uptime     : %lu sec\r\n", (unsigned long)(millis() / 1000));

  // NTP 시간 동기화 상태
  if (TimeProvider::isSynced()) {
    char ts[24];
    TimeProvider::formatTimestamp(ts, sizeof(ts));
    out.printf("  Time (KST) : %s (NTP synced)\r\n", ts);
  } else {
    out.printf("  Time (KST) : (not synced - NTP pending)\r\n");
  }

  out.printf("  Free heap  : %u bytes\r\n", (unsigned)ESP.getFreeHeap());
  out.printf("  Min heap   : %u bytes\r\n", (unsigned)ESP.getMinFreeHeap());
  out.printf("  Lock state : %s", g_lock ? g_lock->stateName() : "n/a");
  if (g_lock && g_lock->currentState() != DevDoorLock::ST_SECURED) {
    out.printf(" (%lu ms remain)", (unsigned long)g_lock->remainingMs());
  }
  out.println();
  out.printf("  Pulse ms   : %u\r\n",  (unsigned)settings.pulseMs());
  out.printf("  Relock ms  : %u\r\n",  (unsigned)settings.relockMs());
  out.printf("  Log level  : %u\r\n",  (unsigned)settings.logLevel());
  out.printf("  Last boot  : %s\r\n",  Watchdog::reasonName(Watchdog::lastBootReason()));
  return 0;
}

static int cli_unlock(int argc, const char** argv, Print& out) {
  if (!g_lock) {
    out.println("ERR: lock not initialized");
    return -1;
  }
  // 인자 있으면 임시 펄스 길이 적용 - v1.0에서는 미구현, 항상 설정값 사용
  if (argc >= 2) {
    out.printf("WARN: ignoring custom pulse_ms (use 'set pulse_ms %s')\r\n", argv[1]);
  }
  g_lock->trigger(SRC_CLI);
  out.println("OK: unlock triggered");
  return 0;
}

static int cli_relock(int argc, const char** argv, Print& out) {
  if (!g_lock) { out.println("ERR: lock not initialized"); return -1; }
  g_lock->forceRelock();
  out.println("OK: force relock");
  return 0;
}

static int cli_set(int argc, const char** argv, Print& out) {
  if (argc < 3) {
    out.println("Usage: set <key> <value>");
    out.println("  keys: pulse_ms, relock_ms, log_level, hs_log_level, led_bright,");
    out.println("        sensor_open_to, sensor_stuck_to,");
    out.println("        web_user, web_pass");
    return -1;
  }
  const char* k = argv[1];
  const char* v = argv[2];
  bool ok = false;

  if (strcmp(k, "pulse_ms") == 0) {
    ok = settings.setPulseMs((uint16_t)atoi(v));
    if (!ok) out.printf("ERR: range %d~%d\r\n", MIN_PULSE_MS, MAX_PULSE_MS);
  } else if (strcmp(k, "relock_ms") == 0) {
    ok = settings.setRelockMs((uint16_t)atoi(v));
    if (!ok) out.printf("ERR: range %d~%d\r\n", MIN_RELOCK_MS, MAX_RELOCK_MS);
  } else if (strcmp(k, "log_level") == 0) {
    ok = settings.setLogLevel((uint8_t)atoi(v));
    if (!ok) out.println("ERR: range 0~5");
  } else if (strcmp(k, "hs_log_level") == 0) {
    uint8_t lv = (uint8_t)atoi(v);
    ok = settings.setHsLogLevel(lv);
    if (!ok) out.println("ERR: range 0~2");
    else homeSpan.setLogLevel(lv);   // 즉시 적용
  } else if (strcmp(k, "led_bright") == 0) {
    ok = settings.setLedBrightness((uint8_t)atoi(v));
  } else if (strcmp(k, "sensor_open_to") == 0) {
    ok = settings.setSensorOpenTimeoutMs((uint16_t)atoi(v));
    if (!ok) out.printf("ERR: range %d~%d\r\n", MIN_SENSOR_TIMEOUT, MAX_SENSOR_TIMEOUT);
  } else if (strcmp(k, "sensor_stuck_to") == 0) {
    ok = settings.setSensorStuckTimeoutMs((uint16_t)atoi(v));
    if (!ok) out.printf("ERR: range %d~%d\r\n", MIN_SENSOR_TIMEOUT, MAX_SENSOR_TIMEOUT);
  } else if (strcmp(k, "web_user") == 0) {
    ok = settings.setWebUser(String(v));
    if (!ok) out.println("ERR: length 1~32");
  } else if (strcmp(k, "web_pass") == 0) {
    ok = settings.setWebPass(String(v));
    if (!ok) out.println("ERR: length 4~64");
  } else {
    out.printf("Unknown key: %s\r\n", k);
    return -1;
  }
  if (ok) out.printf("OK: %s = %s\r\n", k, v);
  return ok ? 0 : -1;
}

static int cli_get(int argc, const char** argv, Print& out) {
  const char* k = (argc >= 2) ? argv[1] : "all";
  bool all = (strcmp(k, "all") == 0);

  if (all || strcmp(k, "pulse_ms") == 0)  out.printf("pulse_ms  = %u\r\n", (unsigned)settings.pulseMs());
  if (all || strcmp(k, "relock_ms") == 0) out.printf("relock_ms = %u\r\n", (unsigned)settings.relockMs());
  if (all || strcmp(k, "log_level") == 0) out.printf("log_level = %u\r\n", (unsigned)settings.logLevel());
  if (all || strcmp(k, "web_user") == 0)  out.printf("web_user  = %s\r\n", settings.webUser().c_str());
  if (all || strcmp(k, "web_pass") == 0)  out.println("web_pass  = ***");   // 보안: 실제값 미표시
  return 0;
}

static int cli_log(int argc, const char** argv, Print& out) {
  if (argc < 2) {
    out.printf("Current log level: %u\r\n", (unsigned)settings.logLevel());
    out.println("Levels: 0=NONE 1=ERR 2=INFO 3=DEBUG 4=VRB 5=ALL");
    return 0;
  }
  uint8_t lvl = (uint8_t)atoi(argv[1]);
  if (settings.setLogLevel(lvl)) {
    out.printf("OK: log level = %u\r\n", lvl);
    return 0;
  }
  out.println("ERR: range 0~5");
  return -1;
}

static int cli_reboot(int argc, const char** argv, Print& out) {
  out.println("Rebooting in 500ms...");
  out.flush();
  delay(500);
  Watchdog::requestReboot(Watchdog::REASON_USER_REBOOT);
  return 0;  // never reached
}

// =====================================================================
// factory 명령 - settings 초기화 또는 전체 factory reset
// =====================================================================
//   factory settings : NVS settings만 초기화 (재부팅 안 함)
//                      펄스 시간/relock 시간/메일 자격증명 등이 기본값으로
//   factory all      : settings + WiFi 자격증명 + HomeKit 페어링 모두 초기화
//                      재부팅 후 첫 부팅 상태로 돌아감 (captive portal 진입)
//
// [factory all의 NVS flush 대기 패턴]
//   여러 NVS write 작업이 연속으로 수행되므로 각 단계 사이와 마지막 reboot
//   직전에 충분한 flush 대기를 둔다. ESP32 NVS는 page rotation 등 비동기
//   작업이 Preferences::end() 이후에도 이어지기 때문이다.
//
//     500ms (settings clear) → 500ms (WiFi clear) → 1500ms (HomeSpan X)
//     → requestReboot 내부에서 추가 1500ms → ESP.restart()
//
//   부록 H "NVS flush 가이드라인" 참고
static int cli_factory(int argc, const char** argv, Print& out) {
  if (argc < 2) {
    out.println("Usage: factory <settings|all>");
    out.println("  settings : reset NVS settings only");
    out.println("  all      : reset settings + HomeKit pairing");
    return -1;
  }
  if (strcmp(argv[1], "settings") == 0) {
    settings.resetToDefaults();
    out.println("OK: settings reset to defaults");
    return 0;
  }
  if (strcmp(argv[1], "all") == 0) {
    // NVS 작업을 단계별로 수행 - 각 단계 사이에 flush 대기 필요
    settings.resetToDefaults();
    delay(500);
    WifiManager::clearCredentials();      // WiFi 자격증명도 삭제 → 재부팅 시 AP 모드 진입
    delay(500);
    homeSpan.processSerialCommand("X");   // HomeSpan: 페어링 + 자격증명 삭제 (대규모 NVS)
    delay(1500);                          // HomeSpan NVS 작업 완료 대기
    out.println("OK: full factory reset, rebooting...");
    out.flush();
    Watchdog::requestReboot(Watchdog::REASON_FACTORY);
    return 0;
  }
  out.printf("Unknown subcommand: %s\r\n", argv[1]);
  return -1;
}

static int cli_test(int argc, const char** argv, Print& out) {
  if (argc < 2) {
    out.println("Usage: test <relay|led>");
    return -1;
  }
  if (strcmp(argv[1], "relay") == 0) {
    out.println("Relay test: ON for 200ms (does NOT trigger HomeKit state)");
    digitalWrite(PIN_RELAY, RELAY_ON);
    delay(200);
    digitalWrite(PIN_RELAY, RELAY_OFF);
    out.println("OK");
    return 0;
  }
  if (strcmp(argv[1], "led") == 0) {
    out.println("LED test: use led_ctrl::setState() directly");
    return 0;
  }
  out.printf("Unknown subcommand: %s\r\n", argv[1]);
  return -1;
}

// =====================================================================
// hap 명령 - HomeKit 페어링 관리
// =====================================================================
//   hap status : 현재 페어링 정보 안내 (HomeSpan 'i' 명령으로 직접 조회 권장)
//   hap unpair : 모든 컨트롤러 페어링 해제 후 재부팅
//
// [NVS flush 대기]
//   homeSpan.processSerialCommand("X")는 HomeSpan의 NVS 영역에서 페어링
//   정보 + 자격증명을 모두 삭제하는 대규모 작업이다. page rotation이
//   비동기로 이어지므로 reboot 전 1500ms 대기로 NVS commit 완료를 보장.
//
//   부록 H "NVS flush 가이드라인" 참고
static int cli_hap(int argc, const char** argv, Print& out) {
  if (argc < 2 || strcmp(argv[1], "status") == 0) {
    // HomeSpan 'i' 명령 = info 출력. 시리얼로만 가능하므로 안내만
    out.println("Tip: type 'i' directly in HomeSpan CLI prompt for full pairing info");
    out.printf("Setup code (default): %s\r\n", HK_DEFAULT_SETUP_CODE);
    return 0;
  }
  if (strcmp(argv[1], "unpair") == 0) {
    homeSpan.processSerialCommand("X");
    delay(1500);                          // HomeSpan NVS 작업 완료 대기 (대규모)
    out.println("OK: all controllers unpaired, rebooting...");
    out.flush();
    ESP.restart();
    return 0;
  }
  out.printf("Unknown subcommand: %s\r\n", argv[1]);
  return -1;
}

// WiFi 관리 명령
static int cli_wifi(int argc, const char** argv, Print& out) {
  const char* sub = (argc >= 2) ? argv[1] : "status";

  if (strcmp(sub, "status") == 0) {
    out.printf("Mode      : %s\r\n",
               WifiManager::currentMode() == WifiManager::MODE_AP ? "AP (captive portal)" :
               WifiManager::currentMode() == WifiManager::MODE_STA ? "STA" : "UNKNOWN");
    out.printf("Has creds : %s\r\n", WifiManager::hasCredentials() ? "yes" : "no");
    if (WifiManager::hasCredentials()) {
      out.printf("SSID      : %s\r\n", WifiManager::ssid().c_str());
    }
    if (WiFi.status() == WL_CONNECTED) {
      out.printf("Connected : %s\r\n", WiFi.SSID().c_str());
      out.printf("IP        : %s\r\n", WiFi.localIP().toString().c_str());
      out.printf("RSSI      : %d dBm\r\n", WiFi.RSSI());
    } else if (WifiManager::currentMode() == WifiManager::MODE_AP) {
      out.printf("AP IP     : %s\r\n", WiFi.softAPIP().toString().c_str());
      out.printf("AP clients: %u\r\n", (unsigned)WiFi.softAPgetStationNum());
    }
    return 0;
  }

  // -------------------------------------------------------------------
  // wifi reset : WiFi 자격증명 삭제 후 재부팅 → captive portal 진입
  // -------------------------------------------------------------------
  // 라우터 PW가 변경되었거나 새 라우터로 이사한 경우 사용. 페어링 정보와
  // settings는 보존되므로 새 SSID/PW만 입력하면 즉시 정상 동작.
  //
  // [NVS flush 대기 800ms]
  //   clearCredentials()는 우리 namespace에서 SSID/PW 두 키를 remove.
  //   단일 namespace의 remove × 2 작업의 page rotation 완료에 800ms 충분.
  if (strcmp(sub, "reset") == 0) {
    out.println("Clearing WiFi credentials and rebooting...");
    out.flush();
    WifiManager::clearCredentials();
    delay(800);                         // NVS flush 대기
    ESP.restart();
    return 0;
  }

  // -------------------------------------------------------------------
  // wifi portal : 강제로 captive portal 모드 진입 (현장 디버깅용)
  // -------------------------------------------------------------------
  // 동작은 wifi reset과 동일. 명령 이름만 다름. 의미적 차이는:
  //   - reset : "라우터 비밀번호가 바뀌었으니 다시 입력하겠다"
  //   - portal: "지금 즉시 portal에 접속해서 설정을 만지고 싶다"
  // 사용자 의도를 명확히 하기 위해 두 가지 alias 제공.
  if (strcmp(sub, "portal") == 0) {
    // 강제로 AP 모드 진입 - 자격증명 임시 삭제 효과
    out.println("Forcing captive portal mode (credentials cleared)...");
    out.flush();
    WifiManager::clearCredentials();
    delay(800);                         // NVS flush 대기
    ESP.restart();
    return 0;
  }

  out.printf("Unknown subcommand: %s\r\n", sub);
  out.println("Usage: wifi <status|reset|portal>");
  return -1;
}

// Watchdog 명령
static int cli_wdt(int argc, const char** argv, Print& out) {
  const char* sub = (argc >= 2) ? argv[1] : "status";

  if (strcmp(sub, "status") == 0) {
    Watchdog::printStatus(out);
    return 0;
  }
  if (strcmp(sub, "history") == 0) {
    Watchdog::printHistory(out);
    return 0;
  }
  out.printf("Unknown subcommand: %s\r\n", sub);
  out.println("Usage: wdt <status|history>");
  return -1;
}

// =====================================================================
// time - NTP 동기화 상태 + 현재 시각 (UTC/로컬 병기)
// -----------------------------------------------------------------------------
// offset 적용 여부를 눈으로 바로 확인할 수 있게 UTC와 로컬 시각을 나란히 찍는다.
//   둘의 차이가 설정한 offset과 일치하면 타임존이 제대로 먹은 것.
// =====================================================================
static int cli_time(int argc, const char** argv, Print& out) {
  (void)argc; (void)argv;

  int32_t offSec = settings.gmtOffsetSec();
  int offH = (int)(offSec / 3600);
  int offM = (int)((offSec % 3600) / 60);

  out.println("=== Time Status ===");
  out.printf("NTP synced   : %s\r\n", TimeProvider::isSynced() ? "YES" : "NO");
  out.printf("GMT offset   : %+d:%02d (%ld sec)\r\n",
             offH, offM < 0 ? -offM : offM, (long)offSec);

  if (!TimeProvider::isSynced()) {
    out.println("Current time : (not synced yet - showing uptime only)");
    out.printf("Uptime       : %lu sec\r\n", (unsigned long)(millis() / 1000));
    return 0;
  }

  time_t utc = TimeProvider::epochNow();   // epoch(UTC) 초

  // UTC 분해 (gmtime)
  struct tm gm;
  gmtime_r(&utc, &gm);
  out.printf("UTC time     : %04d-%02d-%02d %02d:%02d:%02d\r\n",
             gm.tm_year + 1900, gm.tm_mon + 1, gm.tm_mday,
             gm.tm_hour, gm.tm_min, gm.tm_sec);

  // 로컬 시각 (적용된 TZ 기반) - formatTimestamp 재사용
  char local[24];
  TimeProvider::formatTimestamp(local, sizeof(local));
  out.printf("Local time   : %s\r\n", local);

  // 동기화 후 경과
  uint32_t syncAgo = (millis() - TimeProvider::lastSyncMs()) / 1000;
  out.printf("Last sync    : %lu sec ago\r\n", (unsigned long)syncAgo);

  // 검증 힌트: UTC + offset == local 이어야 함
  out.println("(Local should equal UTC + GMT offset)");
  return 0;
}

// ---------------------------------------------------------------------
// Door sensor
// ---------------------------------------------------------------------
static int cli_sensor(int argc, const char** argv, Print& out) {
  const char* sub = (argc >= 2) ? argv[1] : "status";

  if (strcmp(sub, "status") == 0) {
    out.printf("Door sensor:\r\n");
    out.printf("  Enabled (NVS) : %s\r\n", settings.sensorEnabled() ? "true" : "false");
    out.printf("  Available     : %s\r\n", DoorSensor::isAvailable() ? "true" : "false");
    if (DoorSensor::isAvailable()) {
      out.printf("  Current state : %s\r\n", DoorSensor::isOpen() ? "OPEN" : "CLOSED");
      out.printf("  Last change   : %lu ms ago\r\n",
                 (unsigned long)(millis() - DoorSensor::lastChangeMs()));
    }
    out.printf("  Open timeout  : %u ms\r\n", (unsigned)settings.sensorOpenTimeoutMs());
    out.printf("  Stuck timeout : %u ms\r\n", (unsigned)settings.sensorStuckTimeoutMs());
    out.printf("  Pin           : GPIO%d (INPUT_PULLUP)\r\n", PIN_DOOR_SENSOR);
    return 0;
  }
  if (strcmp(sub, "enable") == 0 && argc >= 3) {
    bool b = (strcmp(argv[2], "on") == 0 || strcmp(argv[2], "1") == 0 ||
              strcmp(argv[2], "true") == 0);
    settings.setSensorEnabled(b);
    out.printf("OK: sensor_enabled = %s (reboot required)\r\n", b ? "true" : "false");
    return 0;
  }
  out.printf("Unknown subcommand: %s\r\n", sub);
  out.println("Usage: sensor <status|enable on/off>");
  return -1;
}

// ---------------------------------------------------------------------
// Email notifier
// ---------------------------------------------------------------------
static int cli_mail(int argc, const char** argv, Print& out) {
  const char* sub = (argc >= 2) ? argv[1] : "status";

  if (strcmp(sub, "status") == 0) {
    out.printf("Email notifier:\r\n");
    out.printf("  Enabled       : %s\r\n", settings.mailEnabled() ? "true" : "false");
    out.printf("  From          : %s\r\n",
               settings.mailFrom().length() > 0 ? settings.mailFrom().c_str() : "(not set)");
    out.printf("  Pass set      : %s\r\n", settings.mailPass().length() > 0 ? "yes" : "no");
    out.printf("  To            : %s\r\n",
               settings.mailTo().length() > 0 ? settings.mailTo().c_str() : "(=from)");
    out.printf("  Event mask    : 0x%02X\r\n", settings.mailEventMask());
    out.printf("  Queue depth   : %u\r\n", Notifier::queueDepth());
    out.printf("  Last IP saved : %s\r\n",
               settings.mailLastIp().length() > 0 ? settings.mailLastIp().c_str() : "(none)");
    return 0;
  }
  if (strcmp(sub, "enable") == 0 && argc >= 3) {
    bool b = (strcmp(argv[2], "on") == 0 || strcmp(argv[2], "1") == 0 ||
              strcmp(argv[2], "true") == 0);
    settings.setMailEnabled(b);
    out.printf("OK: mail_enabled = %s\r\n", b ? "true" : "false");
    return 0;
  }
  if (strcmp(sub, "test") == 0) {
    if (!settings.mailEnabled()) {
      out.println("ERR: mail not enabled");
      return -1;
    }
    if (settings.mailFrom().length() == 0 || settings.mailPass().length() == 0) {
      out.println("ERR: missing credentials");
      return -1;
    }
    String body = "CLI 테스트 메일 - uptime ";
    body += String(millis() / 1000);
    body += "초\r\n펌웨어: " FW_VERSION "\r\n";
    bool ok = Notifier::send(Notifier::EVT_TEST,
                              "[FABLE GateOpener] CLI 테스트 메일", body);
    out.printf("%s: queued for delivery\r\n", ok ? "OK" : "FAIL");
    return ok ? 0 : -1;
  }
  out.printf("Unknown subcommand: %s\r\n", sub);
  out.println("Usage: mail <status|enable on/off|test>");
  return -1;
}
