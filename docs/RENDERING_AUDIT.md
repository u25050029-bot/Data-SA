# City route rendering audit

On 1 December 2026 the Windows Vulkan app ran a 19.5-second camera route on an NVIDIA GeForce RTX 2060 using the optimized MSVC release build and all ten development packs. The route starts at street level in Noordheuwel, pulls back over Krugersdorp, dives to street level, jumps to Johannesburg, zooms into Pretoria and pulls back to the country. It jumps to Cape Town, Roodepoort and Noordheuwel before revisiting Cape Town and Roodepoort. At street level the camera rotates at a 55–58 degree pitch. The workload includes 39,473 real building outlines with estimated heights, six street extracts, place labels and elevation.

| Window and run | Mean FPS | p95 frame | p99 frame | Worst frame | Frames over 33 ms | Frames with tile holes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1280 × 820, first | 165 | 7.2 ms | 7.6 ms | 39.9 ms | 2 | 2.2% |
| 1280 × 820, second | 164 | 7.2 ms | 7.6 ms | 26.6 ms | 0 | 2.0% |
| 1920 × 1080, first | 165 | 7.3 ms | 7.9 ms | 31.5 ms | 0 | 2.1% |
| 1920 × 1080, second | 165 | 7.3 ms | 8.3 ms | 30.7 ms | 0 | 1.7% |

The two frames above 33 ms occurred on the country pullback. Most of their CPU time was in the combined label and drawing phase. Krugersdorp reached 1,076,604 building vertices in one frame. The tile metric measures transient gaps in requested tiles across the view. The city samples cover selected neighbourhoods, so this benchmark cannot establish nationwide performance. Frame times are measured between application presents. Input-to-display latency and GPU-only time were not measured.

Three additional six-second Krugersdorp pan-and-orbit runs used a generated 57,600-building fixture and synthetic terrain at 1280 × 820. Peak drawn building vertices were 768,000; p95 was 7.2–7.3 ms and worst frames were 10.6–13.4 ms. An earlier unoptimized build exited once after backend startup before emitting benchmark results. All four final city runs completed.

The renderer now draws every wall orientation and depth-tests buildings during rotation. It also reuses stationary label placement, samples terrain in runs, filters height textures in hardware when supported, and parses the Find dataset off the rendering thread.

![Noordheuwel with street names, buildings and terrain](screenshots/noordheuwel-streets.png)

## Reproduce

From the repository root with the app built, use a separate settings file for each run.

```powershell
build/app/gsa.exe --data devdata --bench-cities --size 1920x1080 --settings build/city-test.json
python tools/devpack/make_3d_stress.py build/stress-data
build/app/gsa.exe --data build/stress-data --bench3d --size 1280x820 --settings build/stress-test.json
```

## Landmark icons and dense street views

The base pack now supplies 442 real OpenStreetMap landmarks across the six sample areas. At street zoom the map draws category pictograms beside available names. Related categories share symbols, such as the education symbol for schools and colleges. The real extracts contain 20 of the 21 supported categories. The synthetic test includes all 21, including aerodromes. The home panel also shows an icon beside each of its ten topic names.

![Cape Town Station, bus terminal, cafés and other landmarks on the tilted map](screenshots/cape-town-landmarks.png)

### How the renderer was optimized

1. **Make the workload repeatable.** Feed the same base pack to the previous and updated Windows release binaries, reset the settings for each run, and keep the GPU, viewport and camera script fixed. Run both the real 13-leg route and a separate six-second Krugersdorp pan and orbit. The latter fixture contains 9,216 generated landmarks, 57,600 buildings and 45 terrain tiles. Report frame intervals between presents and count landmark icons emitted after collision handling.
2. **Separate startup from steady rendering.** The previous binary timed out after 100 seconds when the dense fixture opened at country scale. Its base pack begins at zoom 14. Tracing the tile selection path showed that the camera requested the minimum available tile zoom even when the country filled the screen. The updated renderer activates each pack at most one zoom below its minimum, retaining the existing stricter thresholds for buildings and parcels. Loading, prefetch, drawing and coverage measurements use that threshold.
3. **Reduce work before placing labels.** Project each landmark anchor, discard it if its icon cannot touch the viewport, then look up its name, identity and symbol. Use the OpenStreetMap element ID to keep overlapping tile extracts from duplicating a marker. Icons compete for space with other labels and leave room around the interface. Each pictogram is rasterized once per atlas generation and shares the existing text texture.
4. **Reduce work on curved street names.** Skip road-label tiles whose projected bounds miss the view. Calculate forward distances once and construct the reversed line only when a candidate needs it to read left to right. Emit glyphs directly into the output vertex buffer and roll back a partial run when a bend is too sharp.
5. **Check the output.** Decode the real and synthetic vector tiles to count distinct IDs and category coverage. Check that the new atlas glyphs have visible, distinct silhouettes. Inspect a Cape Town frame with streets, station symbols, buildings, labels and the home panel together. Use the per-stop landmark count to check that the live benchmark exercised the icon path.

To reproduce the dense case, choose a new output directory. The optional landmark generator requires the Python dependencies listed in `tools/devpack/make_base_sample.py`.

```powershell
python tools/devpack/make_3d_stress.py build/icon-stress --icon-side 32
build/app/gsa.exe --data build/icon-stress --bench3d --size 1920x1080 --settings build/icon-run.json
```

### Paired runs on the RTX 2060 at 1920 × 1080

Both builds used the same landmark-enriched tile files. Each workload ran twice per build, with build order reversed for the second pair. The previous build used generic dots and needed a street-level starting position for the dense orbit to get past startup. The updated build started from its default national view. The six-second orbit measurements exclude warm-up.

| Workload | Build | FPS, runs 1 / 2 | p95 ms | p99 ms | Worst ms | Frames >33 ms | Peak visible icons |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| City route | Before | 164 / 165 | 6.6 / 6.4 | 7.8 / 7.5 | 25.2 / 24.4 | 0 | unmeasured |
| City route | After | 165 | 6.6 / 6.7 | 7.5 / 7.4 | 36.6 / 27.0 | 1 / 0 | 115 / 117 |
| Dense orbit | Before | 155 | 7.4 | 7.8 / 7.7 | 15.6 / 8.7 | 0 | unmeasured |
| Dense orbit | After | 165 / 162 | 6.5 / 7.1 | 7.1 / 8.0 | 9.5 / 15.9 | 0 | 1713 / 1711 |

The clearest improvement was startup on street-only packs. On the real route, typical frame times stayed close to the previous build while the updated renderer drew as many as 117 pictograms. The worst updated frame was 36.6 ms at Noordheuwel. The dense orbit drew up to 1,713 icons in one frame and had no frames above 33 ms in the two measured runs. Two repetitions on one machine do not establish a general FPS improvement.

A further 2560 × 1440 run sent the full city camera route through the synthetic fixture. The Krugersdorp street leg peaked at 1,817 icons and 1,152,000 building vertices, with a 7.83 ms p95 and a 10.91 ms maximum. The whole route peaked at 26.3 ms. The fixture covers the Krugersdorp area only, so distant stops in this run measure the transition to an empty map. The real-city runs above use populated samples at all six destinations.

## Version 0.1.1 · Noordheuwel startup hitch

The 36.6 ms frame in the landmark audit was the second presented frame. Its original profile grouped 16.2 ms under tile requests and 13.0 ms under labels and drawing. These timers covered several unrelated operations. To isolate the work, the benchmark now records time spent requesting tiles, processing completed background jobs, initializing the UI font backend, preparing labels, acquiring a Vulkan frame, uploading resources, recording draw commands and submitting/presenting. The last group also includes benchmark coverage accounting. The benchmark prints the first five frames and any frame over 33 ms.

With an optimized Windows build, the same RTX 2060, a 1920 × 1080 window, ten local packs and a fresh process for each trial, one of eight baseline launches reproduced a 36.73 ms second frame. Tile requests took 0.98 ms. Processing completed jobs took 11.67 ms, including 7.21 ms restoring the saved rules and filter. Map preparation took a further 11.06 ms. The first frame separately spent 19.61 ms inside the UI font backend. The trace establishes overlapping costs; it cannot attribute the remaining time to a single GPU operation.

- When the municipal dataset arrives, rebuild the in-memory province filter, rule matches and map colours directly. The previous path called the same setters used for user edits, synchronously serializing and replacing the settings file twice, or three times with a saved colour measure. Explicit edits still save normally.
- Build the ImGui font texture and common street-label glyphs during initialization. This moves first-use work ahead of interactive rendering. Startup-frame measurements exclude this initialization, so they do not measure time from launch to first paint.
- Keep one mapped atlas upload buffer per Vulkan frame in flight. Each slot is reused only after its fence signals. This costs 2 MiB of persistent staging memory and avoids allocating, mapping and retiring a 1 MiB buffer for each glyph atlas update.

The short reproduction uses the same settings contents for every launch. Run each command from the repository root after building the app. Use the full route without the frame cap to check later transitions.

```powershell
'{"base":{"landmarks":true,"buildings":true,"terrain":true},"filter":{"prov":["GT"]}}' | Set-Content build/hitch-test.json
build/app/gsa.exe --bench-cities --frames 40 --data devdata --size 1920x1080 --settings build/hitch-test.json
```

### Cold-start verification

| First 40 frames at Noordheuwel | Baseline | 0.1.1 candidate |
| --- | ---: | ---: |
| Fresh launches | 8 | 12 |
| Median time to restore rules and filters | 4.14 ms | 0.02 ms |
| Median of the per-launch worst frame | 28.25 ms | 24.15 ms |
| Worst frame across launches | 36.7 ms | 32.5 ms |
| Frames over 33 ms | 1 of 320 | 0 of 480 |

The median first-frame UI font-backend cost was 19.85 ms before the fix. It rounded to 0.00 ms in the candidate. The tests restarted the process while retaining normal OS and driver caches. These timings are specific to this machine and workload.

Two additional six-city runs averaged 164 and 165 FPS. Neither Noordheuwel opening exceeded 33 ms. The first run had a separate 41.07 ms frame during the Krugersdorp pullback. Of that frame, 40.43 ms elapsed entering the Vulkan frame before uploads began, which includes waiting for a fence and acquiring a swapchain image. The trace does not distinguish those two waits. The second run peaked at 16.8 ms across the entire route. Both native test suites passed.
