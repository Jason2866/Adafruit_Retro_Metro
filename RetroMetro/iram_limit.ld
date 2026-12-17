/* The second stage bootloader for ESP32-P4 before v3 runs code from 0x4ff28ed0
 * to 0x4ff2bbd0. ESP-IDF lets the app load its own code over it, but does not
 * empty the instruction cache before it starts the app. The app then runs stale
 * bootloader instructions and crashes before its first log line. Data may go
 * there, code may not.
 */
ASSERT(_iram_text_end <= 0x4ff28ed0, "Code in internal RAM overlaps the bootloader: move some of it to flash")
