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
