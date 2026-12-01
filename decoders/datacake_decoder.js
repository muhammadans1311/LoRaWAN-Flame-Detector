// Datacake: product Configuration > Payload Decoder
// Field identifiers must match: SENSOR_RAW (Numeric), ALERT (Boolean), BUZZER_ON (Boolean)
function Decoder(bytes, port) {
  if (port !== 10 || bytes.length !== 4) return [];
  return [
    { field: "SENSOR_RAW", value: (bytes[0] << 8) | bytes[1] },
    { field: "ALERT",      value: bytes[2] === 1 },
    { field: "BUZZER_ON",  value: bytes[3] === 1 }
  ];
}
