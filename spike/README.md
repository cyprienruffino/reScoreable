# Verovio benchmark

Times Verovio 6.4.1 on the tablet (2 × Cortex-A55), to check it can drive an
interactive editor. `gen_score.py` generates the MEI test scores.

```sh
nix develop --command bash -c 'cmake -S spike -B build-rm/bench -G Ninja -DCMAKE_TOOLCHAIN_FILE=$RM_TOOLCHAIN_FILE && cmake --build build-rm/bench'
ssh remarkable mkdir -p /home/root/verovio-bench
tar -C third_party/verovio -c data | ssh remarkable tar -x -C /home/root/verovio-bench
scp build-rm/bench/bench spike/*.mei remarkable:/home/root/verovio-bench/
ssh remarkable 'cd /home/root/verovio-bench && ./bench data piano-100.mei'
```

## Results (2026-11-30)

| | Piano, 100 measures, A4 | Piano, 100 measures, screen-sized pages | Melody, 64 measures, A4 |
|---|---|---|---|
| Load + layout | 355 ms | 390 ms | 135 ms |
| Full relayout | 264 ms | 303 ms | 105 ms |
| Edit: reload the MEI + layout | 369 ms | 414 ms | 141 ms |
| Render a page to SVG | 9–103 ms | 20–23 ms | 40–126 ms |
| Lay out 4 selected measures | 140 ms | 143 ms | 59 ms |
| Render the selection | 18 ms | 19 ms | 12 ms |
| Peak memory | 20 MB | 22 MB | 15 MB |

The simplest editor design, reloading the whole score after each edit, stays
around 400 ms for a long piano piece and 150 ms for a melody, about one e-ink
refresh. Laying out only the measures around an edit cuts it to about 160 ms,
with the full reflow done afterwards on the second core. Memory isn't a
concern.
