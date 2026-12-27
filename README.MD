
![Banner](https://github.com/what3var/fire/blob/master/images/logosources/banner.png?raw=true)

## Making things cross

This project started with the intention of creating a device control suite, tied to a batch or scripting language. As I wasn't able to find a language really cool and appropriate, i started Vibe Coding my own.

I think that i can say, this has grown to a programming language now. It's compiling to native, but still embeddable - the VM and the compiler are C libraries (`libfirevm`, `libforge`, [EMBED.md](docs/spec/EMBED.md)), and a fire program can run fire scripts itself ([script](docs/packages/script.md)) - and in that case (or when debugging in spark) running in a VM.

As things go with vibe coding, everything escaleted quickly. But that's fine 🔥🔥. At this point its kinda half baked, but as time goes by, things evolve.

![Welcome dialog](https://github.com/what3var/fire/blob/master/screenshots/1.png?raw=true)

# fire 🔥

A multi-platform scripting- *and* programming language with its very own character. 

Its syntax is heavily leaned towards C#, but there are things I deliberately designed differently. Some are weird, others are beautiful or simply dangerous.

Alongside with *fire* and its compiler *forge* comes *spark*, a cute, little VS-style IDE. It's written in fire itself and built natively by forge, so you should be able to let it run on linux and osx too. 

The package manager *ember* follows its own philosophies. Packages may only contain source code. Everything will be built at once. No precompiled natives and no hidden spyware. The online package source isnt set up yet, but the offline source works.

Compiling native fire binaries works by translating the bytecode to C. Current targets are Windows, Linux, OSX, the browser (WebAssembly), ESP32, ESP8266, pure FreeRTOS without any devicebindings, and the old ones: 16 and 32 bit DOS, 16 bit Windows, and a boot image that runs right on the BIOS. Your installed toolchain is used, as long as you have one. If youre on Windows and you arent prepared, spark will install a compiler for you, all local and portable.

You should study the other documentation available if youre interested in details. This things went farther than i planned.

Or just download it, compile it and have a look.

[Building fire](docs/BUILDING.md) - `build.bat` (Windows, with w64devkit) or `make` (Linux, macOS): forge-c, then forge, the VM and ember, then spark into `out/spark/`

[The documentation](docs/README.md) - the language, the libraries (UI, graphics, networking, audio, circuits, devices), packages, libraries and targets

[First Steps](docs/tools/first-steps.md)

[The fire language - reference with examples and exercises](https://github.com/what3var/fire/blob/master/docs/language/README.md)

## Screenshots

![samples](https://github.com/what3var/fire/blob/master/screenshots/2.png?raw=true)
![fxml designer](https://github.com/what3var/fire/blob/master/screenshots/3.png?raw=true)
![md viewer/editor](https://github.com/what3var/fire/blob/master/screenshots/4.png?raw=true)
![raster editor](https://github.com/what3var/fire/blob/master/screenshots/5.png?raw=true)
![debugger](https://github.com/what3var/fire/blob/master/screenshots/6.png?raw=true)
![circuit editor](https://github.com/what3var/fire/blob/master/screenshots/7.png?raw=true)
![CAD editor](https://github.com/what3var/fire/blob/master/screenshots/8.png?raw=true)
