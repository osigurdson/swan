# Swan and GPUI DAW: findings

13 December 2026. A first, partial run of the comparison in `swan-gpui-comparison.md`.

## Summary

On a small 740 × 600 window playing the song, a stock GPUI port of the DAW used about **twice
swan's CPU and 16 times its memory**. Ordinary view caching in GPUI helped only a little. The GPU
was nearly idle, and moving drawing onto it didn't make this app cheaper.

| While playing | GPUI, one view | GPUI, cached views | Swan |
|---|---|---|---|
| CPU, one core | 23.6% | 21.7% | 10.7% |
| Memory (PSS) | 68.6 MB | 68.7 MB | 4.3 MB |
| Private memory | 61.3 MB | 61.5 MB | 2.0 MB |
| GPU memory | 65 MB | 65 MB | none seen |
| GPU render engine busy | 3.5% | 3.5% | 0% |
| Executable, stripped | | 28.7 MB | 110 KB |

GPU memory is system RAM on this Intel GPU. It can overlap with PSS, so don't add them.

Audio costs both apps about the same, so the difference is in the UI. One 15 s sample of each,
while playing:

| CPU by thread | GPUI, cached views | Swan |
|---|---|---|
| UI (main thread) | 14.6% | 4.3% |
| Synth and PulseAudio | 6.4% | 6.2% |

GPUI idle (stopped) used 4.6% in total, with the silent audio stream still running. Swan wasn't
sampled idle.

## Why the GPU didn't help

This is reasoning, not a profile. The GPU takes over filling pixels. Building elements, layout,
text, the list of shapes and the Vulkan driver's work stay on the CPU. This window is mostly small
flat rectangles and a little text, and swan repaints only the cached regions that changed, so
pixel filling was never the expensive part.

One likely cost left in the GPUI port: meters change often, and each change rebuilds a whole track
row. Swan caches the meters on their own. `perf` wasn't installed, so this is unconfirmed.

A GPU renderer should do better when many pixels change every frame (large or 4K windows,
scrolling, full-window animation, shadows and blur). None of that was tested.

## What this means for swan

For small, mostly static tools such as panels and widgets, a careful CPU renderer can beat a
GPU toolkit on memory and CPU. That supports keeping swan CPU-only. It says little about large
apps, where GPUI's headroom, cross-platform support, layout, text input and accessibility matter
and 65 MB matters less.

## What was compared

- **Swan:** revision `d5e9edb` with uncommitted changes to `README.md` and `swan-plan.md`.
  `swantest/daw.c` (SHA-256 `b0761e4e...0972`), copied with one added `play_from(&daw, 0)` so it
  starts playing, built with `swan build`.
- **GPUI:** `../gpui-daw`, `gpui` and `gpui_platform` 0.3.0, Rust 1.100.1, `cargo build --release`
  with the default profile. `DAW_AUTOPLAY=1` starts it playing.
  - *One view:* the first port, which rebuilt the whole window on every change.
  - *Cached views:* transport, song row, each track and master are separate cached views.
- **Fidelity:** the Rust synth and waveform samples matched `daw.c` bit for bit over 1,031,500
  samples (21 s of audio and one bar preview). Screenshots at rest looked nearly identical. The
  port uses the installed JetBrainsMono Nerd Font and ignores `SWAN_THEME`.
- **Size of source:** about 1,300 lines of Rust without tests and the generated themes, against
  729 lines of C that use swan's built-in themes and waveform.

## Method

- Intel Core i5-8265U, UHD Graphics 620, 7.4 GiB RAM, Linux 7.3.6-arch1-1, Mesa 26.3.1,
  Hyprland 0.57.2, 1920 × 1080 at 60 Hz, scale 1.5.
- Each window floating at 740 × 600, one benchmark window at a time, three rounds alternating
  builds. Playback went to a temporary PulseAudio null sink.
- About 8 s to settle, then 20.6 s measured (one loop at 128 BPM).
- CPU: process user + system time over elapsed time. Memory: `/proc/PID/smaps_rollup`, read once
  at the end. GPU: `/proc/PID/fdinfo`, deduplicated by DRM client.

Raw results. The first one-view launch exited before measurement for an unknown reason, so that
build has two samples.

```
build      round  cpu%  gpu%  pss_MB  private_MB  gpu_MB
one-view   2      23.4  3.5   68.6    61.3        65.0
one-view   3      23.8  3.5   68.6    61.3        64.9
cached     1      21.4  3.6   68.8    61.5        64.9
cached     2      22.0  3.5   68.8    61.6        64.9
cached     3      21.7  3.5   68.7    61.4        65.0
swan       1      10.7  0.0   4.3     2.0         0.0
swan       2      10.7  0.0   4.3     2.0         0.0
swan       3      10.7  0.0   4.3     2.0         0.0
```

## Limits

- One app, one laptop. Other applications and power settings weren't controlled.
- Shorter runs than the protocol (20.6 s rather than 60 s), with no warm-up loop, no idle
  measurement for swan and no peak memory.
- Not measured: frame count and intervals, startup time, build time, compositor load, power.
- The cached-view build hasn't been click-tested.
- The measuring scripts were temporary and aren't saved in either project, so the protocol's
  reproducible script is still to do.

## Next

1. Measure power draw. CPU percentage doesn't say which app drains a battery faster.
2. Profile the GPUI UI thread with `perf`.
3. Finish the protocol: saved script, 60 s runs, idle, frame timing and startup.
