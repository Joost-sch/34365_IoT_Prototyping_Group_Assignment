// TTN webhook -> uplinks table
import "jsr:@supabase/functions-js/edge-runtime.d.ts";
import { withSupabase } from "jsr:@supabase/server@^1";

export default {
  fetch: withSupabase({ auth: "none" }, async (req, ctx) => {
    // check webhook secret
    if (req.headers.get("x-webhook-secret") !== Deno.env.get("TTN_WEBHOOK_SECRET")) {
      return new Response("unauthorized", { status: 401 });
    }

    const up = await req.json();

    // store raw uplink
    const { error } = await ctx.supabaseAdmin.from("uplinks").insert({
      device_id: up.end_device_ids?.device_id,
      f_port: up.uplink_message?.f_port ?? 0,
      f_cnt: up.uplink_message?.f_cnt ?? 0,
      payload: up,
    });

    if (error) {
      console.error("insert failed:", error);
      return new Response("insert failed", { status: 500 });
    }

    return new Response("ok");
  }),
};
