# The setup protocol

How the setup app and the board talk. For using the board, see the
[guide](guide.md); for building, [development](development.md).

The setup app and the board speak protocol version 1, JSON requests and
answers (`provcore.*`): `info`, `keys`, `set` / `clear` (staged in RAM),
`wifi_scan`, `wifi_test`, `commit` (writes, answers, restarts; nothing
staged: `{"changed":false}` and no restart) and `factory_reset`. Over the
cable each message is one line, `@cfg <json>`, at 115200 baud; every other
line is the log. Each start ends with `@cfg {"ready":true,...}`. Over
Bluetooth (`bleprov.*`): service `edb50001-3985-44d0-a3dd-fd2767d3a6dd`, info
`…0002` (read), rx `…0003` (write), tx `…0004` (notify), each write or
notification one frame (`provframe.h`), encrypted and authenticated (LE
Secure Connections, passkey shown on the screen).

A key with a fixed set of values lists them as `options`: `device.language`
(the board's language) has `["en","es","pt","fr","de","it","ru","tr","pl","ro","uk"]`,
`refresh.interval` has `["off","30m","1h","2h","3h","6h","daily"]`,
`refresh.target` has `["weather","weather_calendar"]`, and
`qr.wifi_auth` (Guest WiFi QR security) has `["WPA","WEP","nopass"]`; `set`
refuses anything else (`<key>: not a valid value`). An older board has no
`device.language` (the setup app then shows no Language step), `refresh.*` or
`qr.*` keys.

A key may carry `help`: a longer note the setup app shows under its field.
`openai.read_key` has one, on which OpenRouter key to use and what it risks.

`keys` never returns a secret's value (such as `qr.wifi_pass`). Two secret keys say a little about
theirs: `wifi.networks` lists its `ssids`, and `calendar.ics` (the calendar
links) its `labels`, one per link (`""` for none) with `max_items` (3); the
links themselves only go in, with `set`, as text: one a line, an optional
label, a space, the address. `webcal://` is stored as `https://`; anything
but https is refused (except in a `STICKY_ICS_HTTP=1` test build).
`qr.cards` (non-secret, `max_items` 6) holds custom QR cards, one a line,
as `label|payload` or bare `payload` (label up to 32 UTF-8 bytes, payload
1 to 200 UTF-8 bytes).

**Photos (`info.photos.v` 2).** `info` also has `storage` (`total`, `used`,
`free` bytes of LittleFS) and `photos`: `count`, `max` (100), `max_bytes`
(240000, one file; 200000 in v1), `chunk` (3072), the areas the Photos app
draws in, `landscape` [800, 436] and `portrait` [480, 756] (under the status
bar), and, since v2, `full`: {`landscape` [800, 480], `portrait` [480, 800]},
the whole screen, for full screen. Only to a board that lists `full` does the
setup app send a file with a full-screen picture (a version 2 file); a v1
board gets version 1 files, as before. A board without `photos` has no photo
ops. The ops:

| Op | Request | Answer |
|---|---|---|
| `photo_list` | | `photos`: [{`id`, `title`, `bytes`, `w`, `h`, `orient`, `added`}], oldest first; `storage` |
| `photo_begin` | `size`, `sha256` (hex, of the whole file) | `photo`: {`id`}, `chunk`, `next`: 0. The same photo already there: `photo` (all of it), `exists`: true, nothing to send |
| `photo_chunk` | `offset`, `data` (base64 of at most `chunk` bytes) | `next`: the offset it wants now. A wrong offset is refused with `next`, so a sender whose answer got lost goes on from there |
| `photo_end` | | checks the size, the SHA-256 and the header, then keeps it: `photo`, `storage` |
| `photo_abort` | | drops the upload on: `aborted` |
| `photo_delete` | `photo` (the id) | `storage` |
| `photo_thumb` | `photo` | `w`, `h`, `data`: the thumbnail's bytes, base64 |

One upload at a time; a new `photo_begin` drops the one before. The part
received goes to `/photos/<id>.part` and becomes `<id>.stp` only once it
checks out; one that is stopped, gets no chunk for 30 s, or is cut short by
a restart is deleted (at the next start for the last). `photo_begin` refuses
a 101st photo and one that would leave less than 256 KB free. The id is the
first 8 hex digits of the SHA-256. The ops run on the loop, a chunk at a
time, so the board stays usable while a photo comes in.

The file (`photostore.h` has the byte layout) is made in the browser: a
96-byte header (`STKP`, version, the pictures' sizes, when it was added, a
title) and up to four pictures packed 2 bits a pixel, 0 black to 3 white:
the photo, the same fitted the other way, a thumbnail and (version 2) the
photo for full screen. The board copies them to the screen as they are: no
decoding, no scaling.

Over the cable a photo of about 120 KB (about 220 KB with the full-screen
picture, so twice as long) takes 18 to 20 s (6 to 7 KB/s:
115200 baud, base64, one chunk in flight). Over Bluetooth each chunk is
about 23 writes of 180 bytes, each waiting for its answer; it is slower,
and the setup app says so.

**Files on the microSD card (`info.files.v` 1).** `info.files` has `chunk`
(3072), `page` (40) and `card` (whether a card is in the slot). A board
without it has no file ops. Paths are from the card's top (`/books/Hesse`);
the board makes them its own first: `.` and `..` are refused, as are the
characters FAT can't hold (`\ : * ? " < > |`, control characters) and a name
ending with a dot or a space; at most 240 bytes. Names match whatever their
case, as on any FAT card. `.sticky`, `apps` and `System Volume Information`
at the top, any case, and everything in them are locked: listed (`locked`)
and readable, never changed. No card: `No microSD card in the board.`

| Op | Request | Answer |
|---|---|---|
| `file_list` | `path`, `offset` (0) | `path`, `offset`, `total` (the folder's entries), `entries`: up to 40 of them from `offset`, folders first, then by name, each {`name`, `dir`, `size` (files), `mtime` (unix time, as the card has it), `locked`}; `locked` (the folder itself); `card`: {`total`, `free`} bytes |
| `file_stat` | `path` | `exists`, `entry` |
| `file_mkdir` | `path` | the folder it goes in must be there |
| `file_delete` | `path` | a file, or an empty folder: `card` |
| `file_begin` | `path`, `size`, `sha256` (hex, of the whole file), `replace` (false) | `chunk`, `next`: where to go on from. The folders of `path` are made. A file of that name and no `replace`: refused with `exists`: true |
| `file_chunk` | `offset`, `data` (base64 of at most `chunk` bytes), `crc` (CRC-32 of the bytes, 8 hex digits; optional) | `next`. A wrong offset, a `data` that isn't base64 or a `crc` that differs is refused with `next`, so the sender sends it again |
| `file_end` | | checks the size and the SHA-256, then puts the file in place (replacing the old one): `path`, `entry`, `card` |
| `file_abort` | | drops the upload and its part: `aborted` |
| `file_read` | `path`, `offset`, `len` (at most `chunk`) | `size` (the file's), `data`: base64 |

One upload at a time. Its bytes go to `<path>.part`, and the board keeps
what it is (path, size, SHA-256) in `.sticky/upload`, so a `file_begin` for
the same file after a pulled cable or a restart answers `next` at the bytes
already on the card and the sender goes on from there (the board reads the
part once to pick up its SHA-256). A `file_begin` for another file deletes
the part of the one before. An upload with no chunk for 30 s lets go of its
file but keeps the part: a `file_chunk` then gets `no upload on: start with
file_begin`, and a new `file_begin` goes on. A part whose SHA-256 differs at
`file_end` is deleted. `file_begin` leaves 64 KB of the card free. `file_list`,
`file_stat` and `file_read` also answer a gated link; the others don't.

## Messages for an installed app

With `info.apps.api` 3 or more, a computer can send an installed app text, and
the app reads it (`host_read` in `sticky_app.h`). Only an app whose manifest
says `"needs": {"host": true}` takes them.

| Op | Request | Answer |
|---|---|---|
| `app_data` | `app` (its id), `data` (up to 4096 bytes of UTF-8 text; empty takes that channel away), `channel` (the sender's name: a-z, 0-9, `_` and `-`, up to 31; optional) | `open`: whether that app is the one on screen |

    @cfg {"id":7,"op":"app_data","app":"sysmon","channel":"laptop","data":"Laptop|21:14\nCPU|23%|23\n"}
    @cfg {"id":7,"ok":true,"open":true}

The board keeps the newest message of each channel, up to 8 channels, in RAM:
nothing is written, and a restart forgets them. It keeps one app's messages at
a time: the open app's, or with none open, those of the app last sent to. The
app on screen hears of a new one at once. It is refused with a reason:
`<id> isn't installed`, `<id> takes no messages`, `another app is open`,
`no room: 8 senders at most`.

The same messages can come through your MQTT broker (`mqtt.host` and the
settings beside it), with no cable: while such an app is on screen, the board
reads the retained messages under `sticky/app/<app id>/<channel>` once a
minute, and hands the app those that changed. A channel whose retained
message was taken off the broker leaves the board at the next read. The
board reads nothing outside that app's own topics, and only while the app is
on screen. Anyone who can publish under those topics on your broker, or plug
in a cable, can send the app text; anyone who can read them sees it.
