# Guitar Studio live USB

A bootable USB stick that starts straight into Guitar Studio, full screen, on most PCs. It doesn't touch the PC's own disk.

- **Build:** `tools/liveusb/build.sh` (needs Docker; downloads about 1 GB the first time). The result is `tools/liveusb/out/guitarstudio-live.iso`.
- **Write to a stick:** balenaEtcher or Rufus (in DD mode) on Windows, or `sudo dd if=guitarstudio-live.iso of=/dev/sdX bs=4M conv=fsync` on Linux. This wipes the stick.
- **Boot:** plug it in, restart, press the boot-menu key (often F12, F11, F8 or Esc) and choose the USB stick. It works with Secure Boot on.
- **Inside:** Debian 13, the `cage` kiosk compositor, PipeWire for sound. Closing the app powers the PC off.
- **Nothing is kept** between boots: settings and imported songs are lost when it powers off.
- **Sound:** plug in the USB audio interface before booting.
