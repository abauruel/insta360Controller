#include <Arduino.h>
#include <NimBLEDevice.h>
#include <vector>

// BLE advertisement probe for YOCTOP YSG05A.
// This passively scans advertisements; it does not connect or alter the remote.
namespace {
constexpr uint32_t SCAN_SECONDS = 0; // 0 means scan continuously.
constexpr uint32_t REPORT_INTERVAL_MS = 1800;

String bytesToHex(const std::vector<uint8_t> &bytes) {
  String out;
  out.reserve(bytes.size() * 2);
  for (uint8_t value : bytes) {
    if (value < 0x10) out += '0';
    out += String(value, HEX);
  }
  out.toUpperCase();
  return out;
}

class ScanCallbacks final : public NimBLEScanCallbacks {
public:
  void onResult(const NimBLEAdvertisedDevice *device) override {
    if (device == nullptr) return;

    const String name = device->haveName() ? String(device->getName().c_str()) : String("(sem nome)");
    const String key = String(device->getAddress().toString().c_str()) + "|" + name;
    const String payload = bytesToHex(device->getPayload());
    const uint32_t now = millis();
    const bool isLikelyTarget = name.indexOf("YOCTOP") >= 0 || name.indexOf("YSG") >= 0 ||
                                name.indexOf("Insta") >= 0 || name.indexOf("Remote") >= 0;

    int slot = -1;
    for (size_t i = 0; i < deviceKeys_.size(); ++i) {
      if (deviceKeys_[i] == key) { slot = static_cast<int>(i); break; }
    }
    if (slot < 0) {
      deviceKeys_.push_back(key);
      lastPayloads_.push_back(payload);
      lastReportMs_.push_back(now);
      slot = static_cast<int>(deviceKeys_.size() - 1);
      report(device, name, payload, isLikelyTarget);
      return;
    }

    const bool payloadChanged = payload != lastPayloads_[slot];
    const bool due = now - lastReportMs_[slot] >= REPORT_INTERVAL_MS;
    // Unnamed BLE remotes are common. Log every payload change for every device,
    // and only repeat unchanged packets periodically for likely target names.
    if (!payloadChanged && (!isLikelyTarget || !due)) return;

    lastPayloads_[slot] = payload;
    lastReportMs_[slot] = now;
    report(device, name, payload, isLikelyTarget);
  }

private:
  static void report(const NimBLEAdvertisedDevice *device, const String &name,
                     const String &payload, bool isLikelyTarget) {
    Serial.printf("[ADV]%s addr=%s rssi=%d name=%s payload=%s\n",
                  isLikelyTarget ? " TARGET" : "",
                  device->getAddress().toString().c_str(), device->getRSSI(), name.c_str(), payload.c_str());
  }

  std::vector<String> deviceKeys_;
  std::vector<String> lastPayloads_;
  std::vector<uint32_t> lastReportMs_;
};

ScanCallbacks scanCallbacks;
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n[YSG05A] ESP32-C3 BLE advertisement probe");
  Serial.println("Aproxime o controle, ligue-o e pressione cada tecla durante a captura.");
  Serial.println("Este firmware apenas observa anuncios BLE; nao pareia nem envia comandos.");

  NimBLEDevice::init("YSG05A-probe");
  NimBLEScan *scan = NimBLEDevice::getScan();
  scan->setScanCallbacks(&scanCallbacks, true); // include repeated results
  scan->setActiveScan(true);
  scan->setInterval(45);
  scan->setWindow(30);
  scan->setMaxResults(0); // callbacks only; do not retain an unbounded scan list
  const bool started = scan->start(SCAN_SECONDS, false, true);
  Serial.printf("[SCAN] %s\n", started ? "iniciado" : "falhou ao iniciar");
}

void loop() {
  static uint32_t lastStatus = 0;
  if (millis() - lastStatus >= 5000) {
    lastStatus = millis();
    Serial.println("[SCAN] aguardando anuncios BLE...");
  }
  delay(100);
}
