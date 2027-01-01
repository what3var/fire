# fire einbetten: `fire_embed.h`, libforge, libfirevm

forge und die VM sind auch Bibliotheken: **libforge** übersetzt, **libfirevm** führt aus. Die gemeinsame C-Schnittstelle steht in
`native/abi/fire_embed.h`. Zwei Packages benutzen sie: [forge](../packages/forge.md) (der Compiler in einem fire-Programm) und
[script](../packages/script.md) (Skripte im eigenen Prozess).

```
cc -O2 -fwrapv -DFIRE_FORGE_LIBRARY -c native/forge/forge.c -o libforge.o     libforge  (dazu -lm -lpthread)
cc -O2 -DFIRE_VM_LIBRARY -c native/vm/fire.c -o libfirevm.o                   libfirevm (dazu -lm -lpthread -ldl)
forge build-embed <ordner>              beide als Shared Libraries (libfireforge.so, libfirevm.so; Windows fireforge.dll, firevm.dll; macOS .dylib)
forge amalgamate <datei.c> [--check]    libforge als eine C-Datei (packages/forge/native/libforge.c)
```

Die Programme sind dünn über den Bibliotheken. `forge` ist `main` (die Ordner aus dem eigenen Pfad, `FIRE_TABLES`, `FIRE_PACKAGES`,
`FIRE_NATIVE_ROOT`) und `fcCliMain` - dieselbe Funktion, die die Bibliothek als `fire_forge_main` anbietet. `fire` ist `main` (Befehlszeile,
gepackte Programme, Varianten der Breiten) über `vmRunProgram`, das auch `fire_vm_run` nimmt. Mit `FIRE_FORGE_LIBRARY`/`FIRE_VM_LIBRARY`
fehlt `main`, und die Schnittstelle ist da.

## Die Schnittstelle

Reines C, undurchsichtige Handles und Getter: es gibt keine Strukturen, die Wirt und Bibliothek gleich halten müssten. Ein Wirt kann die Bibliotheken
linken oder mit `dlopen`/`LoadLibrary` laden und die Funktionen nach Namen suchen. Texte sind UTF-8 mit NUL; was ein Getter gibt, gehört dem Handle.
`fire_embed_version()` ist 1.

| Funktion | |
|---|---|
| `fire_forge_new(tables, packages, native)` | ein Compiler: der Ordner mit `prelude.fire`, der Store der Pakete, `native/` (für die Bibliotheken der Pakete, die er baut); `NULL`: `FIRE_TABLES`, `FIRE_PACKAGES`, `FIRE_NATIVE_ROOT`, sonst neben der Bibliothek (`<ordner>/../tables` oder `<ordner>/native/tables` einer Distribution, `<ordner>/Packages`, `<tables>/..`) |
| `fire_forge_compile(f, path, source, length, mode)` | übersetzt wie `forge run` vor dem Start: eine Datei oder ein Projekt (`source` NULL) oder `source` als Text einer Datei `path`; die Bibliotheken der Pakete werden für die VM gebaut. `mode`: `FIRE_MODE_DEFAULT`/`DEBUG`/`RELEASE`/`PERFORMANCE` |
| `fire_compilation_ok`, `_program`, `_package_path` | ob es ein Programm gibt, die Programmdatei (die Bytes von `forge bytecode`), die Ordner ihrer Paketbibliotheken (wie `FIRE_PKG_PATH`) |
| `fire_compilation_diagnostic_count`, `_diagnostic(c, i, FIRE_DIAG_*)`, `_line`, `_column` | die Warnungen, wie sie kamen, dann die Fehler: Schwere, Code (`E4022`, `TC005`), Datei, Meldung und die Zeile, wie forge sie druckt. Was kein Übersetzungsfehler ist (ein Projekt, das nicht zu lesen ist, ein Paket, das nicht baut), ist ein Fehler ohne Code |
| `fire_forge_main(f, argc, argv)` | die Befehlszeile von forge im Prozess: schreibt auf die Ausgabe des `FireForge`, gibt den Exitcode; `serve` lehnt sie ab |
| `fire_forge_set_output(f, write, user)` | wohin `fire_forge_main` schreibt: an den Rückruf (`write(user, stream, data, n)`, Strom 1 stdout, 2 stderr - auch was die Programme von `forge run` schreiben), `NULL` (Vorgabe): stdout/stderr des Prozesses |
| `fire_vm_new`, `fire_vm_set_package_path`, `fire_vm_set_output(vm, write, user, passThrough)` | eine VM: die Ordner der Paketbibliotheken (vor `FIRE_PKG_PATH`), die Ausgabe an einen Rückruf, sonst gesammelt im Lauf, mit `passThrough` die des Prozesses |
| `fire_vm_run(vm, name, program, length, argc, argv)` | führt eine Programmdatei bis zum Ende aus (`argv` sind `Environment.Args`) |
| `fire_run_status`, `_exit_code`, `_text(r, FIRE_RUN_*)` | wie es endete (`FIRE_RUN_ENDED`, `_EXCEPTION`, `_ERROR`, `_TERMINATED`, `_NOT_LOADED`), der Exitcode wie bei `fire` (0, 1, der Code von `terminate`, 2), die Ausgabe, die Fehlerausgabe, Klasse, Meldung und Stack-Trace der Ausnahme, die niemand fing (bei einem Fehler der Runtime dessen Text als Meldung), warum das Programm nicht geladen wurde |

Die Umsetzung: `native/forge/embed.c` und `native/vm/vm_embed.c`.

**Die Ströme.** In der Bibliothek nennt jedes `stdout`/`stderr` der Übersetzungseinheit die Ströme des Aufrufs - bei forge auch `printf`, `puts` und
`putchar`, bei der VM auch die Konsole der Paketbibliotheken. Unter Linux geht das mit `fopencookie`, unter BSD/macOS mit `funopen`, sonst mit einer
temporären Datei, die am Ende übergeben wird. Ein Programm, das `forge run` startet, schreibt über Pipes dorthin (unter Windows am Ende). Unter Windows
setzt `fire_forge_main` stdout/stderr für die Zeit des Aufrufs binär (wie `main` von forge), sonst kämen CR vor LF.

## Mehrere Instanzen, globaler Zustand, `exit`

* **forge**: Frontend, Compiler und Linker hängen am Kontext (`FcCtx`); jede Übersetzung hat ihren eigenen, jeder `FireForge` seine Ordner. Was der
  Builder für den Prozess hält, wird für die Zeit einer Übersetzung aus dem `FireForge` gesetzt, unter einer Sperre (`feLock`): Übersetzungen laufen im
  Prozess nacheinander (die Bibliotheken der Pakete gehen in einen gemeinsamen Store).
* **VM**: der Zustand der Runtime (`fire_rt.h`: die Handle-Tabelle, die Klassen, die GIL, die Handler, ...) ist der des Prozesses. Ein `FireVm` ist
  unabhängig in seinen Einstellungen, aber es läuft **ein Programm zur Zeit** - ein zweites `fire_vm_run` (aus jedem Thread) wartet (`g_vmEmbedLock`).
  Nach jedem Lauf ist nichts mehr da ([VM_C.md](VM_C.md)). Die Shared Library `libfirevm` trägt eine eigene Runtime mit verborgenen
  Symbolen: in einem nativen Wirt (der seine eigene Runtime hat) und in der VM (deren Runtime die von `fire` ist) begegnen sich die beiden nie - darum
  kann ein fire-Programm in beiden Engines Skripte im eigenen Prozess laufen lassen.
* **`exit`**: libforge ruft es nicht. `_exit(127)` steht nur in den Kindern nach `fork`, `_exit` am Ende von `forge serve` (darum lehnt
  `fire_forge_main` `serve` ab); `abort` gibt es bei einer Ausnahme ohne Handler (ein Fehler in forge) und ohne Speicher. Die VM beendet ein Skript über
  `exitJump` (`fatal`, `terminate`, eine Ausnahme), nicht den Prozess. `vmExecVariant` (`execv` der Variante anderer Breiten) gibt es nur im Programm
  `fire`; die Bibliothek sagt, welche VM das Programm braucht (`FIRE_RUN_NOT_LOADED`).

**Was im Prozess geteilt bleibt:**

| Wo | Zustand | Warum |
|---|---|---|
| `diag.c`, `tools/report.c` | `fcOnReport`, `fcMonitorStepHook`, `fcBg...`; `frLock`, `frEnded`, ... | Haken, Bericht und Abbruch der Befehlszeile (`--report json`, `FIRE_PROGRESS_LINES`); eine Übersetzung der Bibliothek lässt sie leer |
| `linker.c` | `fcProcessStackTrace` | `--stacktrace` der Befehlszeile |
| `typechecker4.c` | `fcLinkClassMeta` | während des Links eines Plugins gesetzt (`gen/native.c`, `build/plugin.c`); gehört eigentlich in `FcCtx` |
| `build/` | `nbBaseDirectory`, `nbNativeRoot`, `nvStoreRoot` | die Ordner (Toolchain, `native/`, Store) - in der Bibliothek je Übersetzung aus dem `FireForge` unter `feLock` |
| `build/`, `project/` | Haken und Optionen von build, test und publish | die der Befehlszeile |
| `build/cvm.c` | `nvKey` | Cache des Hashes der Quellen der VM (für den Prozess gültig: die Quellen ändern sich nicht) |
| `native/vm`, `fire_rt.h` | `g_vmCur`, `g_slots`, `g_handlers`, die Klassen, ... | die Runtime des Prozesses; ein Lauf zur Zeit |
| `vm_embed.c`, `fire.c`, `vm_pkg.c` | `g_vmEmbedNote`, `g_vmOut`/`g_vmErr`, `g_vmOutcome`, `g_vmPkgPathFirst` | der eine laufende Lauf, unter `g_vmEmbedLock` |

## Die Shared Libraries (`build-embed`)

`forge build-embed <ordner>` baut beide mit dem optimierenden C-Compiler der Maschine und `-fvisibility=hidden` - nur `fire_embed.h` verlässt
die Bibliothek. Jede bekommt einen Stempel `.key` (SHA-256 der Dateien unter `native/forge`, `vm`, `base`, `tables`, `runtime`, `abi`, `platform`); ein
Ordner mit aktuellen Stempeln gilt. Ein Programm, das `script` importiert, bekommt sie von selbst (`neEnsureFor`, `build/embedlib.c`): neben forge, wenn
sie dort aktuell sind, sonst im Cache der VM (`<LocalApplicationData>/fire/vm/<rid>/`, beim ersten Mal gebaut - das dauert rund eine Minute). forge gibt den
Ordner seinen Programmen als `FIRE_EMBED_PATH`. Die Brücken suchen in `FIRE_EMBED_PATH`, den Ordnern von `FIRE_PKG_PATH`, neben ihrem eigenen Modul (der
Bibliothek des Pakets) und neben dem laufenden Programm.

Ein gepacktes Programm der VM (`forge build --engine vm`), das `script` importiert, trägt libfirevm im Payload. `forge package-dist` legt beide
Bibliotheken in den Ordner (`--no-embed`: nicht).

## Warum `script` im Prozess läuft und nicht als Kind `fire`

Die Ausnahme eines Skripts kommt so ohne Umweg als Daten an (Klasse, Meldung, Trace), nicht aus dem Text von stderr, und die Schnittstelle prüft sich
selbst: ein Wirt in C, der fire einbettet, ist genau `fire_vm_run`. Die Grenzen: ein Skript zur Zeit; ein Skript, das abstürzt oder nicht endet, hält den
Wirt (kein Abbruch von außen); Werte gehen als Text und Bytes hinüber, nicht als Objekte. Ein Kindprozess `fire` wäre der Weg für Abbruch und Zeitlimit.

<a id="phase-d-schritt-8-libforge-als-eine-datei-im-package-forge"></a>
## libforge als eine Datei im Package `forge`

Ein forge, das für ein anderes Ziel gebaut ist (`forge build tools/forge.fire --engine native -t <ziel>`), braucht libforge für dieses Ziel - im
Programm. Darum trägt das Package `forge` libforge als **eine C-Datei**: `forge amalgamate` setzt `native/forge/forge.c` mit allem, was es einbindet, zu
`packages/forge/native/libforge.c` zusammen. Das ist genau, was der Präprozessor sieht: jedes `#include "..."` relativ zur einbindenden Datei, jedes
Mal eingesetzt; `#include <...>` bleibt. Die Quellen selbst passen nicht in den Mechanismus der Paket-Natives: dort liegen Header flach nach ihrem
Dateinamen, und ein eingesetzter Header kommt nur einmal - forge hat Unterordner, doppelte Dateinamen und Tabellen, die es mehrfach einbindet.

Die Datei hängt nur von den Quellen ab (keine Zeiten, keine absoluten Pfade). **Sie muss nach jeder Änderung unter `native/forge` (und `native/base`,
`abi`, `tables`, dem Deflater von `packages/compression`) neu geschrieben werden**; `forge amalgamate <datei> --check` sagt, ob sie aktuell ist.

Das Paket nennt sie als **Einheit** (`native.units`, [natives](../packages/natives.md)): eine C-Datei, die nicht in die Datei des Programms eingesetzt, sondern
**für sich übersetzt und dazugelinkt** wird. So treffen Makros, `static`-Funktionen und Systemheader von forge die des Programms nicht; nach außen sichtbar
sind nur `fire_embed.h` und Namen mit `fc`/`fb`.

* **Im nativen Build** (`build/builder.c`, `build/pkglib.c`) wird die Datei neben das Programm kopiert (`fire_unit_<import>.c`), mit dem C-Compiler und den
  Optionen des Programms ohne Warnungen (`-w`) übersetzt und dazugelinkt; jede Einheit des Programms bekommt `-DFIRE_PKG_UNITS_<IMPORT>`. Mit dem Define
  ruft die Brücke die Funktionen von `fire_embed.h` direkt, ohne ihn lädt sie die Shared Library.
* **In der Bibliothek des Pakets für die VM** liegen das Objekt (`-fPIC`, `-fvisibility=hidden`) und der Define ebenso.
* **Mit linkage `static`/`shared`** (`build/linkage.c`) wird die Einheit einmal mit der Bibliothek des Moduls des Pakets übersetzt und in sie gelegt; der
  Schlüssel des Moduls im Cache nimmt die Bytes der Einheit dazu. Ein **Plugin** ruft die Natives seines Programms und braucht die Einheit nicht selbst.
  Prüfung: `tests/package-units-linkage.sh <forge> [gcc|tcc]`.
* **Open Watcom und `custom`** lehnen ein Paket mit `units` ab: `custom` baut mit einem fremden Befehl, der nur die Dateien des Programms kennt,
  und Open Watcom übersetzt keine Einheit wie libforge.

**libfirevm bleibt eine Shared Library**: ihre Runtime hat dieselben externen Namen wie die Runtime des Programms (`g_slots`, `g_enums`, ...). Zwei davon
in einem Programm gingen nur mit Werkzeugen, die nicht jeder Compiler hat (`objcopy --localize-hidden`; tcc und MSVC nicht).

`tools/forge.fire` ist ein forge aus diesem Package: `#import "forge"` und `terminate(Forge.Compiler.Main(Environment.Args))`.

## Prüfung

`packages/forge/testing` und `packages/script/testing` laufen mit `forge test` in der VM und mit `--engine native`: ein Programm übersetzt und startet ein
Skript, zwei Skripte teilen keinen Zustand, ein Übersetzungsfehler kommt als Daten, eine Ausnahme des Skripts fängt der Wirt, `terminate` und ein Fehler der
Runtime, ein Skript mit `#import "io"`, die Befehlszeile mit gesammelter Ausgabe.

## Offen

* `script` für andere Ziele braucht libfirevm für das Ziel: ein natives Programm, das `script` importiert, findet libfirevm nur auf der Maschine, für die
  forge sie baut.
* `fcLinkClassMeta` in den Kontext; Übersetzungen nebeneinander (heute nacheinander unter `feLock`).
* Abbruch eines laufenden Skripts, Zeitlimit, stdin für ein Skript.
* `script` unter Windows und macOS ist nicht geprüft.
