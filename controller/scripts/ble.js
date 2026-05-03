const SERVICE_UUID = "4fafc201-1fb5-459e-8fcc-c5c9c331914b";
const CMD_UUID = "beb5483e-36e1-4688-b7f5-ea07361b26a8";
const SETTINGS_UUID = "cba1d466-344c-4be3-ab3f-189f80dd7518";
const STATUS_UUID = "f27b53ad-c63d-49a0-8c0f-9f297e6cc520";

// Status notification type bytes
const STATUS_DONE = 0x01;
const STATUS_BATTERY = 0x02;
const STATUS_LOG = 0x03;

let bleDevice = null;
let cmdChar = null;
let settingsChar = null;
let statusChar = null;

// Callbacks set by ui.js
let onConnected = () => {};
let onDisconnected = () => {};
let onDealDone = () => {};
let onBattery = (_pct) => {};
let onPidLog = (_line) => {};

function setBleCallbacks(callbacks) {
  if (callbacks.onConnected) onConnected = callbacks.onConnected;
  if (callbacks.onDisconnected) onDisconnected = callbacks.onDisconnected;
  if (callbacks.onDealDone) onDealDone = callbacks.onDealDone;
  if (callbacks.onBattery) onBattery = callbacks.onBattery;
  if (callbacks.onPidLog) onPidLog = callbacks.onPidLog;
}

async function bleConnect() {
  bleDevice = await navigator.bluetooth.requestDevice({
    filters: [{ services: [SERVICE_UUID] }],
  });

  bleDevice.addEventListener("gattserverdisconnected", () => {
    cmdChar = null;
    settingsChar = null;
    statusChar = null;
    onDisconnected();
  });

  const server = await bleDevice.gatt.connect();
  const service = await server.getPrimaryService(SERVICE_UUID);

  cmdChar = await service.getCharacteristic(CMD_UUID);
  settingsChar = await service.getCharacteristic(SETTINGS_UUID);
  statusChar = await service.getCharacteristic(STATUS_UUID);

  statusChar.addEventListener("characteristicvaluechanged", handleStatus);
  await statusChar.startNotifications();

  onConnected();
}

function bleDisconnect() {
  if (bleDevice && bleDevice.gatt.connected) {
    bleDevice.gatt.disconnect();
  }
}

async function bleSendDeal(cardCount, direction) {
  if (!cmdChar) throw new Error("Not connected");
  const buf = new ArrayBuffer(2);
  const view = new DataView(buf);
  view.setUint8(0, cardCount);
  view.setInt8(1, direction);
  await cmdChar.writeValue(buf);
}

// Settings packed as 16 bytes, little-endian to match ESP32 native byte order
async function bleSendSettings(kp, ki, kd, startOffset, startSpeed, feederSpeed) {
  if (!settingsChar) throw new Error("Not connected");
  const buf = new ArrayBuffer(16);
  const view = new DataView(buf);
  view.setFloat32(0, kp, true);
  view.setFloat32(4, ki, true);
  view.setFloat32(8, kd, true);
  view.setInt16(12, startOffset, true);
  view.setUint8(14, startSpeed);
  view.setUint8(15, feederSpeed);
  await settingsChar.writeValue(buf);
}

const _textDecoder = new TextDecoder();

function handleStatus(event) {
  const value = event.target.value;
  const type = value.getUint8(0);
  if (type === STATUS_DONE) {
    onDealDone();
  } else if (type === STATUS_BATTERY) {
    onBattery(value.getUint8(1));
  } else if (type === STATUS_LOG) {
    const line = _textDecoder.decode(new Uint8Array(value.buffer, value.byteOffset + 1));
    onPidLog(line);
  }
}
