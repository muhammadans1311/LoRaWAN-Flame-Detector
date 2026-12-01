// The Things Network: Payload formatters > Uplink > Custom Javascript formatter
// FPort 10, 4 bytes: [sensor_raw high, sensor_raw low, alert, buzzer_on]
function decodeUplink(input) {
  var b = input.bytes;
  if (input.fPort !== 10 || b.length !== 4) {
    return { errors: ["expected FPort 10 and 4 bytes"] };
  }
  var raw = (b[0] << 8) | b[1];
  if (raw > 4095 || b[2] > 1 || b[3] > 1) {
    return { errors: ["value out of range"] };
  }
  return {
    data: {
      sensor_raw: raw,        // KY-026 ADC count, 0-4095 (lower = stronger flame)
      alert: b[2] === 1,      // flame alarm active
      buzzer_on: b[3] === 1   // local buzzer sounding
    }
  };
}
