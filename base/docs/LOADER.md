# Loader

The payload is a small program that runs beside the game. It puts the menu's code, the *core*, into the
game, and stays until the game closes to keep the log and the settings file, and to read songs.

```
  loader (its own process)                  game
  ------------------------                  -----------------------------
  picks the offsets, checks them            core and its table of addresses
  maps memory, copies the core    ------>   header and footer images
  points five calls at the core             trampolines for the five hooks
  saves log lines and settings    <------   shared block
  turns songs into sound          ------>   music in the shared block
```

The core runs inside the game, so a native call or a memory read is an ordinary call or read. The
loader reaches the game through the kernel's debug interface only. It never attaches to it as a
debugger with ptrace, because that breaks the game's pause menu.

## What happens, in order

| Step | File | |
|---|---|---|
| Wait for the game | `wait.cpp` | Up to two minutes for it to start, then a minute for its modules to load. A lock file stops a second loader. |
| Pick the offsets | `game.cpp`, `builds.cpp` | By title id and the version in the game's `param.json`. If that cannot be read, by which file fits the code. |
| Check them | `game.cpp`, `verify.cpp` | Every native has its uid at its address, and the controller import looks as expected. Only reads. |
| Wait for story mode | `wait.cpp`, `story.cpp` | The player exists, the HUD is loaded and frames advance. Loading earlier can leave a black screen. |
| Map memory | `alloc.cpp` | Close to the game's code, so a 5-byte call reaches it. The game's own thread runs `mmap` once, through a small stub that is removed again. |
| Copy the core | `map.cpp` | Adjusts its addresses and fills in the `Host`: live offsets, images, settings. |
| Place the hooks | `hooks.cpp`, `stub.cpp` | Reads every write back. If one fails, all are undone. |
| Stay | `main.cpp`, `music_player.cpp`, `code_hooks.cpp`, `core_requests.cpp`, `request_file.cpp`, `request_server.cpp` | Copies new log lines and saved settings to `/data/<id>/`, plays songs from `/data/<id>/music/`, places the hooks that a menu asks for, and passes on what other programs ask for. |

## Notifications

The loader has no window, so it uses notifications of the console, from `notify` in `log.cpp`. The first one shows that it is
running: *Waiting 2 minutes for the game to start*, or *Game found* when the game is there. After that it only
speaks up when it stops, with the reason. In story mode the menu itself shows which buttons open it.

## The five hooks

| Hook | Place | Calls |
|---|---|---|
| Frame | the lock call inside the `playerHandle` native | `ol_core_tick` |
| Controller | import slot of `scePadReadState` | `ol_core_pad`, then hides from the game what the menu uses, and writes the right stick |
| Render | `Acquire` in the render context's vtable | `ol_core_render` |
| Image | `LoadProtocolImage` in the ImageCreator's vtable | `ol_core_image` |
| Sound | the first routine in the vtable of a playing sound | `ol_core_sound`, on the audio threads |

The last four call what was in the slot before, so another tool's hook keeps working. The core starts
by itself on the first hooked call after the loader has written the address of the table to
`ol_boot_host`. Several calls can come per frame, so the tick compares the game's frame number.

A menu can add hooks of its own while the game runs, with [`CodeHook`](api/code-hooks.md). The core leaves the request in
the shared block, as only the loader can change the game's code. The loader compares the code, writes a trampoline, and
puts a jump to it in place of the code. The trampoline keeps all registers.

## When the menu appears

The HUD is already on during the flyover after the loading screen. `base/core/src/play.cpp` tells it from
real play with three game variables. A typical start:

| Seconds | On screen | `loading` | `focus` | `warp` |
|---|---|---|---|---|
| 6 | intro and loading art | 2 | 0, then 2 | changes |
| 32 | flyover with a tip box | 0 | 2 | 0 |
| 40 | black | 0 | 0 | 2, then 3 |
| 41 | the player, in control | 0 | 0 | 0 |

Play starts when all three have been zero for 30 frames. Scripts also use `focus` and `warp` during
play, so after that only a loading screen or a missing player ends it.

## The shared block

`SharedBlock` in `base/core/include/core/shared.hpp`. The core writes log lines into a ring of 8, and the
settings text between two steps of a counter, so the loader can tell a finished save from one in
progress. While the game closes, its memory reads as zeros; the loader checks that a save is whole
before it replaces the file.

## Requests from other programs

Another program on the console can teleport the player, for example a map in a browser. It writes one line to
`/data/<id>/request`:

```
teleport -1200.5 700
teleport -1200.5 700 30.25
```

The numbers are x, y and the height. Without a height the player lands on the ground. Write the file under another name
in the same folder and rename it, so the loader never sees half of it. The loader takes the file within a tenth of a
second and removes it, so a file that stays means that the menu is not running. What is asked during a loading screen or
another teleport is dropped, and the answer says so.

A program can also show the pages of the menu and use their rows, for example a remote control in a browser:

```
page 1 -
page 2 0.3
use 3 0.3 5 2871003
set 4 0.3 6 91820 1.5
```

The first number is any one that the program chooses. It comes back in the answer, which the loader writes to
`/data/<id>/reply` as JSON. After it are the rows that lead to the page, counted from 0, or `-` for the first page.
`page` may end with the first row to show, as a long page comes in parts of up to 8 KB: `next` in the answer says where
the next one starts, or 0. A choice has its `names`, or only their `count` when they are too long for one answer. `use`
does what Cross does, and `set` gives a switch, number or choice a value. Both need the place of the row and its `key`
from the answer, so that nothing else is used when the rows changed.

The answer has the page as it is afterwards. `problem` says why something did not work, or is empty. `steady` tells that
the rows are the same each time. The other pages are filled when they are opened, so they are refused while the menu is
open on the TV. A row that leads to one has `changes`. Ask for one thing at a time.

### Over HTTP

The loader takes the same lines on port 8114, so a program does not need the files:

```
$ curl http://127.0.0.1:8114/
{"menu":"OpenLeonida","version":"0.4.1","base":"0.4.1","api":1}
$ curl -d 'page 1 0.3' http://127.0.0.1:8114/request
{"id":1,"problem":"","title":"Vehicles","steady":true,"first":0,"rows":[...],"next":0}
```

Send one request for each connection, with its `Content-Length`. The loader answers and closes the connection. Requests
of several programs wait for each other.

| Status | Meaning |
|---|---|
| 200 | the menu answered; `problem` may still say why it did not work |
| 400, 404, 405, 413 | the request is wrong, and `problem` says how |
| 403 | it came from a web page |
| 503 | the game is paused or loading, or the menu is busy; nothing was done, so it can be sent again |

When nothing listens on the port, the menu is not running. Only programs on the console can connect. There is no
password, so a program that passes requests on from the network has to decide itself who may use it.

## Music

`MusicBox` in `base/core/include/core/music_box.hpp` is the part of the shared block for songs. Each field is written by
one side only.

- The core writes which song it wants. The loader opens the file, and writes its sound into a ring for about 170 ms, at
  the 48 kHz of the game. It looks every 10 ms while a song plays.
- The core takes 256 frames from the ring each time the game makes sound, and says how far it is. When the station is
  not heard, nothing is taken and the song waits.
- `song.cpp` reads the files. To support another kind, add a `SongDecoder` for it to the list `kinds`.
- `base/third_party/` has the decoders for MP3, FLAC and Ogg Vorbis. They are not our code, are in the public domain,
  and stay as they came.

## Memory

The game has 3.4 to 4 MB left for the menu, depending on its version, and an allocation above that fails. The core with
all its arrays, the two images and the shared block have to fit; `base/loader/src/map.cpp` checks it when the menu is
built. The images get 256 colours each, which `base/tools/embed_images.py` chooses.

## When it does not work

Read `/data/<id>/loader.log`. The first line has the versions of the menu and the base, the next ones
the game version and each step.

| Log | Meaning |
|---|---|
| `is not supported` | there are no offsets for this game version; the supported ones are listed |
| `slot not ready` | the game is still starting |
| `another tool reads the controller` | it was there first, and both work |
| `natives 3/4` | an address is wrong for this version; the next lines say which |
| `the code at … is not the expected one` | a hook of the menu does not fit this version, or another tool changed the same place; only that option does not work |
| `another loader is already running` | it was sent twice; the first one goes on |
