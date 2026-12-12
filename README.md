## fgetpriority

A small LKM for getpriority hiding.

## How to use?

Just install and forget its existence.

The repair copy keeps UID filtering enabled for other application UIDs while
preserving native visibility for system-package UIDs read from PackageManager.
Own UIDs and system/service UIDs also retain their kernel behavior. See
[priority compatibility and hook lifecycle](docs/priority-compatibility.md)
for the repair scope, backend status, and unload procedure.

## Credits

- [backslashxx](https://github.com/backslashxx) - Initial project owner
- [KodateMitsuru](https://github.com/KodateMitsuru) - LKM installation script and other indirect contributions
