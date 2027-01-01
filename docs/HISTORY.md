# What was tried on the real board

Notes on speed and flicker, so nothing is tried twice. All results are from
Apa's Waveshare board. The full list of versions is in the git log.

| Version | Change | Result on the board |
| --- | --- | --- |
| touch test v1 | QIO flash mode | Restarts forever (`ets_loader.c 78`). v2 uses DIO, and so does every hub version since. |
| v0.2.1 | Opening animation | Laggy. Scrolling also a bit laggy, taps fine. |
| v0.2.2 | Animation redraws only what changed, 1000 Hz tick, bigger instruction cache | Scrolling 10 to 13 frames per second, 45 to 55 ms per picture, second core idle. |
| v0.2.3 | Two LVGL drawing threads | Smoother, 13 to 19 frames per second, but flickers while scrolling. |
| v0.2.4 to v0.2.6 | Bounce buffers of 20 lines | Still flickers back and forth. |
| v0.2.7 | Back to one drawing thread | Chosen by Apa: steady matters more than smooth. |
| v0.2.8, v0.2.9 | Waits for `on_frame_buf_complete` instead of VSYNC | Still flickers badly while scrolling (v0.2.9, 27 Dec 2026). |
| v0.2.10 | Longer pause between frames (`kLcdVsyncFront` 4 to 28) | No flicker at any scrolling speed, seen by Apa on a test build with the same fix (27 Dec 2026). |
| v0.2.11 | Beeps for the bought active buzzer instead of three pitches. First release file with the new screens | Not run on the board yet. |
| v0.2.12 | Reads the bought SHT4x temperature sensor. An SHT31 still works | No release file. Included in v0.2.13. |
| v0.2.13 | Battery % corrected for one cell and the blue protection board. New low battery text | Not run on the board yet. |

The cause of the flicker, measured on the board on 27 Dec 2026: the panel is
fed 20 lines at a time by an interrupt that copies them out of PSRAM. A copy
takes about 0.4 ms, but up to 1.31 ms while the hub is drawing. The pause
between frames was only about 0.5 ms. So the last copy of a frame was often
still running when the driver restarted the panel for the next one. In 5
seconds of scrolling, 51 to 74 of about 152 frames lost step. With the longer
pause (about 2.1 ms) none did.

Also tried that day: leaving out the driver's cache flush of the whole picture
for every frame. It made no difference to the flicker.

### Picture shifted to the right (27 Dec 2026)

Sometimes the whole picture sat 20 to 30 px to the right from power-on, with a
black strip on the left. Also seen on a build before the new screens. A restart
did not help. The panel finds the first pixel from DE, or by counting 8 clocks
after the line pulse (ST7262 data sheet 7.3.4, note 3). The hub sent a pulse of
30 and then 30 clocks. It now sends 4 and 8, as in Waveshare's RGB demo, and Apa
saw that the shift was gone. Not proven: why the panel counts on some starts.

### Memory with the new screens (27 Dec 2026)

The new screens have about 50 % more parts. The first flash left only 12 KB of
internal memory free (42 KB before), and 2.5 KB at the lowest while flipping
through the pages. Bluetooth needs that memory too. LVGL now keeps its parts in
PSRAM (`hal/esp/esp_display.cpp`). Measured on the board:

| Screen parts in | Free internal memory | Lowest seen | Whole screen redrawn | Slips |
|---|---|---|---|---|
| internal memory (`malloc`) | 13 KB | 2.5 KB | 135 ms | 0 |
| PSRAM (used now) | 126 KB | 92 KB | 135 ms | 0 |

Ideas not tried yet:

- Two drawing threads again. Risky: one copy already takes up to 1.31 ms of
  the 1.34 ms it has, so more drawing load may bring the flicker back.
- Drawing in small pieces in internal memory. This needs internal memory.
  About 126 KB is free since the change above.
- A pixel clock above 16 MHz. This gives each copy less time (see above).

The serial log prints a `perf:` line every 5 seconds with frames per second,
drawing time, `slips` (frames that lost step, should be 0) and the load on
each core. Ask for it when speed is discussed.

## Meter notes

- The Accu-Chek Instant shows up over Bluetooth as `meter+<serial>`. The PIN
  is on the back label. To pair, start with the meter off and hold the bottom
  button.
- Control solution readings are marked with type 0xA or location 0x4.
- If the meter refuses to send only new records, the hub asks for all of them.
- Not settled: another app (Tidepool) skips some records from Roche meters
  that are marked as type 4. The hub does not skip them.
