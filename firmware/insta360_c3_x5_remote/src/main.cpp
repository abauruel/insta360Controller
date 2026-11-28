#include <Arduino.h>
#include <NimBLEDevice.h>

namespace {
constexpr char REMOTE_NAME[] = "Insta360 GPS Remote C3";
constexpr char SERVICE_UUID[] = "0000ce80-0000-1000-8000-00805f9b34fb";
constexpr char CAMERA_WRITE_UUID[] = "0000ce81-0000-1000-8000-00805f9b34fb";
constexpr char REMOTE_NOTIFY_UUID[] = "0000ce82-0000-1000-8000-00805f9b34fb";
constexpr char INFO_UUID[] = "0000ce83-0000-1000-8000-00805f9b34fb";

constexpr char SECONDARY_SERVICE_UUID[] = "0000d0ff-3c17-d293-8e48-14fe2e4da212";
constexpr char SECONDARY_WRITE_1_UUID[] = "0000ffd1-0000-1000-8000-00805f9b34fb";
constexpr char SECONDARY_READ_2_UUID[] = "0000ffd2-0000-1000-8000-00805f9b34fb";
constexpr char SECONDARY_READ_3_UUID[] = "0000ffd3-0000-1000-8000-00805f9b34fb";
constexpr char SECONDARY_READ_4_UUID[] = "0000ffd4-0000-1000-8000-00805f9b34fb";
constexpr char SECONDARY_READ_5_UUID[] = "0000ffd5-0000-1000-8000-00805f9b34fb";
constexpr char SECONDARY_WRITE_8_UUID[] = "0000ffd8-0000-1000-8000-00805f9b34fb";
constexpr char SECONDARY_READ_9_UUID[] = "0000fff1-0000-1000-8000-00805f9b34fb";
constexpr char SECONDARY_WRITE_10_UUID[] = "0000fff2-0000-1000-8000-00805f9b34fb";
constexpr char SECONDARY_READ_11_UUID[] = "0000ffe0-0000-1000-8000-00805f9b34fb";

// ESP32-C3 SuperMini: one momentary button between GPIO0 and GND.
constexpr uint8_t BUTTON_PIN = 0;
constexpr uint8_t STATUS_LED_PIN = 8; // onboard LED, active-low on the usual SuperMini
constexpr uint32_t BUTTON_DEBOUNCE_MS = 35;
constexpr uint32_t LONG_PRESS_MS = 3000;
constexpr uint32_t RECORD_LED_PERIOD_MS = 800;

// These are the two commands observed from the YSG05A on CE82 notifications.
constexpr uint8_t FRAME_GRAVAR[] = {0xFC, 0xEF, 0xFE, 0x86, 0x00, 0x03, 0x01, 0x02, 0x00};
constexpr uint8_t FRAME_MARCACAO[] = {0xFC, 0xEF, 0xFE, 0x86, 0x00, 0x03, 0x01, 0x01, 0x00};

NimBLEServer *bleServer = nullptr;
NimBLECharacteristic *cameraWriteCharacteristic = nullptr;
NimBLECharacteristic *remoteNotifyCharacteristic = nullptr;
bool cameraConnected = false;
bool cameraSubscribed = false;
bool recordingEstimate = false;

struct ButtonState {
  uint8_t pin;
  bool rawState;
  bool stableState;
  uint32_t changedAt;
};

ButtonState button{BUTTON_PIN, HIGH, HIGH, 0};
uint32_t buttonPressedAt = 0;
bool longPressHandled = false;

String toHex(const uint8_t *bytes, size_t length) {
  static constexpr char digits[] = "0123456789ABCDEF";
  String result;
  result.reserve(length * 2);
  for (size_t i = 0; i < length; ++i) {
    result += digits[bytes[i] >> 4];
    result += digits[bytes[i] & 0x0F];
  }
  return result;
}

class CameraServerCallbacks final : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *, NimBLEConnInfo &connInfo) override {
    cameraConnected = true;
    cameraSubscribed = false;
    Serial.printf("[BLE] camera conectada addr=%s\n", connInfo.getAddress().toString().c_str());
  }

  void onDisconnect(NimBLEServer *, NimBLEConnInfo &, int reason) override {
    cameraConnected = false;
    cameraSubscribed = false;
    Serial.printf("[BLE] camera desconectada reason=%d; anunciando novamente\n", reason);
    NimBLEDevice::startAdvertising();
  }
};

class CharacteristicCallbacks final : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *characteristic, NimBLEConnInfo &) override {
    const std::string value = characteristic->getValue();
    Serial.printf("[RX] uuid=%s len=%u hex=%s\n", characteristic->getUUID().toString().c_str(),
                  static_cast<unsigned>(value.size()),
                  toHex(reinterpret_cast<const uint8_t *>(value.data()), value.size()).c_str());
  }

  void onSubscribe(NimBLECharacteristic *, NimBLEConnInfo &, uint16_t subValue) override {
    cameraSubscribed = (subValue & 0x0001) != 0;
    Serial.printf("[BLE] camera %s notificacoes CE82 (subscription=0x%04X)\n",
                  cameraSubscribed ? "assinou" : "cancelou", subValue);
  }
};

CameraServerCallbacks serverCallbacks;
CharacteristicCallbacks characteristicCallbacks;

void addWriteCharacteristic(NimBLEService *service, const char *uuid) {
  NimBLECharacteristic *characteristic = service->createCharacteristic(uuid, NIMBLE_PROPERTY::WRITE);
  characteristic->setCallbacks(&characteristicCallbacks);
}

void addReadCharacteristic(NimBLEService *service, const char *uuid) {
  service->createCharacteristic(uuid, NIMBLE_PROPERTY::READ);
}

bool sendFrame(const char *label, const uint8_t *frame, size_t length) {
  if (!cameraConnected || !bleServer || bleServer->getConnectedCount() == 0) {
    Serial.printf("[ERRO] camera ainda nao conectou; nao enviei %s\n", label);
    return false;
  }
  if (!cameraSubscribed) {
    Serial.printf("[ERRO] camera nao assinou CE82; nao enviei %s\n", label);
    return false;
  }

  const bool sent = remoteNotifyCharacteristic->notify(frame, length);
  Serial.printf("[TX] %s hex=%s resultado=%s\n", label, toHex(frame, length).c_str(), sent ? "ok" : "falhou");
  return sent;
}

void toggleRecording() {
  if (sendFrame("GRAVAR/SHUTTER", FRAME_GRAVAR, sizeof(FRAME_GRAVAR))) {
    recordingEstimate = !recordingEstimate;
    Serial.printf("[STATE] gravacao=%s (estimado pelo comando; aguardando confirmacao da camera)\n",
                  recordingEstimate ? "ligada" : "desligada");
  }
}

void markMoment() {
  sendFrame("MARCACAO/MODE", FRAME_MARCACAO, sizeof(FRAME_MARCACAO));
}

void pollButton() {
  const bool rawState = digitalRead(button.pin);
  const uint32_t now = millis();
  if (rawState != button.rawState) {
    button.rawState = rawState;
    button.changedAt = now;
  }
  if ((now - button.changedAt) >= BUTTON_DEBOUNCE_MS && rawState != button.stableState) {
    button.stableState = rawState;
    if (button.stableState == LOW) {
      buttonPressedAt = now;
      longPressHandled = false;
    } else if (!longPressHandled) {
      markMoment();
    }
  }
  if (button.stableState == LOW && !longPressHandled &&
      (now - buttonPressedAt) >= LONG_PRESS_MS) {
    longPressHandled = true;
    toggleRecording();
  }
}

void updateRecordingLed() {
  static uint32_t lastToggleMs = 0;
  static bool ledOn = false;
  const uint32_t now = millis();
  if (!recordingEstimate) {
    ledOn = false;
    digitalWrite(STATUS_LED_PIN, HIGH); // active-low: off
    return;
  }
  if ((now - lastToggleMs) >= RECORD_LED_PERIOD_MS / 2) {
    lastToggleMs = now;
    ledOn = !ledOn;
    digitalWrite(STATUS_LED_PIN, ledOn ? LOW : HIGH);
  }
}

void printHelp() {
  Serial.println("[CMD] botao: toque curto=MARCACAO; segurar 3s=GRAVAR alternar; serial: GRAVAR, MARCACAO, STATUS, AJUDA");
}

void handleCommand(String command) {
  command.trim();
  command.toUpperCase();
  if (command == "GRAVAR" || command == "G") {
    toggleRecording();
  } else if (command == "MARCACAO" || command == "M" || command == "MARK") {
    markMoment();
  } else if (command == "STATUS") {
    Serial.printf("[STATUS] camera=%s ce82=%s advertising=%s\n",
                  cameraConnected ? "conectada" : "desconectada",
                  cameraSubscribed ? "assinado" : "sem assinatura",
                  NimBLEDevice::getAdvertising()->isAdvertising() ? "sim" : "nao");
  } else if (command == "AJUDA" || command == "HELP") {
    printHelp();
  } else if (!command.isEmpty()) {
    Serial.printf("[ERRO] comando desconhecido: %s\n", command.c_str());
    printHelp();
  }
}

void setupGattProfile() {
  bleServer = NimBLEDevice::createServer();
  bleServer->setCallbacks(&serverCallbacks, false);

  NimBLEService *mainService = bleServer->createService(SERVICE_UUID);
  cameraWriteCharacteristic = mainService->createCharacteristic(CAMERA_WRITE_UUID, NIMBLE_PROPERTY::WRITE);
  cameraWriteCharacteristic->setCallbacks(&characteristicCallbacks);

  remoteNotifyCharacteristic = mainService->createCharacteristic(
      REMOTE_NOTIFY_UUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
  // NimBLE automatically provides the CCCD for NOTIFY characteristics. Attach
  // the callback here so subscription changes update cameraSubscribed.
  remoteNotifyCharacteristic->setCallbacks(&characteristicCallbacks);
  const uint8_t emptyValue = 0;
  remoteNotifyCharacteristic->setValue(&emptyValue, sizeof(emptyValue));

  NimBLECharacteristic *infoCharacteristic = mainService->createCharacteristic(INFO_UUID, NIMBLE_PROPERTY::READ);
  const uint8_t infoValue[] = {0x01, 0x02}; // matches 0x0201 in the existing TTGO profile
  infoCharacteristic->setValue(infoValue, sizeof(infoValue));

  NimBLEService *secondaryService = bleServer->createService(SECONDARY_SERVICE_UUID);
  addWriteCharacteristic(secondaryService, SECONDARY_WRITE_1_UUID);
  addReadCharacteristic(secondaryService, SECONDARY_READ_2_UUID);
  NimBLECharacteristic *read3 = secondaryService->createCharacteristic(SECONDARY_READ_3_UUID, NIMBLE_PROPERTY::READ);
  const uint8_t value3[] = {0x01, 0x90, 0x1E, 0x30};
  read3->setValue(value3, sizeof(value3));
  NimBLECharacteristic *read4 = secondaryService->createCharacteristic(SECONDARY_READ_4_UUID, NIMBLE_PROPERTY::READ);
  const uint8_t value4[] = {0x01, 0x20, 0x00, 0x18};
  read4->setValue(value4, sizeof(value4));
  addReadCharacteristic(secondaryService, SECONDARY_READ_5_UUID);
  addWriteCharacteristic(secondaryService, SECONDARY_WRITE_8_UUID);
  addReadCharacteristic(secondaryService, SECONDARY_READ_9_UUID);
  addWriteCharacteristic(secondaryService, SECONDARY_WRITE_10_UUID);
  addReadCharacteristic(secondaryService, SECONDARY_READ_11_UUID);

}

void startRemoteAdvertising() {
  NimBLEAdvertising *advertising = NimBLEDevice::getAdvertising();
  const bool serviceAdded = advertising->addServiceUUID(SERVICE_UUID);
  advertising->enableScanResponse(true);
  const bool nameAdded = advertising->setName(REMOTE_NAME);
  const bool intervalAdded = advertising->setPreferredParams(0x06, 0x12);
  const bool started = advertising->start();
  Serial.printf("[ADV] service_CE80=%s nome_scan_response=%s params=%s start=%s\n",
                serviceAdded ? "ok" : "falhou", nameAdded ? "ok" : "falhou",
                intervalAdded ? "ok" : "falhou", started ? "ok" : "falhou");
}
} // namespace

void setup() {
  Serial.begin(115200);
  delay(700);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(STATUS_LED_PIN, OUTPUT);
  digitalWrite(STATUS_LED_PIN, HIGH); // active-low LED off; configure only after reset
  button.rawState = button.stableState = digitalRead(BUTTON_PIN);
  Serial.println("\n[ESP32-C3] Insta360 GPS Remote BLE bridge");
  Serial.println("[IO] botao unico=GPIO0->GND; toque curto=MARCACAO; pressionar 3s=GRAVAR alternar; LED interno=GPIO8");
  Serial.println("[IO] estado do LED e estimado pelo comando; confirmacao de gravacao da camera ainda nao identificada");
  Serial.printf("[BLE] nome anunciado: %s\n", REMOTE_NAME);

  NimBLEDevice::init(REMOTE_NAME);
  setupGattProfile();
  startRemoteAdvertising();

  Serial.println("[BLE] aguardando conexao da camera; selecione Insta360 GPS Remote C3 no menu de pareamento");
  printHelp();
}

void loop() {
  static uint32_t lastStatusMs = 0;
  if (millis() - lastStatusMs >= 5000) {
    lastStatusMs = millis();
    NimBLEAdvertising *advertising = NimBLEDevice::getAdvertising();
    Serial.printf("[STATUS] advertising=%s camera=%s ce82=%s\n",
                  advertising && advertising->isAdvertising() ? "sim" : "nao",
                  cameraConnected ? "conectada" : "aguardando",
                  cameraSubscribed ? "assinado" : "sem-assinatura");
  }
  if (Serial.available()) {
    handleCommand(Serial.readStringUntil('\n'));
  }
  pollButton();
  updateRecordingLed();
  delay(20);
}
