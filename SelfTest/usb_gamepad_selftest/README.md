# USB gamepad self-test (ESP-IDF)

This is a standalone ESP-IDF application, not an Arduino sketch. Its IDF component compiles the production USB host implementation and report decoder directly from src/, so the test exercises the same code as the console firmware.

The test targets the ESP32-P4-Function-EV-Board and its USB-OTG host port. It logs USB enumeration/disconnect events, player-slot transitions, supported controller layout, button changes, and one-second report rates. For DualSense / DualSense Edge and DualShock 4 it also prints stick and trigger values; wired XInput reports get their corresponding axes and triggers.

Build and flash with PlatformIO's ESP-IDF environment. The test inherits the firmware's UART0 console and USB-Serial/JTAG secondary console; connect to either console port at 115200 baud. If more than one serial port is present, pass the correct port explicitly to the monitor command:

    cd SelfTest/usb_gamepad_selftest
    pio run -e esp32_p4_ev
    pio run -e esp32_p4_ev -t upload
    pio device list
    pio device monitor -p PORT -b 115200

If this project was already configured before the console defaults were added, check the generated IDF configuration and enable UART0 plus USB-Serial/JTAG secondary output there before rebuilding.

The directory also has a standard ESP-IDF CMakeLists.txt, so it can be built with idf.py when the matching ESP-IDF toolchain and target are configured.
