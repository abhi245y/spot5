# The song note

With **Settings › Account › Song note** on, Spot5 keeps the playing song in a small
JSON file for other homebrew on the same console. It is off by default. Reading is all others
can do: Spot5 takes no commands from the file.

| Who plays | File, as a payload sees it |
| --- | --- |
| The app | `<Spot5's folder>/now-playing.json`, usually `/data/homebrew/PPSA99061/` |
| The core (Background play on) | `/data/spot5/now-playing.json` |

```json
{"album":"Shores","artist":"Iravu","duration_ms":226000,"paused":false,
 "position_ms":15000,"title":"Manase (Side A)","updated":1798407000,"version":1}
```

`updated` is the console's Unix time in seconds when `position_ms` was true. There is no account
name, no Spotify id and no picture address in it.

## Rules for readers

1. Look at both files and use the one with the newer `updated`.
2. Drop a note that is older than 45 seconds or from the future: Spot5 was closed, crashed or
   the console slept. While Spot5 runs it repeats the note every 15 seconds.
3. `paused` is also true while there is no sound yet, for example because the song still loads.
   While `paused` is false the position is `position_ms` plus the time since `updated`, at most
   `duration_ms`.
4. Ignore a `version` other than 1, and fields you do not know.
5. Ask before sending the song to anybody else. This switch covers this console only.

The file is replaced as a whole, so half a note is never seen. A change shows within about a
second. Turning the switch off or signing out removes the file; when the console closes Spot5 the
file stays and rule 2 applies.

Known limit: the note does not say which PS5 user plays.
