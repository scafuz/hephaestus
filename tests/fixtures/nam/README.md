# NAM test fixtures

Copied unchanged from `example_models/` of
[NeuralAmpModelerCore](https://github.com/sdatkinson/NeuralAmpModelerCore) **v0.6.2**
(© 2023 Steven Atkinson, MIT License — see `LICENSE-NeuralAmpModelerCore`).
They are test models, not captures of real gear: used only by `tests/unit/test_nam.cpp`, never shipped.

| File | Architecture | What it covers |
|---|---|---|
| `wavenet.nam` | WaveNet A1 (tiny, 131 weights) | Full metadata: loudness, input/output levels, gear, tone type, `sample_rate` 48000 |
| `wavenet_a1_standard.nam` | WaveNet A1 "Standard" (13 802 weights) | Realistic A1 CPU cost; no metadata and no `sample_rate` (48 kHz assumed) |
| `A2.nam` | SlimmableContainer of two A2 WaveNets (A2-Lite 3 ch / A2-Full 8 ch) | A2 fast path, container, top-level metadata with `input_level_dbu` |
| `wavenet_a2_feature_test.nam` | WaveNet with every A2 option (FiLM, gating/blending, groups, head1x1, condition_dsp) | Weight-count validation of all A2 options; rejected by `NamProcessor` (condition_dsp) |

SHA-256:

```
66bda2b379289eff079c0755588bc9a92760654d9cc9af1b97cf30d0e92b167d  wavenet.nam
ceb53469a19ce278e2235da982ae676cb8d5451a8de22a7ecc7a2617d07224d1  wavenet_a1_standard.nam
2d2d744516dc0197737a2c5001010429692d4cb20d72b08264781de626fcf4ca  A2.nam
3d9efc2b3e8ae73e82a58d0d2f934a1b6011690a5683922cc40f590d21687c96  wavenet_a2_feature_test.nam
```
