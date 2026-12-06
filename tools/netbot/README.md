# netbot

The game's own simulation (source/core, sim, net) run headless at 60 steps a second as one player over real UDP.

Build (from this folder, gcc on PATH): `mingw32-make -j4 all` gives `build/n6/netbot.exe` and `build/n6/skytiller-server.exe`.
`make NB_SAN=1 all` builds the trap-on-error UBSan variant (no ASan/UBSan runtime on this Windows gcc).

## Second player against the emulator
1. Run the server (PC): `skytiller-server.exe --port 25580 --data DIR [--code X]`
2. The emulator game joins that host:port as player 1; the bot is the other player:
   `netbot.exe 127.0.0.1:25580 --name BOT --pad 1 --script bot.txt --log bot.log`
   (add `--code X` if the server has a code; `--pad 0|1` wanted launch pad.)

Other options: `--log-hz N`, `--cid N`, `--seed N`, `--mut-out PERMILLE`, `--mut-in PERMILLE`, `--junk PER_SEC`, `--exit-on-refuse`.
Exit codes: 0 ok, 3 usage/socket, 4 wait timed out, 5 spawn failed, 7 world_check failed, 20+n refused (NET_REFUSE_n).

## Script commands (one per line, # comments)
Waits: `waitjoin [s]`, `wait <s>`, `waitworld <s>`, `waitcraft <name> [s]`, `waitgone <name> [s]`, `waitasc [s]`, `waitdock [s]`, `idle`.
Craft: `spawn <rocket|tugA|tugB|probe> <name>`, `fly <name>`, `throttle <0..1>`, `stage`, `sas <hold|prograde|retro|in|out|up|off>`,
`heading <deg>`, `pitch <deg>`, `free`, `ascend <peAlt m>`.
Test placement: `orbit <alt> [angDeg]`, `suborb <alt> <speedFrac> [angDeg]`, `ram <name> <speed> <dist> [up|track]`.
Other: `warp <level>`, `dock <name>`, `undock`, `eva`, `flag`, `leave`, `rejoin`, `print`, `mark <text>`, `setlog <hz>`, `mut <out> <in>`, `junk <n>`, `exit [rc]`, `crash`, `say <0..>`, `race <op> <kind>`, `hand`, `point <name> [dx dy]` ("look here" on the map).

Log lines: `L` text, `S` all crafts (uid,owner,soi,rx,ry,vx,vy,parts,fuel,hash,flags,name) in world time, `N` net status each second, `E` world events.

## lossy.py
`py -3 lossy.py --listen 26000 --server 127.0.0.1:25580 --delay 40 --jitter 10 --loss 2 --dup 1 --reorder 5 [--stats f] [--cut-at s --cut-for s]`
Point the bot at the proxy port.

## Status
Built and smoke-tested only: join, spawn a rocket, craft stored on the server, clean leave. The scenario runner is not written.
