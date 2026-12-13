# reterminal-companion

A companion firmware for the [Seeed reTerminal Sticky](https://www.seeedstudio.com/sticky/), the 3.97" magnetic e-paper board with an ESP32-S3. It is a fork of [Sticky OS](https://github.com/Sticky-OS/sticky-os), which already brings the clock, weather, calendar, notes, an e-reader and games. This fork adds what an everyday companion still needs.

> **Early development.** There is no release yet.

## What this fork adds

Planned, in this order:

- **Voice notes through OpenRouter, with an offline queue.** A recording stays on the board until it has been turned into text: with no Wi-Fi, no key or no credit it waits and goes out later. Speech to text runs on [OpenRouter](https://openrouter.ai/) with your own key, in the board's language. A separate key with a monthly limit is recommended.
- **A local notes page.** Read, edit and download the notes as Markdown from a browser on the same network.
- **A homelab and spend screen.** The health of your hosts and services, and AI spend against its limit, from your own MQTT broker.
- **A morning brief.** Weather, the day's calendar and a short summary prepared by your own automation, on the screen when you wake.

Everything Sticky OS already does is described in its [guide](docs/guide.md).

## Build and flash

The build is the same as Sticky OS's ([docs/development.md](docs/development.md)): arduino-cli with the ESP32 core 3.3.11 and the libraries Adafruit BusIO 1.17.4, Adafruit GFX Library 1.12.6 and PubSubClient 2.8, then

    ./upload.sh build

Flash at 115200 baud only, because the board's USB-serial chip drops faster transfers:

    cd firmware/sticky-os/build
    esptool --chip esp32s3 --baud 115200 write-flash 0x0 sticky-os.ino.bootloader.bin 0x8000 sticky-os.ino.partitions.bin 0xe000 boot_app0.bin 0x10000 sticky-os.ino.bin

Seeed's [official web flasher](https://www.seeedstudio.com/sticky/playground/official-firmware/) puts the original firmware back at any time.

## How the code is written and checked

reterminal-companion is built using AI coding tools. The maintainer decides what gets built and is responsible for everything that is merged. The project relies on checks that anyone can inspect.

It is in early development: there is no release yet and no independent security review.

**What a change goes through**

Each change is built with the pinned toolchain above before it is pushed. Every push to `dev` runs the [build workflow](.github/workflows/build.yml) inherited from Sticky OS: the firmware build and its tests.

**What the maintainer decided and read**

The maintainer chose to build on Sticky OS instead of writing new firmware, to send speech to text to OpenRouter with a key kept on the board, and to keep the notes on the board. The code that sends recordings and handles the key is read line by line whenever it changes.

If something looks wrong, open an issue.

## License

MIT, see [LICENSE](LICENSE). Sticky OS is by its authors ([Sticky-OS/sticky-os](https://github.com/Sticky-OS/sticky-os), MIT). The screen and touch drivers come from Seeed's open-source examples, and the rules of several games from [CrossPlay](https://github.com/ma-r-s/crossplay), both MIT. Not made by or affiliated with Seeed Studio or the Sticky OS project.
