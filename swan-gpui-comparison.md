# Swan and GPUI DAW comparison

## Pick up here

Build a standalone Rust version of the four-track DAW in `../gpui-daw` using
GPUI. Compare it with `../swantest/daw.c` on the same Linux Wayland machine.
The question is what a GPU-backed UI costs and what it buys at the upper end of
the workload Swan targets. Swan stays CPU-only.

Write the entire application in Rust, including synthesis, sequencing, audio
playback, waveform generation and controls. Use Rust crates for platform access.
Read the C source as a behavioural reference. Keep the Rust project independent
of Swan, with no shared application code, C bridge or dependency on either
neighbouring checkout.

Start in the Swan checkout. Read the “Pick up here” section of `swan-plan.md`,
then inspect the sibling DAW. It may be untracked, so record its checksum as
well as the Swan revision. If it's missing, recover the source before proceeding.

```sh
git rev-parse HEAD
sha256sum ../swantest/daw.c
(cd ../swantest && ../swan/cli/swan build daw)
(cd ../swantest && ./daw)
```

Capture the reference at rest and during playback. Check the actual theme,
window size and scale. Get a minimal GPUI window running on Wayland and verify
hardware acceleration before porting the DAW. Record the Rust toolchain and
GPUI version and commit the Cargo lockfile with the project.

## What to match

- **Window and transport.** Start at 740 × 600 logical pixels. Match the dark
  theme, spacing, colours, labels and control sizes. Include theme cycling,
  Play/Stop, tempo controls (128 BPM initially) and the section/beat display.
- **Song.** Copy the 11-bar order and the Intro, Groove and Peak patterns from
  the reference. Clicking a bar starts playback there. Edits apply to every
  occurrence of the same section. Loop at the end.
- **Tracks.** Kick, snare, hats and bass each have mute, solo, volume, a
  decaying meter and 16 toggleable steps grouped by beat. Highlight the
  playhead. Bass +/− changes pitch by a semitone with octave wrap. The centre
  pad toggles the step. Rests retain an editable, dimmed note name.
- **Audio.** Port the instrument equations, envelopes, noise generator,
  retrigger fades, mixing and clipping. Match 48 kHz mono float playback,
  block size and roughly 40 ms buffering where supported. Keep audio off the
  UI thread. Drive the playhead from audio, with a silent clock fallback.
- **Master.** Reproduce the cached 4 kHz bar preview and the filled, mirrored
  dotted waveform. Colour played and upcoming portions separately. Draw dots
  in a GPUI canvas or equivalent batched primitive. Recompute samples only
  when the section, pattern, mixer or tempo changes.
- **Updates.** Match Swan's 20 ms polling interval, meter decay and roughly
  30 fps ceiling for playback updates. Avoid continuous redraws while idle.
  Use idiomatic GPUI layout, input and invalidation. Record actual frame counts.

Test section transitions, pitch wrap, editing rests, tempo changes, mute/solo,
stop/restart and shutdown. Compare screenshots at the same bar and step. Check
that audio plays cleanly and that the waveform follows edits. Document any
remaining differences before interpreting performance.

## Benchmark protocol

1. Build both in release mode. Record build flags, stripping, executable sizes,
   OS, CPU, GPU, driver, compositor, display scale, refresh rate and audio
   backend. Verify GPUI uses the hardware GPU. Disable debug logging for timed
   runs. A software fallback is a separate result.
2. Run one visible, unobscured window at a time on the same display, with the
   same power settings and pointer outside the window. Start at the native
   desktop scale. Verify actual physical dimensions. Repeat at other scales
   only if both applications can use the same settings.
3. Alternate application order across at least three trials. Allow 10 seconds
   to settle. Measure 60 seconds stopped, then start from bar one at 128 BPM,
   allow one loop to warm up and measure 60 seconds of playback. Use the same
   audio device and verify sound in both. Keep interaction tests separate.
4. Report medians and ranges. Preserve raw samples, commands and scripts in
   the Rust project. Use the same instrumentation for each pair of runs.

| Metric | How to measure |
| --- | --- |
| Memory, idle and playing | Sample /proc/PID/smaps_rollup once per second. Report PSS, private clean + dirty, and shared-memory PSS where available. Include peaks. |
| GPU allocations | Read /proc/PID/fdinfo DRM resident and total bytes by memory region. Deduplicate repeated descriptors by device and DRM client ID. Mark missing counters unavailable. |
| CPU, idle and playing | Divide process user + system CPU time by elapsed time. 100% means one core. Include all threads. |
| Frame delivery | Count presented frames and measure frame intervals using the same compositor tooling. Report median and p95. Label app-side draw timings separately. |
| Startup | Measure launch to first visible frame with a consistent endpoint. Separate first launch from repeated warm launches. |
| Build and footprint | Compare stripped executable bytes, clean release build times with dependencies downloaded, and application source lines excluding generated code and dependencies. Use isolated build directories. |

Keep process PSS and GPU allocations separate because they can overlap. Swan
uses shared pixel buffers and the compositor may use the GPU for either app.
Record compositor load separately if measurable. Avoid inferring GPU cost from
RSS or treating earlier triangle tests and headless timings as DAW results.

## Deliverables

Leave a runnable Rust project with build and run instructions, a reproducible
benchmark script, paired screenshots and a short results report. Lead with the
measured memory and CPU differences at idle and during playback, then describe
any visible benefit in responsiveness or smoothness. Flag regressions and
unavailable measurements. This compares two complete applications. Differences
in language, audio implementation, text rendering and framework overhead limit
what can be attributed to the GPU alone.
