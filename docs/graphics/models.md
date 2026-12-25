# Models and animations (`Model`, the file `.f3d`)

A **model** is what an object of a [3D scene](3d.md) shows. Besides the templates, OBJ text and arrays, a model can come from fire's own **model file** (`.f3d`):
a tree of **parts** with their colours, and **animations** that move the parts. forge makes `.f3d` from **glTF 2.0**, the open format that Blender and most
3D tools write - when the program is built, so the program carries only the small file.

![The robot of the tests: at rest, waving, jumping, and waving in the lean renderer](../images/model-animation.png)

```fire fragment
#import "scene3d"

var robot = new Object(Model.FromResource(new Resource("robot.glb")))   // glTF: converted when the program is built
robot.AnchorY = 0.0                                                       // stand on the ground
scene.Add(robot)

robot.Play("walk")                  // an animation of the model, from its start (looping as the model says)
while (running) {
    robot.Advance(16ms)             // move it on by the time that passed
    cam.Render()
}
```

## Making a model file

* **A resource:** `new Resource("x.gltf")` or `new Resource("x.glb")` is converted to `.f3d` when the program is compiled (in the VM, a packed program and a
  native build alike); a file that is not glTF 2.0 is a compile error with the reason. `.gltf` may keep its buffers next to it or inside (data URIs).
* **From spark's editors:** `x.fblocks` ([the block editor](#the-block-editor)) and `x.fmesh` ([the CAD editor](#the-cad-editor)) are resources the same way.
* **By hand:** `forge model x.gltf [-o x.f3d] [--fps 30]` writes the file (also of `.fblocks` and `.fmesh`); `Model.FromBytes(data)` reads it (`IO.File.ReadAllBytes`).
* What is read from glTF: the nodes of the scene become the **parts** (a node's translation, rotation and scale - or its matrix - is the part's rest pose,
  its children are child parts); a node's mesh (all primitives of triangles; positions, normals, texture coordinates) is the part's mesh, the base colour of its
  first material the part's colour. **Animations** become clips: translation, rotation and scale of the nodes, sampled at 30 frames per second (linear, step
  and cubic spline keys). Skins (bones that bend a mesh), morph targets, textures and lights are not read.

## The block editor

![A model of 434 blocks from the block editor in a scene: the software renderer and the lean one](../images/block-model-scene.png)

spark builds models from **blocks** (*File > New > Block Model*, a `.fblocks` file; [spark](../tools/spark.md#the-block-editor)): a grid of cells (16 x 16 x 16 to
start, up to 256 on a side), each empty or a block of a colour of the **palette**. One layer of the grid is on the left, the model in 3D in the middle, the preview
on the right when it is switched on, the palette below.

| | |
| --- | --- |
| tools | **Pencil** puts a block of the colour chosen, **Paint** recolours a block that is there, **Fill layer** fills the area of the same colour - or of empty cells - in the layer, **Erase** takes a block away |
| 3D view | a click uses the tool on the block under the pointer; the pencil puts the block on the face it points at, or on the floor. A right click takes a block away, the right button dragged turns the view, the arrow keys turn it too, the wheel zooms |
| layer view | one layer from above, the blocks of the layer below small and dark: the left button uses the tool, the right one erases, both also dragged (a stroke is one step of undo). *Layer down* and *Layer up* change the layer; a frame in the 3D view shows it |
| Mirror | every click also counts on the other side of the middle of x |
| palette | a click chooses a colour, a double click changes it (`#RRGGBB`); *New colour* adds one, *Delete colour* takes the one chosen away - what has it gets the first colour |
| Size of the grid | width, height and depth in blocks; what lies outside goes. *Block (m)* in the Properties panel is the edge of a block in meters |
| parts | new blocks belong to the part chosen in the tool bar; *New part* adds one that hangs from it. The Properties panel has its name, its parent and its **pivot** (in cells), the point it turns around. *Delete part* takes the part chosen away (not the first one): its blocks and its child parts go to its parent, its keys go. The parts are the parts of the model file that animations move (below) |
| Delete | empties the layer shown |
| Preview | the model as a build makes it, drawn by scene3d on a floor; *Animation* above it chooses the clip it plays |
| Export | writes the model file (`.f3d`) next to the document, the same bytes as `forge model` |

Undo and redo are Ctrl+Z and Ctrl+Y. The preview takes the text as it is now, unsaved changes included; what forge finds wrong with it is in the error list.

### Animations

![The block editor with an animation chosen: the head bent in the 3D view, its key at the time chosen in the Properties panel](../images/block-editor-animation.png)

*New animation* adds one (a second long, looping), the selector in front of it chooses the one to work on, *Delete animation* takes it away. While one is chosen, the 3D
view shows every part where the animation has it at the time chosen; blocks are built in the rest pose, so a click there builds nothing until *(no animation)* is chosen
(the layer view always builds). The Properties panel has two more groups:

- **Animation:** its *Length* in seconds, *Loop* (it starts again at its end) and *Time*, the moment that is shown and that the key below belongs to.
- **Key of the part:** *Key at this time* says whether the part chosen has a key there; ticking it makes one that keeps the part where it is at that moment, taking the
  tick away deletes the key. *Rotate* (degrees around x, y, z), *Move* (cells) and *Scale* are three numbers each; writing one makes the key if there is none. Between two
  keys the rows show where the animation has the part then, and a new key starts from there.

So a nod of the head is two keys of the part `head`: at the time `0` a tick at *Key at this time* (the rest pose), at `0.5` *Rotate* `30 0 0`; *Loop* brings it back. The
preview plays the animation.

Between two keys of a part the numbers go linearly; with *Loop* they go from the last key back to the first. A part turns around its
pivot and takes its children with it. In the model file every animation becomes a clip of 30 frames per second that `obj.Play("name")` plays (a clip without Loop stops at its end).

The file is text (JSON, one block a line - it diffs well in git); a program takes it like a glTF file, as a resource: `Model.FromResource(new Resource("tree.fblocks"))`.
forge builds only what can be seen: no face between two blocks of the same part, and neighbouring faces of one colour in a plane become one rectangle - the garden
above has 434 blocks and 820 triangles. Each part becomes a part of the model file at its pivot, with one part under it for each colour it uses. The origin of the
model is the middle of the bottom of the grid.

## The CAD editor

![The CAD editor: the house of the samples with a face of its roof chosen, the preview on the right](../images/mesh-editor.png)

For models that are not made of blocks spark has a CAD editor (*File > New > Mesh Model (CAD)*, a `.fmesh` file; [spark](../tools/spark.md#the-cad-editor)): **corners**
(in meters, y up) and **faces** between them - polygons of three or more corners, counter clockwise seen from the side they are seen from -, each of a colour of the
palette and belonging to a part. A new model is a box of a meter standing on the origin. You work on **faces**: choose some, then use a tool on them.

| | |
| --- | --- |
| view | the model in 3D over a floor of half meters; the right button dragged or the arrow keys turn it, the wheel zooms |
| choosing | a click chooses the face under the pointer, Shift + click adds or takes away one, a click beside the model lets go, *Edit > Select All* takes all. The faces chosen have a yellow frame |
| Add... | a box, a cylinder (16 sides), a sphere (16 x 8) or a plane, a meter in size, on the floor beside the model, in the colour and part chosen; it is chosen then |
| Extrude | a distance in meters: the faces chosen go out along their normals and walls join them to where they were - each face of a region moves by the distance, so a corner of two faces goes diagonally; a negative distance pushes them in. A face on its own (a plane) keeps a copy of itself turned round as its bottom: a closed body |
| Move | by x y z in meters, like `0 0.5 0`. *Middle* in the Properties panel moves the faces chosen so that their middle is at that place |
| Scale | factors for x y z, like `1 2 1`, around the middle of the faces chosen |
| Rotate | an axis and degrees, like `y 90`, around the middle of the faces chosen |
| Mirror | copies the faces chosen to the other side of x = 0; the corners on the plane are shared (the halves stay joined), the copies are turned round so that they face out |
| Flip | turns the faces chosen round, so that they are seen from the other side |
| Delete | deletes the faces chosen |
| palette | a click colours the faces chosen, a double click changes the colour, *New colour* adds one, *Delete colour* takes the one chosen away |
| parts, animations | choosing a part in the tool bar gives it the faces chosen - with none chosen it only becomes the part for new faces. *New part*, *Delete part*, pivots and animations work as in the block editor, in meters. With an animation chosen the view shows its pose, and a click finds a face where it is seen; the tools change the rest pose |
| Preview, Export | as in the block editor; Undo / Redo with Ctrl+Z / Ctrl+Y |

A click on a face also makes its colour and its part the ones chosen.

The file is text (JSON: `"vertices"` one corner a line, `"faces"` one face a line as `[colour, part, corner, corner, ...]`, palette, parts and animations as in
`.fblocks`); a program takes it as a resource like the others: `Model.FromResource(new Resource("house.fmesh"))`, `forge model house.fmesh`. Each face gets its own
normal (flat, low poly), a polygon becomes a fan of triangles; each part becomes a part of the model file at its pivot with one part under it for each colour. The
origin of the model is the origin of the mesh.

Both editors are extensions of spark, `spark.blocks` and `spark.mesh` ([API.md](../spark/API.md#the-extensions-of-spark)).

## Playing

| | |
| --- | --- |
| `obj.Play("name")` / `obj.Play("name", loop)` | starts the animation at its beginning (loop as the model says - clips from glTF loop - or as given); `Play("")` shows the rest pose |
| `obj.Advance(time)` | moves it on (`16ms`, `0.5s`); a clip that does not loop stops at its end |
| `obj.AnimationTime` | the time in the clip (set it to show a moment) |
| `obj.Stop()` | stops where it is |
| `obj.Animation`, `obj.Playing` | the name of the clip ("" none), whether it runs |
| `model.Parts`, `model.Triangles`, `model.Animations`, `model.AnimationLength("name")` | what the model holds |

Times need a unit (`s`, `ms`). An object made from a model has everything an object has: position, rotation, size (the box of the model in its rest pose),
anchor, texture, material, shadows. A part with a colour of its own keeps it; `obj.Color` colours the parts without one.

## The file

Small on purpose (packages/scene3d/native/s3d_model.h describes it byte by byte): a corner takes **8 bytes** (positions as 16-bit numbers in the box of the
part, the normal in two bytes), 12 with texture coordinates; indices are 16 bit (at most 65535 corners a part); a part in a frame of a clip takes 26 bytes.
The robot of the tests - two parts, 24 triangles, two clips - is 3 KB (1.9 KB at 15 frames per second). Parts are **rigid**: an animation moves, turns and
scales whole parts - the way games of the 90s animated their figures, and cheap to compute on a small machine (also with the lean renderer, also on DOS).

Planned (ROADMAP §16): textures in the file,
blending from one clip into the next.
