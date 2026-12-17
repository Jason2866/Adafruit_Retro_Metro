# PSRAM stress test (ESP-IDF)

Checks whether the PSRAM is reliable at the 200 MHz the IDF runs it at (the
console firmware now runs it at 160 MHz, see below). It is a standalone application and does not touch the console firmware.

**Result: it is not.** On an ESP32-P4 Function EV Board (chip rev v0.1,
2026-12-16, 35 to 40 C) random cache lines were read wrong under load.

- One byte lane of the line, byte 3 and less often byte 2 of every word, holds
  the byte of the *next* word. This was checked word by word for two lines, 40
  of 40 words.
- Most of these lines read correctly when fetched again, so the memory was right
  and the read slipped.
- Three minutes of load test at the driver's settings gave 4 bad lines.

**160 MHz had none.** Hysteresis on the strobe (DQS) inputs makes the fault much
more frequent, which points at the strobe and tells good settings from lucky
ones. Bad lines in 40 s each:

| setting | misread | stored wrong |
|---|---|---|
| 200 MHz, hysteresis | 42 | 31 |
| 200 MHz, hysteresis, DQS phase 2 step 11 | 46 | 60 |
| 160 MHz, hysteresis | 0 | 0 |
| 160 MHz | 0 | 0 |

The margin grows as well: from 9 good steps next to the chosen one at 200 MHz to
12 at 160 MHz, in the worse direction. Sequential throughput drops by 16 %. The console
firmware therefore runs the PSRAM at 160 MHz (`src/boards/rm_psram_clock.h`).
80 MHz was not measured, and longer runs at 160 MHz are still to be done.

At 200 MHz without hysteresis, switching off splicing, longer CS times, other
strobe phases and a strobe pull-down gave 0 to 3 misread lines per 40 s, too few
to call any of them a remedy.

The read timing the driver picks is not the cause: it was the same in 30 of 30
resets and sits 9 or more steps from the nearest setting that fails.

## Run it

    cd SelfTest/psram_stress
    pio run -e p200 -t upload -t monitor

`-e p80` builds the same test for 80 MHz. This replaces the console firmware on
the board.

## Reading the report

1. **margin**: one row per strobe phase and byte of the word, one column per
   delay step. `.` is good, `x` has errors, `O` is the setting in use.
2. **round**: a table after every round of about five minutes, added up since
   the start. `misread` lines were good when fetched again, `stored` ones were
   not.

The load is both cores writing back and fetching lines in random order, plus DMA
copies. Display, USB, Wi-Fi and SD are not running.
