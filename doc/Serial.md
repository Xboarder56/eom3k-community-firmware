# Serial port and console

The USB port is a serial port at 115200 baud (`pio device monitor -b 115200`, [Building.md](Building.md)).
The device writes its log there: the start-up, warnings, errors, Wi-Fi and memory figures. With
`classic_serial` on it writes the pressure readings there too, and with `log_ws_commands` on
every WebSocket command and reply ([Configuration.md](Configuration.md#serial-log-of-websocket-commands)).
The Wi-Fi password is not written.

**The port takes no commands.** The console's commands are in the firmware, but it never starts the console on
the serial port. A few commands that only read (`ls`, `cat`, `config list`, `system tasklist` and
others) can be sent over the WebSocket with `serialCmd`, once Networking > Remote Console is on:

- which commands, and their replies: [WebSocket.md](WebSocket.md#serialcmd), `serialCmd`;
- what that lets others on your network read: [Configuration.md](Configuration.md#remote-console).
