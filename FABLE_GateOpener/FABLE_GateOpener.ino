// =============================================================================
// FABLE_GateOpener.ino — main sketch
//
//   FABLE GateOpener
//   Apple HomeKit Door Controller via Interphone Pulse
//
//   ─────────────────────────────────────────────────────────────────────
//   OZSYSTEM IoT Series #2
//     #1 FABLE KEY        — iPhone BLE proximity automatic door lock (2026.04)
//     #2 FABLE GateOpener — HomeKit intercom pulse controller   ← this project
//
//   Author : Woo Hyuk Joon / OZ-Systems
//   License: CC BY-NC 4.0
//   Book   : "FABLE GateOpener — Upgrade Your Intercom with ESP32"
//   ─────────────────────────────────────────────────────────────────────
//
//   [Boot flow]
//     1) load Serial/Settings/WifiManager
//     2) branch on whether credentials are held
//        - if yes: STA mode + start HomeSpan (normal operation)
//        - if no:  AP mode + Captive Portal (initial Wi-Fi setup)
//     3) per-mode loop()
//
//   [Build environment]
//     - Arduino IDE 2.x or PlatformIO
//     - ESP32-S3 board: "ESP32S3 Dev Module"
//     - libraries: HomeSpan v2.1.8 or later (with PR #950)
//                  EMailSender v3.0.13 or later
//                   Adafruit NeoPixel
//     - Partition Scheme: 16M Flash recommended
//     - PSRAM: OPI PSRAM
//     - USB CDC On Boot: Enabled
//
//   [First-boot user experience]
//     1. power the board → no credentials detected
//     2. brings up the AP 'GateOpener-XXXXXX' (open AP, last 6 MAC digits)
//     3. select that AP in the iPhone Wi-Fi settings → the captive page appears automatically
//     4. pick the home SSID from the nearby Wi-Fi scan results, enter the PW
//     5. save → automatic reboot → STA mode + HomeSpan advertising
//     6. iPhone Home app → Add Accessory → enter the Setup Code (466-37-726)
//
//   [Related chapters]
//     - Ch 5  overall design (the 13-step initialisation of setup/loop in this file)
//     - Ch 11 WifiManager + Captive Portal
//     - Ch 7  the 8-state FSM of hap_lock
//     - Appendix G handling mesh Wi-Fi (setScanMethod + enableWiFiRescan, two stages)
//     - Appendix H NVS flush guidelines (safe wait times before a reboot)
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

// Boot mode
static WifiManager::Mode g_mode    = WifiManager::MODE_UNKNOWN;
static DevDoorLock*      g_lock    = nullptr;
static DevContactSensor* g_contact = nullptr;

// Door sensor change → routed to both DevDoorLock and DevContactSensor
static void onDoorSensorChange(bool isOpen) {
  if (g_lock) g_lock->onSensorChange(isOpen);
  if (g_contact) g_contact->update(isOpen);
}

// =====================================================================
// STA mode setup - HomeSpan + LockMechanism normal operation
// =====================================================================
static void setupStation() {
  LOGI("BOOT", "Starting STA mode with HomeSpan");

  // safe initialisation of the relay pin (ahead of HomeSpan starting)
  pinMode(PIN_RELAY, OUTPUT);
  digitalWrite(PIN_RELAY, RELAY_OFF);

  // ===================================================================
  // [Handling mesh Wi-Fi 1/2] at boot — scan all channels + sort by RSSI
  // ===================================================================
  //
  // The first trap in a home with mesh routers (ASUS AiMesh, ipTIME mesh, Google Nest WiFi
  // etc.), where several APs broadcast the same SSID.
  //
  // [The problem]
  //   The default ESP32 Arduino scan method is WIFI_FAST_SCAN.
  //   It stops scanning as soon as it finds the first matching AP and tries to connect to it.
  //   → if a weak AP on channel 1 answers first, it tries that one and association fails;
  //     the strong AP on channel 6 with the same SSID is never even tried.
  //   Placed somewhere other than the living room, such as the entrance, it tries to catch
  //   a distant AP that was scanned first even though a quite different AP is close, and boot hangs.
  //
  // [Fix]
  //   WIFI_ALL_CHANNEL_SCAN: scan every channel to the end
  //   default sort method WIFI_CONNECT_AP_BY_SIGNAL: sort the results by RSSI strength
  //   → try to connect to the strongest BSSID among the APs matching the SSID
  //
  // [Difference from specifying the BSSID directly]
  //   One can also call scanNetworks() directly and then begin() with an explicit BSSID,
  //   but that ties it to the BSSID with no fallback (if the first choice fails, it just stops).
  //   The setScanMethod approach used here has ESP-IDF retry the second BSSID internally
  //   when the first fails, so it is much more robust on a mesh.
  //
  // [Trade-off]
  //   About 2~3 s more until connect at boot (the cost of scanning every channel).
  //   In return it avoids the trap of being tied to a weak AP and retrying forever.
  //
  //   See Appendix G "Handling mesh Wi-Fi"
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);

  // pass the Wi-Fi credentials to HomeSpan
  // this makes HomeSpan start STA at once without the serial 'W' prompt
  homeSpan.setWifiCredentials(
    WifiManager::ssid().c_str(),
    WifiManager::pass().c_str()
  );

  // ===================================================================
  // [Handling mesh Wi-Fi 2/2] in operation — automatic roaming
  // ===================================================================
  //
  // With setScanMethod above the first connection catches the strongest AP, but once
  // connected the ESP32 stays tied to that AP. Unlike ordinary appliances an IoT device is
  // usually on 24/7, so over time the following can happen:
  //   - one of the mesh nodes reboots, it temporarily catches a weaker node, and stays
  //     there even after the original strong node comes back
  //   - environmental changes such as furniture layout/doors opening change the signal pattern
  //   - RSSI varies a lot, especially when built into an intercom box
  //
  // [What enableWiFiRescan does]
  //   periodically scans every channel in the background for other APs with the same SSID
  //   when it finds an AP at least thresh (dBm) stronger than the currently connected AP:
  //     drops the existing connection → reconnects to the new AP (a few seconds without traffic)
  //
  // [Why these parameters]
  //   iTime  = 1   : 1 minute until the first rescan
  //                  right after boot, settling time for HomeKit pairing etc. is needed
  //   pTime  = 60  : every 60 minutes after that
  //                  too short (e.g. 5 min) hurts usability with dropouts every time
  //                  60 minutes is about 24 times a day, enough to track environmental changes
  //   thresh = 5   : switch only on a difference of 5 dBm or more
  //                  locations clearly apart, like living room vs entrance, usually differ by 10+ dBm
  //                  3 dBm or less is the noise zone and would cause frequent roaming, so avoided
  //
  // [Effect on HomeKit]
  //   on roaming the mDNS advertisement stops for a few seconds and is re-advertised on the new BSSID.
  //   The iPhone Home app follows this automatically, so it is almost transparent to the user.
  //   However, the first command right after roaming may be slightly delayed.
  homeSpan.enableWiFiRescan(1, 60, 5);

  // HomeSpan's own log level - uses the value loaded from NVS (default 0)
  // can be changed dynamically from the Web Console / CLI
  homeSpan.setLogLevel(settings.hsLogLevel());
  homeSpan.setSketchVersion(FW_VERSION);
  // setStatusPin not used - LedManager drives the WS2812 pixel directly
  homeSpan.setPairingCode(HK_DEFAULT_SETUP_CODE);

  homeSpan.begin(HK_CATEGORY, HK_DISPLAY_NAME, HK_DISPLAY_NAME);

  // accessory registration
  new SpanAccessory();
    new Service::AccessoryInformation();
      new Characteristic::Identify();
      new Characteristic::Manufacturer(HK_MANUFACTURER);
      new Characteristic::Model(HK_MODEL);
      new Characteristic::Name(HK_DISPLAY_NAME);
      new Characteristic::SerialNumber(FW_NAME "-001");
      new Characteristic::FirmwareRevision(FW_VERSION);

    g_lock = new DevDoorLock();

    // add the ContactSensor service only in sensor-on mode
    // → it changes the HAP database, so a reboot is needed when the toggle changes
    if (settings.sensorEnabled()) {
      g_contact = new DevContactSensor();
      LOGI("BOOT", "ContactSensor service registered with HAP");
    }

  // door sensor initialisation (branches inside on settings.sensorEnabled())
  DoorSensor::begin();
  DoorSensor::onChange(onDoorSensorChange);

  // CLI / button
  Cli::begin(g_lock);
  BootButton::begin(g_lock);

  // start NTP time sync — only meaningful in STA mode
  //   a separate task waits for the Wi-Fi connection → NTP sync → re-sync every 24 hours
  //   before sync, logs show millis() elapsed time; after sync, "YYMMDD-HH:MM:SS.mmm"
  //   see Appendix J "NTP time synchronization"
  TimeProvider::begin();

  // show that an STA connection is being attempted (yellow blink until Wi-Fi connects + HAP advertises)
  // the DevDoorLock constructor already changed it to IDLE once, but STA_CONN overrides it here
  // → after the actual connection, the first loop() must return it naturally to IDLE by looking at the STA state
  LedManager::setState(LedManager::STATE_STA_CONN);

  LOGI("BOOT", "STA setup complete");
}

// =====================================================================
// AP mode setup - initial Wi-Fi setup through the Captive Portal
// =====================================================================
static void setupAccessPoint() {
  LOGI("BOOT", "Starting AP mode (no WiFi credentials)");

  // the relay is kept safe in every mode
  pinMode(PIN_RELAY, OUTPUT);
  digitalWrite(PIN_RELAY, RELAY_OFF);

  if (!WifiManager::startAP()) {
    LOGE("BOOT", "Failed to start AP mode, rebooting in 5s");
    delay(5000);
    ESP.restart();
  }

  CaptivePortal::begin();
  LedManager::setState(LedManager::STATE_AP);

  // the BOOT button works in AP mode too (10 s long press = factory reset possible)
  BootButton::begin(nullptr);   // lock=null → short presses are ignored

  LOGI("BOOT", "AP setup complete. Connect to WiFi 'GateOpener-XXXXXX' and open any URL.");
}

// =====================================================================
// setup
// =====================================================================
void setup() {
  Serial.begin(115200);
  delay(200);

  // boot banner - shows the FABLE series identity
  Serial.println();
  Serial.println("==============================================");
  Serial.println("  FABLE GateOpener");
  Serial.printf ("  v%s  (Build: %s)\r\n", FW_VERSION, FW_BUILD_DATE);
  Serial.println("  Apple HomeKit Door Controller");
  Serial.println("  via Interphone Pulse");
  Serial.println("");
  Serial.println("  Author : Woo Hyuk Joon (OZ-Systems)");
  Serial.println("  Series : OZSYSTEM IoT Series #2");
  Serial.println("  License: CC BY-NC 4.0");
  Serial.println("==============================================");

  // the log ring buffer comes first (before Logger is first called)
  RingLog::begin();

  // load NVS settings - first, because LedManager uses the LED brightness in NVS
  settings.begin();
  WifiManager::begin();

  // LED manager - applies settings.ledBrightness()
  LedManager::begin();
  LedManager::setState(LedManager::STATE_BOOT);

  // watchdog - uses NVS, so after settings.begin()
  Watchdog::begin();

  // Notifier - starts the queue/task. Actual sending happens after the Wi-Fi connection
  Notifier::begin();

  LOGI("BOOT", "Settings loaded: pulse=%ums relock=%ums log=%u",
       (unsigned)settings.pulseMs(),
       (unsigned)settings.relockMs(),
       (unsigned)settings.logLevel());

  // decide the boot mode
  g_mode = WifiManager::resolveBootMode();

  if (g_mode == WifiManager::MODE_STA) {
    setupStation();
  } else {
    setupAccessPoint();
  }
}

// =====================================================================
// loop - branch by mode
// =====================================================================
// =====================================================================
// STA mode first-connection timeout - AP fallback if Wi-Fi never connects
// =====================================================================
// If the first Wi-Fi connection fails within 90 s, force AP mode while keeping the credentials
// If it ever connected, defer to the watchdog's 5 min + 5 retries policy
#define STA_FIRST_CONNECT_TIMEOUT_MS  90000UL

void loop() {
  // watchdog: call on every loop iteration (HW WDT kick + hang detection)
  Watchdog::poll();

  if (g_mode == WifiManager::MODE_STA) {
    homeSpan.poll();
    Watchdog::heartbeatHomeSpan();   // homeSpan.poll() returned normally = alive

    BootButton::poll();
    DoorSensor::poll();   // door sensor debounce (returns at once when unused)

    // WebConsole polling - but it starts after the Wi-Fi connection
    static bool s_webStarted = false;
    if (s_webStarted) {
      WebConsole::poll();
    }

    // watch the STA first-connection timeout — AP fallback if never connected within 90 s
    //
    // [Purpose]
    //   detect that the original SSID/PW changed or the router died.
    //   Force AP mode so the user can enter new credentials in the captive portal.
    //
    // [Important: NVS flush protection]
    //   setForceApFallback(true) calls NVS putBool() → a flash write happens.
    //   ESP-IDF NVS continues asynchronous work such as page rotation even after commit.
    //   Calling ESP.restart() too soon can corrupt NVS with a partial write, and in the
    //   worst case even affect the adjacent PHY/Wi-Fi calibration area, causing RF trouble
    //   such as the AP not broadcasting on the next boot.
    //   A 1 s wait is the safety margin until page rotation completes.
    //   See Appendix H "NVS flush guidelines"
    static bool     s_everConnected = false;
    static uint32_t s_staBootMs     = millis();
    if (!s_everConnected) {
      uint32_t elapsed = millis() - s_staBootMs;
      if (elapsed > STA_FIRST_CONNECT_TIMEOUT_MS) {
        LOGE("BOOT", "STA failed to connect within %us, switching to AP fallback",
             (unsigned)(STA_FIRST_CONNECT_TIMEOUT_MS / 1000));
        WifiManager::setForceApFallback(true);
        delay(1000);                      // NVS flush wait (setForceApFallback writes NVS)
        Watchdog::requestReboot(Watchdog::REASON_WIFI_FAIL);
      }
    }

    // detect Wi-Fi connection state changes - switch the LED display automatically
    static bool s_wasConnected = false;
    static uint32_t s_lastCheckMs = 0;
    uint32_t now = millis();
    if (now - s_lastCheckMs >= 500) {
      s_lastCheckMs = now;
      bool connected = (WiFi.status() == WL_CONNECTED);
      if (connected != s_wasConnected) {
        s_wasConnected = connected;
        if (connected) {
          s_everConnected = true;   // first connection succeeded → stop watching the timeout
          // connected - to IDLE unless the door is pulsing
          if (g_lock && g_lock->currentState() == DevDoorLock::ST_SECURED) {
            LedManager::setState(LedManager::STATE_IDLE);
          }
          LOGI("WIFI", "Connected, IP=%s RSSI=%d", WiFi.localIP().toString().c_str(), WiFi.RSSI());

          // start WebConsole on the first connection (once only)
          if (!s_webStarted) {
            WebConsole::begin(g_lock);
            s_webStarted = true;

            // Notifier - IP notice + notice on an abnormal boot
            Notifier::notifyIpAvailable(WiFi.localIP());
            Notifier::notifyBootReasonIfAbnormal();
          }
        } else {
          // connection lost - show reconnect attempt
          LedManager::setState(LedManager::STATE_STA_CONN);
          LOGI("WIFI", "Disconnected, reconnecting...");
        }
      }
    }
  } else {
    CaptivePortal::poll();
    BootButton::poll();
    // in AP mode HomeSpan is not used, so the heartbeat is explicit
    Watchdog::heartbeatHomeSpan();
  }
}
