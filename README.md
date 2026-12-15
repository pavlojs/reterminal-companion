# reterminal-companion

A companion firmware for the [Seeed reTerminal Sticky](https://www.seeedstudio.com/sticky/), the 3.97" magnetic e-paper board with an ESP32-S3. It is a fork of [Sticky OS](https://github.com/Sticky-OS/sticky-os), which already brings the clock, weather, calendar, notes, an e-reader and games. This fork adds what an everyday companion still needs.

> **Early development.** There is no release yet.

## What this fork adds

- **Voice notes through OpenRouter, waiting on the card.** Speech to text runs on [OpenRouter](https://openrouter.ai/) with your own key (`openai.base_url`), in the board's language. With a microSD card in, a recording is kept on the card first and goes out by itself once there's WiFi, a key and credit again. A separate key with a monthly limit is recommended.
- **The clock as a small dashboard.** Under the time and date: the weather now, the local sensor's temperature and humidity, and how many tasks are open.
- **AI spend from OpenRouter.** It takes the place of Sticky OS's Claude usage gauge: what the key has spent today and this month, how much of its limit is left and when it starts again. An optional read-only management key (`openai.read_key`) adds the whole account and its balance; the setup app says under the field which key to make and what it risks.
- **Weather at home and away.** With your place set, the board shows it on its home WiFi and, on any other network such as a phone's hotspot, the town found from its internet address, with how far that is from home; a swipe in Weather shows home.
- **A page in a browser.** *Settings → Page in a browser* serves, while that screen is open and behind a 6-digit code shown on it, the notes (tick, edit, add, download as Markdown) and the books on the card (send from a computer, filed under each book's author and title; delete).
- **Today, by itself every morning.** At its hour (7:00 unless changed), from any screen and even from sleep, the board puts the day on one screen: the weather with the hours of rain, today's events and the open tasks. Optionally, a sentence from the AI about the day (`today.ai`, off unless turned on) and a text from your own address (`today.url`), such as an n8n flow's.
- **Its own name and screens.** The board starts and turns off with Companion's mark and name, small under them that it's based on Sticky OS. *About* opens on Companion, keeps Sticky OS's own page and lists every source the firmware uses, with its licence.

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

MIT, see [LICENSE](LICENSE). Sticky OS is by its authors ([Sticky-OS/sticky-os](https://github.com/Sticky-OS/sticky-os), MIT). The screen and touch drivers come from Seeed's open-source examples, and the rules of several games from [CrossPlay](https://github.com/ma-r-s/crossplay), both MIT. Every third-party part of the firmware, with its licence, is in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Not made by or affiliated with Seeed Studio or the Sticky OS project.
