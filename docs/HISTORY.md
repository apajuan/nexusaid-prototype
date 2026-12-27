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
| v0.2.8, v0.2.9 | Waits for `on_frame_buf_complete` instead of VSYNC | Not run on the board yet. |

The likely cause of the flicker: with bounce buffers, ESP-IDF 6.1.1 changes
to the next picture before VSYNC, so waiting for VSYNC was too early.

Ideas not tried yet:

- Two drawing threads again, if v0.2.9 shows no flicker.
- Drawing in small pieces in internal memory. This needs internal memory to
  be freed first (about 53 to 70 KB was free in these versions).
- A pixel clock above 16 MHz.

The serial log prints a `perf:` line every 5 seconds with frames per second,
drawing time and the load on each core. Ask for it when speed is discussed.

## Meter notes

- The Accu-Chek Instant shows up over Bluetooth as `meter+<serial>`. The PIN
  is on the back label. To pair, start with the meter off and hold the bottom
  button.
- Control solution readings are marked with type 0xA or location 0x4.
- If the meter refuses to send only new records, the hub asks for all of them.
- Not settled: another app (Tidepool) skips some records from Roche meters
  that are marked as type 4. The hub does not skip them.
