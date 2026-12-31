# Audio Path Architecture

This document describes the architecture of the OHR100 audio path. The requirements it
addresses are in [audio-path-planning.md](audio-path-planning.md).

## Overview

An AK4619VN codec (4 ADC / 4 DAC on one TDM I2S bus) feeds the ESP32-S3, which handles
DSP, routing and mixing, then sends audio back to the codec.

- **Ports:** ports 1–3 are radio ports (interface IDs 1–3 in command_nexus). Port 4 is a
  computer line in/out with no PTT, COS or CTCSS lines.
- **Internal rate:** 16 kHz.
- **Voice synth:** picoTTS (esp-picotts).
- **Top priority:** audio keeps flowing no matter what else the ESP is doing.

## 1. Real-time foundations (the "audio never stops" rules)

- **One RT task (`audio_rt`)** pinned to **core 1**, priority `configMAX_PRIORITIES-1`.
  Everything else runs on core 0 or below this priority:
  - Pin LWIP (`CONFIG_LWIP_TCPIP_TASK_AFFINITY_CPU0`); it is currently unpinned at
    priority 18.
  - Wi-Fi, esp_timer and the main task are already on CPU0.
  - Pin the existing `xTaskCreate` tasks (console, network, telnet) to core 0.
- **CPU at 240 MHz** (`CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ_240`; it is 160 today). Raise
  `CONFIG_FREERTOS_HZ` to 1000 for finer non-RT task timing (the RT task doesn't depend
  on ticks).
- **Clocking:** the RT task blocks on `i2s_channel_read()` (RX DMA), processes one
  block, then calls `i2s_channel_write()` (TX). RX and TX share BCLK/WS, so they can
  never drift apart.
- **Block size:** 32 samples = 2 ms at 16 kHz. DMA: 4 descriptors × 2 ms per direction.
  TX starts pre-filled with silence, which sets the fixed latency. Expected codec-to-codec
  latency is about 6–8 ms plus codec filter group delay, under the 10 ms target.
- **Rules inside the RT task:**
  - No malloc, mutexes, logging, file I/O or I2C. Only lock-free SPSC rings, atomics and
    a double-buffered parameter snapshot.
  - Hot code is `IRAM_ATTR`. All RT buffers and state live in internal DRAM, not PSRAM.
    On the S3, PSRAM shares the MSPI bus with flash and stalls with it.
  - `CONFIG_I2S_ISR_IRAM_SAFE=y`, with the I2S interrupt allocated on core 1.
- **Flash-stall spike (Phase A):**
  - Enable `CONFIG_SPI_FLASH_AUTO_SUSPEND`.
  - Check that the module's flash chip supports it.
  - Hammer NVS writes and a fake OTA write while a 1 kHz tone passes through. Measure
    gaps on the DHO804.
  - Fallback if unsupported: a Kconfig option `OHR_AUDIO_DMA_FRAMES` for a deeper DMA
    buffer, plus documenting that config saves and OTA can click.
- **Self-monitoring:**
  - Cycle-count each block and keep max/avg load, overrun/underrun counters and ring
    underruns, exposed through `audio status`.
  - Repeated overruns raise an event (for logging) but never stop processing.
- **Fail-safe:** if a source or ring is empty, mix silence. The output limiter means the
  DAC never sees out-of-range values.

## 2. Signal flow (fixed topology, fixed sizes)

Port count: `kInputs = kOutputs = 5`. That is 4 codec channels plus 1 reserved virtual
port (network stream, a stretch goal) so the matrix and settings don't need resizing
later. The virtual port is idle until implemented. Internal samples are `float` (S3 FPU
+ esp-dsp); the codec carries 24/32-bit TDM slots.

```
codec ADC n ─► int→float ─┬─► RAW TAP ─────► recorder ring (PSRAM via mid task) ─► SD WAV
                          ├─► decoder feed ─► DTMF (inline Goertzel)
                          │                   CTCSS (inline decimated Goertzel)
                          │                   APRS AFSK ring ─► decoder task (non-RT)
                          ▼
                 CTCSS high-pass (opt) ─► de-emphasis (opt) ─► delay line (0–200 ms)
                          ─► DTMF blank / squelch-tail gate ─► input trim (dB)
                          ─► input gate (open/close ramp, driven by controller logic)
                          ─► metering (peak/RMS)
                                   │
                       routing matrix gain[out][in]  (ramped, many-to-many)
                                   │
 sources (file/TTS/CW/tone/announcement voices) ─► per-output source bus
                                   │        (ducking: priority sources attenuate routed audio)
 output n: Σ routed + Σ sources ─► EQ (stretch) ─► pre-emphasis (opt) ─► output trim
           ─► + PL/CTCSS encode sine (post-emphasis, own level) ─► limiter ─► float→int ─► DAC n
```

Notes:
- **Raw recording tap** is ahead of every filter and mix, as required.
- **Delay line** (int16 storage, ~6.4 KB per input at 200 ms) serves both DTMF blanking
  and squelch-tail elimination (F-04, F-05):
  - The DTMF detector runs on the *undelayed* signal. When it confirms a digit, the
    blanking gate mutes the delayed audio until the digit ends plus a hang time. With the
    delay set longer than detection latency (~40 ms), no DTMF leaks through.
  - The controller can also cut the delayed audio early when COS drops, which removes
    the squelch tail.
- **Input gate:** controller/repeater logic opens and closes each input (COS / CTCSS
  access) through the control API. The engine just ramps over 5 ms to avoid clicks. Gate
  state is not routing.
- **Routing matrix:** `float gain[out][in]`, where 0 means unrouted. Changes ramp over
  one block. This covers any-to-any, monitor-mix level and mute (F-30). Self-routing (in
  n → out n, as in a repeater) is allowed.
- **Ducking:** each source has a priority class (Background < Announcement < ID).
  - When a higher class is active on an output, routed audio and lower sources are
    attenuated by a configurable `duck_db` (default e.g. −12 dB; −∞ means interrupt).
  - IDs always mix in ("must play over other audio") and are never queued behind traffic.
  - Polite-ID *timing* belongs to the controller (F-11).
- **PL encode:** a per-output phase-accumulator sine at a configurable frequency and
  level. It is injected after pre-emphasis and the trim so it isn't emphasized. It can
  be turned off ahead of release (F-06, "drop before PTT release"); the controller drives
  that.
- **Limiter:** a per-output look-ahead-free peak limiter plus soft clip to protect
  deviation.
- **Courtesy tones / test tones:** the RT tone generator (the same oscillator as CW).

## 3. Sources and the announcement handle API

Sources are generated in two ways:

1. **In-RT synthesized sources** (deterministic, cheap, no I/O): CW ID, courtesy/test
   tones and PL encode. CW gets a precomputed key-timeline (elements × samples, ≤20 WPM
   cap per §97.119) with raised-cosine edges, so the RT task only steps through a table.
2. **Streamed voices**: a fixed pool (e.g. 6) of `Voice` slots.
   - Each slot holds an SPSC ring of int16 in internal RAM (~250 ms each), an output mask,
     a level, a priority class and a state.
   - A non-RT **producer** fills the ring: the file player task, the picoTTS callback, or
     a network stream.
   - The RT task consumes it and mixes it into every output in the mask. An underrun
     inserts silence and bumps a counter.

**Handle API** (what announcement generators get):

```cpp
namespace audio {
enum class Priority : uint8_t { Background, Announcement, Id };
using OutputMask = uint8_t;                 // bit n = output n

class Announcement {                         // move-only RAII handle onto one Voice
 public:
  static std::expected<Announcement, Error> open(OutputMask, Priority, float level_db = 0);
  Result say(std::string_view text);         // picoTTS → ring
  Result play_file(std::string_view path);   // WAV (later FLAC/etc.) from SD → ring
  Result cw(std::string_view text, CwParams = {});
  Result tone(float hz, uint32_t ms, float level_db);
  Result silence(uint32_t ms);
  Result write(std::span<const int16_t> pcm, uint32_t rate); // raw/streamed PCM
  void   cancel();
  bool   wait(TickType_t timeout);           // until all queued segments finish
  ~Announcement();                           // drains, then frees the voice
};
}
```

- Segments go into a per-handle **sequence queue** consumed by a `sequencer` task. That
  lets "the time is now" + TTS + file be composed and played back to back with no gaps.
- `open()` with Priority::Announcement on an output that already has an announcement
  **queues** behind it (FIFO per output). Priority::Id **mixes immediately**, with
  ducking.
- **PTT coupling:** the engine publishes per-output `activity` (any routed open input, or
  any active voice). An optional `start_gate` per handle lets controller logic key PTT,
  wait out the TX settle delay, then release the gate. The controller owns PTT; the audio
  component never touches GPIO.
- **picoTTS** (esp-picotts v1.1.3, Apache-2.0, a managed component):
  - **Output:** `PICOTTS_SAMPLE_FREQ_HZ` = 16000, int16, the same as the engine rate,
    so no resampling.
  - **API:** `picotts_init(prio, output_cb, core)` starts its own task; run it on core 0
    at low priority. `picotts_add(txt, len)` takes text, with `\0` meaning "speak now".
    `picotts_set_idle_notify` marks the end of an utterance (it completes the sequencer
    segment). `picotts_set_error_notify` triggers a schedule of shutdown + init.
  - **Single engine:** `tts_picotts.cpp` serializes all `say()` calls through the
    sequencer. `output_cb` copies samples into the active voice's ring and blocks when
    the ring is full, which is fine because it isn't RT.
  - **No cancel API:** `cancel()` sets a discard flag, so the callback drops samples
    until the idle notify.
  - **Resources:**
    - About 1.1 MB of RAM while initialized, so it needs PSRAM. Check that its allocations
      land there (`CONFIG_SPIRAM_USE_MALLOC` threshold).
    - Code is ~175 KB.
    - TA/SG language data (750–1400 KB) goes in **dedicated partitions** (Kconfig
      partition-load option), not embedded. That keeps it out of the 3 MB OTA app images.
    - Add `picotts_ta` (640K) and `picotts_sg` (820K) data partitions to `partitions.csv`
      in the unused upper 8 MB of flash. Language: en-US (or en-GB), chosen by Kconfig.
  - **Possibilities for later:** keep the engine initialized permanently (1.1 MB PSRAM
    is affordable), or init on demand if PSRAM gets tight.
  - It sits behind a `VoiceSynth` interface so a word-pack backend could be added later.
- **Playback:**
  - The file player task reads WAV (PCM16; 8/16/22.05/44.1/48 kHz, mono/stereo→mono)
    using `storage::open_file` with 16–32 KiB reads.
  - A polyphase/linear resampler converts to 16 kHz, then the samples go into the ring.
  - A ring sized for ~500 ms in PSRAM between the SD reader and the voice ring absorbs SD
    latency spikes.
- **IDs:** an `IdConfig` per output picks the method: CW (text = callsign), TTS (text), or
  file (path). `audio::play_id(OutputMask)` builds a Priority::Id handle from it. The
  scheduling and polite-ID logic stays with the controller.

## 4. Decoders

- **DTMF:**
  - Inline in RT: decimate to 8 kHz, then 8 Goertzel bins over a 205-sample (~25 ms)
    window, with twist, energy and harmonic checks.
  - Digit on/off events go out through a lock-free event queue to a `decoder_events`
    task.
  - That task assembles digit strings per radio port and calls that port's
    `nexus::Nexus::submit()` (one Nexus per interface ID 1–3). `submit()` blocks on the
    execution lock, so it must never run in RT.
  - It also drives the blanking gate directly in RT (no round trip).
- **CTCSS:**
  - Inline: decimate (low-pass, then ↓16 to 1 kHz), then a Goertzel bank over the 50
    standard tones with a 200–300 ms window and frequency-discriminating hysteresis.
  - Publishes `detected_tone[in]` (atomic) and change events for access logic (F-01).
  - DCS is out of scope (C priority).
- **APRS (AFSK1200):**
  - RT copies samples into a PSRAM-backed SPSC ring.
  - A low-priority core-0 task runs a Bell 202 demod and HDLC/AX.25 parse, then emits
    "callsign heard" events.
  - Being non-RT means it can drop data under load without hurting audio.
- **Events → rest of system:** one `audio::events()` queue (non-RT side) carries
  `{type, port, payload}`, with metering snapshots as atomics.
- Decoders run only on ports with them enabled (port 4 defaults to off).

## 5. Recording

- Recording is per input, on demand: `audio::record_start(in, path)` / `record_stop`.
- The RT task writes the raw tap into an internal SPSC ring (~64 ms).
- A mid-priority `recorder` task (core 0) moves that into a large PSRAM ring (~4 s per
  active recording), then writes WAV PCM16 16 kHz mono to SD in 16 KiB chunks. The WAV
  header is patched on stop.
- Any number of inputs can record at once. SD throughput at 32 KB/s per stream is
  trivial for SDSPI at 20 MHz. Ring overflow records a gap marker or count, never blocks
  RT.

## 6. Codec control (AK4619VN)

- **Driver:** an `ak4619` class on the new `i2c_master` driver, address **0x10** (CAD
  tied low), 400 kHz. It is called only from the `audio_ctl` task, never from RT. The
  full register map and sequence are in the appendix.
- **Bus format:** the ESP32-S3 I2S0 is TDM master, and the codec is slave-only.
  - **TDM128, I2S-compatible:** 4 × 32-bit slots, fs = 16 kHz, MCLK = 256fs = 4.096 MHz,
    BICK = 128fs = 2.048 MHz.
  - Only SDIN1/SDOUT1 are used.
  - Slots 0–3 = ADC1L, ADC1R, ADC2L, ADC2R (→ ports 1–4) and DAC1L, DAC1R, DAC2L, DAC2R.
  - ADC data is 24-bit, MSB-aligned in the 32-bit slot. In RT, convert
    `int32 → float × 2^-31`. Set DAC input to 32-bit (DIDL=11).
- **Gain mapping** (one user-facing knob per direction, 0.5 dB resolution):
  - **Input** `audio.in_gain.N` (dB×2, −6…+51 dB): the driver picks the largest MIC-amp
    step ≤ the request (−6…+27 dB in 3 dB steps) and puts the remainder in ADC digital
    volume (0.5 dB steps).
    - MIC gain changes are instant with no zero-cross, so they are wrapped in a short
      engine-side mute ramp.
    - ADC volume uses the codec soft ramp.
  - **Output** `audio.out_vol.N` (dB×2): DAC digital volume, +12…−115 dB / mute.
- **Filters on the codec:**
  - Leave the ADC DC-HPF on.
  - ADC and DAC both use the short-delay sharp filters (8/fs ≈ 0.5 ms each at 16 kHz).
  - Codec de-emphasis is **off** (DEM=01). Its curves are CD 32/44.1/48k; FM emphasis is
    done in DSP.
- **Input mode** (differential / single-ended A / B / pseudo-diff, reg 0x0B) depends on
  the board, so it is a Kconfig choice per channel, not a runtime setting.
- **Hardware implications** (for `References/hardware considerations.md`):
  - ADC full scale is 2.83 Vpp per pin at 0 dB gain, with 25 kΩ input.
    - Hot inputs (3 Vpp) need a −6 dB setting or a pad.
    - 20 mVrms needs about 34 dB, which is within MIC + ADC volume but noisier. A front-end
      preamp/pad per port is advisable.
  - DAC output is 2.83 Vpp max into ≥10 kΩ. Meeting "up to 5 Vpp, ~600 Ω" needs an output
    buffer/gain stage.
  - All codec I/O sits at VCOM and needs AC coupling.

## 7. Control plane, settings, commands

- **Settings** (config_store, per-port via `cfg::per_interface`; ports 1–4, plus 5
  reserved):
  - `audio.in_gain.N`: codec MIC + ADC volume, dB×2 (see §6).
  - `audio.in_trim.N`: DSP level-matching trim, dB×10.
  - `audio.out_vol.N`: codec DAC volume, dB×2.
  - `audio.out_trim.N`: DSP trim, dB×10.
  - `audio.route.N`: per output, bitmask of inputs; plus `audio.route_level.O.I` if
    per-crosspoint levels are needed. Start with mask + per-input trim.
  - `audio.ctcss_hpf.N`, `audio.deemph.N`, `audio.preemph.N`.
  - `audio.delay_ms.N`, `audio.dtmf_mute.N`, `audio.dtmf_decode.N`, `audio.ctcss_decode.N`,
    `audio.aprs_decode.N`.
  - `audio.pl_enc_hz.N`, `audio.pl_enc_lvl.N`.
  - `audio.duck_db.N`.
  - `audio.src_lvl.<class>`: TTS / file / CW / tone level, for matching announcement
    level against input audio.
  - ID settings: `id.method.N`, `id.text`, `id.file.N`, CW speed/pitch/level.
- **Applying settings:**
  - `on_change` posts to the `audio_ctl` task.
  - That task rebuilds an `EngineParams` struct: dB→linear, biquad coefficients
    pre-computed.
  - It publishes the struct through a **double buffer + atomic index**, and the RT task
    swaps it in at a block boundary, ramping gains.
  - Codec registers are written over I2C at the same time.
- **CLI** (`audio::register_cli_commands`):
  - `audio status` (load, under/overruns, gates, detected tones)
  - `audio meter [--json]`
  - `audio route`
  - `audio play <file> <outs>`
  - `audio say <text> <outs>`
  - `audio record start|stop <in> <file>`
  - `audio tone <hz> <ms> <outs>`
  - `audio id <outs>`

  Settings use the existing generic `config` CLI.
- **Command-mode IDs:** CW ID request, set ID method and courtesy tone settings, taken
  from `References/command_planning.csv`. Exact IDs are assigned when implemented.
- **REST:** add routes in `components/web/api.cpp`: `GET /api/v1/audio/status`,
  `GET /api/v1/audio/meters` and `POST /api/v1/audio/play`. Settings go through the
  existing `/api/v1/config/audio`.

## 8. Component layout

```
components/ak4619/          I2C codec driver (ESP-only), register map header
components/audio_dsp/       pure C++ (host-testable): biquad + design (HPF, emphasis, EQ),
                            Goertzel, DTMF/CTCSS detectors, delay line, ramps, limiter,
                            oscillator, CW timeline, resampler, SPSC ring, mixer/matrix,
                            WAV header parse/write, AFSK demod
components/audio/           ESP side: i2s_tdm.cpp, engine.cpp (RT block), voices.cpp,
                            sequencer.cpp, player.cpp, recorder.cpp, tts_picotts.cpp,
                            decoders_task.cpp, control.cpp (settings→params), audio_cli.cpp,
                            fake_backend.cpp (QEMU: timer-driven, no I2S)
```

- Follow existing conventions: `idf_component_register`, `include/*.hpp`, namespace
  `audio`, `g_`/`k` prefixes, C++23 with `std::expected`, and no exceptions.
- `audio::add_settings()` is called in `app_main` with the other settings. Commands are
  registered with the others, and `audio::start()` runs after `storage::start()`
  (`main/ohr100.cpp` ~L60–89).
- Use **esp-dsp** (managed component) for the S3-optimized biquad/dot-product, behind
  `audio_dsp` wrappers so host tests use the portable C++ path.
- Pins: a new `Kconfig.projbuild` in `audio` (`OHR_I2S_MCLK/BCLK/WS/DOUT/DIN`,
  `OHR_I2C_SDA/SCL`, `OHR_CODEC_PDN`), with values in `sdkconfig.defaults`. Delete
  `sdkconfig` afterwards, per CLAUDE.md.

## 9. Compute / memory budget (16 kHz, 4 active ports)

- **Per input:** ~4 biquads (HPF 4th order + de-emph), DTMF ~8 Goertzel at 8 kHz, CTCSS
  ~50 Goertzel at 1 kHz.
- **Per output:** ≤5 sources + 5 routed inputs MAC, pre-emph, limiter, PL osc.
- **Estimate:** under 15% of core 1 at 240 MHz. That leaves room for a 5-band EQ
  (stretch) and the virtual network port.
- **Internal RAM:** about 40 KB for delay lines, voice rings, DMA and state. The large
  rings (record, player, AFSK) go in PSRAM, touched only by non-RT tasks except the small
  internal staging rings.

## 10. Phased implementation (tracks Planning.md Phase 2–4)

| Phase   | Work                                                                                                                                                                                                                                                                  |
| ------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| A       | Spikes. I2S TDM 4×4 passthrough with the AK4619 init on a breadboard (verify BCKP/LRCK pulse width, DAC2SEL slot mapping, and the slot→port order). Flash auto-suspend stall measurement. esp-picotts builds and speaks on IDF 6.1. Confirm latency and load numbers. |
| B       | `audio_dsp` core plus host tests; engine with matrix, trims, gates, limiter; settings → params; `audio status/meter/route` CLI.                                                                                                                                       |
| C       | Filters: CTCSS HPF, emphasis, delay line. DTMF + CTCSS decoders, blanking, Nexus hookup per radio port.                                                                                                                                                               |
| D       | Voices + sequencer + Announcement handle; CW/tone; WAV playback; recorder.                                                                                                                                                                                            |
| E       | picoTTS backend; ID config + `play_id`; ducking.                                                                                                                                                                                                                      |
| F       | REST endpoints / web meters. APRS decoder.                                                                                                                                                                                                                            |
| Stretch | Network stream on virtual port 5 (jitter buffer, e.g. WebRTC/Opus or raw RTP). EQ. Compressed formats via Espressif `esp_audio_codec` (FLAC/Opus/MP3 decode; IMA-ADPCM WAV as the cheapest win).                                                                      |

## Verification

- **Host tests** (`tests/unit/test_audio_dsp_host.py` + `components/audio_dsp/host_test/`,
  same g++ pattern as `test_config_host.py`):
  - Biquad frequency response (HPF ≥30 dB rejection at 250 Hz, ≤1 dB at 300+ Hz).
  - DTMF detection on synthetic digits with noise/twist, plus talk-off on speech-like
    signals.
  - CTCSS tone discrimination on adjacent tones.
  - Mixer/matrix sums, ramps without discontinuities.
  - CW timeline WPM accuracy.
  - Resampler, WAV round-trip, SPSC ring.
- **QEMU** (`tests/qemu`): the fake backend proves `audio status`, routing settings, the
  play/record CLI and REST paths work without hardware.
- **Bench** (DHO804 + signal generator / PC line port):
  - Passthrough latency (<10 ms excluding delay).
  - THD/noise.
  - Frequency response.
  - PL removal.
  - DTMF blanking with no leakage.
  - ID over traffic with ducking.
  - Gap-free audio during NVS writes, OTA, a Wi-Fi flood, SD recording of 4 inputs, and
    heavy web/telnet load.
  - `audio status` showing zero overruns over a 24 h soak.

## Appendix: AK4619VN specifics
Source: `References/Datasheets/ak4619vn-en-datasheet.pdf` (rev E-00). Page numbers are
the datasheet's printed pages. The p.4 block diagram shows parts this chip doesn't have;
trust the pin table and register map.

**Register settings for this design**

| Reg     | Value / field                                                              | Purpose                                             |
| ------- | -------------------------------------------------------------------------- | --------------------------------------------------- |
| 0x00    | PMAD1/2, PMDA1/2, RSTN                                                     | Power; RSTN=1 last                                  |
| 0x01    | TDM=1, DCF=010 (I2S-compat), DSL=11 (32-bit slot), BCKP per bench, SDOPH=0 | TDM128                                              |
| 0x02    | SLOT=1, DIDL=11 (32-bit in), DODL=00 (24-bit out)                          | Slot config                                         |
| 0x03    | FS=000                                                                     | MCLK 256fs, 8–48 kHz                                |
| 0x04/05 | MGNxx 4-bit                                                                | MIC gain −6…+27 dB, 3 dB steps, 0x2 = 0 dB, instant |
| 0x06–09 | VOLADxx                                                                    | ADC vol +24…−103 dB, 0.5 dB, 0x30 = 0 dB, 0xFF mute |
| 0x0A    | ADxSD/SL = short-delay sharp                                               | ADC filter                                          |
| 0x0B    | ADxxSEL (Kconfig)                                                          | Input mode                                          |
| 0x0D    | HPF on, ATSPAD                                                             | ADC mute / HPF / ramp speed                         |
| 0x0E–11 | VOLDAxx                                                                    | DAC vol +12…−115 dB, 0.5 dB, 0x18 = 0 dB, 0xFF mute |
| 0x12    | DAC1SEL=00 (SDIN1); DAC2SEL **bench-verify** (try default 01, else 00)     | DAC source                                          |
| 0x13    | DEM1/2 = 01 (off)                                                          | De-emphasis off                                     |
| 0x14    | DAxSD=1, DAxSL=0, ATSPDA                                                   | DAC filter / mute                                   |

Writes to 0x15–0x7F are prohibited. Reserved bits must be written as 0.

**Power-up sequence** (in `ak4619::start()`)
1. Hold PDN low (≥600 ns after supplies), raise it, then wait ≥10 ms.
2. Write regs 0x01–0x14 while in standby (PM=0, RSTN=0).
3. Enable the I2S TDM channels so MCLK, BICK and LRCK run (TX pre-filled with zeros).
4. Wait until ≥100 ms after PDN rose, for input coupling caps.
5. Set PM bits + RSTN=1. Init takes 1056/fs (66 ms) for the ADC and 516/fs (32 ms) for
   the DAC at 16 kHz. Outputs carry zero data until then.
6. Clock changes are only allowed in reset/standby. Raising PDN resets every register,
   so the driver always does a full re-init. A locked-up LDO needs a PDN cycle, so
   `ak4619::recover()` cycles PDN and re-runs the sequence.

**Other facts**
- Bus: slave only, fs 8–192 kHz. TDM modes are TDM128/TDM256 only, with no TDM512 and
  no 8-channel mode.
- MCLK must be 2.027–24.8 MHz. Using 256fs at 16 kHz gives 4.096 MHz, which is OK.
- I2C address 0x10/0x11 (CAD), 400 kHz, auto-increment. SPI mode is also available but
  not used.
- Group delay at 16 kHz: ADC short-delay sharp 8/fs, DAC 8.3/fs, about 1 ms total. That
  puts the expected end-to-end latency at about 7–9 ms with 2 ms blocks and 4-deep DMA.
- Input switching (if ever done at runtime): soft-mute, switch, wait ≥200 ms, unmute.
- Pops are expected on PM/RSTN transitions. The controller keeps PTT released until the
  codec reports ready.
