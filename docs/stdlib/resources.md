# Resources: files inside the program

```
var logo = new Resource("images/logo.png")        // the path is relative to the source file that writes it
var image = Framebuffer.FromResource(logo)        // needs #import "graphics"
print(new Resource("texts/license.txt").Text())
```

`new Resource("path")` is **resolved when the program is compiled**: the preprocessor reads the file, stores its bytes in the program
(`CompiledProgram.Resources`) and replaces the path by the number of the resource - the program that is run contains `new Resource(3)`. Nothing is read from
the file system at run time, so the program does not depend on the place it is started from:

| where the program runs | where the bytes are |
|---|---|
| the virtual machine (editor, `fire run`) | the resource table of the compiled program, filled by the compiler |
| a packed standalone file | the same table, serialized with the program (the payload of the file) |
| a native build | the generated C program - the bytes are part of the binary |

## Rules

- The argument must be a **string literal**: `new Resource(path)` with a variable cannot be resolved and is an error at run time
  (*A Resource needs a path that is a string literal*). Neither a `//` comment nor a string that contains `new Resource("...")` is touched.
- The path is relative to the **source file that mentions it** (also in an `#include`d file); an absolute path works too. A file that does not exist is a
  compile error with the line.
- The same file is stored **once**, however often it is mentioned (`new Resource("a.png")` twice gives two objects with the same `Id`).
- The resources are part of the program: a large file makes the program (and a native binary) large. How large they may be: [below](#large-files).

## Resources of libraries and packages

A library (a project of type `library`) uses resources like a program: `new Resource("../icons/up.png")` relative to its file. When it is **packed**
(`forge build`, *Pack* in spark), the paths are rewritten relative to the project folder (a file outside of it becomes `external/name`) and the files go
into the `.fpk`, next to the prelude (`imports[].resources` in the `package.json`: the path as the prelude writes it -> the file in the package). Installed,
the prelude is read from its own folder: a program that `#import`s the package gets the files embedded like its own, in the virtual machine, a packed file and
a native build. A file that does not exist is an error when the library is packed.

## Resources of plugins

A [plugin](../spec/PLUGINS.md) brings its own files: `new Resource("text.txt")` in it is the file of the plugin, also when the program has one of the same name, and the program can use a `Resource` object it
gets from a plugin. The numbers (`Id`) of a plugin start far behind those of the program, at a place that comes from its name. `Resource.Find(name)` looks into the program first, then into the
plugins that are loaded, the last one first; in the code of a plugin it looks into the plugin's own files first, then into the program and the other plugins. The files stay until the program ends, as the code of the plugin does.
The numbers need an `int` of 32 bits: a plugin with `#intwidth 16` cannot have files of its own (the compiler refuses the number).

## Resources a build script adds

A [build script](../tools/automation.md) can put files into the program that its source does not name: `options.Resources["payload"] = "out/payload.tar.gz"`. The program finds them with
`Resource.Find("payload")` - `undefined` when it was built without the script, so it compiles and runs without the file too. When several resources have the same name, `Find` gives the one of the script.

## Large files

A resource of 1 MB or more is never an array in C and never lies in memory as a whole, neither in forge nor in the program (an ordinary one becomes numbers in the generated C, about 5 bytes for each byte):

| | |
|---|---|
| gcc, clang (also MinGW) | the assembler takes the file in (`.incbin`), linked as an object of its own |
| TinyCC, Microsoft C, Open Watcom for 32 bits | forge writes the object |
| a program with the virtual machine | the program file behind the machine; at the start it is checked and then only looked at (`mmap`), not read |
| a toolchain that only writes files, `custom`, Emscripten, boards, 16 bits | the array in C as before |

Use `Open()` for them: `Bytes()` and `Text()` make a copy in memory. A resource, and natively the whole program, must stay below 2 GB. A `.fbc` file is read into memory as a whole, and so is the program
that `forge run` makes. A packed program with the virtual machine can be signed on Windows afterwards; for `codesign` of macOS build natively.

## The class `Resource` (always available)

| member | |
|---|---|
| `Resource.Find(name)` | the resource with this name (the path as it was written, or the name a build script gave it), `undefined` when there is none. It embeds nothing |
| `Open()` | the content as an `IO.Stream` with a position, read in pieces out of the program itself. Needs `#import "io"` |
| `Name()` | the path as it was written in the source |
| `Length()` | the number of bytes |
| `Bytes()` | the content as a `byte` buffer (a copy) |
| `Text()` | the content as text (UTF-8) |
| `Id` | the number of the resource |

Libraries take resources where they take files: `Framebuffer.FromResource(resource)` (PNG, BMP, GIF). `Fonts.Add(resource)` reads a TrueType font ([Fonts: bitmap and TrueType text](../graphics/fonts.md)).
