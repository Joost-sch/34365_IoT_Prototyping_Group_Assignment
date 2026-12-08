// sends companion state to TTN as a downlink
import "jsr:@supabase/functions-js/edge-runtime.d.ts";

const TTN_DEVICES = "https://eu1.cloud.thethings.network/api/v3/as/applications/rn2483-exercises/devices";

Deno.serve(async (req) => {
  // check secret
  if (req.headers.get("x-downlink-secret") !== Deno.env.get("DOWNLINK_SECRET")) {
    return new Response("unauthorized", { status: 401 });
  }

  const { device_id, state } = await req.json();
  // state must be one byte
  if (typeof device_id !== "string" || !Number.isInteger(state) || state < 0 || state > 255) {
    return new Response("need device_id (text) and state (0-255)", { status: 400 });
  }

  // keep only newest downlink
  const res = await fetch(`${TTN_DEVICES}/${encodeURIComponent(device_id)}/down/replace`, {
    method: "POST",
    headers: {
      Authorization: `Bearer ${Deno.env.get("TTN_API_KEY")}`,
      "Content-Type": "application/json",
    },
    body: JSON.stringify({
      downlinks: [{ f_port: 2, frm_payload: btoa(String.fromCharCode(state)), priority: "NORMAL" }],
    }),
  });

  // TTN error
  if (!res.ok) {
    const detail = await res.text();
    console.error("ttn refused:", res.status, detail);
    return new Response(`ttn refused: ${res.status} ${detail}`, { status: 502 });
  }
  console.log(`queued ${device_id}: ${state}`);
  return new Response("queued");
});
