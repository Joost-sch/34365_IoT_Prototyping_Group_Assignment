// TTN payload formatter for the bottle
function decodeUplink(input) {
  var b = input.bytes;

  // drunk + weight left, 2 bytes each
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
