# The pictures of the documentation

Most pictures are made from the examples of the pages themselves:

```bash
python3 extract.py          # writes src/NAME.fire (and src/NAME/*.fxml) for every picture that stands right before an example
./make.sh                   # runs every program in src/ and writes NAME.png here (all, or: ./make.sh ui-lists ui-menus)
```

`extract.py` explains the rules (a picture before a `fire` block, or before an `xml` block of a `.fxml` file and its code-behind; `<!-- shot: ... -->`
after the example runs code before the picture is taken). Programs in `src/` without the "Made from" line are written by hand (a dialog, a 3D scene, the
circuit view). `src/shot.fire` saves the picture. A program whose markup uses elements of its own is a project, `src/NAME/NAME.fireproj`
(`sim-output`: the mock-up of [SIM_OUTPUT](../spec/SIM_OUTPUT.md), three pictures; made without a display: `FIRE_DISPLAY=headless FIRE_SYSTEM_THEME=off DISPLAY=none ./make.sh sim-output`).
`circuit-faces` (made the same way) is the sample `samples/Circuits/FrontPanel`, dark and light. `circuit-instruments-dark` and `circuit-scopes-light` are copies of the reference pictures
`instruments-dark-150` and `scopes-light` in `packages/circuits.ui/testing/references`.

The pictures in the repository were made on Linux under Xvfb with the font Noto Sans (`~/.config/kdeglobals`: `font=NotoSans-Regular,10`,
`XDG_CURRENT_DESKTOP=KDE`). 

The pictures of spark - `spark-code.png`, `spark-designer.png`, `spark-circuit.png`, `spark-simulation-dark.png`, `spark-simulation-light.png`, `spark-simulation-debug-dark.png`, `spark-simulation-breakpoint.png`, `block-editor.png`, `block-editor-animation.png`, `mesh-editor.png` and
`screenshots/1.png` to `8.png` of the README - are taken by a test class from spark itself (`tools/spark/app/testing/repo_shots_tests.fire`), without a display:

```bash
FIRE_REPO_SHOTS=/tmp/shots forge test tools/spark/app/spark.fireproj --filter RepoShotsTests     # in the folder of the repository; the folder must exist
```

| File written | Used as |
| --- | --- |
| `welcome`, `samples`, `designer-1600`, `markdown`, `pixels`, `debugger-1600`, `circuit-1600`, `mesh` | `screenshots/1.png` ... `8.png` |
| `debugger-1300`, `designer-1300`, `circuit-1300` | `spark-code.png`, `spark-designer.png`, `spark-circuit.png` |
| `simulation-operate`, `simulation-edit` | `spark-simulation-dark.png`, `spark-simulation-light.png` |
| `simulation-debug-dark`, `simulation-breakpoint` | `spark-simulation-debug-dark.png`, `spark-simulation-breakpoint.png` |
| `blocks`, `blocks-animation`, `mesh` | `block-editor.png`, `block-editor-animation.png`, `mesh-editor.png` |

The design view of the designer takes the font of the desktop: here `font=DejaVu Sans,9` in `kdeglobals` with `XDG_CURRENT_DESKTOP=KDE`. Every other text is in
DejaVu Sans. The `spark-fire-*.png` pictures belong to the roadmap and show spark as it was then.
