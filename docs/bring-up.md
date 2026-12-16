# Trace the U-Boot to Linux handoff

If U-Boot is readable but output stops at `Starting kernel ...`, check which UART Linux selects before assuming the kernel hung.

1. Interrupt autoboot at the U-Boot prompt and inspect the environment with `printenv baudrate stdout stderr bootargs`. A boot script may construct the final command line later.
2. Check the kernel’s [serial console configuration](https://docs.kernel.org/admin-guide/serial-console.html). For example, `console=ttyS0,115200n8` selects the target’s `ttyS0` at 115200 8N1. The Windows adapter can still be `COM3`. Verify the target UART name and built-in console driver for your SoC.
3. If the board is reachable over SSH, compare the running kernel’s command line with its registered consoles.

```sh
cat /proc/cmdline
cat /proc/consoles
```

If kernel messages reach the UART but no login prompt appears, check the userspace getty. On a systemd target using `ttyS0`, run `systemctl status serial-getty@ttyS0.service`.
