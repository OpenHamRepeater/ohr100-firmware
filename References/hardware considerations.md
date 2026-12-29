# hardware design requirements

## Jumpers and Buttons

### Buttons

- User reset button
  - pushbutton that must be held for 10 seconds and resets all user auth to factory defaults. Does not alter any other configuration.
  - maybe just combine with reset button.
- reset button
  - hold for <2 seconds (debounced) to restart the controller
  - hold for >10 seconds to reset all configuration to factory defaults

### Jumpers

- Enable Ethernet jumper
  - physically disconnect (maybe power of ethernet chip) ethernet functionality unless this jumper is set

## Power

### Voltages

Since all radio equipment is "12v" (12-14v), we need to support that as the input voltage and drop it to 5v or 3.3v for the controller circuitry.
For communications like RS-232 or RS-385, other special voltages might be needed.

### Protection

See [Power Input](#power-input) for input protection details.

### Sensing

Maybe to support running on a ~12v battery, sensing of the input voltage would allow for a battery % calculation. This could be presented as a sensor and/or to trigger macros

## External Connections

Generally, all the external connections should have ESD protection. This includes Radio Ports and GPIO ports.

### Power Input

The power input should have reverse polarity protection and a fuse correctly rated for the max draw of the controller.

### Serial

Definitely should have RS-232 DB-9 port, but maybe a USB UART of the same port?
And maybe a second serial console on another UART of the ESP

### Radio Ports

- need to make sure the ADC/DAC can handle normal radio audio levels. If not, circuitry will be needed to adjust it. It would be good to have circuitry to 
