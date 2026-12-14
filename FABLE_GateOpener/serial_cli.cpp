// =============================================================================
// serial_cli.cpp
//   CLI command dispatcher + individual command implementations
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
// Internal state
// =====================================================================
static DevDoorLock* g_lock = nullptr;

// Serial input accumulation buffer
static char     g_lineBuf[128];
static size_t   g_lineLen = 0;

// Maximum number of tokenised arguments
#define MAX_ARGV  8

// =====================================================================
// Tokenise - split on spaces, modifies in place
// =====================================================================
// line must be mutable (' ' → '\0' substitution). argv are pointers into line.
// Quote handling is not supported in v1.0 (if needed, commands such as set web_pass that
// take the last argument whole handle it separately)
static int tokenize(char* line, const char** argv, int maxArgv) {
  int argc = 0;
  char* p = line;
  while (*p && argc < maxArgv) {
    while (*p == ' ' || *p == '\t') p++;   // skip leading spaces
    if (!*p) break;
    argv[argc++] = p;
    while (*p && *p != ' ' && *p != '\t') p++;
    if (!*p) break;
    *p++ = '\0';
  }
  return argc;
}

// =====================================================================
// Individual command implementations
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
// Command table - the OZSYSTEM standard pattern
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
// Dispatcher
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

  // make a mutable copy for tokenising
  char buf[128];
  strncpy(buf, line, sizeof(buf) - 1);
  buf[sizeof(buf) - 1] = '\0';

  const char* argv[MAX_ARGV];
  int argc = tokenize(buf, argv, MAX_ARGV);
  if (argc == 0) return 0;
  return dispatch(argc, argv, out);
}

void Cli::handleSerial() {
  // HomeSpan polls serial input by itself.
  // Our CLI accumulates lines separately before processing, but it shares the serial
  // port with HomeSpan, so the following rules apply to avoid conflicts:
  //   - HomeSpan takes priority (serial is handled inside homeSpan.poll())
  //   - our CLI takes commands from the Web Console instead of serial
  //
  // Serial is for HomeSpan only; our CLI works only from the Web Console.
  // (if HomeSpan and line-accumulating input read serial at the same time, both break)
  //
  // If our commands are wanted on serial too, they will be moved to another UART port later.
  (void)0;
}

// =====================================================================
// Command implementations
// =====================================================================
static int cli_help(int argc, const char** argv, Print& out) {
  if (argc >= 2) {
    // help for an individual command
    for (size_t i = 0; i < CLI_TABLE_SIZE; ++i) {
      if (strcmp(argv[1], CLI_TABLE[i].cmd) == 0) {
        out.printf("%-8s  %s\r\n", CLI_TABLE[i].cmd, CLI_TABLE[i].help);
        return 0;
      }
    }
    out.printf("Unknown command: %s\r\n", argv[1]);
    return -1;
  }
  // full list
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

  // NTP time sync state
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
  // if an argument is given, apply a temporary pulse length - not implemented in v1.0, the setting is always used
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
    else homeSpan.setLogLevel(lv);   // applied at once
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
  if (all || strcmp(k, "web_pass") == 0)  out.println("web_pass  = ***");   // security: the real value is not shown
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
// factory command - reset settings or a full factory reset
// =====================================================================
//   factory settings : reset only the NVS settings (no reboot)
//                      pulse time/relock time/mail credentials etc. go back to defaults
//   factory all      : reset settings + Wi-Fi credentials + HomeKit pairing
//                      after the reboot it returns to the first-boot state (enters the captive portal)
//
// [NVS flush wait pattern of factory all]
//   Several NVS write operations run in a row, so leave enough flush time between
//   each step and right before the final reboot. ESP32 NVS continues asynchronous
//   work such as page rotation even after Preferences::end().
//
//     500ms (settings clear) → 500ms (WiFi clear) → 1500ms (HomeSpan X)
//     → a further 1500ms inside requestReboot → ESP.restart()
//
//   See Appendix H "NVS flush guidelines"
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
    // perform the NVS operations step by step - a flush wait is needed between steps
    settings.resetToDefaults();
    delay(500);
    WifiManager::clearCredentials();      // also delete the Wi-Fi credentials → enter AP mode after the reboot
    delay(500);
    homeSpan.processSerialCommand("X");   // HomeSpan: delete pairing + credentials (large NVS job)
    delay(1500);                          // wait for HomeSpan's NVS work to finish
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
// hap command - HomeKit pairing management
// =====================================================================
//   hap status : show the current pairing information (querying directly with HomeSpan's 'i' command is recommended)
//   hap unpair : remove every controller pairing, then reboot
//
// [NVS flush wait]
//   homeSpan.processSerialCommand("X") is a large job that deletes all pairing data
//   + credentials in HomeSpan's NVS area. Page rotation continues asynchronously, so
//   a 1500ms wait before the reboot guarantees the NVS commit completes.
//
//   See Appendix H "NVS flush guidelines"
static int cli_hap(int argc, const char** argv, Print& out) {
  if (argc < 2 || strcmp(argv[1], "status") == 0) {
    // HomeSpan 'i' command = print info. It only works over serial, so just give guidance
    out.println("Tip: type 'i' directly in HomeSpan CLI prompt for full pairing info");
    out.printf("Setup code (default): %s\r\n", HK_DEFAULT_SETUP_CODE);
    return 0;
  }
  if (strcmp(argv[1], "unpair") == 0) {
    homeSpan.processSerialCommand("X");
    delay(1500);                          // wait for HomeSpan's NVS work to finish (large)
    out.println("OK: all controllers unpaired, rebooting...");
    out.flush();
    ESP.restart();
    return 0;
  }
  out.printf("Unknown subcommand: %s\r\n", argv[1]);
  return -1;
}

// Wi-Fi management commands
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
  // wifi reset : delete the Wi-Fi credentials, then reboot → enter the captive portal
  // -------------------------------------------------------------------
  // Use it when the router PW changed or you moved to a new router. Pairing data and
  // settings are kept, so it works at once after entering just the new SSID/PW.
  //
  // [NVS flush wait 800ms]
  //   clearCredentials() removes the two SSID/PW keys in our namespace.
  //   800ms is enough for the page rotation of 2 removes in a single namespace to complete.
  if (strcmp(sub, "reset") == 0) {
    out.println("Clearing WiFi credentials and rebooting...");
    out.flush();
    WifiManager::clearCredentials();
    delay(800);                         // NVS flush wait
    ESP.restart();
    return 0;
  }

  // -------------------------------------------------------------------
  // wifi portal : force entry into captive portal mode (for on-site debugging)
  // -------------------------------------------------------------------
  // The behaviour is the same as wifi reset; only the command name differs. The difference in meaning:
  //   - reset : "the router password changed, so I will enter it again"
  //   - portal: "I want to get into the portal right now and adjust the settings"
  // Two aliases are provided to make the user's intent clear.
  if (strcmp(sub, "portal") == 0) {
    // force AP mode - the effect of deleting the credentials temporarily
    out.println("Forcing captive portal mode (credentials cleared)...");
    out.flush();
    WifiManager::clearCredentials();
    delay(800);                         // NVS flush wait
    ESP.restart();
    return 0;
  }

  out.printf("Unknown subcommand: %s\r\n", sub);
  out.println("Usage: wifi <status|reset|portal>");
  return -1;
}

// Watchdog commands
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
// time - NTP sync state + current time (UTC and local side by side)
// -----------------------------------------------------------------------------
// UTC and local time are printed side by side so you can see at a glance whether the offset is applied.
//   If their difference matches the configured offset, the time zone took effect.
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

  time_t utc = TimeProvider::epochNow();   // epoch (UTC) seconds

  // split UTC (gmtime)
  struct tm gm;
  gmtime_r(&utc, &gm);
  out.printf("UTC time     : %04d-%02d-%02d %02d:%02d:%02d\r\n",
             gm.tm_year + 1900, gm.tm_mon + 1, gm.tm_mday,
             gm.tm_hour, gm.tm_min, gm.tm_sec);

  // local time (based on the applied TZ) - reuses formatTimestamp
  char local[24];
  TimeProvider::formatTimestamp(local, sizeof(local));
  out.printf("Local time   : %s\r\n", local);

  // time since the sync
  uint32_t syncAgo = (millis() - TimeProvider::lastSyncMs()) / 1000;
  out.printf("Last sync    : %lu sec ago\r\n", (unsigned long)syncAgo);

  // verification hint: UTC + offset must == local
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
    String body = "CLI test mail - uptime ";
    body += String(millis() / 1000);
    body += " s\r\nFirmware: " FW_VERSION "\r\n";
    bool ok = Notifier::send(Notifier::EVT_TEST,
                              "[FABLE GateOpener] CLI test mail", body);
    out.printf("%s: queued for delivery\r\n", ok ? "OK" : "FAIL");
    return ok ? 0 : -1;
  }
  out.printf("Unknown subcommand: %s\r\n", sub);
  out.println("Usage: mail <status|enable on/off|test>");
  return -1;
}
