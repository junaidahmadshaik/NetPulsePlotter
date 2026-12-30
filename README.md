Version 1.0---------------------------------------------------------------------------------------------------------------------------------------

- TCP server listens on port 5000 as soon as the application opens.
- The Start Acquisition button sends START\n to the connected hardware.
- Each 2006-byte packet is validated: header AA BB CC, 2000 data bytes, footer DD EE FF.
- The data holds 1000 samples (2 bytes each, LSB first), converted with voltage = value * 3.3 / 4096.
- Live view shows the newest packet (amplitude in V against time in µs).
- Up to 300,000 packets are recorded and shown after the client disconnects, with zoom and drag.
- Messages are shown in the window, the Qt console and debug_notes.txt (cleared at each start).

Version 1.1---------------------------------------------------------------------------------------------------------------------------------------
 
- Add CsvWriter class; save one CSV per connection to the Desktop
- Show CSV progress and completion in the status bar

Version 1.2---------------------------------------------------------------------------------------------------------------------------------------
 
- Parse 4-byte hardware counter and use it for CSV timestamps
- Change sample interval to 2 us (2 ms per packet)
- Show complete recording with a time axis in ms