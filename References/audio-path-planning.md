I will be using the ak4619vn (see References/Datasheets/ file) for the audio input and outputs for the radio ports.
This means the audio will be coming in via TDM i2s and will need to go out the same way.

Since the audio codec has 4 ports, 3 will be used for radio ports and 1 will be for line in and out to a computer.
The computer in/out will not have any associated lines like PTT, COS, PL/CTCSS, etc.

I would like to plan out how to architect the audio path. I have the following requirements
  - input gain selection and output volume control
    - the audio codec has these, they need to be controllable
    - the audio mixing should also have some way of controlling the audio level of all the inputs so the user can match the levels of e.g. the input audio to the announcement audio
  - decoders on each input (e.g. DTMF and APRS and maybe PL/CTCSS)
  - routing
    - route audio from any input port to any number of any output ports
    - input to output is many to many; an input can go to any/some/all of the outputs and the outputs can have any/some/all inputs going to it
  - output mixing
    - if multiple inputs are bound to one output, they need to be combined together
    - each output will automatically get at least one additional input from one or more of the following
      - playback of recorded audio
      - voice synthesizer
      - CW ID
      - PL/CTCSS output generation
  - filtering
    - remove PL/CTCSS tone from input
    - emphasis or deemphasis
    - DTMF blanking (should only blank when DTMF is detected, might need an audio delay filter too)
  - recording and playback
    - I want to be able to record any number of inputs to the SD card. The audio being recorded should come from before and filtering or mixing in of other sources
    - I want to be able to trigger playback of an audio file to any output
  - IDs and announcements
    - IDs should be able to be either CW, voice synth, or an audio file on the SD card
    - IDs must be able to be played even over other audio
    - announcements should be either voice sync or audio file
      - announcements are event driven things like
        - "the time is now eight P M"
        - "the net is in thirty minutes"
        - "detected APRS callsign: W4DW"
      - the triggering of announcements is outside this scope, we just need a handle or something that can be passed to functions which generate announcement audio which allows them to output audio to a given output

The audio path needs to have the utmost priority and no matter what else is happening on the ESP, audio needs to get passed through

Stretch goals

- have another input and output which is via a network stream
- maybe an EQ filter if there is compute headroom
- record/play audio files that are in a compressed format (ogg? flac? mp3?)
