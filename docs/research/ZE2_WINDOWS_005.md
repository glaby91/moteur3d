# ZE2 Windows validation 005

[Windows run 49384806741](https://github.com/glaby91/moteur3d/actions/runs/49384806741) compiled the application at e497a64. [Planner run 49385158841](https://github.com/glaby91/moteur3d/actions/runs/49385158841) passed. The Windows artifact includes V17.650 and the ZE2, 010 and 008 launchers. See [the visibility experiment](ZE2_VISIBILITY.md) for reproduction and scope.

Microsoft Basic Render Driver, 320 × 180, MSAA 1, texture resolution 256, synchronous planning. The diagnostic ran ZE010 day, ZE2 day and ZE2 night. All 33 direct frames and 9 captures succeeded. For ZE2, the maximum submitted padded count was 119604. The day pool PNG was byte-identical between 010 and ZE2. The facade capture had 61 receivers versus 24 and the interior 32 versus 24. Receiver count alone says nothing about whether each source is complete. Some panels still look flat or grey, especially inside.

| Exterior day, four poses, median | 010 | ZE2 |
| --- | ---: | ---: |
| Active receivers | 24 | 61.5 |
| Padded triangles | 50919 | 68483 |
| Planning ms | 33.93 | 40.65 |
| Wall ms | 226.63 | 273.09 |

These short software measurements show a cost increase. Hardware FPS, continuous temporal stability and full-resolution image quality remain unverified. Keep the 010 launcher for comparison. No production switch.
