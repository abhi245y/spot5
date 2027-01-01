# Background music and the Control Center card

The PS5 suspends Spot5 when a game starts, and mutes any ordinary app that is not in front.
So with **Background play** on, neither the Spotify session nor the sound lives in the app:

```
Spot5 app (screens) ──127.0.0.1:7866──▶ core payload ──127.0.0.1:7867──▶ worker in SceShellUI ──▶ TV
                     commands, state    (session, queue,   48 kHz sound,     (sound port and
                                         decoder, volume)  card state         Control Center card)
```

- **Core** (`helper/core.cpp`, `spot5-core.elf`): started by the app through the ELF loader. A payload is not
  suspended. It holds the same `service::LocalEngine` the app uses when Background play is off.
- **Worker** (`shell/src/worker.cpp`, inside `spot5-shell.elf`): one thread in SceShellUI plays what the core
  sends. That needs no function hook. The Control Center card hooks three functions; if that fails the
  sound still works.
- The sound goes this way all the time, also with Spot5 in front, so nothing changes hands when a game starts.
- Dcord and nexHEN may be loaded too, before or after. Spot5 needs neither.

## Living beside Dcord and others

- Own names for everything: ports 7864 to 7870, `/data/spot5`, `[spot5]` log lines, `__spot5` globals,
  process names `spot5-*.elf`. Spot5 never ends or restarts SceShellUI or another program's process.
- Loading into SceShellUI takes turns through `/data/shellui-coord/pt.lock`, as Dcord does. Dcord's card
  loader comes 15 s after a home screen start and gives up when the lock stays busy for 5 s, so Spot5
  comes at 25 s, waits for whoever is there, and lets go at most 3 s after its own injection.
- The hooks stack on those of others and pass on everything that is not Spot5's.
- When someone restarts the home screen, the worker is loaded again (two unproven loads at most).

If the ELF loader is missing or the worker cannot load, the app plays by itself as before and says so.

## Link between core and worker (127.0.0.1:7867, the core listens)

Frames: type u8, reserved u8 (0), payload length u16 little endian, payload (at most 4096 bytes).

| From | Type | Payload |
| --- | --- | --- |
| worker | `H` | hello: protocol version u32. First frame. |
| core | `P` | sound, 48 kHz S16LE stereo |
| core | `F` | flush: drop what has not been played (seek, skip, pause) |
| core | `S` | the card's state, JSON (below), sent on every change |
| core | `Q` | the card's second line: what comes next (below). A worker from before it passes over it |
| worker | `K` | u32: frames played or dropped since the last `K`; the core keeps at most 100 ms on its way |
| worker | `E` | u8: 1 = the sound port failed five times in a row (the app then plays by itself), 0 = it works again |
| worker | `C` | a command from the card, plain text (below) |

## Card state (`S`)

UTF-8 JSON, at most 2000 bytes; long names are cut by the core at a character boundary.

```json
{"v":1,"signed_in":true,"track":"spotify:track:id","title":"...","artist":"...","album":"...",
 "cover":"/user/data/spot5/shell/cover-0123.jpg","duration":215000,"position":61000,"paused":false,
 "still":false,"volume":8,"device":"PS5","shuffle":false,"repeat":false,"quality":2,"max_quality":3,"playing":2,
 "sleep":0,"sleep_left":0,"menu":"32 hex digits","list":4,"image":"https://...","small":"https://..."}
```

- `track` is `""` when nothing is loaded. `cover` is `""` until the picture is on the disk.
- `position` is right when the line is sent; the card counts on from there while neither `paused` nor
  `still` (the song is not paused, but there is no sound yet).
- `failure` says why playback stopped, as a sentence for the user. It is missing when nothing failed, and
  goes as soon as the music goes on.
- `volume` is 0 to 10, Spot5's own level.
- `quality` is the setting and `max_quality` the best the account may choose (0: 96, 1: 160, 2: 320 kbps,
  3: Lossless); both are missing while the account is not known. `playing` is what is heard, the same way.
- `sleep` is the sleep timer's choice (0: off, minutes, -1: end of song), `sleep_left` its seconds to go.
- `menu` is the key for the questions below, `list` changes whenever other songs are to come, `image` is the
  cover's address and `small` the same cover at 64 px. All are missing when nobody is signed in.
- The card leaves out the part whose field is missing, so an older core keeps working.

## Next songs (`Q`)

A second line, so that names do not have to share the first one's 2000 bytes; it has the same limit.

```json
{"v":1,"from":"THE BOOK","songs":[["22-character-id","title","artist"]]}
```

At most five songs after the playing one. `from` is `""` when the list's name is not known (the app
says it for lists it knows; an album names itself). A `title` is `""` until Spotify has said it.

The script asks with `console.log("[spot5] pull")`; before that call returns, the worker calls
`__spot5Feed(state, next)` with the newest lines, or `""` when no core is connected.

## Commands (`C`)

The script sends `console.log("[spot5] do <command>")`, at most 31 characters: `play`, `pause`, `next`,
`previous`, `seek <ms>`, `volume <0-10>`, `shuffle <0|1>`, `repeat <0|1>`, `quality <0-3>`,
`sleep <0|15|30|45|60|-1>`, `jump <id> [n]` (n songs with the same id come before it in the list), `quit` (stop the music and end the core).

Shuffle moves only the songs after the playing one (and not one that is decoded already); turned off,
what is left goes back into the list's order. A new list starts unshuffled.

## The menu's own questions (127.0.0.1:7870, the core listens)

The state line is too small for a whole list, a radio or the user's playlists. The card's script asks the core
for those itself: `GET /<key>/<question>?<field>=<value>`, one answer in JSON per connection. Without the key,
which changes with every start of the core and is only in the state line, the answer is 403. Signed out, every
answer is `{}`. The core asks Spotify only while the menu is open, and answers when Spotify has.

| Question | Answer |
| --- | --- |
| `list?of=queue\|radio&from=0&n=40` | `{"total":214,"from":0,"rows":[["uri","title","artists",ms,"64 px picture"]]}`, at most 40 rows |
| `song?song=<uri>&image=<cover>` | `{"liked":true,"raw":"#402030","light":"#f0b0c0"}`: is it in Liked Songs, and the cover's colours |
| `radio?song=<uri>` | `{"name":"...","image":"...","total":50}`; its songs are then `list?of=radio` |
| `play?song=<uri>&index=0` | `{"ok":true}`: that song's radio plays, from its song `index` |
| `jump?song=<uri>&ahead=12` | `{"ok":true}`: the list goes on at that song, `ahead` songs after the playing one |
| `places?song=<uri>` | `{"places":[["uri","name","picture",holds]]}`: Liked Songs and the playlists the user may change |
| `save?song=<uri>&to=<place>&on=1` | `{"ok":true,"error":""}`: put into that place, or taken out (`on=0`) |

`radio` and `places` say `{"error":"..."}` when it did not work.

## Files

`/data/spot5/shell/` (seen from SceShellUI as `/user/data/spot5/shell/`): `request.bin`, `status.bin`,
`worker.lock` (held while a worker lives), `loads.bin` (loads that have not proven themselves), icons and covers.
Logs: `/data/spot5/logs/`.
