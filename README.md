[readme.md](https://github.com/user-attachments/files/36043355/readme.md)
# 34365 IoT Prototyping — Group Assignment

This repository contains the firmware, Progressive Web App (PWA), and backend infrastructure for our IoT hydration tracking system. Below is a guide to where the code for each component is located on the `main` branch.

---

## 1. Water Bottle Holder

Firmware for the smart water bottle holder (load cell weight measurement and LoRaWAN uplink):

* **`bottle_loadcell/bottle_loadcell.ino`** — Main Arduino sketch for measuring bottle weight and transmitting hydration events.

---

## 2. Companion

Firmware, e-paper display drivers, and image assets for the physical hydration companion ("Dewdrop"):

* **`companion/companion.ino`** — Main Arduino sketch handling LoRaWAN communication and updating the companion's state on the e-paper display.
* **`companion/dewdrop.h`** — Bitmap image assets for the Dewdrop character states.
* **`companion/epd1in54_V2.cpp` & `companion/epd1in54_V2.h`** — 1.54" e-paper display driver.
* **`companion/epdif.cpp` & `companion/epdif.h`** — Hardware interface layer for the e-paper display.
* **`companion/invert_image_xbm_to_txt.py`** — Helper script for inverting and converting XBM image assets for the display.

---

## 3. PWA / Backend

### Progressive Web App (`app/`)
The frontend application built with React, TypeScript, and Vite:

* **Application Code:**
  * `app/src/App.tsx` — Main application UI and logic.
  * `app/src/main.tsx` & `app/index.html` — Application entry points.
  * `app/src/lib/supabase.ts` — Supabase client configuration.
  * `app/src/lib/time.ts` — Time and date helper utilities.
  * `app/src/styles.css` — Application styling.
  * `app/assets/` — Character mood and UI icons (`happy.png`, `neutral.png`, `sad.png`, `Target.png`).
* **Setup & Configuration:**
  * `app/README.md` — Instructions for running and configuring the PWA.
  * `app/appplan.md` — Application architecture and planning notes.
  * `app/migration.sql` — Initial database schema migration.
  * `app/.env.example` — Template for required environment variables.
  * `app/package.json` & `app/vite.config.ts` — Dependencies and build configuration.

### Backend (`backend/`)
Database logic, Supabase Edge Functions, and The Things Network (TTN) integration:

* **SQL Views, Triggers & Utilities (`backend/sql/`):**
  * `current_pet_state.sql` — Query/view for the companion's current state.
  * `trg_sync_bottle_uplink.sql` — Trigger to process incoming bottle uplink data.
  * `trg_sync_uplink_character.sql` — Trigger to sync uplink data from the companion device.
  * `trg_queue_pet_state_after_drink.sql` — Trigger to queue a companion state update after a drink event.
  * `trg_decay_pet_state_on_poll.sql` — Trigger to handle companion state decay over time.
  * `trg_send_pet_downlink.sql` — Trigger to dispatch downlink updates to the companion.
  * `demo_reset.sql` — Utility script for resetting data during demos.
* **Supabase Edge Functions (`backend/supabase/functions/`):**
  * `ttn-uplink/index.ts` — Webhook endpoint receiving uplinks from TTN.
  * `ttn-downlink/index.ts` — Function for scheduling downlinks to TTN.
* **TTN Payload Formatter (`backend/ttn/`):**
  * `bottle-uplink-formatter.js` — JavaScript payload decoder for bottle uplinks in The Things Network.

---

## Additional Documentation

* **`docs/main.md`** — General project documentation.
