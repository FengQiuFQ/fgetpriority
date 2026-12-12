## fgetpriority

A small LKM for getpriority hiding.

## How to use?

Just install and forget its existence.

The repair copy keeps the original UID filter enabled, including the original
seccomp, app UID, multi-user and isolated-process conditions. See
[priority compatibility and hook lifecycle](docs/priority-compatibility.md)
for the repair scope, backend status, and unload procedure.

## Credits

- [backslashxx](https://github.com/backslashxx) - Initial project owner
- [KodateMitsuru](https://github.com/KodateMitsuru) - LKM installation script and other indirect contributions
