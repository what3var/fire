# spark, the editor

spark is the IDE of fire, written in fire (`tools/spark`; Windows, Linux, macOS). **First Steps** ([first-steps.md](first-steps.md); *Help > First Steps*, `F1`) walks
through it; this page shows what is where. `Ctrl+F1` (*Help > Documentation*) opens the [documentation](../README.md).

**spark has no compiler** (milestone M3 of [ROADMAP_C_PORT.md](../ROADMAP_C_PORT.md)): forge (`native/forge`, a C program) compiles, builds and tests, and
answers the editor's questions (`forge serve`: completion, live errors, hover, signature, definition, the tests of a file - [FORGE_SERVE.md](../spec/FORGE_SERVE.md));
programs run in `fire` (`native/vm`); the Package Manager runs `ember` (`tools/ember`). They are next to spark - the build of spark puts the
folder of `forge package-dist` there (forge, fire, `native/`, `Source/`, `Prebuilt/`) and ember (`build.bat` and `make`: [Building fire](../BUILDING.md));
`FIRE_FORGE` names another forge. What spark has of its own, in fire, are its services (`tools/spark/services`): the way to these programs, the data of
their reports, the debugger's client, the programs of the previews, and the models of the editors in its extensions (`tools/spark/ext`).

![The code editor, a program paused at a breakpoint](../images/spark-code.png)

- **Code editor:** completion (`Ctrl+Space`), go to definition (`F12`, also into the libraries), [Find in Files](#find-in-files) (`Ctrl+Shift+F`), a
  [right-click menu](#the-right-click-menu-of-the-code-editor) and a [box of the classes and members](#classes-and-members-in-the-strip-of-the-code-editor), live errors while typing, the error list with codes
  ([error codes](errors.md)). In a lambda with an expression body (`q.Where(p => p.`) the parameter has the type the called method gives it
  (`bool lambda<T>`, `lambda expression<T>`, with `T` of the receiver); the mouse over the parameter shows its type, and for a parameter
  `lambda expression<T>` that the lambda becomes an [expression tree](../language/12-lambdas.md#expression-trees-lambda-expressiont).
  Completion offers only what the code at the cursor may use: `private` members inside their class, `protected` ones also in derived classes,
  nothing of either outside ([access](../language/08-classes.md#access-public-private-protected)); `Class.` shows the static members, an object the
  others. The type of `x.` comes from declarations, `var x = ...`, fields, return types, global variables (also in methods and lambdas) and the
  variables of the method around a lambda; the class of an `.fxml` (in the project or `#include`d) and the libraries it imports are known in the
  code-behind. The class's own members come first, then the inherited ones, the names that start with what was typed in the same case before the
  others, and the lower-case state of a library (`cw`, `styled` of `UI.Element`) last. When the type is unknown, the members of the program's own
  classes are offered (those of the libraries only after a first letter). All of it comes from `forge serve` (without a forge there is no completion and no
  live analysis - a build still reports the errors).
- **Run and debug:** `F5` starts (and continues to the next breakpoint), `Ctrl+F5` starts without debugging (breakpoints are ignored), `Ctrl+Shift+F5`
  compiles again and starts, `Shift+F5` stops; `F9` sets a breakpoint, `F10`/`F11` step, `Ctrl+F10` runs to the cursor ([below](#run-to-cursor)); **`F6` (*Run > Break All*, the *Pause* button of the *Run*
  tool strip) pauses** a program that runs under the debugger - each running thread stops in the line it is in, or when it comes to its next statement
  (one that waits in a call of the system, `Sleep` or a read, when the call returns), and the stop is like any other: the call stack, the variables,
  the steps, *Continue* (in the VM, natively, and on a remote target over its line - the same `pause` of the [protocol](../spec/NATIVE_DEBUG_PROTOCOL.md));
  *Pause* is on only while the program runs under the debugger and no thread is paused. The panels *Threads*, *Scope* and *Stack* show the paused program.
  *Run > Run Engine* chooses *Virtual Machine* (the default) or *Native* (a native build that runs) - the same as the first two entries of the target box,
  *This computer - VM* and *This computer - Native* (below), kept in spark's settings as `spark.runEngine`; native programs are debugged the same way, an ESP32 over its serial port ([targets](../targets/README.md)).
  The virtual machine is the VM in C: forge compiles the program file (`forge bytecode --report json`), spark runs `fire run x.fbc` as a child process - its
  output in the *Output* panel, the line below it is its input, *Stop* ends it - and debugs it like a native program; a crash of the program does not take
  spark with it. **Console windows (Windows):** every helper spark starts - forge (build, plan, test, serve, templates), the VM as a tool, git,
  the toolchain tests, the builds of extensions and of Setup/Prepare, `idf.py` - runs hidden (`ProcessOptions.Hidden`; `Process.Run` has no window
  either, `Process.WindowMode`), and forge without a console window starts its compilers and linkers without one too. Only the user's console program can get
  a window (below); a program with a window (`#noconsole`, `subsystem: gui` - the output `subsystem` of `forge bytecode`, the PE header of a native
  program) gets no console at all, also when the VM runs it (its lines go to the *Output* panel).
- **Console programs: a console window of its own or the Output panel.** The toggle *Output in spark* (the console symbol, in the *Run* tool strip of
  the full window and next to *Redo* in the title bar of the small window) chooses where a console program runs, under **Debug and under Run
  (Ctrl+F5)** alike:
  - **Off - a console window of its own** (as Visual Studio): a real console - stdout, stderr and stdin are the console's, not redirected to spark, so
    the `console` package (colours, the cursor, keys) works. spark starts the program inside `fire exec --pause-at-exit --report <base>`
    ([VM_C.md](../spec/VM_C.md#das-programm-fire-schritt-7)), which runs the VM or the native program in that console and, at its end, writes
    `<program> exited with code N.` / `Press any key to close this window . . .` and waits for a key (not a modifier alone) - the window stays open, the
    run in spark is over at the end of the program. The text is English (it comes from `fire exec`, not from spark). *Stop* closes the window with
    the program. The exit code (also 70 after `Fatal error: ...`), a crash and an unhandled exception still reach spark - not through stdout, but
    through the side channel of `fire exec`: `<base>.pid` (the ids of `fire exec` and of the program), `<base>.err` (a copy of everything the program
    writes to stderr - the crash report and the status bar read it), `<base>.exit` (its exit code), in the temporary folder (`spark-run/console-*`),
    deleted at the end of the run. The debugger talks to the program over **tcp** then (`FIRE_DEBUG`; stdout belongs to the console), the *Output*
    panel's input line has nothing to write to. **Windows:** `CREATE_NEW_CONSOLE`. **Linux:** a terminal emulator - `$TERMINAL`, then
    `x-terminal-emulator`, `gnome-terminal` (`--`), `konsole`, `xfce4-terminal` (`-x`), `xterm` (`-e`), the first one found in `PATH`, only with
    `DISPLAY` or `WAYLAND_DISPLAY`; the folder and the variables of the run go to `fire exec` as `--cwd`/`--env` (a terminal such as gnome-terminal
    is a server that has neither of spark's). **macOS:** Terminal (`open -a Terminal` with a `<base>.command` script). Without a terminal emulator
    the program runs in the *Output* panel and the Output and the status bar say so.
  - **On - the Output panel:** the program's output and its errors come into the *Output* panel, the line below it is its input (stdin redirected), no
    window, no pause; the debugger uses the transport it is set to.
  - **The defaults:** a single script in the **small window** (opened with *Open* or *New*): the Output panel; the **full window**, or a project or
    a solution open (also in the small window): a console window of its own. Opening another file inside an open project changes nothing (*Start* runs
    the project). The toggle follows these defaults when the context changes (the small or the full window, another target, a project opened or
    closed) - unless it was clicked: a click switches the **current target** (the script, the project or the solution *Start* runs) the other way and
    is **remembered per target** in spark's settings (`spark.runConsole`: target path -> `"panel"` or `"window"`, like the program arguments in
    `spark.runArguments`), for this and later sessions, in the small and in the full window.
- **The start project:** *Start* runs the **start project** of the solution from every file that belongs to the solution - a file of any of its projects
  (also of a library), a project file, the solution file, the notes; without a solution the project itself. Only a script that belongs to no project runs
  on its own. *Set as Startup Project* in the context menu of a project (also in the *Project* menu; *Properties...* of the solution)
  chooses the start project. The start project is shown in bold in the Solution Explorer and is saved in the
  solution file as `"startup": "Name"` ([projects](projects.md#the-files); a solution without it starts its first program). *Start* in the
  context menu of a project starts that project once, without changing the start project.
- **Build, Build Solution and Clean** (*Run* menu; the context menus of the solution and of a project have them too): *Build* (also the hammer of the
  *Run* tool strip) is always **native**: the project of the active file for the target of the tool strip, into `out/<arch>/`, a debug build into `out/debug/` (a library is
  packed). *Build virtual* makes a program that carries the virtual machine (the same folder: it holds the latest build). *Build Solution* (`Ctrl+Shift+B`) builds every project
  of the solution natively, each library before the projects that reference it (a project whose library failed is skipped); its log is in the
  *Build log*, its errors and warnings in the *Error list*, and *Cancel Build* (`Ctrl+Break`, `Shift+F5`) stops it. *Clean* removes the build folders
  `out/` and `obj/` of the project of the active file, *Clean Solution* those of every project ([projects](projects.md#build-folders)) -
  never a source: a build folder that holds a fire source or a project file is left alone and the log says why. Every build of a project copies the files with
  the build action *asset* next to the program ([projects](projects.md#build-actions)).
- **Publish** (*Run > Publish*, *Run > Publish Solution*, the *Publish* button of the *Run* tool strip - the package): every project that has publishing on (*Project Properties > Publish*: on/off, the folders - separated by commas,
  absolute or relative to the solution -, VM or native, the configuration, the target, "empty the folders first") is built again where something changed
  (otherwise its program is taken as it is) and copied with the files it needs and its *Copy* files into its folders; libraries first, a library is
  published as its package. It is a build job like Build Solution: the *Build log* says per project what was built and what was copied, errors go into
  the *Error list*, *Cancel Build* stops it, the status bar ends with the summary ("2 projects published to ..."). *Publish* of a project with publishing
  off opens its properties on the *Publish* page instead ([projects](projects.md#publish)).
- **spark builds with forge:** every build - *Build*, *Build virtual*, *Build Solution*, the build of a native *Run* or *Debug* (also for the ESP32),
  *Publish*, *Pack Library* and *Install* of a library - runs `forge build`/`forge publish` with `--report json` as a child process
  ([the report](forge.md#the-report-for-tools)): what spark shows in the *Build log*, the build window, the status bar and the *Error list* is what
  forge reports, and *Cancel Build* asks forge to stop (it ends its compilers and deletes what it had begun and its temporary folders; a forge that has not
  ended after ten seconds is killed with its process tree). **Unsaved text is built as it is in the editor**, without saving: each changed document goes to
  forge as an overlay (`--overlay <file>=<copy>`; the copies are deleted as soon as the build - of a test run: the run - ended), a script that was never saved as a temporary file - the same as when spark built in its own process
  (Visual Studio saves first; spark leaves saving to you, so a build never writes your files). spark still decides what it decided before: the target of
  the tool strip (`-t`), the mode of the run (`-m`), where the program goes (`-o`), the statistics switch (`--stats`), the hare (`--quick`); a missing compiler is asked for
  in spark before forge starts. Clean builds nothing and stays in spark. `FIRE_FORGE` names another forge. *Build virtual* only writes the program now;
  *Start* compiles for the VM itself (`forge bytecode --report json`).
- **Build action of a file** (build, asset: copied next to the program, ignore, automation, native): the page *Build actions* of the project properties edits the list of the project
  file as text ([projects](projects.md#build-actions)), the page *Solution* that of the files beside the projects ([projects](projects.md#files-beside-the-projects-of-a-solution)).
- **Tag** (page *General* of the project properties): what the project is for. `installer` and `uninstaller` are suggested while typing, *Publish Solution* knows them
  ([projects](projects.md#tags-uninstaller-and-installer)).
- **Window class** (*Project > Project Properties...*, page *Run*): the project setting `windowClass` - *default*, `shared` or `instance` - decides what the desktop
  groups the windows of the program by (`Window.DefaultClass`: the program's name, or the name and two random numbers, so that the windows of two running instances
  are not grouped - [windows](../ui/windows.md#the-class-and-the-handle-of-a-window)). The tooltip of the choice and the note under it say what each value does on
  Linux (X11 `WM_CLASS`, Wayland `app_id`: the icon of the desktop entry) and on Windows (the AppUserModelID: the task bar group and the pinned shortcut). The
  choice is saved like the other settings - in place, *default* takes the member out of the file - and is **off** (with the reason in the note, the value stays) while the
  *Target* field on the *Native & Toolchain* page names a target without such windows: a browser (`wasm`), a board (ESP32 and the like), an old PC (DOS, Windows 3.x) or
  macOS, whose Dock groups the windows by the program itself; an empty target or one of `fire.native.json` leaves it on.
- **Quick build (the hare):** the hare at the end of the *Run* tool strip, after the console toggle (also *Run > Quick Build*; one state with the menu, kept in the settings of spark as `spark.quickBuild`)
  makes every native build and publish spark starts - *Build*, *Build Solution*, the build of a native *Run* or *Debug*, *Publish* - a **quick build for
  tests**: forge gets `--quick` ([forge](forge.md#options)), the C compiler works without optimisation (-O0; msvc /Od) and the program is compiled in
  units side by side wherever the toolchain can split (gcc, clang, MinGW, msvc, Emscripten - also for *Publish*, which otherwise stays one file;
  [NATIVE_SPLIT](../spec/NATIVE_SPLIT.md#schnellbuild)). The mode stays what it is (Debug, Release, Performance: asserts and checks as before); the natives of
  the packages keep their optimisation, so does everything built for the VM. While it is on the hare glows amber - a quick build is no release: a quick
  *Publish* says "Quick build (-O0, split)" in the build log, in the summary of the status bar and in the `.firepublish` mark of the publish folder,
  and it is not "up to date" for a normal *Publish* (nor the other way round). spark builds with -O0 (the
  shortest build); on the command line `forge build --quick=1` takes -O1 (about twice the compile time of -O0, a program almost as fast as a normal build; measured in
  [NATIVE_SPLIT](../spec/NATIVE_SPLIT.md#schnellbuild): a test publish of the assistant 273 s -> 73 s with -O0, 151 s with -O1). TinyCC - the automatic Build compiler - is quick anyway: with it the
  hare changes nothing; it matters for the Publish compiler (GCC) and for a Build compiler gcc or clang.
- **Run configuration (the box before *Start*):** the *Run* tool strip of the full window starts with a box **Debug / Release / Performance** - the mode of
  Start, Debug, Build, Build Solution and Publish. It is one state with several faces: the box, *Run > Debug / Release / Performance*, the selector of
  the open scripts (the pill of the small window, the strip of an editor) and spark's settings (`spark.runMode`, 0 Debug, 1 Release, 2 Performance - also
  readable and changeable by hand while spark runs). A choice anywhere shows everywhere, and the next session starts with it.
- **The Run tool strip** (the full window): `[Debug v] [target v] | Start, Pause, Restart, Stop | Step Over, Step Into, Step Out, Breakpoint | Build
  (the hammer), Publish (the package) | Output in spark, the hare, Statistics` - one strip for running, debugging and building. A second strip, **Remote**,
  holds only the line to a remote target (below) and is shown only while a remote target is chosen. The strip of an editor shows the tools of the run
  (the mode, the engine, Start, Pause, the steps) only for a script that belongs to no project (no `.fireproj` in its folder or above) - a file of a project
  is run by the *Run* strip; its own strip keeps the breakpoint and the classes and members of the file. The small mode, which has no tool strips, shows
  them all.
- **Target box (the combo box after the mode):** the *Run* tool strip continues with a box that looks and works like a combo box: closed it shows the
  name of the chosen target; opened it shows **one tree** in a single popup - **This computer - VM** and **This computer - Native**, then the groups as
  bold headings (they cannot be chosen) with their targets indented below them, the chosen one marked with a check mark; Up/Down (headings are
  skipped), Enter and Escape as in a combo box or menu. **The target decides what Start does:** *This computer* runs the program in the VM or natively
  (the same as *Run > Run Engine*); a **remote** target (`esp32`, `esp8266`, `dos16`, `dos32`, `bios16`, `bios16-dos`) is built, flashed and debugged over
  its line by *Start* (F5 - below); a target that is **only built** (another desktop, the browser, `freertos`, `win16`, the targets of a
  `fire.native.json`) has no *Start*: *Start*, *Start Without Debugging*, *Restart* and the steps before a run are off, *Build* builds for it. A heading
  says what its targets offer - *Embedded boards (Remote)*, *Desktop (Build only)* -, and a target that differs from the others of its group says its
  own: *freertos (Build only)* under the boards, *win16 (Build only)* under the old PCs. The target is also the one of the native *Build* and *Build
  Solution* (`-t`; not of *Publish*, which has its own target in the project). *This computer - VM* is the default. The
  tree lists the targets **forge** knows by group - *Desktop*, *Browser*, *Embedded boards*, *Old PCs (DOS, Windows 3.x, BIOS)*, and *Of this project*
  for the targets of its `fire.native.json` ([targets](../targets/README.md)). The list is asked of forge (spark runs `forge native <file> -t ...` for
  the answer "unknown target ... (known: ...)" - forge has no list command), so a new target of forge appears without a change of spark (a name spark does
  not know has no group yet and goes under *Other*); it is read again when the full window comes and when a project is opened or closed. The choice is kept
  in `spark.buildTarget` (and the engine of this computer in `spark.runEngine`); a target the project does not have any more is changed back to *This
  computer*. The small mode has no target box: there *Start* always runs on this computer.
- **Debugging on a remote target** (a board or an old PC over a serial line): when the chosen target is `esp32`, `esp8266`, `dos16`, `dos32`, `bios16` or `bios16-dos`, the
  **Remote** tool strip appears with four controls - the box **Interface** (the serial ports of this machine, listed by the device manager of the `devices` package; the last entry *Add connection...* is the
  place for other kinds of connection, a socket for example: it does nothing yet), the **baud rate** of the chosen interface (kept per interface), the **wait** (below) and a **refresh** button -,
  and **Start** (F5) debugs on the target. For another target the strip is hidden. Nothing detects a plugged or removed port by itself, so the list is read when the first remote target is chosen and again by the
  refresh button; the chosen interface stays chosen - marked *(not available)* when its port is gone - and is never changed to another one behind your back (*Start* then says so
  instead of starting). **Start** with a remote target builds the program for the target as a debug build (`forge build -t <target> -m DEBUG --debug-info`), flashes a board (`idf.py -p <port> flash` in an
  ESP-IDF project - of a project in its folder `out/natives-debug/<target>/idf` (the same every time, so `idf.py` builds on from the last time; *Clean* saves its `sdkconfig` as `native/<target>/sdkconfig`, which is used from then on), of a single file in a new folder of the temporary folder; idf.py runs with ESP-IDF's environment - the ESP-IDF folder of *Options*, else the one spark finds: `IDF_PATH`, EIM's `eim_idf.json`, `C:\esp\*\esp-idf`, `~/esp/esp-idf`, ..., the highest version - so it need not be exported, [ESP32](../targets/esp32.md#how-spark-finds-esp-idf); the target `esp8266` takes only ESP8266_RTOS_SDK - the ESP8266_RTOS_SDK folder of *Options*, else `C:\esp\ESP8266_RTOS_SDK`, `~/esp/ESP8266_RTOS_SDK`, ...; with only the other kind of SDK on the machine the run stops before the build with what is missing, [ESP8266](../targets/esp8266.md#how-spark-finds-esp8266_rtos_sdk)), opens the line, connects and debugs **as on this machine**: breakpoints, step over/into/out, the Scope, Call Stack and
  Watch panels, `evaluate`, Stop; what the program writes goes to the Output panel, the input field sends its standard input over the same line ([protocol](../spec/NATIVE_DEBUG_PROTOCOL.md)).
  For a PC target there is no upload: the program is built to a temporary `.exe` (the Output panel names it), you copy it to the PC and start it; spark waits for it and connects ([old PCs](../targets/dos.md)).
  **Wait for the debugger:** the box after the baud rate is how many seconds the program waits for the debugger's first command after it started (a board 3, a PC 30 - the
  defaults of the agent; 0 waits without a limit). It is kept **per target** in `spark.remoteWaits` (`dos16=60000;esp32=5000`, milliseconds) and is built into the program: *Start* adds
  `-D FIRE_DEBUG_WAIT_MS=<ms>` to the build, so it applies from the next *Start* (a program that is on the target already keeps the wait it was built with). While the default is
  chosen nothing is passed and the build is as before. For a PC spark's own connect timeout follows a longer wait. The environment of a DOS program (`FIRE_DEBUG=COM2;wait=MS`)
  is not something spark can set; started by hand it wins over the build ([old PCs](../targets/dos.md)).
  The choice is kept in `spark.remoteConnection` (`serial:<port>`) and `spark.remoteBauds`. The project properties `port` and `baud` (*Native & Toolchain*, *Serial port of the board* and *Baud rate of its console*) are only the
  **default**: while nothing has been chosen in the toolbar, the interface and baud rate of the project are shown; a choice in the toolbar wins and is not written back into the project.
  `win16` is only built (no debug line yet): no Remote strip, *Start* is off.
  The baud rate is applied by `Devices.SerialPort.SetBaudRate` on Linux, macOS and Windows; the serial ports of a board and of DOS keep 115200.
- **Statistics** (the bar chart at the end of the *Run* tool strip, also *Run > Build Statistics*; one state, kept in `spark.buildStats`): when it is
  on, *Build* writes the statistics of the native build (`forge build --stats`, [forge](forge.md)) and opens them in a tab - the size of the program and what it takes
  to load, the code by origin (the C of the packages, the runtime, the C library, the generated fire code by module), the data, how much of the generated
  functions are C numbers, the biggest functions. The report of the build names the file (output `stats`). With TinyCC (no map) the sizes are those of
  the program's own object, without the C library; a toolchain that gives no sizes (MSVC) still writes the typing of the generated functions, and the viewer
  shows the note of the file that says what is missing. A `.stats.json` next to a program opens in the same viewer.
- **Runtime panel:** docked on the right, it shows itself while a program runs and hides again a few seconds after it ended (unless it was open
  before): CPU and memory of the last minute as curves with the values of now, and the state of the run (building, running, paused in the debugger, ended with its exit code)
  with the engine (VM or native) and the process. Memory is what the operating system counts for the process - the VM's runtime has no garbage collector to report on (it frees by ownership). spark samples
  the processes of the run (`ProcessStats.SampleRun`) and shows the **sum**, stacked in two colours of spark's palette: at the bottom the **base** -
  `fire exec` around the program in a console window of its own (its id comes from `<base>.pid`) and, for a run in the VM, the memory the VM held at
  the first sample of the program (the VM's own baseline; its CPU counts to the program) - in grey (the comments' `#8B7F93`, light `#A094A8`), on top
  the **program's own share** in magenta (`#F2479E`, light the accent `#B70052`). The numbers read `CPU 12 % (program 11 %)` / `Memory 9.5 MB (program
  4 MB)` - the sum and the program's part; without a base (a native program in the Output panel) only the sum.
- **Profiler:** *Run > Run with Profiler* profiles a run in the VM or a native debug run: when the program has ended, the *Profile* tab
  shows where the time went (in the VM the lines with the most instructions, natively the lines that took the longest in microseconds, and how often each
  was entered) and every own file with the counts beside each line - hot lines in
  orange, lines with code that never ran in red (*Only what never ran* lists just those); a click on a line opens it in the editor.
- **New Project / New Solution** (*File > New > Project...*, *Solution...*; the ☰ menu's *New*; *Add > New Project...* of a solution) and **New File** (a template):
  every row has **two lines - the title and what it is**. *New File*: the templates and the name. *New Project*: the templates at the left (the
  whole description of the chosen one below the list), at the right the **name**, **what is created** and **where**. What is created: *New solution* - the folder of
  the solution with the project in a sub-folder (`<folder>/<Name>.firesln`, `<folder>/<Name>/<Name>.fireproj`) -, *Add to the solution X* (only while a solution is
  open; what *New Project...* proposes then) - the project goes into a sub-folder of that solution and into its `projects`, the solution stays open -, or *Project
  without a solution* - the folder of the project alone. Where: **`<home>/spark/<Name>`** (Windows: `%USERPROFILE%\spark\<Name>`; the folder spark has its templates
  and samples in). The folder **follows the name** as long as you have not written one of your own (emptying the field makes it follow again); a project that is added
  to the open solution goes into the solution's folder - into the folder of the solution that is selected in the Solution Explorer, when one is -, the field is fixed then. ***Browse...*** beside the field opens spark's folder dialog: the new folder
  is made in the one that is chosen, with the name, which it goes on following; a folder that has the name already is the location itself. The line below the field names the files that are made; missing folders are made. A
  name you wrote stays when another template is chosen.
- **Options** (*Tools > Options...*): the settings of spark for this machine. At the left the **areas under the headings of
  their categories**: a heading (*APPLICATION*, *TOOLS*, *EDITORS*, *EXTENSIONS*) is a caption - it cannot be chosen -, the areas of the category stand
  below it, set in, and one area of all is chosen: *Application* > *General* (language, theme, window background, file types), *Editor* (font size, tab width);
  *Tools* > *Boards* (the ESP-IDF and ESP8266_RTOS_SDK folders), *AI Tools*; a page an extension names `Category/Area` (`"page": "Editors/Pixel"`) is the area under
  that category, any other page of an extension stands under *Extensions*.
  The settings themselves: *General*: the language, the theme, the **window background** of the main window (Mica - the default -, Acrylic or None:
  opaque; shown at once, kept in `spark.backdrop`; only Windows has these materials - elsewhere the choice is shown but cannot be made, and the window is
  opaque; the dialogs keep acrylic - only the welcome dialog follows the choice -, the panels in windows of their own follow the main window) and, on Windows and Linux, the file types spark opens. *AI Tools*: the assistant and the MCP server on or off, its port. *Boards*: the ESP-IDF folder (`spark.idfPath`; empty: spark looks for it - the line below the field says which one it takes), the ESP8266_RTOS_SDK folder of the target `esp8266` (`spark.idf8266Path`; the line below it says which SDK is taken, or that only ESP-IDF is there). **Compilers** (*Tools > Toolchain Settings...*, a dialog of its own): a grid with
  one row per C/C++ toolchain - the ones found with their version and path, the ones fire can download marked "not installed - download (size)", the others
  with how to get them (Linux: the package manager, e.g. `sudo apt install tcc` / `g++`) - and two columns of radio buttons: **Build** (spark's Build, Run,
  Debug and Build Solution, `forge build`, `forge test`) and **Publish** (Publish, `forge publish`), one choice per column. *Automatic* (the first row) takes the
  recommended compiler when it is there, else the best one there: for Build **TinyCC** (fast, barely optimised, C only), for Publish **GCC** (slow, proven,
  optimised; on Windows w64devkit, without it Visual C++ when that is found). *Download the chosen toolchains that are missing* (on by default, only where fire can
  download one: Windows - the TinyCC zip, checked by its SHA-256, and w64devkit) makes *OK* download the chosen ones that are not there, in the progress
  window of the setup, into `Toolchains/` next to forge (shared by the users of the machine; when the folder cannot be written the page says so in red above
  the table and offers no download). The choice is kept in the user's own `toolchain.json` (`%APPDATA%\fire`, `~/.config/fire`; `"build"`, `"publish"`:
  `tcc`, `gcc`, `clang`, `msvc` or `auto`) - forge reads it first, then a `toolchain.json` in `Toolchains/` (or the old `Toolchain/`) next to forge.
  A project's own toolchain goes first (*Project Properties > Native & Toolchain*, `toolchain` in `fire.native.json`, a target that names one, `--toolchain`);
  both dialogs say so. Debug, Release and Performance stay the build *modes* - the compiler no longer depends on them. TinyCC compiles only C: when a
  program has natives in C++ and Build is TinyCC (chosen or automatic), the build hands it to the next compiler (GCC, else Clang or MSVC) and the build log
  says so in one line ([natives](../packages/natives.md#0-c-or-c)).
- **Setup wizard** (at the first start, *Help > Setup Wizard...*): one page at a time, each with its title, a short text, its choice and the row of buttons
  (*Skip*, *Previous*, *Next*, *Finish*); the bar in the band shows where you are (*n/N*), a page that is higher than the window scrolls. *Enter* is *Next*, *Esc* skips. The pages: *Language*
  (*System language* or one of the six), *Look* (dark, light or the system's, and the font size of the editor with a sample), *Git* (found, or a button that installs it; the name and the e-mail of your
  commits - `git config --global`, written by *Finish* only when you changed them), *Compilers* (the same grid as *Tools > Toolchain Settings*: what is chosen for *Build* and *Publish* above it),
  **Additional targets**, *The assistant* (its character and its model), *File types* (Windows and Linux) and the *Summary* with what *Finish* does. *Finish* applies the choices and prepares spark on a page of its own: a row per step with its progress bar, *Cancel* (one step by its
  own button, or all), *Retry* and *Continue anyway* for a step that failed; the steps of different lanes run side by side (the standard packages, the model of
  the assistant, each additional target), so the downloads do not wait for each other.
  **Additional targets** offers what fire can also build for, each as a box with its size: *Old systems - DOS, Windows 3.1, Windows 9x, BIOS* (Open
  Watcom, about 90 MB; 64-bit Windows and Linux), *ESP32 boards* (the newest stable ESP-IDF that Espressif's installer EIM offers, read from its list when the page is shown - the card shows the version -, with its tools for the common chips `esp32`, `esp32s2`, `esp32s3`, `esp32c3`, `esp32c6`, about 3 GB), *Further ESP32 chips* (`esp32c2`, `esp32h2`, `esp32p4` and what else EIM offers as stable; they need the RISC-V compiler of `esp32c3`/`esp32c6` and nothing of their own, so *no extra download*: ticked alone it installs the ESP-IDF of the ESP32 card with all chips, next to an ESP-IDF without that compiler it adds it with EIM, about 450 MB, Windows 1 GB - [ESP32](../targets/esp32.md#further-chips)) and *ESP8266 boards*
  (ESP8266_RTOS_SDK v3.4 with its tools and Python environment, about 0.7 GB; needs git - the page *Git* - and Python 3, which a step *Python 3.11* installs on Windows when there is none). What is installed already is shown as such with its
  folder (the lookups are the ones that forge and spark use later) and is not downloaded again; the choice is kept in `spark.targetsChosen` (`old`, `esp32`, `esp32more`, `esp8266`), the folder an
  installation used in `spark.targetFolderOld`, `targetFolderEsp32`, `targetFolderEsp32more` (the ESP-IDF whose RISC-V tools the further chips use), `targetFolderEsp8266` and `targetFolderPython`. **Where it goes:** into the folder `Toolchains` next to forge
  (`Toolchains/watcom`, `Toolchains/python`; Espressif's tools stay in `~/.espressif`) - the setup of fire makes it writable for everyone - when spark can
  really write a file there; when it cannot, the targets go to the folders of the user - Open Watcom into `%LOCALAPPDATA%\fire\Toolchains` (Linux and macOS:
  `$XDG_DATA_HOME/fire/Toolchains`, else `~/.local/share/fire/Toolchains`) - and the box and the step say "installed for this user: <folder>"; forge and spark look there too.
  **The ESP SDKs are the exception** (ESP8266_RTOS_SDK v3.4 and ESP-IDF before 5.0 do not run from a path with a space or a parenthesis, Espressif's guide for 5.x asks for no spaces,
  no parentheses and at most 90 characters on Windows): `Toolchains/esp/<version>/esp-idf` and `Toolchains/esp/v3.4/ESP8266_RTOS_SDK` only when the SDK's path in it is clean and
  `Toolchains/esp` can be written; else **`C:\Espressif`** (Windows) or **`~/esp`** (Linux, macOS) - the card names the folder and says why. When that cannot be used either (not writable, a
  home folder with a space) the page shows a field *Folder for the ESP SDKs* (checked as you type: absolute, no space, no parenthesis, at most 90 characters on Windows, writable;
  a folder that fails is refused with the reason and not kept; a good one is kept in `spark.targetFolderEspRoot`); without one the step stops with that note. An SDK that is installed already
  in a path with a space (an earlier installation under `C:\Program Files`) is not touched: spark warns before a build or a flash with it ([ESP8266](../targets/esp8266.md#a-path-with-a-space)). **Later:** *Tools > Install Additional Targets...* opens only this page (no other
  page, nothing else is applied); the downloads, the progress and the failures are the same ([first steps](first-steps.md#the-setup-wizard)).
  For tests and mirrors the addresses and folders can be changed by the environment: `FIRE_TARGETS_MIRROR` (the base address of the downloads fire does itself),
  `FIRE_TARGETS_ESP8266_REPO`, `FIRE_TARGETS_ROOT`, `FIRE_TARGETS_USER_ROOT`, `FIRE_TARGETS_USER_ESP`, `FIRE_TARGETS_WORK`, `FIRE_TARGETS_GIT`, `FIRE_TARGETS_PYTHON`,
  `FIRE_TARGETS_EIM`.
- **The start** (the spark written in fire, `tools/spark`): `spark <file>` opens the file in the **small mode** (one document: spark's own title bar
  with the ☰ menu, the editor, output and runtime - no menus, strips or solution explorer). `spark <project | solution | folder>` starts in the **full
  mode** with its solution explorer and the welcome page. `spark` alone starts **small, without a document**, and shows the **welcome dialog** over it -
  modal, in a window of its own in the middle of the main window: a project or a solution chosen there (*New project*, *Open...*, a recent one) switches
  to the full mode; a file (*New script*, *New biscuit*, a recent file) or closing the dialog stays in the small mode (☰ > *Full Mode* switches by hand).
  The welcome dialog: a band on top that shows the material of the main window (Mica, acrylic; a colour of its own where there
  is none) with a line from a pool - one for the day (6 to 22), one for the night - and in front of it a small flame in the colours of spark's symbol, from which sparks fly, on the left *New project...* and tiles with only a symbol and a tooltip
  (script, circuit, Markdown, canvas - a new `.xmd` -, samples), on the right, in a section that scrolls, *Open...* and below it all recent solutions and files with
  the name and in a second line the path (a long one is shortened in the middle, the tooltip has all of it).
  **The ☰ menu** of the small mode: **New** is a sub-menu with everything *File > New* has - *Script...* (Ctrl+N), *Markdown*, *Raster Image*, *Circuit*, *Block Model*,
  *Mesh Model (CAD)*, *Data Model*, and *Project...* and *Solution...* (which switch to the full mode) -, **Open...** (Ctrl+O), *Build*, *Settings...*, *Full Mode*,
  **Help** as a sub-menu with the rows of the *Help* menu of the full mode (also those an extension adds: *Documentation*), *Exit*. **Open takes a project or a solution,
  too** (`.fireproj`, `.firesln`; the dialog lists them): it is opened as the project it is - the full mode with its Solution Explorer -, not as the text of the file. (In the full mode *File > Open...* **asks**: *Open Project*, *Open as Text* or *Cancel*; *Open Project or Solution...* opens the project without a question, *Open Project File* / *Open
  Solution File* of the Solution Explorer show the text without one. Of several files chosen at once the others open first, then each project file is asked for.)
  **The Markdown editor in the small mode**: the **view** (*Text*, *Text and Preview*, *Preview*, *Surface*) is the selector in the pill of the title bar; the
  **tools of the canvas** stay in the title bar, at its right, as symbols - *Select*, *Container*, *Rectangle*, *Ellipse*, *Arrow*, *Pen*, *Text*, *Connect* (the chosen one
  pressed), *Embed...*, *Fit* - beside *Back*, *Forward* and *Help*; the **tools one edits with** are in a **strip of the editor** below the tab: the heading level, bold,
  italic, strikethrough, code, the lists, the indentation, link, code block, rule, and - where the surface is shown - **Color**, **Fill** and *Delete*. The editor has no
  strip where there is nothing to edit with (the view *Preview*). In the full mode all of them are in the editor's strip, as before, the tools of the canvas as symbols there, too.
  **Color and Fill show the colour that is chosen**: *Color* is the outline of a rectangle drawn in the colour, *Fill* a rectangle filled with the filling (the colour
  of the text while it is *Default*); the arrow beside it opens the colours, the tooltip names the one chosen.
  At the first start (and after an update) the setup wizard comes first, then the welcome dialog (the box *Show at start* in it switches it off, `spark.welcomeDialog`; *Help > Welcome...* shows it again); *Tools > Install
  Additional Targets...* brings back its page of the old systems, ESP32 and ESP8266.
  The dialogs of spark that have a window of their own open in the middle of the main window (`StartupPosition.ParentCenter`,
  [windows](../ui/windows.md#where-a-window-opens); on Wayland the compositor places them).
- **Panels:** Output, Build log, Error list, Solution Explorer, Test Explorer ([testing](testing.md)), Todo ([notes](notes.md)), Devices
  ([devices](../devices/README.md)), Properties, Runtime. All of them dock, float or auto-hide; *View > Reset Layout* brings the start layout back
  (and docks the auto-hidden ones again). **Auto-hide:** the pin button in the caption of a docked panel (or *Auto hide* in the menu of its caption)
  hides the panel - with the others of its pane - to a strip at its edge, which shows their titles; pointing at a title slides the panel out over the
  editor, clicking it slides it out with the focus; it slides back when the pointer leaves it (pointed at) or the focus goes elsewhere (clicked). The pin
  button of the slid-out panel docks it again ([docking](../ui/docking.md#auto-hide)). Auto-hidden panels are part of the saved layout (`spark.layout`) and of
  the workspace.
- **Pinned documents:** the pin on a tab (shown while the pointer is over an unpinned tab, always on a pinned one), *Pin tab* in the context menu of the
  tab or *File > Pin / Unpin Document* pins a document: its tab goes to the front of its group, behind the other pinned ones, and stays there when tabs
  are dragged. *Close others* (context menu of a tab) and *Close all but pinned* (context menu; *File > Close All But Pinned*) leave pinned documents open. Whether a
  document is pinned is saved with the workspace.

## Closing a solution or a project closes its documents

The document tabs that **belong to a solution or project close with it**:

- *File > Close Solution / Project* closes every document whose file lies in the folder of the solution or of one of its projects, or is named by the file list of one
  of them - in every group, pinned ones too, whatever editor shows it (code, schematics, block and mesh models, markup, Markdown, project files as text) -, and the
  documents without a file that are about such a file (the changes of a file, *Generated Output*) and the read-only viewers of such a file.
- **Another solution or project in place of the open one** does the same, but what the new one has as well (a project of both solutions, by the files on the disk)
  stays open.
- ***Remove from Solution*** closes the documents of that project; a project that another one of the solution references is still part of it and keeps its documents. A
  file in a project inside the folder of another belongs to the innermost one. *Remove Folder from Solution* closes nothing: the projects in it stay in the solution.
- **Everything else stays**: files of no project of it, new documents that were never saved, packet traces.
- **Unsaved changes** are asked for first. One document: the question of a tab that closes (save, don't save, cancel). **Several: one dialog for all**, a row with a
  tick for each - *Save* saves the ticked ones and closes the others without saving, *Don't Save* saves none, *Cancel* closes nothing: the solution stays open (and the
  other one is not opened, the project not removed). Closing spark asks for all open documents in the same way.
- The arrangement is kept **before** the documents close: opened again, the solution has its documents back (next section).
- A solution (or a single project) whose **file is deleted** on the disk is closed too, without a question: its documents close, but one with unsaved changes
  stays open, and for one whose own file is gone as well spark asks as always. A file that another program only writes anew (deletes and makes again) is no
  deletion: spark looks a second time before it closes.
- Switching between the small and the full mode closes nothing. A program that runs or is debugged is not touched.

## The workspace is restored

When a solution or a project is closed (*File > Close Solution / Project*, another one opened, spark ends), spark keeps its **arrangement**; when it is opened
again, the arrangement comes back as far as it can:

- the open documents, group by group in the order of their tabs, which one each group shows and which group is active;
- whether a document is pinned; for a text editor its caret and the first line it shows;
- how the groups share the area (side by side or one above the other, and their sizes);
- the layout of the panels: docked at which edge, floating, auto-hidden or hidden (the same as `spark.layout`, but per workspace).

A file that is gone in the meantime is left out, with a line in the Output panel (`spark: <file> of the last session of this workspace is gone - it was
not opened.`); documents that are open already when a workspace is opened stay open. The welcome page gives way when documents came back. A workspace
that was never saved changes nothing.

**Where it is kept:** in spark's settings file (`settings.json` in spark's settings folder - `%APPDATA%\fire\spark` on Windows, else `$XDG_CONFIG_HOME/fire/spark`
or `~/.config/fire/spark`; `FIRE_SPARK_HOME` where set), the key `spark.workspaces`: an object by the full path of the `.firesln`/`.fireproj`, at most 20 workspaces (the one used last at the
end; the oldest go), like `spark.debugState` keeps the breakpoints and watches of a workspace. It is written when the workspace is left and when spark
ends; in between spark keeps it up to date in memory every few seconds. The small mode (one file) keeps no arrangement of its own; a workspace that is
left while the small mode is on keeps its documents, with the panels as the full mode had them.

## Process ownership

spark owns every process it starts, and none of them outlives it.

**What spark starts** (all through `Spark.Services.Job` or `ServeClient`, each with `ProcessOptions.Owned`): `forge serve` (the language), `forge plan` (the Solution Explorer),
`forge bytecode`/`build`/`publish`/`clean`/`pack` (Build, and the build before Run and Debug), the user's program in the VM (Run; in a console window `fire exec` and the program), the
debugged program (Debug, also remote and the flash tools of a board), `forge test` and the VMs it starts (Tests), `forge new`/`templates`/`targets`, `ember` (Package Manager), `git`
(the Git panel, Clone), the jobs of the extensions (`IForge.Run`, `Plan`), and the program of the markup designer (`forge run` of the design script, `HostView` with `Owned`). Not owned:
the file manager or terminal that *Show in file manager* opens (they belong to the desktop) and the short `Process.Run` lookups (`uname`, `vswhere`, `xdg-mime`).

**How spark knows what to end** - the processes record themselves ([process.md, Owned processes](../stdlib/process.md#owned-processes)): each owned start gets a report file
(`FIRE_PROCESS_REPORT`); every VM writes its pid and start time into it when it starts (so the VM that `forge run` or `forge test` started is known, though spark did not start it), and
the process library writes every process a fire program starts (the user's program's own children). Stop, Cancel and the end of spark use `Process.KillTree`: the recorded processes,
the innermost first, by pid (Windows `TerminateProcess` on a handle opened for the pid, POSIX `SIGKILL`), then the process spark started, by its handle. A recorded pid whose start time
differs (the system reused the pid) is not touched; nothing is ended by name or pattern. Chosen over "forge ends its child when told to" because it reaches every level (the program's
children too) without a protocol in each tool, and over a process group because Windows has none without a job object. The design view: a class that never returns is stopped with
forge and its VM (`HostView.EndedIds`, `F4SandboxTests.HangEndsTheVm`).

**When spark crashes or is killed** it cannot end anything - so the processes notice it themselves: an owned process gets `FIRE_OWNER_PID` (spark's pid), and forge and the VM
(also those started further down, they inherit it) wait for the end of that pid in a thread that blocks - Windows `OpenProcess` + `WaitForSingleObject`, Linux `pidfd_open` + `poll`,
macOS `kqueue` `NOTE_EXIT`, other POSIX `kill(pid, 0)` every 250 ms - and then end what the tree recorded (also processes that are no fire programs) and themselves (exit code 143). The
interpreter loop pays nothing; a program started outside spark has no variable and no thread (`native/base/fire_lifeline.h`, `tests/ide/lifeline-owner`). On Linux the VM of `forge run`
also ends with forge through `PR_SET_PDEATHSIG` (kept, not the only mechanism). No job object and no watcher process: the lifeline works on every system for the fire processes, and the
others of the tree are ended by the fire process that notices.

**Closing spark** (the window, *File > Exit*): when something the user started still runs - the program under Run or Debug, a build, the tests - spark asks (*Stop what is
running?*, `dialog.running.*`): **yes** ends it with everything it started and spark closes; **no** - spark stays open and it runs on. A build counts as started by the user (it is asked
for, then cancelled: forge ends its compilers, after 3 s it is killed). Spark's own background processes (`forge serve`, the plan, git, ember, the design view) end without a question.
At the very end `Process.KillOwned()` ends whatever owned process is still left (`F5CloseTests`).

Verified on Linux (the spark tests, `tests/ide/lifeline-owner`); the Windows and macOS branches are compiled (MinGW; macOS not compiled here), not run in this environment.

## Trace: where does the time of the start go

When spark stands still or starts slowly, switch the trace on: `FIRE_SPARK_TRACE=<file>` in the environment (`1`: the file `trace.log` in spark's settings folder - `%APPDATA%\fire\spark` on
Windows, `FIRE_SPARK_HOME` where set) or the option `--trace` / `--trace=<file>` (the option wins). The file is made anew at every start and every line is written at once, so what was
going on when spark hung is in it. Every line begins with the milliseconds since the start:

```
[    412 ms] the mode changes: full
[    418 ms] program #1 starts (job): C:\Program Files\fire\forge.exe native C:\Users\me\AppData\Local\Temp\spark-targets\probe.fire -t -   in ...
[  11600 ms] program #1 ended: exit code 2 after 11182 ms, 0 lines
[  11601 ms] targets of forge: 11188 ms  <-- on the thread of the window
```

What it records: the phases of the start (splash, workbench made, `Begin`, first cycle, the window runs) and of every change of the mode (`Full Mode`, a project opened); **every program
spark starts** - what (`job`, `serve`, `program`, `assistant`, `sync`: a short call that waits, such as `vswhere` or `uname`), its arguments and folder, its end with the exit code, the
time it took and the lines it wrote; every call that **waits on the thread of the window** and takes 20 ms or more (marked `<-- on the thread of the window` from 200 ms); the
clients that took 200 ms or more when they were pumped; and every gap of 200 ms or more in which the window ran no cycle at all (with what took long meanwhile and how many programs run). A
program that starts and ends again and again shows as a run of `program #n` lines, a program that never ends as a `starts` without an `ended`.

**The main loop.** The cycle of the window is cut into sections (services, polls, posted work, tools, panels, commands ...). Every 5 s the trace says how many cycles the window made, how long they
took in all and at the longest, how much time went on *outside* of the cycle (events, layout, drawing) and where the time of the cycle went (`section ... ms (longest ...)`); a cycle of 200 ms or
more is a line of its own with its long sections; `counted:` lists events that are counted by name, such as `window resized to 800x600 x1500` - a window that is resized again and again shows
there, and `a repaint was waiting at the start of the cycle x...` counts the cycles that start with something to repaint (a window that is repainted in every cycle without anybody touching it
is a full core). The time *outside* of the cycle is cut up: `outside of the cycle: events ...; poll (bindings, styles) ...; layout ...; drawing ...; rest (the window system, waiting for the frame,
sleeping) ...`; `repaints asked for by source (n in all):` names the elements that asked for a repaint most often in the period (their class and name, and what changed - `Invalidate`, a field
such as `Rows`, `Reveal`), and `state:` gives what grows with the time (the elements in the tree of the window, popups, frames painted, documents, rows of the panels, the memory of the
program). A window that stays busy with nobody touching it names its cause there. A **watchdog thread** (only with the trace on) looks every second whether the window still starts cycles and writes
`WATCHDOG: the window has started no cycle for 12 s - it is in section #5` when it does not - also when the window is stuck in a loop that never ends and cannot write a line itself (`section #5 = ...`
names the sections; *no section* means events, layout or drawing). The modal loop of a dialog (the welcome dialog, a message box) is no standstill: the trace says `a modal dialog loop begins` and
`... ended after n ms`, and neither the watchdog nor the gap nor the time of the cycle count what the dialog took. `folders enumerated:` counts what spark listed on the disk, by caller, with the number of calls, the entries seen and the time (an enumeration of 200 ms or more is a line of its own);
the line `summary:` at the end gives the totals. A start that is slow because of what is on the disk (a large SDK in `Toolchains`, a project in a big folder) shows there - the lookups of
ESP-IDF and ESP8266_RTOS_SDK list one level of folders per pattern (`esp/*/esp-idf`), never the folders of the SDK.

**The window and its frames.** For a window that stays stale after a size change (the picture of the last size stays, events still arrive) the trace has these lines. `window: small|full mode,
interface WxH at <scaling>, framebuffer WxH, window WxH (normal|maximized|minimized|full screen), resizable yes|no, limits MinWxMinH - MaxWxMaxH, desktop scale S, frames by
pixels|directcomposition|..., auto resize <mode>` is written when any of it changes (at most one line in 250 ms; the last state follows at the next report). When the interface has not followed
its framebuffer, the window is smaller than its framebuffer or much bigger than it, the line ends in `- MISMATCH: ...` and says which. `the mode changes: ...` carries the same text `before it:`
and `after it:`. The 5 s report adds `window since the last report: cycles that painted +n; frames handed over +n; cycles that handed over nothing new +n; events +n` (what the window grew by,
not the totals): a window that is resized and shows nothing new has *frames handed over* at 0 while the cycles run. The counters `a repaint waited through a cycle that painted nothing` (something to
repaint at the start and still at the end of a cycle that painted nothing: the interface cannot paint) and `an exception in the interface (Root.OnFault)` count what stops the interface from painting;
the first ten exceptions are lines of their own, `the interface threw (#n, cycle c): <message>` - the first one is the cause: an interface that throws in every cycle (a private method called from another class, in a layout that only a window that is not maximized reaches) paints nothing any more and stays at its last frame while the events still arrive. `WindowSizeTests` runs the window at several sizes and fails on such an exception (`MainWindow.UiFaults`, `LastUiFault`). A `frames by` that changes from `directcomposition` to `pixels` says that the window fell back to the
plain display path (three frames in a row that could not be shown, or a lost device). `Window.PresentsShown`, `Window.PresentsUnchanged` and `Window.LastPresented()` are the counters behind it.

**What the panels show.** Every line of the *Output* panel, the *Build Log* and the status bar is also a line of the trace (`output: ...`, `build log: ...`, `status: ...`;
a cleared panel is `output: (cleared)`), so what scrolls away in the window - a run that fails again and again, a flash that loops - can be read afterwards. A line that comes again
right away is written once; `(the line above came n more times)` follows when another line comes (and every 1000 times while it goes on).

**At rest.** A window in which nothing happens does not run 60 cycles a second: after a second without an event, a repaint or work (a program, a build, forge serve with an open question, a
device, posted work, the MCP server, a document of an extension; a simulated device alone does not count) it waits up to 100 ms between two cycles (`Workbench.RestMs`, [UI.Root.IdleRest](../ui/windows.md#a-window-at-rest)); an event
ends the wait at once. The 5 s report of an idle spark then counts about 50 cycles, not 300.

Without the trace spark keeps one warning: a window that did not run its cycle for 5 s writes a line into the *Output* panel (how long, what took long, how to switch the trace on).

The Full Mode switch and the target box never wait for forge: the box shows the targets of this version at once, and `Spark.Services.TargetsReader` asks forge in the background (a first
call of forge installs the standard packages and waits for another forge that does - one installation at a time per store - which takes long on a new machine). `spark --play` knows the
steps `full-mode`, `drivers`, `idle <seconds>` and `frames <n>` for a headless run (`FIRE_DISPLAY=headless FIRE_SPARK_TRACE=trace.log spark --play steps.txt`); `idle` runs the
real cycle of the window (events, the interface up to date, the cycle of the workbench, the frame), so the trace of `full-mode` followed by `idle 30` shows what keeps a window busy at rest. `frames <n>` paints the whole window again n times and says how much the resident memory grew (bytes a frame): the test for a leak that comes with the frames (a native spark: `--stats` and `FIRE_STATS=classes` name the classes that pile up).

## Tests

*Test > Run All Tests* (Ctrl+R) runs the tests of the scope that *Scope: Solution*, *Scope: Project* and *Scope: Current File* in the *Test* menu set: *Solution* (the default: the open solution, else the open project or file), *Project* (the project of the
active document, else of the selected node, else the startup project; no project: the file) and *Current File* (in a project the classes of the file - found by `Spark.Services.TestScan` -
as `--filter`, else the file as a program of its own). *Run Tests of This File* sets that scope and runs; a file of a project without a test says so in the status bar. *Run Failed Tests*
runs the failed tests of the results again (`Class.Method` as `--filter`; the other results stay). The check mark of the menu and `Runner.TestScope` say which scope is set.

The **Test Explorer** panel (*View > Test Explorer*, at the bottom) lists the tests **before a run**: for every test file (`testing/`) of every project of the plan spark asks `forge serve` for the
`[Test]` methods (the request `tests`: nothing is built, no document has to be open; where forge serve does not run the lines of the file are read, `Spark.Services.TestDiscovery`,
`TestScan.TestsOf`). The tree is **project > class > test**, a class named as forge names it (`Spec.MathTests` for a class in a namespace), a test with the title of `[Test "title"]`. A symbol and a colour on
every row say its state: not run (pale flask), running (blue arrows), passed (green check), failed (red cross); a class and a project show the worst state of their tests and "(2 of 4 passed)". The
tests are found again when the plan is loaded, when a test file is saved, when the text of an open test file changes (after forge serve has analysed it) and with the strip button
*Find the tests*; a test file that is open and **not saved** is read from the editor, not from the disk (`TestDiscovery.TextOf`: its text goes with the request `tests`). A test with
`[Parameters]` gets **a row per set** below it once it ran (`adds(1, 2, 3)`, as forge names the case), each with its own state and message; the test row counts them ("adds (1 of 2 passed)") and
opens when a set failed. Two projects can have a class of the same name: every row has the state of **its own project** (a result knows its project from its file, or from the run forge names after
the project), and running one project alone keeps the results of the class in the other. The strip: *Run all* (the scope of the Test menu), *Run the selected class or test* (a
project node runs that project alone, a class or test node runs in its project with the class or `Class.Method` as `--filter`; the results of the others stay), *Run the failed tests*, *Debug*, *Stop*,
*Go to test*, *Find the tests*, open / close all classes. A double click or *Go to test* opens the file at the line of the method - also for a test that never ran. Without a project the tests of the active
script are listed (*View > Test Explorer* or *Find the tests*) and a run gives the results as before.

**Details.** Below the tree (when the panel is much wider than high, docked at the bottom: beside it) are the details of the selected row: for a test or a set its name, description, state, the whole
message of a failure, what it printed (*Output:*) and its file and line; for a class or project its counts and the failed tests. Next to the text is the **call stack** of the failure (the frames forge
test puts under the message, `Store.Find (main.fire:16)`): a double click on a frame opens its file at the line (the file next to the project or the test, or the test file of that name). A set of
`[Parameters]` runs with its test (forge runs all sets of a test): *Run* and *Go to test* on a set are those of its test.

## Live errors

While you type, spark checks the document in the background - nothing of it runs on the keystroke itself:

- **After a pause in typing** (0.4 s) the document is compiled with the other files of its project and the libraries it imports, on a thread of its
  own; a newer pause replaces a check that is still waiting, and cancels one that runs. Results arrive in order: an older result never replaces a
  newer one, and the errors of the final text always come. Until then the squiggles move with the text.
- **An error does not hide the others:** after a syntax error the check goes on with the next statement or member, and an unknown name does not stop the
  check of the types. What is missing at the end of a line is marked there, not in the line below. A build still stops at the first syntax error.
- **Hover and signature** of a method with overloads show one of them with `2/3` between two arrows: Up/Down, the mouse wheel over the box or a click on an arrow
  switch. The signature starts with the overload that fits the arguments; one that was chosen stays while the call is typed.
- **Indentation** while typing and pasting: [the editor](../ui/code.md#the-text), `AutoIndent`.
- **One analysis at a time:** the active document first, then the other open documents, then the checks of whole projects - a project is not
  checked while an analysis of a document is due or on its way.
- **A result of the text of a moment ago** (the analysis ran while you typed on) is shown where its text is now: its lines and columns are carried
  through the changes since. After the text was replaced as a whole (the server came again) such a result is dropped; the check of the new text
  follows.
- **The other files:** when the check finds that what the other files can see of the document changed (a declaration, a signature, a field, an
  `#import` - not the body of a function), the open documents that use it are checked again, and so are the projects that contain it, for the files
  that are not open. Closing a document checks its project again. Texts that did not change are not analysed twice, and the files on the disk are
  read once while they do not change.
- **The same findings as the build:** a document is analysed with the files of its project as the plan lists them - the script of each markup
  file (`.fxml`, `.biscuit`, ...) of the project and of its libraries, the symbols of the project's settings (`defines`) for `#if`, resources by
  their path - so a class of another file, of a window written as markup or of a project of the solution is known in the editor exactly where the
  build knows it. A file that changes on the disk (saved and closed, written by git or a tool) counts at once, and the server then analyses the
  open documents again by itself: their new diagnostics arrive without typing in them.
- **Where errors show:** a squiggle under the line (red for an error, amber for a warning; the mouse over it shows the message), a bar in the
  margin next to the line number, the *Error List* (every open document, the files of the solution that are not open, and what the last build
  reported beyond that; columns symbol (error, warning or message, in its colour; a click on the header sorts by it), file, line, column, code and message - the column stays empty where the position has none) and the count in the status bar (a click shows the list). An error in a library file is listed with that file.
  The context menu of a row has *Copy* (Ctrl+C) and *Copy all*: a problem is copied as the compilers write it, `<file>(<line>,<column>): error <code>: <message>`, one per line. The same
  two are in the context menus of the references, the matches of Find in Files, the threads, the call stack, the breakpoints, the exceptions, the profile, the extensions and the frames of a
  failed test; a node of the scope, of the watches and of the Test Explorer has *Copy*. *Output* and *Build Log* are text: their menu copies the selection or, with *Copy all*, everything.
  A finding is in the list **once**: what the analysis of the editor (`forge serve`: the full path of the file, a column) and the last build (the path as forge printed it, relative to
  the project) both report is one row - the same file (a relative path is the file of a full path that ends with it), line, code and message, and the same column where both have one
  (a column that is not known matches any). The richer one is shown, the one with the column and the full path, so a double click opens it. When the analysis no longer reports
  the finding (it was fixed in the editor), the row of the last build stays until the next build - as everything the last build reported beyond the analyses. `get_diagnostics` of the
  [MCP server](spark-mcp.md) reads the same list.
- **The files that are not open:** each project is checked with one request to `forge serve`, `checkProject` ([FORGE_SERVE.md](../spec/FORGE_SERVE.md)):
  the server makes the plan as the build does (a project of a solution through the solution, so its settings count) and checks every file, the open
  documents with their unsaved text (the request is sent to every server - there is no file-by-file fallback for one without `checkProject`). Problems of the plan (a
  reference to a program, a missing project) are listed under the project file. In a solution every project of it is checked, one after the
  other, by its name; the result of a project replaces what that project said before, the findings of the other projects stay. Closing a document
  starts the round again.
- **Generators:** the diagnostics of a generator ([generators](../spec/GENERATORS.md)) - the markup (`.fxml`), and the generators of packages (`.fsm`,
  ...) - are listed with the file and line of the generator's **input**, whether they come from the check of the project or from an `#include` in an
  open document; a double click opens that file at that line (an input of a package's generator opens in the plain text editor, not as a script). A
  generator that fails on a source makes a problem of the plan (`lights.fsm: line 3: ...`); spark turns it into the errors of that file and line.
- **Inactive `#if` branches:** the lines that `#if`/`#elif`/`#else` leave out are grey (and get no other colours). For a script built for the VM on this
  machine (no target, no defines of the project) the lines are what `forge serve` says (`inactive`, asked with every check, so they follow the
  typing); for another configuration (a native target, defines of the project) spark's own rule decides with the symbols of that configuration.

## The Solution Explorer (spark in fire)

The tree is made from the plan of forge (`forge plan --json`, [PLAN_JSON](../spec/PLAN_JSON.md)); every row has a symbol (`spark-icons.ttf`): the solution, a
project by its kind (program, library, tests), the **start project** in heavy letters with a rocket, folders (closed/open), files by their type (fire code,
`.fxml`, `.biscuit`, Markdown, JSON, pictures, data, text), the references of a project. The project files and the solution file are **no rows**: *Open
Project File* / *Open Solution File* in the context menu of the project and of the solution open them (other `.fireproj`/`.firesln` files, not part of the
open solution, stay normal files of their folder).

**A markup file and its code-behind.** `X.fxml.fire` (the code-behind of [`X.fxml`](../ui/markup.md), made with it by *Add view*) is **nested under the markup file**: the `.fxml` row has two children, *Designer* and
`X.fxml.fire`. A double click on the `.fxml` row opens the designer (and opens the row), the *Designer* row does the same, the code-behind row opens the code. A code-behind without its markup file stays a row of its folder.

**The pair is one thing for rename, move and delete.** *Rename* (F2) of an `.fxml` renames `X.fxml.fire` with it (`Y.fxml` and `Y.fxml.fire`), dragging an `.fxml` into
another folder moves both (an open document of either follows), and *Delete* (Del) of an `.fxml` that has a code-behind asks once with a text that names both files and
deletes both on *Yes* (with several selected nodes the count and the names include the code-behind). A name that is taken - the markup file's or the code-behind's - is
reported before anything moves (rename: the status line; drag: the question to replace), so a pair is never half renamed; if the second file cannot be moved after all, the first
goes back. The code-behind row itself is an ordinary file: renamed, moved or deleted alone it is just that file. **Copying** an `.fxml` (dragging with `Ctrl`, or dropping it from another program) always
copies `X.fxml.fire` with it, unchanged like a rename leaves it (the copy keeps the file name, so the class name in it still fits); a taken name of either file asks once, and when the code-behind
cannot be copied the copy of the markup file goes again. Copying the code-behind row alone copies only it.

**The order.** Below a project: *References* (the projects and packages it refers to), then the folders with a meaning of their own - `automation`, `native`, `notes`, `templates`, `testing`, then what forge writes: `out`, `pub` (and
`obj` with *Show All Files*) -, then the other folders, then the files, each by name. Below a solution: the same special folders of its own folder, then its solution folders and projects, then the other folders and the files.
The special folders have symbols of their own (a robot, code, a notebook, two sheets, a flask, a hammer, a package). Only folders right below a project or the solution are special, and only the folder that holds the notes is the notes
folder; deeper such a name is a folder like any other.

**What lies beside the projects.** Everything in the folder of a solution belongs to it: the solution row shows the other folders and files of that folder too (`LICENSE`,
`README.md`, `docs/`, `automation/`). They are made, renamed, moved, copied and deleted like the files of a project and have [build actions](projects.md#files-beside-the-projects-of-a-solution), which the
solution file keeps. A folder of a project is only the project's row, in its place; when a project lies in the folder of the solution itself, everything is in the project. Hidden are the names that are hidden in a
project (`bin`, `obj`, `.git`, `node_modules`, names with a dot but for `.gitignore`), and folders that a `.gitignore` names; the two switches below show them pale.

The folder may be a large one - a repository, a home folder, one that holds other solutions: only its top is read at first, **a folder below it when it opens**. Projects and solutions in it that do not belong to
the open solution are ordinary folders and files. *Expand All* reads folders until about 1,000 rows came; the filter looks at the first 20,000 files and folders, those nearer to the solution first, and the status bar
says when that was not all; of a folder with more than 5,000 files the tree shows the first ones and a row with the number of the others (a double click opens the folder in the file manager). A link that leads to a
folder it lies in is a row, and is not followed.

**What is pale** ([projects](projects.md#build-actions)): a file or folder that somebody left out - its [build action](#build-actions-in-the-explorer) is *Ignore* by an entry of the project
file, a pattern or the folder it is in. A picture or a text that forge does nothing with only because of its type looks like any other file. Of a pale folder only the files show that have an entry of their own.
A folder that a `.gitignore` (with *Sync .gitignore*) or `excludedDirectories` leaves out is **not in the tree**, and neither are `bin`, `obj`, `.git`, `node_modules` and dot folders.
*Show Excluded Folders* (a switch in the context menu, kept in the settings, off by default) shows the ones the project file or `.gitignore` excluded - pale,
with the symbol of an excluded folder, without their files. The exceptions are **`out`**, `pub` and `native/out`, the build output of the project ([projects](projects.md#which-folders-are-read)):
forge excludes it by itself, and the tree shows it always when the folder exists - pale, "Build output" behind the name, without its files, also with *Show All Files* - instead of hiding it; `out` and `pub` of the solution
are such a row below the solution. **A double click (or `Enter`) opens the folder in the file manager** of the system. The search in files passes over `out` and `pub` beside
a project or solution file as over `bin` and `obj`.

**The context menu** by node (an entry that cannot be used now is disabled, not hidden; shortcuts are shown where a command has one):

| Node | Entries |
| --- | --- |
| Solution | *Build Solution* (`Ctrl+Shift+B`), *Rebuild Solution*, *Clean Solution*; *Add* > *New Project...*, *Existing Project...*, *Add new file...*, *Import existing...*, *Add markdown...*; *Add folder...*; *Set Startup Project* > the projects; *Open Solution File*, *Open Folder in File Manager*, *Properties...* (the name, the file and the start project of the solution); *Show Excluded Folders*, *Refresh* |
| Project | *Build*, *Rebuild*, *Clean*, *Build Options...* (the project's settings on the Build page); *Start* (`F5`), *Start Without Debugging* (`Ctrl+F5`); *Set as Startup Project*; *Add* >, then *Add folder...*; *Add Reference...*; *Remove from Solution*; *Open Project File*, *Open Folder in File Manager*, *Properties...*; *Show Excluded Folders*, *Refresh* |
| Folder | *Add* >, *Add folder...*; [*Build Action*](#build-actions-in-the-explorer) >, *Exclude from Project*; *Rename...* (F2), *Rename Namespace...* (only when the namespace of the folder is clear, else off with the reason), *Delete* (Del); *Copy Path*, *Open Folder in File Manager*, *Properties* |
| Folder or file beside the projects | as below a project, without *Exclude from Project*; *Build Action* has no *Build* and no *Native* (nothing is compiled there) |
| Excluded folder | *Build Action* >, *Remove Exclusion* (only an exact entry of the project file; a pattern or a `.gitignore` line is not undone here) |
| File | *Open*, *Open With...*, *Build Action* >, *Split into Class Files...*, *Move to Namespace...* and *Rename Class...* (code files with a class, see Rename and move), *Rename...* (F2), *Delete* (Del), *Copy Path*, *Open Containing Folder*, *Properties* (the Properties panel) |

An entry with **"..."** asks for something in a dialog before anything happens, one with an **arrow** opens a submenu, every other one acts at once
(*Delete* asks only whether you mean it).

**Selecting several, dragging.** The tree takes several nodes: `Ctrl+click` adds or removes one, `Shift+click` takes the rows from the last clicked one,
`Shift+Up/Down/Home/End` extend the selection, `Ctrl+A` (*Edit > Select All* while the tree has the focus) takes every visible row; a folder that is closed
takes the rows in it out of the selection again, and a new plan (a file changed on the disk) keeps the selection. A right click on a selected row keeps the
selection (the menu is about the row under the mouse); on another row it selects that one alone. What the commands do then:

| Command | Works on |
| --- | --- |
| *Add* (*Add new file...*, *Import existing...*, *Add class/view/biscuit/simulation/markdown...*, *Add folder...*), *Add Reference...*, *Rename...*, *Open With...*, *Open Folder in File Manager*, *Open Containing Folder*, *Build*, *Start*, ... | only the row under the mouse (the one that was right-clicked) |
| *Delete* (`Del`) | all selected files and folders, one question for all ("Delete 3 items (a.fire, b.fire, c)? ..."); disabled when a project, the solution or a reference is selected too; a file inside a selected folder is no extra item |
| *Build Action*, *Exclude from Project*, *Remove Exclusion* | everything selected that the entry fits (the project file of each changes, the plan is read once) |
| *Copy Path* | the paths of all selected rows, one per line |
| *Open* / `Enter` | all selected files |

**Drag and drop in the tree.** Files and folders (one or all selected ones) are dragged onto a **folder, a project or the solution** (then into its folder): they are **moved** (a document that is open
follows - also one inside a moved folder - and so do the `buildActions`, `excludedDirectories`, `entry` and references of the project files, as with *Rename*);
with `Ctrl` held at the drop they are **copied** (a folder with all that is in it). The target row is framed while a drop would work, the cursor says no where it
would not: not onto a file, not onto the build output, not into the folder itself or below it, not into the folder they are in. Projects, the solution and project or
solution files cannot be dragged (a selection that has one is not dragged). When a file or folder of that name is in the target already, one question asks for
all of it - *No* leaves everything as it was, *Yes* replaces what is there (nothing is overwritten silently). Files dragged in from the file manager are copied the same way.

**Open Folder in File Manager** / **Open Containing Folder** show the folder in the file manager of the system - and with *Open Containing Folder* the file
marked: Windows `explorer <folder>` (backslashes: `explorer` opens its default folder for a path with `/`) and `explorer /select, <file>`; macOS `open <folder>` and
`open -R <file>`; Linux `xdg-open <folder>`, a file through the D-Bus call `org.freedesktop.FileManager1.ShowItems` (when `dbus-send` is there and a file manager answers it)
and else `xdg-open <its folder>`. The command lines are `Spark.Services.FileManager` (a function per platform, tested).

*Add* (project and folder): *Add new file...* (the template dialog), *Import existing...* (a file of the disk is copied into the folder; asks before it replaces
one), - *Add class*, *Add view* and *Add window* (fxml) - *Add biscuit*, *Add simulation* ([The simulation](#the-simulation); at a project into its folder `automation/`) - *Add markdown*; the files come from the templates of forge (`Code/Fire Class`, `Code/FXML View`,
`Code/Circuit`, `Code/Markdown`, `Code/FXML Window`) with the name asked, so whatever a template fills in is there. *Add folder* follows below the submenu.

The **Project menu** does the same on the project of the command: the project of the selected node of the Solution Explorer (a project or what it
holds), else the project of the active document, else the startup project. *Add New > Fire Class / FXML Window / FXML View / Markdown Document...* ask the name and make the
file from the template in the folder of the selected node (when it is in that project), else in the project's folder; *Script...* and *Other File...* open the template dialog there.
*Add Existing File...* copies a file into that folder (a project that lists its `files` gets the copy added to the list), *Add New > Raster Image...* asks name, size (1 to 4096 pixels
a side) and background (transparent, white, black) and writes a PNG that opens in the pixel editor, *Add Reference...* is the dialog of the
context menu (a library of the solution or a package), *Add Existing Project to Solution...* writes the project into the solution file and *Set as Startup Project* sets `startup`
(both only with a solution). Without a project or solution the status bar says that adding needs one.

*File > Templates* works on the templates that `forge templates` lists: *Open Template...* shows all of them (the project templates first) with their description and opens the files of the
chosen one as text - not as part of a project, so what `$name$` stands for is no error (a `.fire` file of a template has no program language). A template of the installation or of a package asks first:
*Copy and Open*, *Open Here* or cancel. *Copy Template to My Templates...* copies the template folder to `~/spark/templates/Code/<title>` (or `Project/`), sets its title to `<title> (copy)`, refuses
when the folder is there, and opens the copy; *Open My Templates Folder* makes `Code` and `Project` there and shows the folder in the file manager. The copy is one of the user's templates: forge lists it
with the others from then on (services: `Spark.Services.UserTemplates`).

### Build actions in the explorer

*Build Action* in the context menu of a file or folder says what forge does with it ([the five actions](projects.md#build-actions)): *Build*, *Asset*, *Ignore*, *Automation*, *Native*, or
*Like the Folder* - no entry of its own. What the type of the file cannot be is off (a picture is never *Build*). *Always Copy* copies an asset with every build. With several rows selected all of them
get the action; one that cannot have it stays as it is. spark writes `buildActions` of the project file - of the solution file for what lies beside the projects -, and only what differs: a file that gets the action it has from its folder gets
no entry (with a pattern in `buildActions` or in `exclude` it does: only forge knows what the patterns say). Entries are sorted in by their path; comments and order of the file stay.

The **Properties panel** shows the action of the selected row and where it comes from ("Asset - from the folder data/") and changes it there. It follows the selection while the tree has the focus.
A `.rc` that another one includes says so behind its name ("included by app.rc"): it is not linked on its own.

**Entries go with their files.** A file or folder that is renamed or moved in spark takes its own entry and those of what is in it along, also into another project and from a project beside it or back (*Build* and *Native* do not go into the solution file); a copy gets copies of them; what is
deleted in spark takes them with it. Everything without an entry follows the folder it is in now. When a file was moved outside of spark, its entry names nothing: the *Error List* has a message for it, and the
context menu of that row has *Delete Entry* and - when exactly one file of the project without an entry has the same name - *Transfer to ...*. forge does not change the project file by itself.

*Exclude from Project* on a folder writes `"assets/": "ignore"` and, with `syncGitignore` (default on), the line `/App/assets/` below `# spark: excluded from App.fireproj` into the `.gitignore` nearest to the
project. *Remove Exclusion* and every other build action take both out again - only spark's own line (one somebody else wrote stays; spark says so). *Remove Exclusion* also takes out an exact entry in
`excludedDirectories`, which earlier versions wrote. The plan is read again at once, the tree is made anew with its selection and open folders.

**Changes on the disk** are seen without a command: a file or folder that comes, goes or is renamed, a project file, a `.gitignore` (calmed down: the plan
is read once, 300 ms after the last change - also for a Git branch change with many files). One recursive watcher on the folder of the solution (and one for a project folder outside it) does it, with a
skip list (`WatchPlan`, `IO.FileWatcher.Skip`): the folders the plan excludes, the folders it does not know (hidden ones) and `bin`, `obj`, `.git`, `node_modules` at any depth are not
listed, watched or told - a folder with a hundred thousand files costs nothing. The folders beside the projects that were opened in the tree have a second watcher, those that were not are skipped.

### Build and publish scripts in spark

[Scripts](automation.md) under `automation/` run with the builds of spark. When one wants more than its frame allows, or before the first start of a project whose publisher is not known, spark asks
([In spark](automation.md#in-spark)); *Tools > Options > Trust* shows what you have said. *Debug Script* in the menu of `build.fire` or `publish.fire` runs the build with that script
[under the debugger](automation.md#debugging-a-script). While a script is the active document, Start and Build mean its project.

## The tool bar of the solution explorer

Right-click a file or folder for its [*Build Action*](#build-actions-in-the-explorer), a folder for *Exclude from Project* or *Remove Exclusion*, also for several selected at once.

Above the tree of the Solution Explorer ([projects](projects.md)) a row of buttons (each one explains itself in its tooltip) and a filter box:

| Button | What it does |
| --- | --- |
| *New file from a template* | the dialog *New File* with the templates for code, for the selected folder - for a selected file, project or solution its folder; with nothing selected the folder of the startup project |
| *New folder* | asks for a name and makes the folder in the same place; on the solution row or on a folder of the solution it makes a **folder of the solution** (see below) |
| *Collapse All* | closes every project and folder; the solution stays open (a single project without a solution too: its folders close), the selection moves up to the row that can still be seen |
| *Expand All* | opens every project and folder (beside the projects up to about 1,000 rows of folders that were not read yet) |
| *Track Active Document* | a switch: selects the file of the active document, as *Sync with Active Document* does, whenever another document becomes active (and at once when it is switched on); a document that is no file of the solution leaves the selection alone, without a word in the status bar; a file that is not in the tree yet (just made) is selected by the next tree |
| *Properties* | for a project - or a folder, the references or a reference of it - the dialog of its properties; for the solution or a folder of the solution what *Properties* of the solution's menu opens (its name, its file and its start project); for a file, or with nothing selected, the *Properties* panel is brought to the front |
| *Show All Files* | a switch: also shows what the projects leave out - `bin`, `obj`, `node_modules`, files and folders whose name starts with a dot, the folders a project excludes (`excludedDirectories`, a `.gitignore`; "excluded" / "ignored by .gitignore" behind them) with what is in them - pale (`.git` and the build output only as a folder); their context menu opens, shows and deletes them, and takes an exclusion back |
| *Read the solution again* | reads the folders of all projects again from the disk (a file added or deleted outside spark) |
| *Sync with Active Document* | selects the file of the active document in the tree: its folders open and the tree scrolls to it (a filter that hides it is cleared); the status bar says so when the document is no file of the solution |
| *Rename* | renames the selected file or folder (as F2 in the tree); nothing for another row |
| *Delete* | deletes the selected files and folders after one question (as Del in the tree); nothing when a project, the solution or a reference is selected too |

The two switches, *Show All Files* and *Track Active Document*, are kept in spark's settings and shown pressed while they are on.

The bar is a tool strip: in a **narrow panel** the buttons that do not fit are rows of the menu behind the small arrow at its right end, with their
names and symbols (the row of a switch that is on has a filled background, as its button). At the first width of the panel the first seven buttons fit;
*Read the solution again*, *Sync with Active Document*, *Rename* and *Delete* are in the menu until the panel is made wider. (The menu of every tool strip
works this way.)

**Folders of the solution.** *New folder* on the solution row or on a folder of the solution (the button, or *Add folder* in their context menus)
makes the folder on the disk and writes it into the `folders` of the solution file, relative to it ([projects](projects.md)). Such a folder is a
row below the solution, before the projects (by name); a project lies in the row of the folder above its own - `libs/Lib/Lib.fireproj` under
`libs` - also when the solution file does not list that folder. The name is checked (no path characters, not a folder the solution already
shows), and the folder has to be inside the folder of the solution. The context menu of such a folder: *Add* (*New Project...*, *Existing
Project...*, *Add new file...*, *Import existing...*, *Add markdown...*), *Add folder*, *Open Folder in File Manager*, *Remove Folder from Solution* (takes it out of `folders`; the folder and what is in it
stay on the disk, and it is a row among the other folders beside the projects then), *Refresh*. Its files and other folders are shown below its projects.

The **filter box** shows only the rows whose name contains the text - without regard to case, several words must all occur (`main fire` finds
`main.fire`) - and the folders they are in, opened; below a matching folder everything stays (closed as it was). `Enter` or `Down` goes into the tree on
the first match, `Esc` (also in the tree) or the cross empties the box, and the tree folds back to how it was before the filter, with the selected row in
sight. While the filter is on, the tree is built again as always (a new file that matches shows up).

## Notes, todo list and samples (spark in fire)

([notes](notes.md), [templates](templates.md#samples-help--samples))

- **Solution Explorer:** every project has a row **notes** (the folder `notes/`, or the `"notes"` setting) and the solution one before its projects: pale while the folder does
  not exist. A double click (or *Enter*) makes the folder and `notes/overview.xmd` and opens it; the menu of the row has *Open Overview* and *Todo List* (and *Refresh*). The
  notes folder, `todo.md` and `.xmd` files have symbols of their own.
- **Project > Todo List** and **View > Todo** show the **Todo** window (docked with Properties, hidden at first): the list of the active project (it follows the
  active document). The box at the top chooses *Active project*, the solution or a project by name; a project chosen there - or by *Todo List* of a notes row - stays until
  *Active project* is chosen again (*Project > Todo List* does that). A click on the box of a task moves it on; a double click or **F2** edits the text in place; the tool bar
  and the context menu set *Blocked*, delete, open `todo.md` and so on; the box at the bottom adds a task (to the group of the selected one).
- **Project > Overview** opens the canvas `notes/overview.xmd` of the project (made when it is not there) in the view *Surface* of the **Markdown editor**: every Markdown
  document has the views *Text*, *Text and Preview*, *Preview* and *Surface*; the tools of a canvas (*Select, Container, Rect, Ellipse, Arrow, Pen, Text, Connect*, *Embed...*, *Color*, *Fill*, *Delete*, *Fit*)
  are in its tool bar (shown only where they work). Text is edited in place by a double click, with the format buttons of the Markdown editor - a new container (the
  *Container* tool) opens its text at once; while a text is edited, what lies in its container (or, for the text of the overview, the whole surface) shows at half opacity.
  Containers show their text as Markdown and `src=` documents as page, picture or link; a `src=` that is another canvas (`.xmd`) shows that canvas as a surface of its own,
  read only (a double click opens it; a file that is already on the way - the canvas itself, or one it is shown in - is shown by its name). A click on the box of a task
  (`[ ]`, `[/]`, `[#]`, `[x]`) in the text of a container or of the overview moves it on like the Todo window (open, in progress, done, open; blocked becomes open) - one
  undo step that changes only that line, also in the view *Preview*. A click on the box of a task of a **todo list that a container shows with `src=*.md`** writes **that
  file** the same way (only the mark of its line; the canvas itself does not change and has nothing to save): a document of the file that is open follows at once, one
  with unsaved changes is in the way (the status bar says so - save it first), and a file that changed meanwhile is read again instead of written. **Undo and
  Redo** (`Ctrl+Z`, `Ctrl+Y`) in the canvas take such a tick back in that file and set it again, in order with the steps of the canvas: again only the line of the task changes, also when it
  moved to another line; when the task is no longer as the canvas left it, nothing is changed, the status bar says so and the step is dropped; while a document of the file has
  unsaved changes nothing is changed either, and the step stays for later. The first tool in a plain `.md` asks whether the document becomes a canvas and renames it to `.xmd` (an unsaved one
  is made a canvas in memory; *Save As* then suggests `.xmd`).
- **Help > The fire Language** opens the reference of the language (`docs/language/README.md`, found like the docs of *Documentation*: `FIRE_DOCS`, else `docs/` next to spark or above it) in the Markdown preview; **View > Toggle Markdown / Design Preview** (`Ctrl+Shift+V`) switches the Markdown tab between text and preview (in a canvas it ends the editing of a container first; in the view *Surface* without an open text it does nothing); in the markup editor it switches its design view the same way. It is the editor command `togglePreview` of `IEditor.Edit`. **Help > First Steps** (`F1`) opens [first-steps.md](first-steps.md) the same way, **Help > Documentation** (`Ctrl+F1`, the command `markdown.help` of `spark.markdown`) `docs/README.md`, the start page of the documentation (no menu bar in the small mode: spark takes both keys itself).
- **Help > Samples...** (also a tile of the welcome dialog): the sample projects as tiles by category, a folder for the copy, *Copy* and *Open*.
- **Tools > Package Manager...**: a dialog with a search text (a part of a name or description; empty: everything; `github:owner/repo[@ref]`: a package straight from GitHub) and a table of what
  the sources offer next to the installed version (and the installed packages no source offers, e.g. from a file). *Install* (*Update* when another version is installed), *Remove* (the first press changes the
  button to "Remove x? Press again", the second removes - one dialog at a time, so no question window) and *From file...* (`.fpk`) run `ember install` / `ember remove`; the table fills again when ember is done and
  a failure shows ember's message under the table. Nothing waits for ember: `Spark.Services.EmberClient` is a job that the window pumps. The program is found as `Tools.Ember` finds it (`FIRE_EMBER`, next to
  forge, PATH); the store is the one of the settings (`FIRE_PACKAGES`). After a change the open scripts are checked again.
- **Tools > MCP Server (for AI Tools)** switches spark's **MCP server** on and off ([spark-mcp.md](spark-mcp.md)): its tools, resources and events and the connection file
  (`spark-mcp.json` in the folder `fire` of the application data, the URL on `127.0.0.1` and a token), which AI tools and the assistant use. The row is kept
  (`spark.mcpServer`: the server starts with spark); *Tools > Options > AI Tools* sets it and the port (`spark.mcpPort`, 0: a free one). The server never blocks the window: it is
  `Mcp.HttpHost`, a job the window pumps like the others, and `check` answers when the build has ended. The status bar says where it listens or why it could not start.
- **Tools > Assistant** is a submenu: *Enabled* (checkable, below), the **character** - the row is named after the one chosen (*Sparky*), its submenu has Sparky,
  Flint and Wick as a choice of one -, *Model* (the models of the catalog of `ai.models` whose files are in the models folder, `FIRE_MODELS`, as a choice of one - the
  one `assistant.json` names, else the one the assistant takes, the first that is there; none: a disabled "(no model installed)" - and *Download Models...*, the page of
  the assistant of the Setup Wizard) and *Settings...* (*Tools > Options* at the page *AI Tools*). The character and the model go into `assistant.json` (what else it holds
  stays); a running assistant hears them at once (the MCP event `{"event": "settings", "character": ..., "model": ..., "apply": ...}`: it changes its character at
  once). Another **model** while the assistant runs is asked first (`ModelWhenDialog`): *After the next answer* (`"apply": "answer"`: at once when it is idle,
  else when its answer is through), *With the next session* (`"apply": "session"`: when it begins a new or another session, or at its next start) or *Cancel*
  (nothing changes); the page of the assistant of the first start asks the same when it closes ([assistant](../ai/assistant.md)). One that does not run reads
  the file at its start. The submenus are filled when they open (`UI.MenuItem.OnOpen`), so a model that
  came with a download or a character chosen in the assistant's own menu shows. **Tools > Assistant > Enabled** switches the **assistant** on and off ([assistant](../ai/assistant.md)): the program `Assistant/assistant.fire`
  next to spark (the package `assistant`; a checkout: `tools/assistant/assistant.fire`) as a process of its own that talks to spark over the MCP server - which runs
  while the assistant is on, whatever *MCP Server* says. The row is kept (`spark.assistant`: it starts with spark; also *Tools > Options > AI Tools* and the page of the
  assistant of the first start, which writes the character and the model into `assistant.json` - the catalog of `ai.models` there, with what fits this machine; *Finish*
  downloads the chosen model and builds the assistant, see "First start" in [assistant](../ai/assistant.md)). Where a C compiler is found spark builds it natively first (`forge build
  --engine native` into `assistant-native/` beside its settings, a job of spark at the side; GCC with `-O0 -w`, else Clang or MSVC) and starts the binary when the build is
  done; from then on the binary starts at once, built again only when the script, the packages it uses or forge changed (the key in `assistant.key`). Without a compiler,
  or when the build failed (remembered for its key in `assistant.failed`; the Output shows forge's messages), it runs with `forge run` in the VM; `FIRE_ASSISTANT_ENGINE=vm`
  keeps it there. **One assistant for all sparks**: the spark that starts it writes its id into `assistant.pid`; another spark finds it running and starts none (the
  assistant finds every spark by its connection file). It is not an owned process of that spark (it would end with it): it ends by itself when the last spark has gone
  (its "closing", its file removed, or it no longer answers), and a spark that closes ends the process it started only when no other spark is open. **Ctrl+^** (the key
  left of 1: `^`, `` ` `` or `²`) pokes it: the MCP event `{"event": "poke"}` - it opens its question line for this spark; when it is off the status bar says how to switch
  it on. A poke before the assistant has connected to this spark waits until it has (at most two minutes).
- **Git > Clone Repository...**: a dialog with the address of the repository and the folder that gets it (the last choice, else the home folder); the clone goes into a folder of its own in it (named after the
  address), a target that is not empty is refused. It runs the `git` of the system (`git clone --progress`, no prompts: only what git finds itself - credential helper, SSH agent) as a job that the window pumps
  (`Spark.Services.GitClone`); then the Explorer opens the first `.firesln`, else the first `.fireproj`, else the folder. Progress and a failure show in the status bar and in the Output panel.
- **View > Git** (and *Git > Show Git Panel*) shows the **Git** panel (docked left with the Solution Explorer, hidden at first) for the repository of the open solution or project (else of the active file).
  Everything runs through the `git` of the system as a job that the window pumps - the same rule as *Clone*: `GIT_TERMINAL_PROMPT=0`, no credential prompt of spark: only what git finds itself (a
  credential helper, an SSH agent); when git asks for credentials the notice says what to set up. The panel shows the branch with how far it is from the server ("2 to push, 1 to pull"), the box for
  the message with *Commit* (what is staged; with nothing staged it asks whether all changes go in, new files too) and *Commit & Push*, and four lists: **Staged Changes**, **Changes**, **Untracked**
  and **Stashes**, with the letter and colour of each row (M, A, D, R, U, `!` for a conflict). The tool bar: Fetch, Pull, Push, Refresh | Stage, Unstage, Discard | Branches, Stash, History; the context
  menu of a row: Open, Show Changes, Stage / Unstage, Discard Changes (asks first; a new file is deleted), Add to .gitignore (a new file), and for a stash Apply, Apply and Remove, Drop. A double click or
  *Enter* shows the changes of the file as a read-only document with a `.diff` title (green / red lines, headings of the hunks). *Git > Branches...* lists the local branches and those of the servers
  (switch - a server's branch gets a local one that follows it; create at the commit you are on; delete, which asks again at the button and says why an unmerged branch stays); *Git > History...* and
  *History of This File...* list the commits (newest first) with what the selected one changed; *Server Address...* sets `origin`; *Create Repository...* runs `git init` with a `.gitignore` for what a
  build writes. Unsaved documents are saved before a commit, a discard or a switch; after a pull, a switch, a discard or a stash the Explorer reads the project again. The state is read again after
  every command, after a save and now and then while the panel is shown. The service layer is `Spark.Services.IGit` with the backend `GitCli` (`72_git.fire`): the panel only knows the interface and
  `GitResult`, so another backend (libgit2) can replace the CLI later.
  Around the panel ([git](git.md#spark-in-fire)): the buttons of a row (the pointer on a file: **+** stage, back arrow unstage, curved arrow discard), **Ctrl+Enter** in the message commits, a commit that fails for want
  of a name opens the **Commit Identity** dialog (also *Git > Commit Identity...*; `git config`, for the repository or `--global`), the **Explorer** shows a coloured letter behind a changed file and a `*` on the
  folders that hold changes (*Git > File States in the Explorer*, one `git status` for all rows), the **status bar** shows `git: main  2 to push, 1 to pull  3 changed` (a click opens the Repository view), and
  **Git > Repository** opens the **Repository view** (a window of its own; its tool strip has symbols for *Fetch*, *Pull*, *Push*, *Stash...* and *Refresh* - a text beside the symbol only at *Fetch* and *Stash...*, a tooltip at each - and the filters): the commits of all branches as a graph with lanes, the branches, servers' branches, tags and stashes, the files and changes of a commit, filters by text, author and
  path, and in the context menus *Check out*, *New branch / tag here*, *Cherry-pick*, *Revert*, *Merge*, *Rebase*, *Reset* (soft, mixed, hard: the question names the commits and the changes that are lost), delete,
  *Push tag*, the stashes; a merge, rebase, cherry-pick or revert that stops shows a banner with *Continue*, *Skip* and *Abort*. Staging single lines is not built (the owner, 22.12.2026: not needed for now).
- **Help > About spark...**: the picture, the version (`Spark.Services.AboutInfo.Version`, the `MyAppVersion` of `setup-fire.iss`; a test keeps them the same), the copyright and the system, the works spark
  is built with (libschrift, the Oldschool PC Font Pack, Material Design Icons, Raven, Falstad: authors, license, address) and the license texts (`tools/spark/app/Assets/licenses`); *Copy Info* puts version and system on the clipboard.

## Devices (spark in fire)

The **Devices** panel (*View > Devices*, on the right next to *Runtime*) and the **Devices** menu work on the devices of spark: the serial ports of this machine,
the devices of the drivers of the installed packages (see *The drivers of packages* below) and, when *Devices > Show Simulated Loopback Device* is on, the simulated
echo device `loopback:echo` ([devices](../devices/README.md)). They are spark's devices: a device
spark connected stays connected after a program ran, and the programs spark runs use the same ones (see *The device host* below). The work is done by
`DeviceService` of `spark.services` (`58_devices.fire`); the panel is `Devices.fire`.

- **The list:** the drivers as headings (*Serial (serial)*, *Simulation (loopback)*, *GPIO (gpio)*, ...), under each its devices in the order they were found: a round mark
  of the state (green: connected, the accent colour: available, red: unavailable, an empty ring: not checked yet), the name, the description, the state, and a star for the
  default device. The tooltip of a device names its identifier and state. When there is none: *No devices - Search for Devices finds them.*
- **The second line of a simulated device** (the loopback device, a device whose name ends with `sim` - `gpio:sim`, `usb:sim`): its state, live -
  *No Messages* until something went to it or came from it; then the **last message**, with the marks of the terminal for its direction (`>>` sent, `<<` received): as **text** when every
  byte is printable (32..126, tab, CR, LF; a line break at the end is left out, other line breaks and the tab are shown as spaces), otherwise **every byte in hex**
  (`00 01 7F FF 41 0A`); cut with `…` at the edge of the panel, the tooltip has the whole message and its length. A **GPIO port** shows the levels of its pins instead:
  a box per pin, side by side without a gap, **every box 8 wide** (12 high) - 8 so that a box is a whole number of pixels at every scale of the user interface that is a multiple of 1/8
  (100 %, 125 %, 150 %, 175 %, 200 %): every box is as wide as the next one. A box is **grey for 0** and **wine red for 1**, each in two shades that take turns with the number of the pin
  (an even pin the darker red `#9A1B33` or, for 0, the darker grey of a dark theme and the lighter one of a light theme; an odd pin `#C2334F` and the other grey), so two neighbours are
  told apart also when both are 1 or both are 0; on a chosen row the boxes stand on a plate in the colour of the list. The number of the pin stands before the first box,
  before every pin that does not follow the one before (a gap in the pins) and before every 8th box: `0 ▮▯▮▯ 8 ▮▯ 17 ▮`. The tooltip lists every pin with its
  level (`Pins (pin=level): 0=1, 1=0, 2=1, ...`). The second line belongs to its device: a click on it chooses the device, the arrow keys go past it. The panel is drawn
  anew when the devices changed, at most every 200 ms - a device that sends all the time does not redraw it in every cycle; a simulated GPIO port is read at most
  every 100 ms. **The simulated GPIO chip of a program spark runs** (`new Gpio.Pin(17)`, `Gpio.Board.DefaultChip()` - the chip `sim` where there is no board) shows here, too:
  the chip lives in the program, so the program tells spark the levels of its lines whenever one changed (see *The device host* below); they are the second line of
  `gpio:sim` - a device that stands in under *GPIO (gpio)* while the program runs when spark has no such device of its own, and goes when the program ended; when spark has
  one (the driver of the package `gpio`), it shows the program's levels while the program runs and its own again after. Every change is a packet of the packet trace
  (`#` and the levels as a number, `>>` when the program set a line, `<<` when something else did - `Gpio.Sim.Drive`, a circuit that runs alongside).
  A line with [software PWM](../devices/gpio.md#software-pwm) shows its duty behind its box (`17 ▮25%`, in the tooltip `17=25%`; the box is red unless the duty is 0): the program
  reports it when it changes, not every edge (packet `#131072 17=25%`).
  A **real device** has the second line only while spark connected it (*Connect*, the terminal): a device that is not connected is never read, so no
  hardware is polled that nobody uses; the same limits of 200 ms and 100 ms hold.
- **The strip:** *Search for Devices* (every driver looks again; every device is opened for a moment to see whether it can be - this runs on the thread of the window and
  takes a moment with many serial ports), *Connect*, *Disconnect*, *Check Availability*, *Open Packet Trace*, *Open Terminal*, and the **default device** as a selector
  (*(none)*, the devices, and the chosen one when it is not found now). The right-click menu of a device has the same and *Set as Default Device* / *Clear Default Device*,
  *Set as Default for this Project* / *Clear Project Default* and *Reload Package Drivers*; a double click opens the packet trace.
- **The menu *Devices*:** *Search for Devices*, *Connect*, *Disconnect*, *Set as Default Device*, *Clear Default Device*, *Set as Default for this Project*, *Clear Project
  Default*, *Open Packet Trace* act on the device chosen in the panel (without one the status bar says *Choose a device in the Devices panel first.* and the panel comes to
  the front); *Show Simulated Loopback Device* adds or removes `loopback:echo`; *Reload Package Drivers* loads the drivers of the installed packages again. What happened is said in the status bar (*1 device(s) found.*, *Connected: loopback:echo*, *Default device: loopback:echo*, ...).
- **The default device** is `Device.Default` of the programs spark runs. It is global: kept with spark's settings (`settings.json`: `devices.default`, and `devices.loopback`
  for the loopback device), for the user. A project or solution may **override** it: *Set as Default for this Project*
  makes the chosen device the default device while that project (solution) is open, *Clear Project Default* removes it again (*Open a project or a solution first.*
  without one). The default of a project is kept **in the project** - in the open `.fireproj` or `.firesln`, as
  `settings.defaultDevice` (like `settings.port` of a board; `""` means "no default device" for that project), written in place (comments, order and spaces stay) and only
  by *Set as Default for this Project*, *Clear Project Default* (which removes it, and an empty `settings` with it) and *Overwrite*; forge reads the key and ignores it. The star is on the default device that counts; its tooltip says whether it is the project's
  (*The default device of this project ... - it overrides the global one*) or the global one. When the default device is changed (strip, menu, context menu) while
  the project's counts, spark asks: **Overwrite** saves the new one as the project's; **Ignore** makes it the global default device and ignores the project's until the
  project (solution) is opened again (the tooltip says so: *the project's (...) is ignored until the project is opened again*); **Cancel** changes nothing.
- **The terminal** (*Open Terminal*) is a tool window that floats over spark, one per device: the state and *Connect* / *Disconnect*; what came and went in blocks per
  direction (`<<` received, `>>` sent) as **ASCII** (control bytes as `<0D>`) or as a **hex dump** (offset, 16 bytes, the characters); *Show sent*, *Follow*, *Clear*; below,
  the line to send - **ASCII** with `\r \n \t \xNN` and a line ending (none, LF, CR, CR+LF) or **Hex** (`48 65 6C`, `0x0D,0x0A`); Enter or *Send* sends (connecting the
  device first). A problem (not hex, not connected) is a line `! ...` in the terminal. Closed, it stops listening; opened again it is empty.
- **The packet trace** (*Open Packet Trace*) is a document *Packets <device>.fplog* (`:` becomes `_`) in the packet viewer of `spark.packets`: every packet of the device
  from then on - also those of a running program - as a line of the `.fplog` format. Its strip has **Record** (on: packets are added) and **Clear** besides the direction
  filter and *Copy*. The document is changed with every packet; *Save* writes it as a `.fplog` (the file dialog offers `.fplog`), which opens in the same viewer. Closing
  the document ends the trace; the same device again brings the open trace to the front.
- **The device host:** a program spark runs in the VM (*Run > Start*, F5 under the debugger, Ctrl+F5) gets `FIRE_DEVICE_HOST=tcp:127.0.0.1:PORT;token=T` and reaches
  spark's devices through it - the list, connect, read and write, `Device.Default` - with the protocol of `native/vm/vm_devhost.c`
  ([VM_C](../spec/VM_C.md)); the server is `DeviceHostServer` (`59_devicehost.fire`), started with the first run, listening on 127.0.0.1 only, and a connection that does
  not say the token first is closed. It answers in spark's cycle. Through the host a program sees the devices of the drivers it would have without it - the serial
  ports and `loopback:echo` -, not the devices of the driver agent (those stay spark's). So a program behaves the same with and without the host: every program spark
  starts - in the VM, native, under the debugger - also gets `FIRE_DEVICES` (the drivers: `serial,loopback` as far as spark has them) and `FIRE_DEFAULT_DEVICE`
  (the default device that counts, the project's or the global one); a program built **native**, or run without host, opens these devices itself and
  `Device.Default` is the same device.
  The other direction are **reports**: what happens on a device that lives in the program itself - the lines of its simulated GPIO chip, the packets of its own GPIO, I2C, SPI
  and USB devices (`DeviceHost.Report`, [devices](../devices/README.md#the-host)) - goes to spark as a write to the reserved handle -2 (identifier, direction, data); the
  program does not wait for the answer. spark puts it into the packet trace under the identifier the program names and into the second line of that device
  (`DeviceService.Report`); a device spark does not have stands in while the program runs (`ReportedDevice`: it shows, it cannot be connected). Only a program in the VM has
  the host: the simulated chip of a **native** program is not shown.
- **The drivers of packages**: a library lists its drivers in its project (`"drivers": [ "UsbDriver" ]`; in the
  package `drivers` of the import in `package.json`). spark loads the drivers of the installed packages when it starts and with *Devices > Reload Package Drivers*: it
  writes a small program, the **driver agent** (`58_packagedrivers.fire`), that imports the packages and adds each driver to its `DeviceManager`, builds it with forge and
  runs it in the VM; spark talks to it over its standard input and output (list, refresh, connect, disconnect, check, write; what a connected device sends comes back
  by itself). Its drivers and devices then stand in the panel like the others - connect, terminal, packet trace, default device. A driver that cannot be made (a
  class that is not there, a constructor that throws, a package that does not compile) is left out: the agent is built again without it, the reason is a line in the
  Output panel, and the status bar says *Device drivers of the packages: gpio, i2c, ... - 1 driver(s) could not be made (see the Output panel)*. Only installed
  packages are loaded, not the libraries of the open solution. The agent holds a device it opened: it is busy for a program at the same time.
- **Not checked yet:** serial ports and real devices of packages on real hardware; Windows and macOS use the natives of `devices` (`_WIN32` and POSIX branches).

## The markup designer

![The FXML designer: the live design view above, the markup below](../images/spark-designer.png)

`.fxml` files open with the **design view** above the text - drawn by the `ui` library itself, so it looks exactly like the program. A click in the
picture puts the caret into the element; the *Properties* panel lists and edits its attributes ([markup](../ui/markup.md#the-editor)).

**Layout.** The first choice of the tool strip shows the *Text*, *Text and Design* or the *Design* alone. With both, the design view lies **above the text**;
the button beside it - its picture shows the layout there is - puts them **side by side** (the text on the left) and back. The splitter between them moves, and
its place is kept for each layout by itself. The choice holds for all designers, the open ones too (the setting *Editors > Markup*, `markup.split`: `stacked` or `side`).

**The size of the window.** The root is drawn **as large as it is defined** (`Width`, `Height`; without them as large as it opens: 640 x 480, or what the content
takes with `AutoSize`), on a darker ground that scrolls when the root is larger than the pane. A `Window` has a simple title bar with its `Title` above it, which does not
count in the size (none when the markup brings its own `TitleBar`). The root has three **handles**: at its right side, its bottom side and the corner.

- Dragging one shows the new size and lays the interface out in it; the button let go writes `Width` and `Height` (only what was dragged, added when it is missing) -
  one step of the undo. Escape during the drag cancels it.
- The edges go on the grid (Alt: off it) and stay within `MinWidth`, `MinHeight`, `MaxWidth` and `MaxHeight`; without them a side has at least 16 px.
- A side whose size is bound or an expression (`{...}`) has no handle, nor has a root sized by its content (`AutoSize`).
- A click on the title bar selects the window, one beside the root takes the selection away.
- The tool **Fit** (`markup.fit`, off by default) lays the root out in the size of the pane instead, to see how it behaves in another size; it has no handles then.

**With the mouse.** The **Toolbox** (a panel on the left while a markup file is active) lists what can be placed: **Pointer** first,
then the elements of the project (`local:` classes), the containers, the controls and the elements of other packages - all from forge's schema
(`markupElements` of [forge serve](../spec/FORGE_SERVE.md)); a filter narrows the list. Every element has its own picture; the classes of the project
share one, a piece of a puzzle.

- **Placing:** a row arms its element (the status bar says so); a click in the design view puts it there, or drag the row into the view. Afterwards the
  Pointer is marked again. *Pointer* and **Escape** stop placing. A new element comes with a few defaults (`Text` of a button, a size of a list, the
  rows and columns of a grid).
- **Moving:** a press selects an element (the caret goes into its start tag, the Properties panel shows it), dragging moves it - the element, its
  children and its comments. Escape during the drag cancels it.
- **Where it goes:** while dragging, the container under the pointer is outlined and the place is shown: a **line** between the children of a stack
  (vertical, horizontal, wrap), a **rectangle** in a dock panel (the side nearest the pointer, `DockPanel.Dock`, or the middle that fills), in a grid
  (the cell from `Rows`/`Columns`: `Grid.Row`, `Grid.Column`) and in an absolute container (below). The topmost container under the pointer takes the
  drop (the deepest; of overlapping siblings the one drawn on top) - except in a band of 2 px at its inner edge, where its parent does: so a child that
  fills its container completely still lets you drop into the container. A container with its single child, the moved element and what is in it take
  nothing. The attributes of the old container (`Grid.Row`, `DockPanel.Dock`, `Left`, `Top`, `Anchor`) go when an element changes to another kind of
  container, and its `ZIndex` goes when it changes containers at all (it orders it among the siblings it leaves).
- **Absolute containers** (the window itself, `Canvas`, `Panel` - a `UI.Panel` that does not arrange its children itself, see
  [Absolute layout and anchors](../ui/containers.md#absolute-layout-and-anchors)): the dropped element's **corner goes where the pointer holds it**, the
  rectangle shown has its size (a moved element's box, a new one's `Width`/`Height` or `MinWidth`/`MinHeight`), and `Left`/`Top` are written **on a grid**
  of 8 px (the setting *Editors > Markup > grid*, `markup.grid`; 0: none) - **Alt** held places it off the grid. **Moved inside the same container** the
  element stays where it is in the markup: only `Left`/`Top` change (by the distance it was moved), `Anchor` and `ZIndex` stay. A click hits the topmost
  element - by `ZIndex`, then the order of the markup, as the program draws them.
- **Resizing:** the selected element of an absolute container has **8 handles** around its outline; dragging one changes `Width`/`Height` (and
  `Left`/`Top` for the handles on the left and top), the moved edges on the grid (Alt: off it), at least 4 px - one change of its start tag, one step of
  the undo. Escape during the drag cancels it.
- **Elements that fill the container** (`Docked`, `HorizontalAlign="Fill"`, [containers](../ui/containers.md#filling-a-panel-or-canvas)): on an axis an
  element fills there is nothing to move or to size. It has only the handles of the other axis (a docked element: none), a drag changes only the other
  axis, and *Align*, *Make Same Size* and *Distribute* leave the filled one alone. Set `Docked` or the alignment back in the Properties panel to move it freely.
- **[Switches](../ui/markup.md#switches)** (`Docked`, `!Enabled`): the Properties panel shows them as `true` and `false`; a switch that is changed there stays a
  switch, a value set anew is written as `Name="true"`.
- **Dot grid:** the absolute containers of the design view show the grid as **dots** - the spacing of `markup.grid`, in a subtle colour of the theme, only
  where none of their children lies, only in the designer (the program does not have them). A fine grid or a very large container is thinned out (every
  second dot, as long as they would come closer than 6 px or number more than 40 000). The tool **Grid** of the designer (and the setting
  *Editors > Markup > dots*, `markup.dots`) hides them; a grid of 0 has none.
- **Guide lines** (snaplines, as in the Visual Studio designers): while an element is moved or resized in an absolute container, a line is shown where one
  of its edges lies on an edge of a sibling or of the container (left and right alike: aligned, or side by side), or its middle on a middle - from the
  element to what it aligns with. Within **5 px** an edge **snaps** to such a guide, which wins over the grid; a resize snaps only the edges it moves.
  **Alt** turns guides and grid off; the setting *guides* (`markup.guides`) turns the guides off for good.
- **Display scaling** (125 %, 150 %, ... of the development machine): all numbers of the designer are **logical pixels** - the units of the markup.
  `Left`, `Top`, `Width`, `Height`, the grid of 8, the 5 px of the guides and the 4 px of the smallest size mean the same at every scale. At 150 % a drag
  of 12 pixels of the screen moves an element by 8, and the dots of the grid are 12 pixels of the screen apart. The design view draws its picture at the
  scale of spark's window (the program gets it as `FIRE_SCALE`, [ui.host](../ui/host.md#scaling)) and shows it one to one, sharp. Only whole logical
  pixels are written: the pointer is rounded down to a logical pixel, and a move or a resize counts from where it began, so the many small steps of a
  drag add nothing up. When the window gets another scale (another screen, `Scaling` set), the picture is drawn again. The outlines and handles are
  logical too - they grow with spark's interface; a dot is one pixel of the screen. Tests force a scale with `FIRE_SCALE=1.5` (or `root.Scaling`).
- **Several elements:** **Ctrl+click** adds an element to the selection or takes it away, **Shift+click** adds it; the element clicked last is the
  *primary* one (outlined twice, at the caret; the others once, without handles). A **rubber band** - a drag that starts on the empty part of a container
  that is not selected (the window too) - selects the children of that container it touches; a drag on a selected container moves it instead. A plain
  click on one of the selected elements keeps the selection, a click on another element selects it alone, Escape (or typing in the text) ends it.
  - **Moving** one of them moves all: inside absolute containers their `Left`/`Top` change by the distance the held one moved (on the grid or a guide; none
    goes left of or above its container, so they keep their places to each other) - one step of the undo. Into another container they go when they share
    their container and the target has room for all: cut from their places and put in at the new one in the order of the markup; into an absolute
    container each where it lay to the held one.
  - **Copy**, **Cut**, **Delete** and **Paste** take all of them (an element inside another selected one goes with that one): the clipboard holds their
    markup one after the other, a paste puts all in (their `Left`/`Top` kept: in an absolute container they lie to each other as before; names made free)
    and selects them. *Bring to Front* and the other three order all of them (in a panel each by `ZIndex`, keeping their order among each other).
  - The **Properties** panel shows the attributes all of them have - the value where they share it, *(mixed)* where they differ; a change writes it into all
    of them (a value that is an element's default takes its attribute away), one step of the undo.
  - In one absolute container the context menu can **Align** (*Lefts*, *Centers*, *Rights*, *Tops*, *Middles*, *Bottoms*), **Make Same Size**
    (*Width*, *Height*, *Both*) - on the primary element - and **Distribute** (*Horizontally*, *Vertically*: three or more, the outermost stay, the gaps
    between them become equal): `Left`/`Top` (and `Width`/`Height`) of the others, one change of the text.
- **The text** changes as little as possible: the element is cut from its lines and put in at the new place with the indentation there (a
  self-closing container is opened); a drop is **one step of the undo**.
- **Clipboard and keys** in the design view: **Ctrl+C**, **Ctrl+X**, **Ctrl+V** (after the selected element, or at the end of a selected container;
  `Name`s are made unique - `ok` becomes `ok2`), **Delete**; Escape takes the selection away. The Edit menu does the same while the design view has
  the focus.
- **The context menu** (right click; with no element under the pointer it is the one of the root). Every row has a symbol; one that cannot act is disabled:
  - **Fill** (checked while the element fills its parent): writes `Docked` ([filling a panel](../ui/containers.md#filling-a-panel-or-canvas)) and takes an alignment
    and an `AutoSize` that contradict it away; once more takes it away again. `Left`, `Top`, `Width` and `Height` stay in the markup - they do not count while the
    element fills, and are its place again afterwards. In a `DockPanel` the last child fills: the element loses its side and becomes the last. Not for the root.
  - **Events**: the events of the element - its own first, then those every element has; a bound one is checked and names its method. A click opens the method in the
    code-behind with the caret in it. When there is none it is made: the attribute in the markup and a method with the
    parameters and the type of the event in the class (named as the markup names its others, else `ok_OnClick` by the `Name` or `Button_OnClick` by the
    element; a number behind it when the name is taken), in the open editor of the code-behind (its undo) or else in the file. Without a code-behind spark asks first and then makes one, as *Add view* does.
    With the root selected they are those of the [window or the view itself](../ui/markup.md#events-of-the-window-and-of-a-view) (`OnLoaded`, `OnClosing`, ...); the Properties panel has the same rows.
  - **Go to Tag**: the caret at the start of the element's tag, the text scrolled there and with the focus (the *Design* alone changes to *Text and Design*).
  - **Select All** (Ctrl+A): the children of the container the selected element is in, of the root when the root is selected (elements of one container are selected together);
    **Select Children**: those of the selected container; **Select Parent**.
  - *Cut*, *Copy*, *Paste*, *Delete*.
  - **Bring to Front**, **Send to Back**: the [`ZIndex`](../ui/containers.md#zindex) that puts the element over (under) all its siblings - the highest one and 1 more, the lowest
    and 1 less, nothing when it is there already, no attribute where 0 will do. **Bring Forward**, **Send Backward** go one step; a sibling gets a `ZIndex` only where equal values would
    not give the new order. The order of the markup, and with it the layout of a stack or a dock panel, stays (`UI.Element.BringToFront` ... do the same at run time).
    In a container that is no `UI.Panel` (a `SplitPanel`, ...) there is no `ZIndex`: the first two are disabled, the other two move the element in the markup.
  - *Align*, *Make Same Size*, *Distribute* (for several, above), *Properties* (the Properties panel to the front, with the focus).
- **The method of an event that is gone:** when a change of the designer - a row of the Properties panel cleared or given another name, an element cut or deleted, the undo of an event just made - leaves
  a method of the code-behind that no event of the markup names any more, that method would be an `override` of nothing (`TC015`). spark takes it out when it is empty (nothing in its body, or only the
  `return` spark wrote; nothing else in the file names it; no comment or attribute stands above it), otherwise only the word `override` goes and the code stays. Undo of the markup, or the event set again in
  the designer, gives the word (or the method) back. The code-behind is changed in its editor when it is open (one step of its own undo, unsaved), else in the file; the status bar says what happened.
  The markup is still one step of the undo. A name typed or deleted in the text changes nothing in the code-behind: `TC015` names the markup then. A markup whose root is a class of the project
  (`<local:Toolbar Class="...">`) is left alone: the method may be the one of that class.
- **The window in the Properties panel:** a designer that opens has its root selected, and a click on the free area of the root, on its title bar or on its frame selects it. The
  panel shows the attributes of the `Window` or `View` then (`Title`, `Width`, `Height`, ..., `UIRoot.*`); a drag of its handles changes the numbers there when the button is let go.
- **Defaults in the Properties panel:** an attribute that is not given shows its default: the value of a **fresh instance** of the element's class, else the
  `[Default v]` of the member (forge's `markupAttributes` passes it), else nothing ([markup](../ui/markup.md#members-of-your-own-classes-property-elements-converters-text)). The instances are made by the
  program of the design view in its sandbox, after its picture (no second process): serve's `markupModel` gets `defaults` - the elements already read - and its script makes
  each other element class it runs with the constructor the markup uses and prints the properties the panel edits as markup text (`@default <element>|<attribute>|<value>`, then
  `@defaults <element>`; enums by name, flags as `Top, Left`, colours as `#RRGGBB`, numbers, `true`/`false`). The editor keeps them per element (`Defaults`,
  `DefaultsRead`) until the project changes (`IEditorHost.ProjectChanges`: a save, a new plan, a package), so a selection shows them at once; the panel shows them as soon as
  they come. A class that is a placeholder in the design view (`[RuntimeOnly]`, one that threw in the sandbox, its file not runnable) or that throws when it is made again,
  and a value that cannot be read (`undefined`, no getter, a brush that is no colour), keep the `[Default]`; while the design view is hidden (*Text* only) no instances are
  made - what was read before stays, the rest shows the `[Default]`. So `Anchor` shows *Top, Left* checked, `ZIndex` 0, a `Canvas` `Filled` *false* (its constructor sets it),
  a `Stack` `Width` 100 (`[MarkupCreate 0, 0, 100, 100]`). Unchecking every box of `Anchor` writes `Anchor="None"`; setting a value back to its default takes the attribute
  away (flags compare as sets: *Left, Top* is *Top, Left*).

The circuit editor's Toolbox has the same *Pointer* row first; Escape in the schematic stops placing and marks it.

## The Markdown editor

`.md` files open in the Markdown editor (`spark.markdown`): the text, the preview, or both side by side (the first choice of its tool bar). In the text and
in the text-and-preview view the tool bar has the **format tools**; in the preview they are off.

| Tool | Key | What it does |
|---|---|---|
| Heading (choice: *Paragraph*, *Heading 1* - *6*) | Ctrl+1 - Ctrl+6, Ctrl+0 | sets the level of the lines; the choice shows the level at the caret (the key of the level the line has takes it off again, Ctrl+0 makes a paragraph) |
| **Bold** | Ctrl+B | `**text**` |
| *Italic* | Ctrl+I | `*text*` (`_text_` is recognized too and removed again) |
| Strikethrough | Ctrl+Shift+X | `~~text~~` |
| Code | Ctrl+< or Ctrl+E (US keyboard: Ctrl+Shift+,) | `` `text` `` |
| Bullet list, numbered list, task list | Ctrl+Shift+8, Ctrl+Shift+7, Ctrl+Shift+L | `- `, `1. `, `- [ ] ` on every line of the selection; the same again takes it off; numbers are counted again |
| Quote | Ctrl+Shift+Q | `> ` on every line |
| Outdent, indent | Ctrl+[, Ctrl+] | list items by the width of their marker (nested lists), quotes by one level, other lines by two spaces |
| Link | Ctrl+K | `[text](url)` around the selection or the word at the caret, the caret in the parentheses (a selected URL becomes the address); inside a link it is taken off |
| Code block | Ctrl+Shift+K | a fenced block around the lines (longer fence when the text has backticks); inside a block it is taken off |
| Horizontal rule | - | `---` with a blank line before it |

- **On the selection or the word at the caret**; without a word an empty pair of markers is put in with the caret between them (pressing again removes it).
  A format applied to part of a formatted span splits it; inside a fenced code block nothing is formatted. Over several lines the markers go on every
  non-blank line, behind quote and list markers.
- The tools that mark a state (bold, italic, strikethrough, code, the lists, the quote, the heading) are **pressed** while the caret is in such text.
- **One format is one step of the undo** (Ctrl+Z takes it back, with the selection it had).
- **Tab / Shift+Tab** in a list line indent / outdent the item; in other lines they are what they were. **Enter** in a list item goes on with the list
  (the next number, an open task, the same quote); an empty item ends the list.
- The tools are also in the right-click menu of the text (*Format*), with their keys. Inline code is **Ctrl+<**: the key `<` of a German or another ISO keyboard (left
  of Y / Z); an American keyboard has no such key, there it is **Ctrl+Shift+,** (Shift+, types `<`; both are taken everywhere). Ctrl+` is not a format
  key: it pokes the assistant, like Ctrl+^ (*Tools > Assistant*). *Ctrl+E* does the same as Ctrl+< on every layout.
- The work is done by `TextFormat` of `spark.services` ([SERVICES](../spark/SERVICES.md#textformat-46_formatfire)), which knows nothing of the editor:
  other text fields can use it through `SparkMarkdown.FormatBar` and `IFormatTarget`.

## The circuit editor

![The circuit editor with the 555 blinker running](../images/spark-circuit.png)

`.biscuit` files open in the circuit editor: a toolbox of parts on the left, the schematic simulating live in the middle, the properties of the
selected part on the right ([circuits](../circuits/README.md#the-circuit-editor-of-spark)).

A right click on an element that is a visible part (a switch, a lamp, a scope, ...) offers **Show in Simulation**: the element comes onto the page of the
project's simulation.

## The simulation

![The simulation: switches, a knob, lamps, a digit and an oscilloscope, operated while the circuit runs](../images/spark-simulation-dark.png)

`.fsim` files are pages with the visible parts of one or more circuits, drawn as they look: switches and buttons to press, knobs to turn, lamps that shine, an
oscilloscope, a multimeter, a power supply, sensors with a slider ([all of them](../circuits/README.md#parts-as-they-look-uicircuitface)). *Add > Add simulation...* at a project in the Solution Explorer makes `automation/<project>.fsim` and opens it; the sample `Circuits/FrontPanel`
has one. The circuits run on their own while the page is seen, and pause while another tab covers it.

- **Add** (*+* in the strip) lists the circuits of the project with their parts that have a name: search, tick the parts, or tick the circuit for all of them.
  What is on the page already is not offered again.
- **Operate** and **Edit** are the two modes (the box in the strip). *Operate*: a click closes a switch, a drag turns a knob; Alt + drag moves an object. The
  *Key* of an object operates it from the keyboard while the page is the active document.
- *Edit*: a click chooses (Ctrl: one more), a drag on the free page draws a frame, a drag on an object moves everything chosen on a grid of 8 (Alt: without
  the grid), the arrow keys move by 8 (Alt: by 1), Escape during a drag puts it back. An oscilloscope has handles for its size. *Align...* lines up what is chosen
  or spreads it evenly. `Del` takes objects off the page; the circuit keeps the element. A double click goes to the element in the circuit.
- The **Properties** panel shows the object chosen: caption, color, key, place and size.
- **Pause / Run**, **Reset** (time zero), **Fit** (everything is seen), **Beside** (the page moves into a group of its own next to the code, so that both are
  seen). Ctrl + wheel zooms, the middle button moves the page.
- Undo and redo know every change of the page; `Ctrl+S` saves it. Where the switches and knobs stand is **no** change of the file: spark remembers it for the
  next time, in its settings. That is also so for what is set at an instrument - the volts of a supply, a temperature, the dial of a multimeter - until the drawing says
  another value: then that one counts.
- A circuit is read from its file; when it is saved in the circuit editor, the page follows and the switches stay as they are. An object whose element or circuit
  is gone keeps its place and says in the Properties panel what is missing.
- What lies in `automation/` of a project has the build action `automation` and is no part of its program ([projects](projects.md#build-actions)).

![The mode Edit: the oscilloscope is chosen, with its handles, and its properties](../images/spark-simulation-light.png)

### The pins of a program

![A program under the debugger: its pins light the lamps, a digit counts, the oscilloscope shows the PWM signal of the dimmed lamp; the button and the knob steer the program](../images/spark-simulation-debug-dark.png)

While a program of the project runs **under the debugger** (F5) on this machine - in the VM or as a native debug build -, its pins on the simulated chip (`gpio:sim`, [gpio](../devices/gpio.md)) and the circuits of the simulation work together: outputs drive a circuit, inputs read it. The sample `Circuits/TrafficLight`
shows it. Without the debugger nothing is connected, and a program on a board is not either.

- **An LED or a button, quickly:** right-click a pin of `gpio:sim` in the Devices panel, **Connect an LED** or **Connect a Button**. spark draws the small circuit that fits (`automation/Pins.biscuit`): the LED with its resistor to ground, at an open drain from the supply;
  the button to ground at a pull-up, to the supply at a pull-down, and with a resistor of its own when the program has no pull. Pins that are connected are underlined there; the tooltip says where they lead.
- **Connect a pin:** the circuit needs an input there (an output, where the program reads) - in the circuit editor, a right click on a pin of an element offers **Make Pin an Input** and **Connect to a Device...** (it makes the input when there is none).
  Or drag a pin box of `gpio:sim` from the Devices panel onto the page, or right-click it. The dialog asks for the pin, the input or output, and the voltage of high.
  `gpio:sim/0-3` or `gpio:sim/5,6,13,19` connects several to `Board.D0-3` in one row.
- **Links** in the strip shows the table of the links: pin, input, kind, level and state. Drag another pin onto a row or press `F2` to change it, `Del` disconnects it, the menu disconnects all of the device. Every change is one
  step of undo. The state says what is wrong: an input that has another name now, a device that is not there, a short circuit, two that drive the same wire.
- **PWM** is shown as frequency and duty; the circuit makes the signal itself, so the oscilloscope shows it and an LED is as bright as its average.
- **Pull resistors** of the program (`Gpio.Pull.Up`) are part of the circuit, and so are those of the board: the Properties panel of a link has the board (ESP8266, Raspberry Pi), the resistor at the pin, the supply and the size of the built-in pulls.
- **Inputs** of the program read 1 above 55 % of the supply and 0 below 45 %. `WaitEdge` sees a button typically within 20 to 40 ms. An input that nothing holds - no button closed, no pull, no resistor - **floats**: the table says so, and its box in the Devices panel is dashed. On a board it
  would read anything; write `Input(Gpio.Pull.Up)` or draw a resistor.
- **Analog:** link `i2c:sim/0x48/In0` to an output of the circuit (the middle of a potentiometer). The program reads it like a converter: `new I2c.Bus("sim").ReadRegister(0x48, 0)` is 0 to 255 for 0 to 3.3 V. The Properties panel of the link has the reference and the bits.
- **Analog out:** link `i2c:sim/0x60/Out0` to an input of the circuit. What the program writes to register 0 of the device 0x60 is the voltage there: 0 to 255 is 0 to 3.3 V. With more than 8 bits channel k is in the registers 2k (high byte) and 2k + 1.
- **SPI:** `spi:sim/Q0-7` puts the bits of the last byte sent on inputs of the circuit, like a shift register (74HC595); `Q8-15` is a second one behind it, up to `Q31`. `spi:sim/D0-7` makes outputs of the circuit the first byte the program receives in a transfer, `D8-15` the second.
  The table and the cards show bits as a data sheet does, the highest on the left, and name them that way: `Q7-0`.
- **Text displays:** a `TextDisplay` drawn in the circuit with `pins` = i2c is the display of the program at its address (0x27): the usual libraries for these boards write to it as they do on a board. One with pins is linked line by line to `gpio:sim`; there the program
  needs the waits of the data sheet (about 100 µs for each half byte), as it does on a board. A **keypad** is linked with its rows and columns; the program pulls one row after the other low and reads the columns. The answer of the circuit takes 20 to 40 ms here, on a board microseconds: wait 50 ms between the two (`Sleep(50ms)`), or switch on **Lockstep** (below). Otherwise the program finds the key in a later row.

  ![The program writes to the text display at the I2C bus; a keypad and a fan beside it](../images/spark-simulation-terminal-dark.png)
- **Graphic displays and LED matrices:** a `GraphicDisplay` (SSD1306) with `pins` = i2c shows what the program writes to its address (0x3C), a `LedMatrix` (MAX7219, up to eight modules) with `pins` = spi what it sends to the SPI device. The table and the cards say how many
  dots are lit, and when a display stays dark because the program has not switched on its charge pump.

  ![A graphic display at the I2C bus and two modules of 8 x 8 LEDs at the SPI device, beside them their cards and links](../images/spark-simulation-pictures-light.png)
- **Rotary encoders and DIP switches** are linked to inputs. An encoder needs 20 ms from one rest to the next (`edge`: 5 ms from change to change); a program that reads the two lines again and again, or waits for an edge, gets every change with its distance to the one before.
- **Converters, shift registers and displays drawn in the circuit** (`I2cAdc`, `I2cDac`, `SpiShiftOut`, `SpiShiftIn`, `GpioLine`, `TextDisplay` and `GraphicDisplay` with `pins` = i2c, `LedMatrix` with `pins` = spi) belong to the program without a link. The table lists them; they are changed in the drawing.
- The program finds the devices from its first line on. A device object of a bus is a card with a bar for every channel and the bits of the shift registers:

  ![A knob read over I2C sets the brightness of the LED, switches read over SPI set the digit; the cards and the table show the numbers](../images/spark-simulation-buses-dark.png)
- **Renaming** an input, a part or a circuit file takes the links and objects along.
- **At a breakpoint** the circuit stands with the program, at the same moment, and a step moves it on. Switches still work then. **Run On at a Breakpoint** in the strip lets it go on.
- **Lockstep**, a button in the strip next to that, is for programs that read an input microseconds after they have switched an output: the usual scan of a keypad, a sensor read bit by bit, the time of a resistor and a capacitor. With it, reading a linked input waits
  until the circuits have come to that moment. The program runs slower - mostly 0.1 to 0.3 ms for each read, now and then as long as spark takes for a frame - and its clock counts that time too. It is off until you switch it on, also while the program runs, and spark
  remembers it. A linked input says *in lockstep* in the table. When the circuits do not answer within a quarter of a second, the program goes on without them, and the table says so; it never waits at a breakpoint, while the simulation is paused or after its tab was closed.

  ![The button Lockstep is switched on; the table says which link waits](../images/spark-simulation-lockstep-light.png)
- **A device** on the page (drag it from the Devices panel, or *Add*) is a card with its pins or, with *Shows: log*, its last messages.
- **The tab** comes to the front once when debugging starts, and opens when it was closed; after that never by itself. At a breakpoint the code comes to the front, unless the simulation is in a group of its own - then
  both are seen. **Bring to Front When Debugging** in the menu of its tab switches it off. With several simulations in a project the button **Use When Debugging** chooses the one that works.
- After the program its last state stays, pale. **Run** lets the circuits run alone again.

![At a breakpoint, next to the code: the yellow lamp was switched on, the green one is still on](../images/spark-simulation-breakpoint.png)

How it works is in [SIM_OUTPUT](../spec/SIM_OUTPUT.md) (German).

## The block editor

![The block editor: one layer of the grid on the left, the model in 3D in the middle, the preview on the right, the palette below](../images/block-editor.png)

`.fblocks` files (*File > New > Block Model*) open in the block editor: a model built from blocks of a palette, like a world of blocks
([models](../graphics/models.md#the-block-editor)). In the 3D view a click puts a block on the face under the pointer, a right click takes one away; the
layer view on the left draws one layer of the grid from above. A program uses the file as a resource - forge makes fire's model file of it.

## The CAD editor

![The CAD editor: the model in 3D with a face chosen, the preview on the right, the palette below](../images/mesh-editor.png)

`.fmesh` files (*File > New > Mesh Model (CAD)*) open in the CAD editor: a model of corners and faces ([models](../graphics/models.md#the-cad-editor)). A click in the
3D view chooses a face, Shift + click one more; *Extrude* pulls the faces chosen out to a body, *Move*, *Scale* and *Rotate* take numbers, *Mirror* copies them to the
other side, and parts and animations work as in the block editor.

## Find in Files

**Edit > Find in Files...** (`Ctrl+Shift+F`, also in the right-click menu of the code editor) opens the panel **Find Results** (*View > Find Results*,
at the bottom) with the selection - or the word at the caret - in the field *Find* and the field focused. `Enter` in *Find* or *Find* on the strip searches.

- **The options** on the strip of the panel: **Aa** (match case), **[ab]** (whole word: the match may not touch a letter, a digit or `_`), **.\*** (a
  regular expression of the [regex](../packages/README.md) package, line by line; one that cannot be read is said on the line of the result). A change of
  an option searches again. They are kept in spark's settings (`find.matchCase`, `find.wholeWord`, `find.regex`, `find.scope`, `find.filter`).
- **The scope** (the box on the strip): *Current Document*, *Open Documents*, *Current Project* (the project of the active document, else the one chosen in
  the explorer), *Entire Solution* (the default: the folder of the solution and the folders of its projects outside it) or *Folder...* (asked for).
- **File names**: `*.fire;*.fxml` - patterns separated by `;` or `,`; empty searches every file. Folders that start with a dot, `bin`, `obj`,
  `node_modules` and, at the top of a project, `out`, `pub` and `native/out` are left out, as are binary files (a zero byte in the first 8000) and files over 8 MB.
- **Open documents** are searched as they are in their editors, unsaved changes included.
- **The search does not block spark**: it runs a few milliseconds per cycle of the window, the hits appear while it goes on, **Stop** ends it (what was
  found stays). It stops by itself after 20000 hits and says so.
- **The results** are grouped by file (the path relative to the solution, the number of matches), below each file a row per match: line and column, the
  text of the line with the match highlighted. A double click (or `Enter`) opens the file at the match and selects it. **Clear** empties the list.
- **Replace All** replaces every match listed with the text of *Replace* (a regular expression may use `$1`, `${name}`; while *Replace* has a text, the
  list previews it: the match struck through, the replacement after it). spark asks first (how many matches in how many files). Files that are not open are
  written all or none ([Refactor.WriteAll](#rename-and-move)); open code documents are changed in their editors - unsaved, one undo step each - so
  nothing is written behind an editor's back. A file that changed since the search, or an open document of another editor with unsaved changes, stops it
  before anything is written: search again. **Edit > Refactor > Undo Refactoring** takes the whole replacement back (the files and the editors).

## The right-click menu of the code editor

A right click in the text first puts the caret where the click was (unless it falls into the selection), so the commands act on the word under the mouse.
The menu has the built-in rows (*Undo*, *Redo*, *Cut*, *Copy*, *Paste*, *Select All*), then for a fire file:

| Row | Key |
|---|---|
| *Go to Definition* | `F12` |
| *Find References* | `Shift+F12` |
| *Rename Symbol...* | `F2` |
| *Refactor* > *Move to Namespace...*, *Split into Class Files* | |
| *Toggle Comment* | `Ctrl+Shift+C` |
| *Format Document* | `Shift+Alt+F` |
| *Format Selection* (with a selection) | `Ctrl+Shift+Alt+F` |
| *Toggle Breakpoint* (a saved file) | `F9` |
| *Run to Cursor* (a saved file) | `Ctrl+F10` |
| *Open Markup (Designer)* (a code-behind `X.fxml.fire` with its `X.fxml`) | |
| *Find in Files...* | `Ctrl+Shift+F` |

Other text files get *Find in Files...* only. *Format Document* and *Format Selection* put the indentation and the blanks in order
([Formatting code](formatter.md)); a text with a syntax error stays as it is, and the status bar says why.

### Run to Cursor

*Run > Run to Cursor* (`Ctrl+F10`, also in the right-click menu of the code editor) runs the program up to the line of the caret and stops there, as in
Visual Studio:

- While the program is **paused** it runs on; while it **runs** under the debugger the stop is set and nothing else changes; when **none runs** the program
  is started under the debugger (whatever the mode of the *Run* strip says) and stops there the first time it comes by.
- A line **without code** (empty, a comment, a brace) stands for the next line of the file that has some.
- It is a stop for once: it is not in the *Breakpoints* panel, and it is **gone as soon as the program stops anywhere** - there, at a breakpoint before it, at
  an exception, by *Break All* - or ends. Another *Run to Cursor* takes the place of the last one.
- A **breakpoint** that is on that line stays as it is. This one time the program stops whatever its condition or hit count says, and a tracepoint there
  does not write its line.
- It works the same in the virtual machine, natively and over a serial line (a board gets the stop with its breakpoints).

**The text of the markup editor** has its own rows after the built-in ones: *Toggle Comment* (`Ctrl+Shift+C`, `<!-- ... -->` around each line, or taken off
when all of them have it; also *Edit > Toggle Comment*), *Format Document* and *Format Selection*, *Go to Code-Behind* (the `X.fxml.fire`, when it is there), *Show Generated Script*, *View* >
*Text*, *Split*, *Design*, and *Properties*.

## Classes and members in the strip of the code editor

The strip of a fire file has a box with the **classes of the file and their members**, a tree like the box of the build target: the classes (and the
interfaces, enums, structs) in the order of the file, below each its members - constructors first, then by name. It comes from the outline of
`forge serve` (the same as the *Outline* panel) and follows the caret: the member the caret is in is chosen, else its class. Choosing an entry puts the caret
on the name of the class or member. Without a class the box says *(no classes)*.

## Refactor: split into class files

### Rename and move

*Edit > Refactor > Rename Symbol...* (F2; also in the right-click menu of a code file) and *Edit > Refactor > Move to Namespace...* open one dialog. The new name (or the namespace; empty
= the global namespace) goes in the text field, *Preview* asks `forge serve` (`rename`, `move`: it changes nothing; the busy popup shows that it works), *Apply* writes.

**What is renamed:** namespaces (the segment under the caret, also in `#using` and qualified names), classes (frozen or not), interfaces, actors, enums, units, and their members (fields,
properties, methods, enum members, parameters), each with every use - unqualified, qualified, in `#using`, and in `.fxml` files (the handler names `On...="Name"` of a class that
derives from the file's `Class`, types in `{Expr ...}`, `namespace="..."`). A new name that exists already (a type, a namespace, a member of the same owner, a member of the same enum)
is a **conflict**: the dialog says so and nothing is written. Names of the standard library or of a library outside the scope are refused with the reason.
Occurrences of the name as text in strings and comments (also inside `$"..."`) are **not** renamed: the dialog counts them (*Also change n occurrence(s) as text...*, off by default; tick it to
change them too). A class in a file named like it (`Shape.fire`) and nothing else gets the choice *Rename the file along with the class*.

**Move to namespace** cuts the declaration out of its block (empty blocks go with it) and writes it into `namespace NEW { }` at the end of the file; uses get the short name where the new
namespace is visible and the full name otherwise (statics and enum values always need the full name outside the namespace). A name that exists in the target is a conflict. The file is not
moved into a folder unless you tick the choice below, and nothing is renamed. A comment (and the attributes) directly above the declaration moves with it; a file header
separated by an empty line stays. Before it writes, the move checks the language rules and reports a **conflict** (nothing is written) when two namespaces in sight of a place would both have the
type name after the move (E4062), or when the first part of the new full name is hidden at a place by a name, member, type or namespace *and* `global` is hidden there too. Otherwise spark writes the
full name as `global.Ns.Type` at such a place (the language resolves a namespace-qualified name after `global.`; a `global.Ns.Type` written already stays). Names in strings (`Type.Of("A.B")`) stay and are counted as text occurrences.

**The file goes along (optional).** When the file holds only that one declaration: *Move* offers *Move the file X to the folder F* (off at first; the folder is the namespace below the project's
`defaultNamespace`, `App.Models` -> `Models/`, made when needed); *Rename* of a class named like its file offers *Rename the file along with the class* (on, `.fire` and `.script`). A file or folder
that exists is a conflict, never overwritten; a folder that the project excludes, a namespace outside the default namespace and files with `#include` lines (the relative path would break; spark does
not rewrite them) are refused with the reason, and nothing is changed. The project's lists (`includedDirectories`, `entry`, references), open documents and the tree follow, and *Undo Refactoring* moves
the file back and removes the folder it made. If moving fails after the texts were written, the texts are taken back.

**From the explorer.** On a code file with a class (the only one, or the one named like the file): *Move to Namespace...* and, when the class is not named like the file, *Rename Class...* (*Rename* then
renames the file; with the class named like the file it opens the class dialog). With several classes and none named like the file the entries are off. On a folder of a project whose namespace is clear
(a code file directly in it declares exactly `default namespace + folders`): *Rename Namespace...* suggests the last segment and offers to rename the folder along (on).

**Names in text that are edited.** In `$"{Name} {this.Name:D3}"` the names that resolve to the symbol are renamed; `{{Name}}` and `p.Name` remain text occurrences. In `.fxml`, `{Binding Name}` and
`{Binding Pet.Nick}` are renamed when the data context of the view is clear (all `SetDataContext(new T())` of its class name `T`); `ElementName=` and `<DataTemplate>` bindings are counted only.

**The scope** (a choice in the dialog, remembered in the settings `refactorScope`/`refactorRoot`): *Only this project*, *The solution* (the default) and *The whole path* with a folder (the
solution's folder, or the project's when there is no solution; change it to take more code along). The dialog says how many files and projects it searched. Files below the folder that belong to
no project are listed separately, **unticked**, token for token (no resolution): tick the ones that mean the same declaration.

**The preview** lists all files with the first places (line and text) in a scrollable list with a filter box and *All* / *None* (for the files shown), and the loose files the same way; untick a file to leave it alone. *Apply* writes **all files or none**: open documents get the edits in their editor (one step of
undo each, also unsaved ones), the others are written on the disk; a file that changed since the preview (a place no longer has the old name) stops the whole refactoring and says which.
*Edit > Refactor > Undo Refactoring* takes the whole last refactoring back (files, open documents, a renamed file), when none of them was changed since.
An open markup file is edited in its designer's text (unsaved, one undo step there) like an open code file - not written under the editor.

**A markup and its code-behind keep one class.** `X.fxml` names its class with `Class="A"` and generates `ABase` (unless `Base="..."` names it); `X.fxml.fire` declares `class A : ABase`
([markup](../ui/markup.md)). When the class of the one gets another name, the other follows:

* *Rename* of the class in the code-behind (or of a use of it anywhere): the `Class` of the markup is one of the places, and so is every use of `ABase` in the scope (`BBase`; `forge serve` finds them,
  [FORGE_SERVE.md](../spec/FORGE_SERVE.md) "Markup"). `BBase` existing already is a conflict.
* The **Properties panel** of the designer, `Class` of the root: the same refactoring without the dialog (the scope is the one the dialog remembers) - the code-behind (written on the disk when it is not
  open), `ABase`, every use of `A` in the scope and the attribute in the designer. A conflict leaves everything as it was and the status bar says why.
* The `Class` **typed** in the markup's text: when the markup is **saved** (not at every key), the class of the code-behind is renamed the same way.
* The class line of the code-behind typed (`class A` -> `class B`) and saved: the `Class` of the markup follows and `ABase` in the code-behind becomes `BBase`; the other uses of `A` are yours, as with any name typed anew.

Each is one *Undo Refactoring*. A code-behind without a class of the old name (its class is called differently) gets only `ABase` -> `BBase`; with `Base="..."` the generated name does not change and only
the class is renamed. The file names stay (renaming a file keeps its class, renaming a class keeps its files: `X.fxml.fire` is not named like the class).

*Edit > Refactor > Split into Class Files...* (also in the right-click menu of a code file in the editor and of a file in the solution explorer) puts every declaration of a code file - `class` (also generic), `interface`, `frozen`, `actor`,
`enum` and `flag enum`, `unit` - into a file of its own in the same folder: `Name.fire` (a generic class without its type parameters in the name). Each file gets, character for character, what stood with the declaration -
the comment lines directly above it (no empty line between), its attributes (`[Keep]`), its `namespace` blocks (as written, also nested or with two different ones in one file) - and the `#import`, `#include`, `#using`, `#define` and `#undef`
lines of the head of the original. The text is not reformatted; the line breaks (also `\r\n`) and a byte order mark stay. The text of the file is the one in its editor (unsaved changes count). The language itself reads where the
declarations stand (`forge serve`, the request `declarations`), so braces and comment marks inside strings and comments are no problem.

**The namespace of the new files** is a text field of the dialog. It starts with the namespace the file has (when all its declarations stand in the same, `namespace A { namespace B` is `A.B`) - left like that, every file gets the
blocks as they were, character for character. A file without a namespace gets the one of the project - `defaultNamespace`, else the project name ([the default namespace](projects.md#the-default-namespace)) - and the folders of the file below the
project folder joined by dots: `Models/Data` in the project `SparkApp` is `SparkApp.Models.Data`, a file directly in the project folder `SparkApp`; a folder name that is no identifier is made one by the same rule as the project name (`my-models` -> `my_models`,
`3d` -> `_3d`; forge does it: the request `namespaceName`). A file outside of a project, or one with different namespaces in it, starts with an empty field. Another name than the suggested replaces the blocks of the file in the
new files by ONE block with it (the text of the declarations is moved left and indented by four spaces for it; this is the only change of the text), an empty field gives files without a namespace; the dialog says that places that
use the classes may have to be adapted - **nothing is renamed**. A text that is no namespace name stops the split.

The dialog shows the files and the text of the chosen one, and asks:

* **Put all enums of the file together in `Enums.fire`** / **all units in `Units.fire`** - off: a file per enum or unit (the enums of different namespaces keep their own `namespace` blocks in the one file). The last choice is remembered.
* **When nothing else is left in the original file:** *Leave it empty* (the default) or *Delete it* (an open editor of it closes).

Functions and top-level code stay in the original file, with the head lines it needs (top-level code runs in the order of the files, so the entry point stays where it is); a `namespace` block that is empty afterwards goes. A declaration that
is named like the file stays in it. **Nothing is ever written over:** when a file of the plan exists already (also with another case), the dialog lists it and *Split* does nothing until the file is renamed or moved or the options
are changed. Nothing is done for a file without declarations, with only one file to make, with `#if` lines (which declarations are in cannot be told) and for `class extends X { }` (it stays). The new files are taken by the project by themselves; a project with a `files` list gets them added to it.

**The window does not wait.** The plan for the options is made on a thread of its own (`Spark.Services.SplitWork`; a long file takes its time), so the window, the editor and the other
panels go on. While a plan is made the dialog says *Computing the files ...* with a running bar, *Split* and the list of files wait, and the options can still be changed (a newer plan replaces the one that is running;
only the last one is shown). *Split* writes the files on a thread as well: the dialog stays open and busy until it is done, then it closes; what is begun is finished (the writing cannot be cancelled, an error
is shown in the dialog). A work that takes longer than a quarter of a second also shows its row in the [progress popup](#busy-work-the-progress-popup-and-the-busy-pointer) (with *Cancel* for a plan: it is dropped and the
dialog closes) and the busy pointer; *Cancel* or Escape of the dialog drops a running plan, too.

## Busy work: the progress popup and the busy pointer

Work that takes a while does not block the window: it runs in the background and shows itself in the **progress popup** at the lower right of the window (one row per work: its title, the last line - a percentage
of forge makes the bar determinate - and, where it can be stopped, a *Cancel* button; *Hide* puts the popup away while the work goes on) and as the **busy pointer** over the whole window (`UI.Root.BeginBusy`: the arrow with the
spinner, `UI.Cursor.Progress` - Windows *IDC_APPSTARTING*, X11 `left_ptr_watch`; `UI.Cursor.Wait`, the hourglass or `watch`, where a work blocks the window; it goes back to what the elements say when the work ends, also after an error).
A work that ended well leaves; one that failed stays with its reason until *Close*. It is used for

* **opening a project or a solution** (*File > Open*, the recent list, the welcome dialog, the command line): forge reads the plan in the background; the row *Opening <name>* (with *Cancel*: the project is closed again) and
  the pointer stay until the plan is there and the solution explorer is filled, or the plan failed (the reason stays in the popup). A plan that is read again after a change in the folder is quiet;
* **Split into class files** (above),
* downloads and installations (toolchains, the standard packages, the build of an extension) and the steps of *Prepare*.

In the code a work calls `Workbench.BusyBegin(key, title, cancel)` and `Workbench.BusyEnd(key, ok, text)` (the popup row and the pointer, counted per key; `BusyEnd` is safe to call twice); `ProgressBegin/Line/End` is
the popup alone.

## More

- [Projects and solutions](projects.md), [templates](templates.md) (*File > New*), [git](git.md), [notes](notes.md)
- The look: spark's colours, dark or light (*View > Theme*); on Windows 11 the main window lies on Mica - the title and menu bar open on it, panels and
  editors opaque -, on Windows 10 on acrylic, on Linux and macOS it is opaque. Dialogs in windows of their own and the menus keep acrylic
  ([the look of spark](../ui/styling.md#the-look-of-spark)).
- *Tools > Package Manager (ember)* - it runs `ember find --json`, `ember list --json`, `ember install`, `ember remove` ([ember](ember.md)), *Tools > Toolchain Settings...* (the compilers of Build and Publish), *Tools > Options...*
- *Tools > Open the Package Sources Folder* opens the sources of the standard libraries - the folder `Source` next to `forge`, the one `forge install-standard`
  reads - in the file manager of the system (the same way as *Open Containing Folder* of the solution explorer). *Tools > Install Changed Package Sources*
  runs `forge install-standard`: every package of that folder that is not installed yet or changed since is packed and installed (the same packages as at the
  start of spark or forge, see [packages](../packages/README.md)); the work is shown in the progress popup while it runs, the Build Log has forge's lines
  and the status bar its result.
- *Tools > Install Changed Packages of the Solution...* does the same for the **libraries of the open solution** (or project) - the `packages/` of the fire
  repository, a solution of your own libraries: a dialog lists them with what the package store has of each (*not installed*, *changed since it was installed*,
  *another version is installed*, *same version, not compared*, *up to date*) and ticks the ones that are due (*Only changed* ticks them again, *All*, *None*, a filter).
  *Install* checks, packs and installs each ticked library with `forge install` ([forge](forge.md)) - a library after the ones it needs - in the progress popup
  (with a **Cancel** button that stops the run) and the Build Log; the status bar says how many were installed. A library is compared by the hash of its folder
  with what was installed (the mark `forge install-standard` and `forge install` make in the store); one that was installed some other way and has the same
  version is *not compared* and stays unticked. A project with `versionAutoIncrement` gets its version raised by the install, as with *Pack*
  ([projects](projects.md#the-version)). ([spark.services](../spark/SERVICES.md#packagesources-68_packagesfire-tools--install-changed-packages-of-the-solution))
- *Project > Install Library* installs **one library** the same way - the one selected in the Solution Explorer (a project, or a file or folder of it), else the
  project of the active document, else the only library of the solution - with the same progress popup, Cancel and Build Log; a selected program, or several
  libraries with none chosen, are told in the status bar. *Tools > Install Package File (.fpk)...* asks for a package file and installs it as it is
  (`forge install <file>.fpk`: nothing is built, no version is raised; the package of the same name is replaced).
- *File > Open* (Ctrl+O) can open **several files** at once: Ctrl/Shift+click or Ctrl+A in the dialog ([dialogs](../ui/dialogs.md#the-file-dialogs)), each file in
  its own tab, the last one active; the status bar says `Opened 3 files.` *Save As* chooses one file.
- The Markdown viewer and editor (`.md`), the raster editor for pictures (PNG, BMP, GIF; the extensions `spark.image` and `spark.pixel`, `tools/spark/ext`, with the codecs of the
  package `graphics`; the pixel editor draws with pencil, eraser, fill, picker, line, rectangle and filled rectangle, changes the size (*Size...*) and the kind of the picture
  (*Palette* or truecolor) - each one step of Undo -, keeps a picture with a palette as one and writes PNG or BMP by the ending of the file), the packet viewer (`.fplog`) of the
  device traces
