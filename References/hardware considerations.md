# Software driven hardware design requirements

## Jumpers and Buttons

### Buttons

- User reset button
  - pushbutton that must be held for 10 seconds and resets all user auth to factory defaults. Does not alter any other configuration.
  - maybe just combine with reset button
- reset button
  - hold for <2 seconds (debounced) to restart the controller
  - hold for >10 seconds to reset all configuration to factory defaults

## Connections

### Serial

Definitely should have RS-232 DB-9 port, but maybe a USB UART of the same port?
And maybe a second serial console on another UART of the ESP
