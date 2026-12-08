// TTN payload formatter for the bottle
function decodeUplink(input) {
  var b = input.bytes;

  // debug uplink (port 3)
  if (input.fPort === 3 && b.length === 14) {
    var events = ["boot", "refill from empty", "refill", "drank", "no change", "load cell failed", "bottle out"];
    return {
      data: {
        debug_event: events[b[0]] || "code " + b[0],
        mpu_ok: (b[1] & 1) === 1,
        load_cell_ok: (b[1] & 2) === 2,
        mpu_i2c_result: b[2],
        hx711_samples: b[3],
        raw_avg: (b[4] << 24) | (b[5] << 16) | (b[6] << 8) | b[7],
        weight_g: int16(b, 8),
        baseline_g: int16(b, 10),
        vcc_mv: (b[12] << 8) | b[13]
      }
    };
  }

  // normal uplink: drunk + weight left
  if (b.length === 4) {
    return {
      data: {
        drunk_ml: (b[0] << 8) | b[1],
        remaining_weight_g: (b[2] << 8) | b[3]
      }
    };
  }

  return { data: { bytes: b }, warnings: ["unexpected payload length " + b.length] };
}

// signed 16-bit
function int16(b, i) {
  var v = (b[i] << 8) | b[i + 1];
  return v > 32767 ? v - 65536 : v;
}
