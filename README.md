# ps2-keyboard-driver

A Linux keyboard driver for US QWERTY PS/2 keyboards operating in i8042 translated mode.

## Support

- Standard, extended and multimedia keys
- Print Screen and Pause keys
- LED indicators
- Key repeat
- Keyboard reconnection after system suspend

## Usage

These commands assume the keyboard is connected to `serio0` and has device type `06`.

Build and load the driver:
```bash
make
sudo insmod build/ps2kbd.ko
```

Identify and save the original driver:
```bash
original_driver=$(basename "$(readlink /sys/bus/serio/devices/serio0/driver)")
```

Bind the driver:
```bash
echo -n ps2kbd | sudo tee /sys/bus/serio/devices/serio0/drvctl
```

Test keyboard events:
```bash
sudo evtest
```

Restore the original driver and unload the module:
```bash
echo -n "$original_driver" | sudo tee /sys/bus/serio/devices/serio0/drvctl
sudo rmmod ps2kbd
```