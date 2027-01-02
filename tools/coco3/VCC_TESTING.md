# VCC test harness

`vcc_probe.py` checks VCC 2.1.10.0pre1's Debug Server through its Debug
Adapter Protocol (DAP) endpoint. It reports the adapter's capabilities and
threads, which confirms that the harness can attach before adding game-level
controls.

1. Open VCC and enable **Debugger → Debug Server**.
2. Use the server's **Listen Port** value for the probe.
3. Run:

   ```powershell
   py tools/coco3/vcc_probe.py --port <listen-port>
   ```

The `vccdap.py` module also provides DAP memory read/write and expression
helpers for the next layer of automated CoCoSPUTM checks. VCC is attached to
the currently running emulator; the probe does not reset it or load a disk.
