# Swan showcase

These apps use the checkout in the parent directory. Run the commands here
or use `make showcase` at the repository root to build them with sanitizers.
For smaller examples of individual features, see [Learn Swan](../examples/).

## [System dashboard](dashboard.c)

`../cli/swan run dashboard`

Watch CPU, memory, network and load history alongside per-core usage and
local disk space. The dashboard shows CPU temperature when it finds a
supported sensor. The cards rearrange to suit the window's width and scroll
when they don't fit. A very small window shows only the CPU load.

## [Process monitor](processes.c)

`../cli/swan run processes`

Filter Linux processes by name or PID. Sort by CPU or proportional set size
(PSS), which divides the cost of shared pages among processes. A dash means
the reading is unavailable. Add names to compare totals across processes.
The comparison list is stored in `~/.swan-monitor-compare`. This app reads
live data from `/proc`, so the gallery omits its screenshot.

## [Four-track sequencer](daw.c)

`../cli/swan run daw`

Install the development files for `libpulse-simple`. Press **Play**, jump to
a section, edit the pattern or mute a track. The audio thread synthesises
the instruments. Swan draws the waveform and caches track panels. Playback
runs silently if no PulseAudio or PipeWire Pulse server is available.
Screenshots skip audio setup.

[![Four tracks, song sections and the master waveform](../docs/gallery/daw.png)](daw.c)
