# pico/common/tools/equates

What each fujinet-dbc-clients copy of a cart's mailbox equates must hold: one map per cart.

## How it fits
- `../checkequates.py <cart> <copy>` works out each line of `<cart>.map` from
  `pico/<cart>/firmware/include/fuji_mailbox.h` and the headers it includes, and compares it
  with the copy's equate of that name. The pico cartridges workflow runs it on every copy.
- atari-2600, atari-5200 and studio2 check their copies with their own `tools/checkdefs.py`.

## Notes
- A line is `COPY_NAME = expression`, or a name the copy shares with the header;
  `include <header>` reads one more. The clients' own variables and the FujiBus command ids
  aren't listed.
- A renamed header field or a moved address fails until the map and the copy follow it; open
  the fujinet-dbc-clients pull request from the same branch name, as `pico/README.md` says.
