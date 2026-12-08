# 34365 IoT Prototyping — Group Assignment

This repository contains the firmware, web application, and database setup for our IoT hydration tracking system. Below is a guide to where the code for each component is located in this branch.

---

## 1. Water Bottle Holder

Firmware for the smart water bottle holder (load cell, accelerometer, and LoRa transmission):

* **`bottle_loadcell/bottle_loadcell.ino`** — Arduino sketch for the load cell-based bottle weight measurement.
* **`17112026_ProMini_AccWeightLoRaRecalibrate_v5/17112026_ProMini_AccWeightLoRaRecalibrate_v5.ino`** — Arduino Pro Mini firmware combining accelerometer, weight sensing, recalibration, and LoRa communication.

---

## 2. Companion

Firmware and display assets for the e-paper hydration companion ("Dewdrop") and its LoRaWAN downlink communication:

* **`epd1in54_V2_30_nov.ino`** (root directory) — Standalone e-paper sketch (alongside root driver/asset files `dewdrop.h`, `epd1in54_V2.cpp/.h`, `epdif.cpp/.h`, and `imagedata.cpp/.h`).
* **`epd1in54_V2/`** — Complete 1.54" e-paper display sketch (`epd1in54_V2.ino`), display drivers, fonts, `dewdrop.h`, and LoRaWAN code in **`epd1in54_V2/loraWAN/loraWAN.ino`**.
* **`character_epaper/`** — Character display sketch (`character_epaper.ino`) with supporting e-paper drivers, fonts, and image data.
* **`character_downlink/character_downlink.ino`** — Firmware for handling LoRaWAN downlink messages to update the companion state.
* **`dewdrop_code_for_simulation/`** — Simulation sketch (`dewdrop_code_for_simulation.ino`) and `dewdrop.h`.
* **`invert_image_xbm_to_txt.py`** — Helper script for inverting/converting XBM image assets for the e-paper display.

---

## 3. PWA / Backend

The Progressive Web App (React + TypeScript + Vite) is located in the **`app/`** directory, and the Supabase and TTN backend code in the **`backend/`** directory:

* **Frontend (PWA):**
  * `app/src/App.tsx` — Main application UI and logic.
  * `app/src/main.tsx` & `app/index.html` — Application entry points.
  * `app/src/lib/time.ts` — Time and date helper utilities.
  * `app/src/styles.css` — Application styling.
  * `app/assets/` — Character mood icons (`happy.png`, `neutral.png`, `sad.png`, `Target.png`).
* **Backend & Database (Supabase):**
  * `app/migration.sql` — SQL schema and database migration script.
  * `app/src/lib/supabase.ts` — Supabase client setup.
  * `app/.env.example` — Template for required environment variables.
* **Backend Logic (Supabase + TTN):**
  * `backend/supabase/functions/ttn-uplink/index.ts` — Edge function called by the TTN webhook, stores every uplink in the `uplinks` table.
  * `backend/supabase/functions/ttn-downlink/index.ts` — Edge function that queues the companion state as a downlink in TTN.
  * `backend/sql/trg_sync_bottle_uplink.sql` — Trigger that logs a drink in `water_logs` from the bottle weight.
  * `backend/sql/trg_sync_uplink_character.sql` — Trigger that logs the state reported by the companion in `character_logs`.
  * `backend/sql/trg_queue_pet_state_after_drink.sql` — Trigger that raises the companion state after a drink.
  * `backend/sql/trg_decay_pet_state_on_poll.sql` — Trigger that lowers the companion state after 20 minutes without a drink.
  * `backend/sql/trg_send_pet_downlink.sql` — Trigger that sends a new companion state to the `ttn-downlink` edge function.
  * `backend/sql/current_pet_state.sql` — Helper function returning the current companion state.
  * `backend/sql/demo_reset.sql` — Function behind the dashboard reset button.
  * `backend/ttn/bottle-uplink-formatter.js` — TTN payload formatter decoding the bottle uplink.
* **Setup & Documentation:**
  * `app/README.md` — Instructions for running and configuring the app.
  * `app/appplan.md` — Application architecture and planning notes.
  * `app/package.json` & `app/vite.config.ts` — Dependencies and build configuration.

---

## Additional Documentation

* **`docs/main.md`** — General project documentation.
