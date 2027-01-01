# Automation: Build-Actions, Skripte, Installer

**Vom Besitzer freigegeben am 27.12.2026, wird stufenweise gebaut ([Bauplan](#8-bauplan)). Gebaut: die Stufen 1 bis 10 (Build-Actions, Ordner, spark, `tag`, der Rahmen in der VM, die Skripte in forge, die Frage in spark).** Alles andere ist Entwurf. Grundlage ist das Konzept des Besitzers mit seinen Ergänzungen ([DECISIONS.md](../DECISIONS.md), letzter Abschnitt "Automation: ..."),
hier die Teile Publishing, FileType / BuildAction, Scripting-Strukturen und Installer; "Sim-Output" steht in [SIM_OUTPUT.md](SIM_OUTPUT.md). Seine Punkte gelten; wo sie sich
mit dem Bestand oder untereinander stoßen, steht es in [Kollisionen](#kollisionen), was er entschieden hat, in [Antworten](#antworten-des-besitzers).
Der Bestand: [Projekte](../tools/projects.md), [`forge plan --json`](PLAN_JSON.md), [Generatoren](GENERATORS.md), [Sandbox](SANDBOX.md), [forge](../tools/forge.md).

## Kurz

* Jede Datei und jeder Ordner hat **genau eine Build-Action**: `build`, `asset`, `ignore`, `automation`, `native`. Fast immer folgt sie aus dem Ordner und dem Dateityp;
  im Projekt steht nur, was davon abweicht.
* Alles Gebaute liegt in `out/`, `obj/` und `pub/`, je Ziel ein Ordner, F5 in `debug`.
* `automation/build.fire` und `automation/publish.fire` steuern Build und Publish. Ohne sie macht forge dasselbe wie die Standard-Skripte - **mit demselben Code**: die Schritte
  liegen in forge, ein Skript ruft sie nur auf.
* Ein Skript läuft in einem eigenen Prozess in der VM, in einem **Rahmen**: es liest und schreibt nur in der Solution, ohne Netz, ohne andere Programme. Was darüber hinausgeht, steht im Projekt
  und wird einmal bestätigt. Adminrechte bekommt ein Skript nie. Öffnen eines Projekts führt kein Skript aus.
* Publish einer Solution füllt je Ziel **einen** Ordner. Projekte mit dem Tag `installer` kommen zuletzt und packen ihn ein.
* Ein Manifest der installierten Dateien und Änderungen macht Update und Deinstallation sicher: gelöscht wird nur, was darin steht.

## 1. Build-Actions

**Gebaut (Stufe 1)** in forge; beschrieben für den Benutzer in [Projekte](../tools/projects.md#build-actions). Offen sind die Teile von spark (Stufe 3) und die Regeln für Dateien der Solution (Stufe 4).

### Die Actions

| Action | Dateitypen, die sie nehmen kann | Was geschieht | Name bisher |
|---|---|---|---|
| `build` | `.fire .script .fi .fic .fxml .biscuit .fdata`, die Muster der [Generatoren](GENERATORS.md) der referenzierten Bibliotheken, `.rc .res` | wird übersetzt; `.rc`/`.res` kommen als Win32-Ressourcen in ein Programm für Windows | `build`, `win32Resource` |
| `asset` | jede | wird mit seinem Pfad neben das Programm kopiert, nicht gebaut | `copy`, `copyAlways` |
| `ignore` | jede | weder gebaut noch kopiert | `ignore`, `exclude`, `excludedDirectories` |
| `automation` | `.fire .script .fi .fic .fxml .fdata`, die Muster der Generatoren, dazu `.biscuit` und `.fsim` für die Simulation | gehört zu den Skripten oder zur Simulation, nie zum Programm | neu |
| `native` | `.c .cc .cpp .cxx .h .hh .hpp` | Natives des Projekts | `native/**` |

* **`copyAlways` wird eine Option von `asset`**: `"settings.ini": { "action": "asset", "always": true }`. Sie wird selten gebraucht: `asset` kopiert schon, wenn die Datei neuer
  ist oder eine andere Größe hat.
* `native.sources` ist ohne Angabe "alle Dateien mit der Action `native`" statt `native/**`. Eine Liste dort (Reihenfolge, `platformSources`) gilt weiter. Ohne den Abschnitt `"native"` im Projekt wirkt
  die Action nicht, denn die Sprache (C oder C++) muss gesagt sein; forge gibt dann einen Hinweis.
* `new Resource("logo.png")` bettet die Datei weiter ein, **egal welche Action** sie hat: der Code nennt sie.

### Welche Action gilt

Die erste passende Zeile entscheidet:

| # | Regel | Beispiel |
|---|---|---|
| 1 | der Eintrag der Datei | `"old/readme.txt": "asset"` |
| 2 | das letzte passende Muster | `"**/*.ini": "asset"` |
| 3 | der Eintrag des nächsten Ordners darüber (tiefster gewinnt; ein Ordner endet mit `/`) | `"data/": "asset"` |
| 4 | der feste Ordner | `native/` → `native`, `automation/` → `automation`, `out/`, `obj/`, `pub/` → `ignore` |
| 5 | Projekt und Solution | `build` |

Danach der Dateityp: kann die Action den Typ nicht nehmen, ist es `ignore` (`native/README.md`, `src/logo.png`); nur `.rc` und `.res` sind auch unter `native/` `build`. Nennt der Eintrag einer Datei
`automation` oder `native` und passt der Typ nicht (`"readme.md": "native"`), ist das ein Fehler des Projekts. `"readme.md": "build"` ist keiner: das hieß bisher "wie ohne Eintrag" und heißt es weiter. Ordner sind immer Ordner: `src/images/` hat `build`, die Bilder darin `ignore`.

* **Nicht betreten** werden Ordner mit `ignore`, außer für genau benannte Dateien darin (Regel 1). So kostet ein großer Ordner nichts, wie bei `excludedDirectories`.
* **Fest und nicht überschreibbar `ignore`:** `out`, `obj`, `pub`, dazu wie heute `bin`, `native/out`, `.git`, `.vs`, `node_modules`, versteckte Ordner, Ordner mit `.firepublish`, die
  Ordner anderer Projekte und was die `.gitignore` nennt. `templates/`: `ignore`, eine Datei dort zählt nur mit eigenem Eintrag. Der Ordner der Notizen ist einer wie jeder andere: eine Quelle darin wird gebaut. `testing/`: `build`, aber nur für `forge test`.
* **`exclude`** ist ein Muster mit `ignore`, das vor `buildActions` gilt; **`excludedDirectories`** schließt den Ordner ganz, auch für darin genau benannte Dateien - so wie bisher.
* **Mit `"files"`** sind nur die Dateien dort Quellen; für `asset` und Win32-Ressourcen gilt dann nur, was in `buildActions` steht.
* **Der Zustand "undecided" entfällt**, jeder Ordner hat ja eine Action. `includedDirectories` hat damit keine Bedeutung mehr.
* Ob Publish neu bauen muss, prüft forge an allen Inhalten des Projekts und an den Dateien, die ein `new Resource("...")` der Quellen nennt; sonst bemerkte es ein geändertes
  Bild in einem Ordner mit `ignore` nicht.

### Win32-Ressourcen

`.rc` und `.res` haben `build`, ohne Eintrag. Das hat Folgen:

| Fall | Was geschieht |
|---|---|
| der Eintrag `win32Resource` in einem Projekt | wird als `build` gelesen; `forge migrate` schreibt `build` |
| eine `.rc`/`.res`, die heute ohne Eintrag im Projekt liegt | **würde ab jetzt gelinkt** - auch ihre Versionsinfo und ihr Symbol 1, und die gehen vor denen der Einstellungen. `forge migrate` trägt für sie `ignore` ein, damit nichts anders wird; ohne Umstellung nennt forge beim Bauen für Windows jede gelinkte Datei im Log |
| eine `.rc`, die nur eine andere einbindet | forge erkennt `#include "strings.rc"`: Sie wird nicht einzeln übersetzt; der Plan sagt `includedBy`, der Explorer zeigt es ab Stufe 3 ("eingebunden von app.rc"). Nicht erkannt werden Namen aus Makros und `<...>`; dort braucht es `ignore` |
| `app.res` neben `app.rc` (Visual Studio legt sie so ab) | nur die `.rc`, mit Zeile im Log - beide zusammen wären jede Ressource doppelt. Ein eigener Eintrag für die `.res` gilt trotzdem |
| dieselbe Kennung in zwei Dateien | Fehler des Linkers wie heute |
| ein Generator nimmt `*.res` | er geht vor; so ein Fall liegt in `tests/ide/generator-sandbox` |
| ein Projekt mit `"files"` | nur, was dort oder in `buildActions` steht, wie bei Quellen |
| eine Bibliothek | wird **nicht** gelinkt, wie heute (Kennungen zweier Bibliotheken stießen zusammen), jetzt mit Zeile im Log. Wer sie braucht, nimmt sie ins Programm |
| andere Ziele als Windows, tcc, Open Watcom | ausgelassen mit Zeile im Log, wie heute |

### Gespeichert werden nur Abweichungen

So hat es der Besitzer freigegeben. Der Vergleich, der dafür spricht:

| | jede Datei im Projekt (mit Abgleich beim Laden) | nur Abweichungen |
|---|---|---|
| zwei Zweige fügen je eine Datei ein | **Konflikt** in der Projektdatei, wenn beide an derselben Stelle der Liste landen (mit git ausprobiert), und beim Laden schreibt der Abgleich weitere Änderungen | die Projektdatei ändert sich nicht |
| Datei kommt von außen (git, Dateimanager) | erst nach dem Laden in spark dabei; ein Bau auf dem Server müsste selbst abgleichen | sofort dabei |
| 6000 Bilder in einem Ordner | 6000 Zeilen | eine: `"images/": "asset"` |

Einzeln sichtbar und änderbar ist trotzdem jede Datei: `forge plan` nennt alle mit ihrer Action, spark zeigt sie. Eine feste Liste mit Reihenfolge gibt es weiter mit `"files"`
(20 der 281 Projekte im Repository). `buildActions` schreibt spark nach Pfad sortiert, damit zwei Zweige selten dieselbe Stelle treffen.

```json
"buildActions": {
  "data/": "asset",                                         // ein Ordner mit allem darin
  "old/": "ignore",                                         // nicht im Build
  "res/old.rc": "ignore",                                   // sonst wäre sie eine Win32-Ressource des Programms
  "settings.ini": { "action": "asset", "always": true }     // bei jedem Build kopieren
}
```

### Verschieben, kopieren, von außen

Damit ist die Regel des Besitzers fast von selbst erfüllt: **ein Eintrag der Datei wandert mit, alles andere folgt dem neuen Ordner.**

| Was | Ergebnis |
|---|---|
| `a.fire` von `src/` nach `automation/` | `automation` |
| `a.fire` nach `old/` (`ignore`) | `ignore`; zurück nach `src/`: wieder `build` |
| `help.txt` mit dem Eintrag `asset` nach `src/` | bleibt `asset`; der Eintrag bekommt den neuen Pfad |
| `logo.png` (automatisch `ignore`) nach `data/` (`asset`) | `asset` |
| ein Ordner mit Eintrag, auch kopiert | sein Eintrag und die darin wandern mit bzw. werden kopiert |
| dasselbe von außen | die Datei folgt dem Ordner; ein Eintrag, dessen Datei fehlt, wirkt nicht |

Einträge ohne Datei zeigt spark als Hinweis in der Fehlerliste mit *Eintrag löschen* und - wenn genau eine neue Datei gleich heißt - *Auf ... übertragen*. forge schreibt die
Projektdatei dafür nicht um: nach einem Wechsel des Zweigs kommt die Datei vielleicht zurück.

**Solution.** Sie hat dieselben Regeln für die Dateien neben ihren Projekten. `build` heißt dort: die Projekte werden gebaut. Eine lose `.fire`-Datei neben den Projekten gehört zu
keinem Programm und wird nicht übersetzt. Nützlich sind `automation/` und `asset`: `"LICENSE": "asset"` in der `.firesln` legt die Datei beim Publish in den gemeinsamen Ordner.

### Übergang und Umbau

* Die alten Namen werden weiter gelesen: `copy` = `asset`, `copyAlways` = `asset` mit `always`, `win32Resource` = `build`, `exclude` und `excludedDirectories` = `ignore`,
  `includedDirectories` ohne Wirkung. spark schreibt nur die neuen; `forge migrate <projekt|solution>` stellt eine Datei um (mit `--check` nur zeigen).
* Ein Projekt ohne Einträge hat dieselben fire-Quellen wie bisher. Anders wird es nur für `.rc`/`.res` (oben), Quelltext unter `automation/`, `out/`, `pub/` und `.fire`-Dateien unter `native/`; forge nennt
  Quelltext unter `automation/` (solange es dort kein Skript gibt) und `native/` im Log, bis ein Eintrag da ist.
* **`forge migrate`** rechnet die Listen des Projekts nach den alten und den neuen Regeln (Quellen, Tests, Kopien, Natives, Win32-Ressourcen). Wo sie sich unterscheiden, trägt es die Action ein, die
  alles beim Alten lässt; geht das nicht, schreibt es nicht und nennt die Dateien. Kommentare und Reihenfolge der Projektdatei bleiben.
* **Geprüft:** alle 282 Projekte des Repositorys haben vor und nach dem Umbau, ohne und mit `forge migrate`, dieselben Quellen, Kopien, Natives und Win32-Ressourcen. Umgestellt sind sechs
  (alle bis auf spark in `tests/`); `tests/ide/plan-folders` behält die alten Namen als Test.

| Teil | Änderung |
|---|---|
| `native/forge/project` (gebaut) | `projectmodel.c` (Actions, Einträge für Ordner), `projectfiles.c` (die Tabelle oben), `workspace.c` (Natives, Kopien, Win32-Ressourcen), `publisher.c` (eingebettete Dateien im Stempel), `migrate.c` |
| `forge plan --json` | gebaut: je Projekt `items` und `notes`, `folders` mit `action` ([PLAN_JSON](PLAN_JSON.md)); `state`, `copyFiles` und `ignoredFiles` bleiben; spark liest `items`. Auch gebaut: `items`, `buildActions` und `problems` der Solution, `tag`. Offen: `automation` (die zwei Skripte, ihre Dateien, ihr `needs`, Probleme) |
| spark, Explorer (gebaut) | Kontextmenü *Build Action* > die fünf und *Wie der Ordner*, auch für mehrere; blass ist nur, was ein Eintrag oder ein Ordner auf `ignore` setzt - ein Bild, das nur wegen seines Typs `ignore` hat, sieht normal aus. *Exclude from Project* schreibt `ignore` (und wie bisher die `.gitignore`) |
| spark, Eigenschaften | an Datei und Ordner die Action mit Herkunft ("asset, vom Ordner data/"); Projekt: *Tag*, die Namen der Skripte |

**In spark gebaut (Stufe 3)**; für den Benutzer: [Build actions in the explorer](../tools/spark.md#build-actions-in-the-explorer). Genauer als oben:

* Der Eintrag wird auch dann geschrieben, wenn ein Muster in `buildActions` oder `exclude` mitreden könnte - nur forge weiß, was das Muster ergibt.
* *Exclude from Project* schreibt eine Zeile in die `.gitignore`, der Ordner verschwindet deshalb aus dem Baum wie bisher (*Show Excluded Folders* zeigt ihn). *Build Action* > *Ignore* lässt ihn blass stehen.
* Was in spark gelöscht wird, nimmt seinen Eintrag mit; was außerhalb verschwindet, meldet die Error List.

## 2. Ordner der Ausgabe

**Gebaut (Stufe 2)** in forge und spark; für den Benutzer steht es in [Projekte](../tools/projects.md#build-folders). Anders als hier entworfen:

* Die Statistik (`.stats.json`) liegt weiter neben dem Programm, das `.fbc` von F5 in `out/debug/`: beides wird dort gesucht. In `obj/` liegen Objektdateien, fertige Programme und Stempel.
* Debug nativ übersetzt immer im selben Ordner (`out/natives-debug/c/`, danach geleert), denn die Debug-Infos nennen den Pfad; sonst träfe nie eine Objektdatei.
* `obj/` wird nur benutzt, wenn das Programm an seinen Platz in `out/` geht. Mit `-o` oder `output` bleibt es beim Cache des Benutzers.
* Läuft das Programm noch und ist seine Datei gesperrt (Windows), fragt spark nicht, sondern nimmt für diesen Start einen anderen Namen (`App-run<Zahl>.exe`); der nächste Bau räumt ihn weg.
* *Clean* legt die `sdkconfig` nach `native/<ziel>/`; erst wenn sie dort liegt, gleicht spark sie vor jedem Bau ab. So bekommt niemand ungefragt eine erzeugte Datei in den Quelltext.
* `packages` und `generated` sind als Name eines Ziels ebenfalls ein Fehler.
* Zwei Projekte, die in `pub/$arch$/` eine Datei gleichen Namens mit verschiedenem Inhalt ablegen, sind ein Fehler. `clean` leert den Ordner einmal je Lauf und nur, wenn alle Projekte dabei sind, die dorthin gehen.
* Ein Build einer einzelnen Datei in spark geht ebenfalls nach `out/debug/` oder `out/$arch$/` neben ihr (`forge build x.fire --project-folders`), nicht mehr nach `bin/`. Ohne die Option bleibt `forge build x.fire`, wie es war.

Vorgabe des Besitzers. Alle liegen neben der Projektdatei, `pub/` neben der Solution (ohne Solution neben dem Projekt):

| Ordner | Inhalt | Heute |
|---|---|---|
| `out/debug/` | was F5 startet: Programm, seine gemeinsamen Bibliotheken, Assets | ein Ordner im Temp (`spark-run`), `bin/<ziel>-dbg/` |
| `out/natives-debug/` | das erzeugte C, die Natives des Projekts für die VM, ESP-IDF-Projekt unter `esp32/idf/` | `<programm>.src/`, `obj/native/`, `native/out/<ziel>/idf/` |
| `obj/debug/` | Objektdateien, `.fbc`, Stempel, Statistik (`.stats.json`) | verteilt |
| `out/$arch$/`, `out/natives-$arch$/`, `obj/$arch$/` | dasselbe für den Build eines Ziels | `bin/<ziel>-rel/`, `bin/<ziel>-perf/`, `bin/vm-rel/` |
| `pub/$arch$/` | Publish | `publish/<projekt>/` |

**`$arch$` ist Ziel und Prozessor**: `linux-x64`, `windows-x64`, `windows-x86`, `macos-arm64`. Heute kennt ein Ziel nur `windows`; auf welchem Prozessor es läuft, entscheidet die Toolchain. forge fragt
sie danach (`-dumpmachine`, bei MSVC ihr Ordner) und nimmt ohne Toolchain den dieser Maschine. Ziele mit nur einem Prozessor und eigene aus `fire.native.json` heißen wie das Ziel:
`esp32`, `wasm`, `dos16`, `my-board`. `debug` und `natives-...` sind als Name eines Ziels ein Fehler.

**Was nicht im Namen steht.** Engine, Modus, `--quick` und Compiler ändern `out/$arch$` nicht: er enthält den **letzten** Build (vom Besitzer so bestätigt). Der Stempel in `obj/` weiß, wie er entstand;
passt er nicht, wird neu gebaut.

**`obj/` hält die Objektdateien je Buildtyp getrennt** (Vorgabe des Besitzers), damit ein Wechsel hin und her nicht alles neu übersetzt. Der Buildtyp ist Engine, Modus und Quick, der Name ein Unterordner:

```
obj/linux-x64/release/        Objektdateien und Stempel des nativen Release-Builds
obj/linux-x64/performance/
obj/linux-x64/quick/
obj/linux-x64/vm/             .fbc, Natives für die VM
obj/debug/vm/, obj/debug/native/
```

* Jeder Unterordner hat seinen eigenen Stempel. Zurück zu Release heißt: die Quellen sind unverändert, die Objektdateien passen, es wird nur gebunden - oder gar nicht, wenn das fertige Programm noch im Cache liegt.
* **Größe:** je Buildtyp bleibt nur der letzte Stand, keine Geschichte: was der neue Build nicht mehr braucht, löscht er in seinem Unterordner. Andere Compiler und Optionen desselben Buildtyps
  ersetzen den Stand (der Stempel nennt sie). Es sind also höchstens so viele Stände wie Buildtypen, die jemand benutzt.
* *Clean* löscht `obj/` ganz, also alle Buildtypen aller Ziele.

| Fall | Ordner | Was dabei zu beachten ist |
|---|---|---|
| Modus Debug, gleich für welches Ziel | `out/debug/` | Debug für den ESP32 ersetzt das Debug-Programm des PCs; das IDF-Projekt bleibt, weil es unter `natives-debug/esp32/` liegt |
| Release nach Performance, nativ nach VM | `out/linux-x64/` | überschreibt; beides nebeneinander: `-o` oder `output` |
| `--quick` | `out/$arch$/` | Publish sieht im Stempel "quick" und baut neu; ein Testbuild wird nie versehentlich veröffentlicht |
| F5, während das Programm noch läuft | `out/debug/` | unter Windows ist die Datei gesperrt: spark fragt, ob es das laufende beenden soll |
| Bibliothek (`.fpk`) | `out/Core-1.2.0.fpk`, `pub/packages/` | ein Package hat keinen Prozessor |
| ohne Projekt (einzelne Datei) | Temp, wie heute | |
| Generatoren, übersetzte Skripte | `obj/generated/`, `obj/automation/` | gelten für jedes Ziel |

* **Was zum Starten gebraucht wird, liegt in `out/$arch$/`**, auch gemeinsame Bibliotheken: Windows sucht DLLs neben dem Programm. `natives-...` braucht nur, wer das C ansehen oder weiterbauen will.
* **`sdkconfig`** ist eine Einstellung des Menschen, kein Ergebnis, und *Clean* löschte sie in `out/` mit. Sie zieht nach `native/esp32/sdkconfig` in den Quelltext: forge kopiert sie vor
  dem Bau ins IDF-Projekt und nach `menuconfig` zurück.
* **`.gitignore`:** spark schreibt beim Anlegen `/out/`, `/obj/`, `/pub/` hinein (mit *Sync .gitignore*).
* **Clean** löscht `out/` und `obj/` des Projekts; `pub/` nur `Clean(CleanTarget.Publish)`. Die Schranken von heute bleiben (nie ein Ordner mit Quelltext).
* **Umzug:** nichts wird verschoben. forge baut in die neuen Ordner; *Clean* nimmt alte Ausgaben (`bin/<ziel>-<modus>/`, `native/out/`) mit, nachdem es eine `sdkconfig` von dort nach `native/`
  gerettet hat. Ein altes `publish/` bleibt liegen, das hat vielleicht jemand weitergegeben. Die Einstellungen `output` und `publish.targets` gelten weiter. Anzupassen sind
  `pjOutputFolder` und die Stellen, die `bin` kennen: Explorer, Suche, *Clean* und Watcher in spark, die Tests, Doku. `Makefile` und `build.bat` geben ihre Ordner selbst an.

## 3. Skripte

**Gebaut (Stufe 6)** in forge und im Package `automation`; für den Benutzer: [Build and publish scripts](../tools/automation.md), [das Package](../packages/automation.md). Die Frage in spark
und `--debug-script` kamen mit Stufe 7. Noch nicht: die Installer (ab Stufe 11). Genauer oder anders als unten:

* **Das übersetzte Skript liegt beim Benutzer** (`<LocalApplicationData>/fire/cache/automation/<schlüssel>/`), nicht in `obj/automation/`: im Projekt könnte ein fremdes Zip ein fertiges Programm mitbringen,
  das zu harmlosem Quelltext bestätigt würde, und ein Skript könnte das Programm eines anderen ersetzen. `obj/automation/` ist `Project.WorkDirectory`.
* **stdout und stderr des Skripts sind zwei Leitungen.** Eine Anfrage steht auf stdout; in einer gemeinsamen Leitung könnte eine Meldung sie zerreißen.
* **`forge run`, `forge test`:** `Build()` des eigenen Projekts sagt nur, wo das Programm liegen würde (`Program` ist leer); übersetzt wird danach, im Prozess, der es ausführt. Bei `forge bytecode` (F5) ist
  `Build()` der Bau selbst. Fehlt es im Skript, baut forge danach.
* **`publish.fire` ohne `build.fire`:** ein Build startet und fragt nichts.
* **Ohne `Build()` im Skript** entsteht bei `build` und `publish` kein Programm. Nur ein Publish ohne `publish.fire`, das ein Programm braucht, baut es dann selbst.
* **Während forge für ein Skript baut, kopiert oder löscht, steht dessen Prozess still** - sonst könnte ein Thread nach der Prüfung eines Pfads einen Link dorthin legen.
* **Liegt ein Projekt im Ordner seiner Solution**, gehört das gemeinsame `automation/` dem Projekt.
* `versionAutoIncrement` zählt wie ohne Skript, beim Bau in forge und je Lauf einmal; `BuildResult.Version` nennt die neue Nummer, `Project.Version` die vom Anfang.

### Finden

```json
"tag": "installer",
"automation": {
  "build": "automation/build.fire",                          // Vorgabe, wenn die Datei da ist; "" schaltet das Skript ab
  "publish": "automation/publish.fire",
  "references": [ { "project": "../Tools/Helpers.fireproj" } ],  // Bibliotheken nur für die Skripte
  "needs": { "run": [ "signtool" ] }                         // was über den Rahmen hinausgeht (unten)
}
```

Dasselbe gilt in der `.firesln`; ihr `automation/` liegt neben ihr. Ein genanntes Skript, das fehlt, ist ein Fehler; fehlt die Standarddatei, baut forge ohne Skript.

**Was zum Skript gehört:** alle Dateien des Projekts mit der Action `automation` (`.fire`, `.fxml`, was die Generatoren der `references` nehmen), der Einstiegspunkt
zuletzt. Der jeweils andere Einstiegspunkt, `.biscuit` und `.fsim` bleiben draußen. Code auf oberster Ebene darf nur im Einstiegspunkt stehen, wie in einer Bibliothek. Die Klassen
des Programms selbst sind nicht dabei (sie sind vielleicht für einen ESP32 geschrieben); gemeinsamer Code gehört in eine Bibliothek. Skripte der
Projekte sehen die Klassen der Solution nicht - auch dafür die Bibliothek. Mit `.fxml` kann ein Skript ein Fenster zeigen; auf einem Server ohne Bildschirm scheitert das mit der Meldung der VM.

**Für die [Simulation](SIM_OUTPUT.md)** stehen dieselben Dateien, hier mit `.biscuit` und `.fsim`, im Plan (`automation.files`).

### Übersetzen und starten

* **Ein eigener Prozess in der VM**, wie bei den Generatoren - ein Skript, das hängt oder abstürzt, nimmt forge nicht mit, und der Rahmen gilt für den ganzen Prozess. libfirevm in
  forge geht nicht: sie führt ein Programm zur Zeit aus und lässt sich nicht von außen abbrechen ([EMBED](EMBED.md)).
* Immer für die Maschine, auf der gebaut wird, mit `int` 64 und `float` 64 Bit, egal was das Projekt sagt; `#if AUTOMATION` ist gesetzt. Beim Bauen für einen ESP32 oder für Windows unter
  Linux läuft das Skript also auf dem PC.
* Das übersetzte Skript liegt in `obj/automation/<schlüssel>/`; der Schlüssel nimmt Quellen, Bibliotheken, Packages und forge selbst, wie bei Generatoren.
  Gemessen (Linux, geteilte Maschine): das Standard-Publish-Skript mit einer Attrappe des Packages übersetzen 0,2 s, danach starten 8 ms.
* **forge macht die Arbeit, das Skript bittet darum.** Jeder Aufruf der API ist eine Zeile JSON mit einer Marke auf stdout, die Antwort eine Zeile auf stdin. Alles andere auf stdout
  ist Log. Damit gelten in jedem Schritt die ungespeicherten Texte des Editors (`--overlay`), der Bericht, der Abbruch, der Cache und der Rahmen, und das Package braucht keine Natives.
  Preis: `stdin` gehört dem Protokoll; nach einem Kennwort fragt `Script.Secret`.

### Wann welches Skript läuft

| Aufruf | Skripte |
|---|---|
| `forge build App.fireproj`, *Build* | erst `build.fire` der referenzierten Projekte (in Build-Reihenfolge, je Lauf einmal - es kann Quelltext erzeugen), dann das eigene |
| `forge run`, `forge test`, F5 | dieselben; hat das eigene Skript nicht gebaut, tut forge es danach |
| `forge build All.firesln --all`, *Build Solution* | `build.fire` der Solution; ihr `Build()` stößt die Projekte wie oben an. Ohne `--all` baut `forge build All.firesln` wie heute nur das Startprojekt |
| `forge publish All.firesln` | `publish.fire` der Solution, darin die der Projekte |
| `forge publish ... -p App` | nur `publish.fire` von App |
| Öffnen, Analyse (`serve`), `plan`, `diagnostics`, *Clean* | **nie eines** |
| ein installiertes Package | nie: `automation/` kommt nicht in die `.fpk` |

**Rekursion.** `Build()` auf dem eigenen Projekt ist in `build.fire` der eingebaute Build, nicht wieder das Skript; ebenso `Publish()` in `publish.fire` und beides in den Skripten der Solution. `Build()` in
`publish.fire` läuft dagegen über `build.fire`. Ein anderes Projekt läuft immer über sein Skript. Schließt sich ein Kreis, endet der Lauf mit der Kette:
`App (build.fire) -> Tool (build.fire) -> App`. Eine Bibliothek, die nur als Referenz gebraucht wird, packt ihr `Build()` nicht: ihr Quelltext geht wie heute in das Programm.

**Aktuell oder nicht.** Das Skript läuft bei jedem Aufruf; forge kann nicht wissen, was es liest. Seine Schritte sind so sparsam wie heute (Stempel, Programm-Cache, Kopieren nur bei
Änderung), ein Publish ohne Änderung kostet also Millisekunden mehr. Ein erzeugter Quelltext wird nur geschrieben, wenn er sich ändert (`Script.WriteText`).

**Parallel.** Die Aufrufe eines Skripts laufen nacheinander, forge übersetzt darunter wie heute parallel. Mehrere Projekte zugleich zu bauen ist eine spätere
Arbeit in forge (sein Zustand gilt je Prozess), die am Skript nichts ändert.

**Nach `publish.fire`** erledigt forge, was heute zum Publish gehört: weitere Ordner aus `publish.targets` bekommen eine Kopie, `.firepublish` wird geschrieben,
`versionAutoIncrement` zählt - nur bei Erfolg und nur, wenn etwas gebaut wurde.

### Fehler, Abbruch, Ausgabe

| Fall | Was geschieht | Exitcode |
|---|---|---|
| das Skript lässt sich nicht übersetzen | Diagnosen mit Datei und Zeile, wie die des Projekts | 1 |
| ein Schritt scheitert | die Methode wirft `AutomationException`; ungefangen endet das Skript. Die Diagnosen des Builds sind schon gemeldet | 1 |
| andere Ausnahme, `terminate(n)` mit n ≠ 0, `Script.Fail` | die Meldung mit Datei und Zeile des Skripts | 1 |
| der Rahmen verbietet etwas | `SandboxException`, die Meldung nennt den fehlenden Eintrag in `needs` | 1 |
| genanntes Skript fehlt, Projekt nicht lesbar, Bestätigung fehlt | Meldung, nichts läuft | 2 |
| Abbruch | der laufende Schritt endet wie heute; der nächste Aufruf wirft `CancelledException`, `finally` läuft; nach 5 s wird der Prozessbaum beendet | 3 |

`--report json` bekommt `{"type":"script","state":"start"/"end","project","file","ok"}` und `{"type":"consent",...}` (unten); die Objekte dazwischen haben das Feld `script`. spark rückt sie im Build-Log unter dem
Skript ein. **Debuggen:** *Skript debuggen* im Menü der Datei startet `forge build --debug-script <skript>=<adresse>` (bzw. `publish`); forge reicht die Adresse als
`FIRE_DEBUG` nur an dieses Skript weiter und übersetzt es dafür im Modus DEBUG, spark hängt sich wie an jedes Programm. Ein `FIRE_DEBUG`, das forge selbst bekommt, gilt nur dem Programm.

## 4. Der Rahmen

Bisher führt das **Bauen** eines fremden Projekts keinen fremden fire-Code mit Rechten aus (Generatoren laufen in der [Sandbox](SANDBOX.md)). Mit Skripten täte es das. Darum läuft jedes Skript in einem
Rahmen, auch das eigene - sonst merkte der Autor nicht, was er anmelden muss.

### Was ohne Frage geht

| | Im Rahmen | Außerhalb: anzumelden in `needs` |
|---|---|---|
| Schreiben, Löschen | im Ordner der Solution (ohne sie: des Projekts) und im eigenen Temp-Ordner | `"write": ["../shared", "~/Desktop"]` |
| Lesen | dort, dazu fire selbst und die installierten Packages | `"read": ["~/certs/shop.pfx"]` |
| Netz | nichts | `"network": ["api.example.com:443"]` |
| andere Programme | keine; die Compiler startet forge | `"run": ["signtool", "git"]` |
| Umgebung | `PATH`, `HOME`, `TEMP`, Sprache, `FIRE_*` ohne Geheimnisse | `"environment": ["CI_COMMIT"]` |
| Geheimnisse | keine | `"secrets": ["signing"]` |
| Natives (Package von Dritten, Bibliothek mit C, `Library.Load`) | nur die der Standard-Packages | `"native": ["sensorkit"]` |
| **Adminrechte** | **nie, auch nicht mit Bestätigung** | - |

**Auch in der Solution geschützt** (nur mit `write` für genau diesen Pfad): `.git/`, `automation/`, Projekt- und Solution-Dateien, `fire.native.json`. Sonst schriebe sich das Skript selbst einen neuen
Eintrag in `needs`, einen Git-Hook oder eine Toolchain `custom` (ein beliebiger Befehl) und liefe beim nächsten Mal außerhalb. Pfade werden vor dem Vergleich aufgelöst, damit ein Link nicht hinausführt.

Ein Eintrag in `needs` darf einen Satz dazu haben, der in der Frage steht: `{ "name": "signtool", "why": "signiert Shop.exe" }`. Was nicht angemeldet ist, wird **nicht** mitten im Lauf gefragt: es scheitert, und beim eigenen
Projekt bietet spark *Zu "needs" hinzufügen* an. So steht alles vorher fest, ist im Git sichtbar und geht auf einem Server ohne Rückfrage.

### In der VM gebaut (Stufe 5)

`fire run --frame=<datei>` und `forge run --frame=<datei>`; Format, Regeln und was der Rahmen unter Linux und Windows hält und was nicht: [SANDBOX.md, The frame](SANDBOX.md#the-frame). Aus `needs`
macht erst Stufe 6 so eine Datei (`tools/automation.c`). Genauer oder anders als oben:

* **Natives ohne Frage** sind nicht die aller Standard-Packages, sondern nur die, die bei jedem Zugriff die VM fragen oder nichts berühren: `io`, `filesystem`, `net`, `tls`, `process`, `console`, `time`,
  `compression`, `hash`. `data.sqlite` öffnet mit `ATTACH` jede Datei, `graphics`, `windows` und die übrigen fragen auch nicht: sie brauchen einen Eintrag in `native`.
* **`Environment.Set` geht nicht**: die Bibliotheken im selben Prozess lesen die Umgebung auch (`OPENSSL_CONF` nennt eine, die geladen wird). Einem gestarteten Programm gibt `ProcessOptions.Environment`
  seine Variablen.
* **Lauschen, Datagramme (UDP) und `ProcessOptions.Owned`** gehen nicht, auch nicht mit Eintrag.
* Ein Programm wird durch die bestätigte Datei ersetzt; `PATH` entscheidet nichts. Bestätigte Programme und Bibliotheken kann das Skript nicht überschreiben.

### Was die Sandbox der VM vorher konnte

| | Vorher (Sperren ausprobiert mit `forge run --sandbox=...`) | Dafür nötig |
|---|---|---|
| Schreiben, Lesen | ganz an oder aus; der Haken `io_allow` bekommt aber schon jeden Pfad mit der Art des Zugriffs | eine Liste von Ordnern in der VM (gebaut) |
| Netz | ganz an oder aus (Kategorie `network`); `net_allow` bekommt Host und Port und lässt heute alles durch | eine Liste von Hosts |
| Programme | ganz an oder aus (`process`) | eine Liste; der aufgelöste Pfad zählt, nicht der Name |
| Adminrechte | Kategorie `shell` verbietet `StartElevated`; ein direkter Start von `sudo` wäre nur ein Programm wie jedes andere | `sudo`, `su`, `doas`, `pkexec`, `runas`, `osascript` nie starten; unter Linux `PR_SET_NO_NEW_PRIVS` vor dem Start der VM |
| Natives | je Kategorie; ein Package ohne Angabe ist `unknown` | `unknown` und `library` verbieten |
| Umgebung | das Skript sieht alles (`__EnvCall` hat keine Kategorie) | forge gibt nur die Liste weiter |

Was das Skript **forge machen lässt**, prüft forge nach denselben Regeln - `Copy` nach `/srv`, `BuildOptions.Output`, `publish.targets` aus einem fremden Projekt. Sonst wäre forge der Umweg.

**`run` verlässt den Rahmen ganz.** Ein gestartetes Programm hat die Rechte des Benutzers, Netz und Dateien eingeschlossen; die Sperren der VM gelten nur in ihrem Prozess. Die Frage sagt das so:
"signtool kann alles, was du auch kannst." Programme, die beliebige Befehle nehmen (`sh`, `cmd`, `powershell`, `python`), und solche aus dem Projekt selbst bekommen eine deutlichere Warnung. Dass auch deren
Kinder begrenzt werden (Landlock unter Linux, AppContainer unter Windows), ist eine spätere Verstärkung, kein Teil des ersten Baus.

### Herausgeber und Bestätigung

**Gebaut (Stufe 6)** in forge ([Whose scripts are these?](../tools/automation.md#whose-scripts-are-these)). Genauer oder anders als unten:

* **Zeilenumbrüche und Steuerzeichen** in einem Wert von `needs`, im Namen eines Skripts oder im Pfad der Solution: nichts läuft. Eine Zeile mehr in der Datei des Rahmens wäre eine Erlaubnis mehr.
* **Was in der Frage steht**, zeigt keine Steuerzeichen, Zeichen der Schreibrichtung und unsichtbaren Zeichen; stehen sie im Namen eines Projekts, der Solution oder einer Datei der Skripte, läuft nichts.
* **Programme der Solution** (`run`, `native`, die Dateien, die ein Toolchain-Befehl einer `fire.native.json` nennt): ihr Inhalt gehört zum Hash, und sie sind für alle Skripte des Laufs geschützt, auch vor
  dem, was forge für sie kopiert, löscht oder baut. Folge: ein Werkzeug, das der Build selbst erzeugt, kann ein Skript nicht starten; was es tut, gehört in eine Bibliothek. Was ein solches Programm
  seinerseits startet oder liest, sieht forge nicht.
* **Zwei Geheimnisse mit derselben Variablen** (`a-b` und `a_b`) sind ein Fehler, auch in zwei Projekten der Solution; die Frage nennt die Variable.
* **Als root oder erhöht** startet forge kein Skript, auch nicht mit `--trust all`, nur mit `--trust <hash>`.
* **Ändert ein Skript des Laufs, was ein anderes mit `needs` benutzt** (eine Bibliothek unter `references`), läuft das andere nicht mehr: es wäre nicht das bestätigte.
* **Geheimnisse** kommen aus `FIRE_SECRET_<NAME>`, sonst aus dem Speicher des Benutzers (Stufe 7, unten).
* **Befehle in `fire.native.json`** der Solution stehen nur mit in der Frage, wenn die Solution Skripte hat; ohne Skripte laufen sie wie bisher.
* **Die Warnung vor dem ersten F5** eines Projekts ohne Skripte kommt als `consent` mit `"required": false` in den Bericht von `bytecode` und `build`; spark zeigt sie vor dem Start und
  meldet sie als gesehen (`forge trust <datei> --hash ""`, das bestätigt keine Skripte). Auf der Befehlszeile warnt forge nur vor Skripten.
* **"eigen" gilt für den Pfad** der Solution oder des Projekts, das gebaut wird. Wer an dieselbe Stelle später ein fremdes Projekt legt, wird nicht gefragt; `forge trust <datei> --remove` vergisst ihn.

**Gebaut (Stufe 7)** in forge und spark; für den Benutzer: [In spark](../tools/automation.md#in-spark), [Secrets](../tools/automation.md#secrets). Genauer oder anders als unten:

* **Bestätigt wird, was gezeigt wurde:** spark gibt den Hash aus der Frage mit (`--hash`); hat sich inzwischen etwas geändert, lehnt forge ab, und der nächste Bau fragt neu. Ungespeicherte Skripte
  speichert spark mit der Antwort, denn forge bestätigt, was auf der Platte steht.
* **Enter** beantwortet die Frage nicht. Über den MCP-Server kann niemand zustimmen: das Werkzeug bekommt den Fehler, der Dialog wartet auf den Benutzer.
* **Geklont:** spark merkt sich den Ordner mit seiner Adresse (`clones` in `trust.json`), nicht jedes Projekt darin.
* **Was über eine Solution gesagt ist** ("eigen", "schon gewarnt"), gilt auch für ihre Projekte, wenn eines allein gebaut wird. Was Skripte dürfen, wird je Datei gefragt.
* **`args` und `libs` einer Toolchain** in `fire.native.json` stehen in der Frage (Art `arguments`); Dateien der Solution darin, auch der Ordner hinter `-B`, gehören zum Hash und sind geschützt.
* **Der Ordner mit `trust.json` und den Geheimnissen** ist für jedes Skript unsichtbar (`hide` in der Datei des Rahmens), auch wenn `read` den ganzen Benutzerordner nennt.
* **Speicher der Geheimnisse** (`tools/secrets.c`): je Solution und Name; unter Linux `secret-tool`, wenn eine Sitzung mit Secret Service läuft, sonst `secrets.json` mit Rechten 600.
* **Der Cache der Skripte** räumt sich beim Übersetzen auf: die 40 zuletzt benutzten bleiben, höchstens 30 Tage.

**fire kann einen Herausgeber heute nicht prüfen.** `settings.author` ist nur Text, und die Adresse in `.git/config` kann in einem Zip beliebig stehen. Darum:

| Stufe | Wer | Was gefragt wird |
|---|---|---|
| **eigen** | mit spark oder `forge new` auf dieser Maschine angelegt, oder "Das ist mein Projekt" gewählt | nichts; der Rahmen gilt trotzdem |
| **bekannt** | von spark selbst geklont, von einer Adresse, deren Besitzer (`github.com/what3var`) der Benutzer als bekannt markiert hat | nur, was über den Rahmen hinausgeht |
| **unbekannt** (Vorgabe) | alles andere | beim ersten Bauen einmal die Warnung, dazu was über den Rahmen hinausgeht |

> **Der Herausgeber dieses Projekts ist nicht bekannt.** Beim Bauen laufen Skripte aus *Shop*. Sie dürfen in diesem Ordner lesen und schreiben. Zusätzlich verlangen sie:
> das Programm **signtool** starten (signiert Shop.exe) - es kann alles, was du auch kannst · das Geheimnis **signing** lesen
> [Skripte ansehen] [Erlauben] [Ohne Skripte bauen]

* **Gemerkt** wird beim Benutzer, `trust.json` neben `toolchain.json` (dorthin kommt kein Skript): Ordner der Solution, Herkunft, die bestätigten `needs` und ein Hash der Skripte samt ihrer Bibliotheken.
  Eine Kopie in einem anderen Ordner fragt neu. *Tools > Options > Vertrauen* zeigt die Liste und nimmt zurück.
* **Nach einer Änderung:** `needs` gewachsen → nur das Neue wird gefragt. Nur die Skripte geändert → solange nichts über den Rahmen hinausgeht, reicht eine Zeile im Log; ist
  etwas aus `needs` bestätigt, wird neu gefragt, denn dieselbe Erlaubnis kann jetzt etwas anderes tun. Bei eigenen Projekten nie.
* **Befehlszeile:** ein Skript im Rahmen läuft, bei unbekanntem Herausgeber mit einer Warnung. Darüber hinaus fragt forge im Terminal dasselbe; ohne Terminal endet es mit 2 und nennt die Zeile, die hilft: `forge trust All.firesln`.
* **Server (CI):** `forge publish ... --trust <hash>`; den Hash zeigt `forge trust --show`, er gilt für genau diese Skripte und `needs`. `--trust all` ist möglich, wenn der Server nur eigene Projekte baut.
* `--no-scripts` und `FIRE_SCRIPTS=off` bauen ohne Skripte. Mit `--report json` kommt die Frage als `consent` heraus; spark zeigt sie und startet mit der Antwort neu.
* **Läuft forge selbst erhöht**, hätte auch das Skript diese Rechte. Dann läuft es nicht, außer mit `--trust <hash>` (Container bauen oft als root).
* **Geheimnisse:** `Script.Secret("signing")` liest `FIRE_SECRET_SIGNING`, sonst den Speicher des Benutzers (Windows DPAPI, macOS Schlüsselbund, Linux Secret Service, ohne ihn eine Datei mit Rechten 600), sonst
  fragt forge bzw. spark. Eine Freigabe gilt je Solution, sonst holte sich ein fremdes Projekt mit dem Namen "signing" das eigene Kennwort. In Log und Bericht steht `***`.

Der **Installer**, den ein Skript baut, darf nach Rechten fragen, wenn ein Mensch ihn startet. Das Skript kann ihn nicht starten, ohne `run` anzumelden, und auch dann nicht erhöht.

### Was sich nicht garantieren lässt

* Ein bestätigtes Programm (`run`) oder eine bestätigte Native. Unter Windows kann ein solches Programm selbst nach Rechten fragen; unter Linux verhindert `NO_NEW_PRIVS` `sudo` und `pkexec` auch in
  Kindern, nicht aber die Bitte an einen Dienst (polkit über D-Bus).
* **Das gebaute Programm.** Ein Skript darf Quelltext erzeugen, und F5 startet das Ergebnis mit allen Rechten - wie schon heute jedes fremde Projekt. Der Rahmen schützt das Bauen, nicht das Ausführen (Frage 2).
* Fehler in der VM oder in den Standard-Packages: der Rahmen steckt im Prozess der VM, nicht im Betriebssystem.
* Was ein Skript in der Solution liest, kann es ins Programm schreiben, das jemand weitergibt.
* Die Toolchain `custom` und ein `buildCommand` in `fire.native.json` sind schon heute beliebige Befehle ohne Skript. Sie kommen als `run` mit in dieselbe Frage.

## 5. Das Package `automation`

Namen wie im Konzept. Statt `Artifact` heißt es **`Program`**: so nennt es schon `forge plan`; bei einer Bibliothek ist es ihre `.fpk`.

| `Source` | Inhalt |
|---|---|
| `Program` | die Datei, die `Build` macht, mit dem, ohne das sie nicht startet (`App.js` zu `App.wasm`; der Ordner eines ESP-IDF-Projekts) |
| `Libraries` | gemeinsame Bibliotheken daneben (`linkage: shared`) |
| `AllBinaries` | beide |
| `Assets` | die Dateien mit `asset`, auch die der Bibliotheken |
| `Everything` | alles, dazu Desktop-Eintrag, Symbole und MIME-Datei unter Linux |

```fire outline
namespace Automation {
    enum Source { Program, Libraries, AllBinaries, Assets, Everything }
    enum CleanTarget { Build, Publish }
    enum Step { Build, Publish }

    class Script {                                    // der laufende Aufruf
        static Solution Solution                      // ohne .firesln eine mit genau diesem Projekt
        static Project Project                        // dessen Skript läuft (undefined im Skript der Solution)
        static Step Step                              // warum es läuft
        static BuildOptions Options                   // was der Aufrufer will: Ziel, Modus, Compiler; im Publish nach den Einstellungen von "publish"
        static PublishOptions PublishOptions          // dieselben mit Ordnern und Clean
        static undefined Log(string text)             // auch Warn(text); Fail(text) beendet das Skript mit einem Fehler
        static undefined Progress(string text, int done = 0, int total = 0)
        static ProcessResult Run(string program, any args = undefined, string directory = undefined, any timeout = undefined)   // wirft bei Exitcode != 0; braucht "run"
        static string Secret(string name, bool required = true)                                                                 // braucht "secrets"
        static string Pack(string folder, string archive)       // .zip, .tar.gz; gibt den vollen Pfad
        static bool WriteText(string path, string text)         // nur wenn anders; true: geschrieben
    }

    class Project {
        string Name, Tag, Type, Version, Description, Author    // Metadaten
        string Setting(string name, string otherwise = "")      // jede andere Einstellung, auch eigene
        string File, Directory, BuildDirectory, PublishDirectory, WorkDirectory     // für das Ziel des Aufrufs; WorkDirectory: für Zwischenstände in obj/
        BuildResult Build(BuildOptions options = undefined)
        PublishResult Publish(PublishOptions options = undefined)
        List<ProjectFile> Files(Source source)
        int Copy(Source source, string to, bool recursive = true, string pattern = "*", bool lambda<ProjectFile> filter = undefined)
        int Copy(string source, string to, bool recursive = true, string pattern = "*", bool lambda<ProjectFile> filter = undefined)
        int Delete(string path, bool recursive = true, string pattern = "*", bool lambda<ProjectFile> filter = undefined)
        undefined Clean(CleanTarget target = CleanTarget.Build)
    }

    class Solution {
        List<Project> Projects                        // in Build-Reihenfolge
        Project Current                               // = Script.Project
        string Name, Version, File, Directory, PublishDirectory
        Project Find(string name)
        List<Project> Tagged(string tag)
        List<BuildResult> Build(BuildOptions options = undefined)
        List<PublishResult> Publish(PublishOptions options = undefined)
        // Clean, Copy(string, ...), Delete wie beim Projekt
    }

    class BuildOptions { string Target, Mode, Engine, Toolchain, Output; List<string> Defines; Dictionary<string, string> Resources; bool Rebuild }
    class PublishOptions : BuildOptions { List<string> Folders; bool Clean }
    class BuildResult { Project Project; string Target, Arch, Mode, Program, FileName, Folder; bool UpToDate; int Warnings; TimeSpan Duration }
    class PublishResult : BuildResult { string PublishFolder; List<string> Folders, Files }
    class ProjectFile { string Path, RelativePath, Name, Extension; int[64]:B Size; DateTime Modified; BuildAction Action; bool Hidden, ReadOnly }
}
```

* **Pfade.** Quellen (`Copy("docs", ...)`) sind relativ zum Projekt. Ziele und `Delete` sind relativ zum Ordner des Schritts: in `build.fire` `out/$arch$/`, in `publish.fire`
  `pub/$arch$/`. Absolut geht immer, im Rahmen. `Copy` und `Delete` geben die Zahl der Dateien zurück.
* **Filter.** `pattern` nach Name und Endung (`"*.{png,svg}"`), `filter` nach allem anderen: Größe, Datum, Datei-Attribut (`Hidden`, `ReadOnly`) oder Build-Action - "attribut" im Konzept
  kann beides heißen. Der Filter läuft im Skript, kopiert wird in forge.
* **`Delete` und `Clean` haben die Schranken von `publish.clean`** (nie ein Laufwerk, das Heimatverzeichnis, ein Ordner mit einem Projekt oder Repository), dazu: nie eine Quelle oder ein Asset eines Projekts.
* **Mehrere Ziele** in einem Lauf: `Build`/`Publish` je Ziel aufrufen; jedes hat seine Ordner.
* **`Resources`**: Name → Datei; forge legt sie unter diesem Namen ins Programm, wie heute schon `fire:fileTypes`. Das Programm liest sie mit `Resource.Find("name")` (neu; `undefined`, wenn es sie nicht
  gibt). So übersetzt das Projekt auch ohne die Datei, und der Editor meldet keinen Fehler.

### Die Standard-Skripte

*Add > Build Script* und *Add > Publish Script* (Code-Templates `Build Script`, `Publish Script`, für die Solution eigene) legen sie an. Alle Skripte dieser Seite sind mit einer Attrappe des Packages übersetzt und gelaufen.

```fire fragment
// automation/build.fire - baut dieses Projekt.
//
// forge startet dieses Skript, wenn das Projekt gebaut wird: `forge build`, "Build" in spark, oder weil ein anderes Projekt es braucht.
// So wie es hier steht, macht es dasselbe wie ein Build ohne Skript. Was vorher oder nachher geschehen soll, kommt davor oder dahinter.
#import "automation"

var project = Automation.Script.Project

// Hier zum Beispiel Quelltext erzeugen: was hier geschrieben wird, übersetzt der Build darunter mit.

// Der Build selbst. Script.Options sind die Wünsche des Aufrufers (Ziel, Modus, Compiler). Ein Fehler beendet das Skript und den Build.
var result = project.Build(Automation.Script.Options)

Automation.Script.Log(project.Name + " liegt in " + result.Folder)
```

```fire fragment
// automation/publish.fire - macht aus diesem Projekt das, was weitergegeben wird.
//
// forge startet dieses Skript bei `forge publish` und bei "Publish" in spark. So wie es hier steht, macht es dasselbe wie ein Publish ohne Skript.
#import "automation"

var project = Automation.Script.Project

// 1. Bauen: mit den Publish-Einstellungen des Projekts (Release, wenn dort nichts steht). Ist alles aktuell, wird nicht neu gebaut.
var result = project.Build(Automation.Script.Options)

// 2. In den Publish-Ordner kopieren: das Programm, seine Bibliotheken, alle Dateien mit der Build-Action "Asset".
//    Ein relatives Ziel liegt im Publish-Schritt unter dem Publish-Ordner; "." ist der Ordner selbst.
var files = project.Copy(Automation.Source.Everything, ".")

Automation.Script.Log(files + " Dateien nach " + project.PublishDirectory)
```

```fire fragment
// automation/build.fire der Solution - baut alle Projekte.
#import "automation"

// Die Projekte in der Reihenfolge ihrer Referenzen. Ein Projekt mit eigenem Build-Skript wird über dieses gebaut.
Automation.Script.Solution.Build(Automation.Script.Options)
```

```fire fragment
// automation/publish.fire der Solution - macht aus allen Projekten das, was weitergegeben wird.
#import "automation"

var solution = Automation.Script.Solution

// Solution.Publish hält diese Reihenfolge ein:
//   1. alle Projekte, bei denen Publish eingeschaltet ist, in den gemeinsamen Ordner pub/<arch>
//   2. Projekte mit dem Tag "uninstaller" in denselben Ordner - der Uninstaller wird mit installiert
//   3. Projekte mit dem Tag "installer": sie packen den Ordner ein und landen neben ihm
foreach (result in solution.Publish(Automation.Script.PublishOptions)) {
    Automation.Script.Log(result.Project.Name + (result.UpToDate ? ": aktuell" : ": neu gebaut"))
}
```

### Drei Beispiele

**Windows und Linux mit Archiv.** Bleibt im Rahmen. Unter Linux braucht das für Windows MinGW oder clang, sonst scheitert `Publish` mit der Meldung von heute.

```fire fragment
// automation/publish.fire - ein Archiv für Windows und eines für Linux.
#import "automation"
#import "filesystem"

var project = Automation.Script.Project

foreach (target in ["windows", "linux"]) {
    var options = new Automation.PublishOptions()
    options.Target = target
    options.Clean = true                                    // keine Reste vom letzten Mal
    var result = project.Publish(options)                   // nach pub/windows-x64 und pub/linux-x64

    // Die Handbücher als PDF dazu, aber keine Entwürfe
    project.Copy("docs", IO.Path.Combine(result.PublishFolder, "docs"), pattern: "*.pdf",
                 filter: (Automation.ProjectFile file) => !file.Name.StartsWith("draft-"))

    // Pack wählt das Format nach der Endung; .tar.gz behält das Recht zum Ausführen. Das Archiv liegt neben dem Ordner.
    var archive = project.Name + "-" + project.Version + "-" + result.Arch + (target == "windows" ? ".zip" : ".tar.gz")
    Automation.Script.Log("gepackt: " + Automation.Script.Pack(result.PublishFolder, IO.Path.Combine(result.PublishFolder, "..", archive)))
}
```

**Signieren.** Im Projekt dazu: `"needs": { "run": [ { "name": "signtool", "why": "signiert das Programm" } ], "secrets": [ "signing" ] }`. Netz und Zertifikat braucht signtool, nicht das Skript.

```fire fragment
// automation/publish.fire - das Programm für Windows signieren, bevor es verteilt wird.
#import "automation"
#import "filesystem"
#import "time"

var project = Automation.Script.Project
var result = project.Build(Automation.Script.Options)
project.Copy(Automation.Source.Everything, ".")

if (result.Target == "windows") {
    // Signiert wird die Kopie im Publish-Ordner: die Datei im Build-Ordner bleibt, wie forge sie gebaut hat, und gilt weiter als aktuell.
    var program = IO.Path.Combine(project.PublishDirectory, result.FileName)

    // Das Kennwort steht nicht im Projekt: Script.Secret liest FIRE_SECRET_SIGNING oder die Geheimnisse des Benutzers und schwärzt es
    // im Log. Fehlt es, endet das Skript hier mit einer Meldung.
    var password = Automation.Script.Secret("signing")
    var certificate = project.Setting("signing.certificate")

    // Run wirft, wenn der Exitcode nicht 0 ist - dann schlägt das Publish fehl. Der Zeitstempel-Server darf nicht ewig brauchen.
    Automation.Script.Run("signtool", ["sign", "/fd", "SHA256", "/f", certificate, "/p", password,
                                       "/tr", "http://timestamp.digicert.com", "/td", "SHA256", program], timeout: 2min)
}
```

**Solution mit Installer, zwei Systeme.** Das Projekt `Setup` hat das Tag `installer`, sein Build-Skript steht in [Abschnitt 6](#6-tags).

```fire fragment
// automation/publish.fire der Solution "Shop" - Programm, Werkzeug und Installer für zwei Systeme.
#import "automation"

var solution = Automation.Script.Solution

if (solution.Tagged("installer").Count == 0) { Automation.Script.Fail("Kein Projekt hat das Tag 'installer'.") }
solution.Clean(Automation.CleanTarget.Publish)

foreach (target in ["windows", "linux"]) {
    Automation.Script.Log("--- " + target)
    var options = new Automation.PublishOptions()
    options.Target = target
    options.Mode = "release"
    foreach (result in solution.Publish(options)) {
        if (result.Project.Tag == "installer") { Automation.Script.Log("Installer: " + result.Program) }
    }
}
```

## 6. Tags

**Gebaut (Stufe 4)**, für den Benutzer: [Tags](../tools/projects.md#tags-uninstaller-and-installer) und
[Dateien neben den Projekten](../tools/projects.md#files-beside-the-projects-of-a-solution). Genauer als unten:

* Die Assets der Solution kommen nach dem Uninstaller in den Ordner, erst danach der Installer. So kann `clean` den Ordner vorher leeren, und eine gleichnamige andere Datei eines Projekts fällt auf.
* Der Installer ist eine Datei. Braucht er Assets oder Shared Libraries daneben, nennt das Log sie; sie gehören in ihn hinein.
* Die Version im Namen ist die der Solution, sonst die des Installers, sonst fehlt sie. Die Tags wirken nur an Programmen und nur in einer Solution auf Reihenfolge und Ort.
* Der Hinweis in spark nennt seit Stufe 6 auch `Solution.Tagged`.
* Der Explorer zeigt alles, was im Ordner der Solution liegt, mit den Build-Aktionen (*Build* und *Native* gibt es dort nicht); ein Ordner wird gelesen, wenn man ihn öffnet. Als Text stehen die `buildActions` auf der Seite *Solution* der Projekteigenschaften.

`"tag"` auf oberster Ebene der Projektdatei, ein beliebiger Text, ohne Unterschied von Groß- und Kleinschreibung verglichen. In spark auf der Seite *General* ein Feld mit den Vorschlägen
`installer` und `uninstaller` und dem Hinweis darunter:

> Kennzeichnet, wofür das Projekt da ist. Skripte finden es mit `Solution.Tagged("...")`. Zwei Tags kennt Publish: **installer** wird zuletzt gebaut und packt den Publish-Ordner der Solution
> ein; **uninstaller** wird davor gebaut und liegt mit im Ordner. Jeder andere Text ist frei.

**`Solution.Publish()`**, mit und ohne Skript:

1. Alle Projekte mit `publish.enabled`, in der Reihenfolge ihrer Referenzen, nach `pub/$arch$/` der Solution; dazu die Assets der Solution. Schreiben zwei Projekte verschiedene Dateien
   unter demselben Namen, ist das ein Fehler, der beide nennt - nichts wird still umbenannt. Packages (`.fpk`) gehen nach `pub/packages/`.
2. Projekte mit `uninstaller` in denselben Ordner.
3. Projekte mit `installer`; ihr Programm landet **neben** dem Ordner: `pub/Shop-1.4.0-windows-x64-setup.exe`, sonst steckte der alte Installer im neuen.

Die beiden Tags schalten Publish ein; `"enabled": false` schaltet es ab. Ein eigenes `publish.targets` eines Projekts gilt weiter: dann liegt es nicht im gemeinsamen Ordner. Scheitert ein Projekt, wird kein Installer
gebaut. `forge publish -p Setup` veröffentlicht vorher, was der Installer braucht (1 und 2); in einem Lauf wird nichts zweimal veröffentlicht.

**Das Build-Skript des Installers** (im Template dabei, bleibt im Rahmen):

```fire fragment
// automation/build.fire des Projekts "Setup" (Tag "installer") - packt, was die Solution veröffentlicht, in den Installer.
#import "automation"
#import "filesystem"

var project = Automation.Script.Project
var options = Automation.Script.Options

if (Automation.Script.Step == Automation.Step.Publish) {
    // forge hat die anderen Projekte schon veröffentlicht: ein Projekt mit dem Tag "installer" kommt immer zuletzt
    var folder = Automation.Script.Solution.PublishDirectory
    var payload = Automation.Script.Pack(folder, IO.Path.Combine(project.WorkDirectory, "payload.tar.gz"))

    // Als Ressource "payload" ins Programm - der Installer liest sie mit Resource.Find("payload")
    options.Resources["payload"] = payload
}
// Ein einfacher Build (F5 in spark) hat keine Nutzlast: der Installer zeigt dann seine Seiten und installiert nichts.

project.Build(options)
```

**Gebaut (Stufe 8)**; für den Benutzer: [Packing](../packages/automation.md#packing), [Large files](../stdlib/resources.md#large-files), [What is not extracted](../stdlib/compression.md#what-is-not-extracted).
Genauer oder anders als unten:

* **`Pack` ist überall gleich**: Namen sortiert, Zeit immer 1980-01-01, Rechte nur 755 oder 644. Programm ist, was hier startbar ist oder wie eines beginnt (ELF, Mach-O, `#!`), denn Windows kennt das Recht
  nicht. Ein Archiv, das gleich bliebe, wird nicht neu geschrieben. Ein Link auf einen Ordner ist ein Fehler.
* **Verzeichnis mit Größe und SHA-256**, damit der Installer die Liste hat, ohne das Archiv zu lesen: im `.zip` ein eigenes Feld (`FN`) im Zentralverzeichnis, vor dem `.tar.gz` leere gzip-Teile, deren
  Kopf es trägt (Feld `FN`, je höchstens 64 KB). `tar`, `gunzip` und Python lesen darüber hinweg.
* **MSVC, tcc und Watcom** bekommen ein Objekt, das forge selbst schreibt (COFF oder ELF), kein `RCDATA`: so liegt die Ressource wie jede andere im Programm, und der Weg ist auf allen Systemen derselbe.
* **Eingepackte VM**: die Programmdatei wird ab 1 MB eingeblendet statt gelesen ([VM_C](VM_C.md#gepackte-programme-schritt-8)).
* **Grenzen**: eine Ressource unter 2 GB, nativ auch das ganze Programm. `codesign` (macOS) nur mit nativem Bau.

**Große Ressourcen.** Vorher wurde eine Ressource im nativen Build ein C-Array aus Zahlen. Gemessen mit gcc: 28 MB brauchten 62 s und **4 GB Speicher**. Für den Installer ist das zu viel. Ab 1 MB legt forge
sie deshalb unverändert ab: gcc und clang mit `.incbin`, Windows als `RCDATA` über den Resource-Compiler. Dazu `Resource.Open()` als Strom, damit das Entpacken nicht alles doppelt
im Speicher hält. Signieren geht danach wie bei jedem Programm.

## 7. Installer und Uninstaller

### Aufbau

**Gebaut (Stufe 11, Schritt 1)**: beide Templates mit allen Seiten im Testmodus; für den Benutzer: [Installer and Uninstaller](../tools/templates.md#installer-and-uninstaller). Genauer oder anders als unten:

* `Product.fire` hat eine Methode `Describe()`, die ein `Platform.Product` füllt; ein Package `setup` gibt es nicht.
* Die Grundklasse der Seiten ist `SetupPage`; Farben und Größen stehen als Styles in `SetupWindow.fxml`, mit dem Trigger-Zustand `Dark` für beide Ansichten.
* Beim Zurückrollen sagt die Fortschrittsseite, was passiert; eine eigene letzte Seite gibt es für "nicht installiert" (mit *Log zeigen*) und für "abgebrochen";
  ihr Knopf heißt *Schließen*, und Zähler und Balken bleiben, wo die Arbeit aufhörte. Der Grund steht dort in der Sprache des Benutzers (nach `Result` und `Reason`, dazu `FailedFile`), der englische
  Text von `platform` nur im Log. Ging auch das Zurückrollen nicht zu Ende, behauptet die Seite nicht, alles sei wie vorher, sondern bittet um einen neuen Start.
* War eine frühere Installation unterbrochen (`Interrupted`), sagt es die erste Seite; in Ordnung gebracht wird es erst mit *Installieren*, nicht schon beim Öffnen des Fensters.
* Die Seite der laufenden Programme zählt nicht als Schritt: der Zähler springt nicht, wenn sie kommt und geht.
* Dort steht vor dem Klick, was *Programme schließen* bewirkt (`HasWindow`): ein Programm mit Fenster kann noch nach dem Speichern fragen, eines ohne endet sofort; unter Windows muss der Benutzer es selbst
  beenden.
* Die Texte des Uninstallers liegen in seinem eigenen Projekt, die Kennung steht in beiden `Product.fire`.
* Echt installiert wird mit `--from <Ordner>`: neu, Update, Reparatur, Entfernen, unterbrochen und für alle Benutzer (mit einem zweiten Prozess, der sich für den Administrator hält) laufen als Tests durch
  das Fenster, immer gegen ein eigenes `HOME` (`testing/real_tests.fire` der Templates und `tests/ide/template-installer`).
* `automation/build.fire` packt erst, wenn im Publish-Ordner mehr liegt als der Uninstaller; sonst baut es den Installer im Testmodus und sagt, was fehlt. Den ganzen Weg - Projekt aus dem Template, Publish,
  installieren, starten, aktualisieren, entfernen - geht `tests/ide/template-installer-pack`.

Zwei Projekt-Templates, *Installer* und *Uninstaller*. Im Template liegen die Seiten, die Texte und **eine Datei zum Anpassen**, `Product.fire`. Das Heikle - Dateien tauschen, Manifest, zurückrollen,
Betriebssystem - liegt im Package `platform`: dort wird es einmal geprüft, und eine Korrektur kommt mit dem nächsten Bau in jeden Installer.

```
Setup/
    Setup.fireproj              Tag "installer", subsystem gui, Symbol
    main.fire                   Befehlszeile lesen, Fenster oder still
    Product.fire                was installiert wird - die Datei zum Anpassen
    SetupWindow.fxml(.fire)     das Fenster: Titel, Schritte, Zurück/Weiter/Abbrechen
    pages/*.fxml(.fire)         eine Datei je Seite
    i18n/setup.<sprache>.json   en de fr es pl ru, dazu eigene
    license.txt                 leer: keine Lizenzseite
    automation/build.fire       packt den Publish-Ordner ein (oben)
```

```fire fragment
// Product.fire - was installiert wird. Für ein eigenes Programm ist das meist die einzige Datei, die angepasst wird.
#import "platform"
#import "setup"

class Product {
    // Die feste Kennung: an ihr erkennt eine neue Version die alte. Sie bleibt über alle Versionen gleich.
    public static string Id = "com.example.shop"
    public static string Name = "Shop"
    // Das Programm, das Verknüpfungen und Dateitypen starten - relativ zum Installationsordner, ohne .exe
    public static string Program = "Shop"

    // Ordner, die den Dateien des Benutzers gehören: ein Update ergänzt und ersetzt darin, löscht aber nichts.
    public static string[] Shared() { return ["Packages"] }

    // Dateien, die nur angelegt werden, wenn sie fehlen, und die ein Update nie überschreibt.
    public static string[] KeepExisting() { return ["settings.ini"] }

    // Was außer den Dateien eingerichtet wird. Jede Änderung kommt ins Manifest - Update und Uninstaller nehmen genau sie zurück.
    public static List<Platform.Change> Register(string folder, Platform.Scope scope, bool desktopIcon) {
        var program = IO.Path.Combine(folder, Product.Program)
        var changes = new List<Platform.Change>()
        changes.Add(new Platform.Shortcut(Product.Name, program).Create(Platform.Place.Menu, scope))
        if (desktopIcon) { changes.Add(new Platform.Shortcut(Product.Name, program).Create(Platform.Place.Desktop, scope)) }
        changes.Add(Platform.FileTypes.Register(program, Setup.FileType.Declared(), scope))
        return changes
    }
}
```

Eine Seite:

```xml
<!-- Die erste Seite: was installiert wird und für wen. Die Texte kommen aus i18n/setup.<sprache>.json. -->
<StackPanel Class="WelcomePage" Spacing="12" Margin="24">
  <Label Text="{I18n setup:welcome.title}" FontSize="26"/>
  <Label Name="text" Text="{I18n setup:welcome.text}" WordWrap="true"/>
  <RadioButtons Name="scope" SelectedIndex="0">
    <item>{I18n setup:scope.user}</item>
    <item>{I18n setup:scope.machine}</item>
  </RadioButtons>
</StackPanel>
```

### Seiten

| | Neu | Update, Reparatur | Uninstaller |
|---|---|---|---|
| 1 | Willkommen: was, Version, "nur für mich" / "für alle" | was da ist und was kommt (1.3 → 1.4), *Aktualisieren* | was entfernt wird; Kästchen "auch meine Einstellungen" (aus) |
| 2 | Lizenz (wenn vorhanden) | - | - |
| 3 | Ordner, benötigter und freier Platz | - (*Ändern...* öffnet 3 und 4) | - |
| 4 | Verknüpfungen, Dateitypen, PATH, Autostart - was `Product` anbietet | wie beim letzten Mal | - |
| 5 | laufende Programme, die Dateien benutzen: *Schließen*, *Erneut prüfen* - nur wenn es welche gibt | ebenso | ebenso |
| 6 | Fortschritt, *Abbrechen* rollt zurück | ebenso | Fortschritt |
| 7 | Fertig, "Shop starten" | ebenso | Fertig, was liegen blieb |

Die Seiten teilen ein Objekt `SetupState` (gefundene Installation, Ordner, Umfang, Optionen, Fortschritt); jede sagt nur, ob sie gezeigt wird und ob *Weiter* geht. Ist eine **neuere** Version da, fragt die
erste Seite nach. `--from <ordner>` nimmt einen Ordner statt der Ressource, zum Entwickeln.

**Testmodus** (vom Besitzer so gewünscht): der Installer erkennt beim Start selbst, dass die Nutzlast fehlt - so ist es nach F5 und nach *Build* ohne Publish - und läuft dann als Test:

* Oben auf jeder Seite steht deutlich "Testmodus - es wird nichts installiert", auch im Titel des Fensters und im Log.
* Alle Seiten kommen in der Reihenfolge wie im Ernstfall. Weil es keine Dateien gibt, spielt der Fortschritt eine kleine erfundene Liste ab; *Abbrechen* zeigt das Zurückrollen.
* **Nichts am System ändert sich:** kein Ordner, keine Verknüpfung, kein Eintrag, keine Frage nach Rechten. Dafür sorgt nicht jede Seite selbst, sondern `Platform.Installation`: ohne Nutzlast schreibt sie nur ins
  Log, was sie täte.
* Auf Seite 1 lässt sich wählen, was gespielt wird: neu, Update, Reparatur, ein laufendes Programm, ein Fehler mitten im Kopieren. So sieht man jede Seite, ohne sie herbeiführen zu müssen.
* Der Uninstaller macht dasselbe, wenn neben ihm kein Manifest liegt.
* `--silent` ohne Nutzlast ist dagegen ein Fehler (Exitcode 2), damit ein Installer ohne Inhalt nicht unbemerkt ausgeliefert wird. Publish prüft, dass die Nutzlast da ist.

**Still:** `setup --silent [--scope user|machine] [--folder <pfad>] [--options desktop,filetypes,path] [--close-apps] [--log <datei>]`. Exitcodes: 0 fertig, 1 Fehler (zurückgerollt),
2 falscher Aufruf, 3 abgebrochen, 4 fertig mit Neustart, 5 Rechte fehlen, 6 ein Programm läuft noch.

**Sprache:** die des Systems, umschaltbar auf Seite 1 (`i18n`). **Log:** immer, jede Datei und Änderung mit Zeit; während des Laufs im Temp-Ordner, danach `.install/log.txt`, bei einem Fehler mit Knopf *Log zeigen*.

### Manifest und Update

`<ordner>/.install/manifest.json`: Kennung, Name, Version, Umfang, Optionen, je Datei Pfad, Größe, SHA-256 und Art, dazu die Änderungen am System (`Platform.Change`) als Text.

| Art der Datei | beim Update | beim Entfernen |
|---|---|---|
| Programm (Vorgabe) | ersetzt; gelöscht, wenn sie im alten Manifest steht und im neuen fehlt | gelöscht |
| `Shared` (Ordner) | ersetzt und ergänzt, nie gelöscht | gelöscht, was das Manifest nennt |
| `KeepExisting` | nur angelegt, wenn sie fehlt | nur mit "auch meine Einstellungen" |
| **nicht im Manifest** | **nie angefasst** | bleibt; der Uninstaller nennt den Ordner |

Damit bleiben die Toolchains ohne Sonderfall: sie kamen nie mit dem Installer, stehen also nicht im Manifest. Einstellungen des Benutzers liegen ohnehin in seinem Profil. Der Hash spart Arbeit
(gleiche Dateien bleiben liegen) und dient *Reparieren*; hat der Benutzer eine Programmdatei geändert, wird sie ersetzt und die alte als `.install/changed/<pfad>` behalten.

**Ablauf mit Rückweg:** entpacken nach `<ordner>/.install/new/` und Hashes prüfen → Programme schließen → jede alte Datei nach `.install/old/` umbenennen, die neue an ihren Platz (dasselbe Laufwerk, also
schnell, und jede einzelne Datei ganz oder gar nicht) → Änderungen am System → Manifest schreiben → `old/` löschen. Jeder Schritt steht vorher in `.install/journal`. Ein Fehler oder *Abbrechen* geht das Journal
rückwärts durch. Nach einem Absturz oder Stromausfall macht das der nächste Start des Installers. Unter Windows lässt sich eine laufende `.exe` umbenennen, aber nicht löschen: was bleibt, verschwindet beim nächsten Neustart.

**Der Uninstaller** kopiert sich zum Laufen in den Temp-Ordner, sonst hielte er unter Windows seinen eigenen Ordner fest (`Installation.RunAside`; unter Linux nicht nötig).
Die Kopie kann sich nicht selbst löschen: ein Handle mit `FILE_FLAG_DELETE_ON_CLOSE` von Anfang an ließe die eingepackte VM ihre eigene Datei nicht mehr öffnen. Als Administrator gestartet, liegt sie in
`Windows\Temp` in einem Ordner, den nur Administratoren ändern können, und verschwindet beim nächsten Start von Windows; sonst räumt die nächste Installation oder Entfernung desselben Produkts sie weg - nur
Ordner mit genau diesem Namen, die keinem Link entsprechen, diesem Benutzer gehören und nichts als die Kopie enthalten. Im Temp-Ordner des Benutzers wird nie etwas für den Neustart vorgemerkt: er könnte bis dahin
einen Link an die Stelle setzen.

### Für mich oder für alle

| | nur für mich (Vorgabe) | für alle |
|---|---|---|
| Windows | `%LOCALAPPDATA%\Programs\<Name>`, HKCU | `Program Files\<Name>`, HKLM |
| Linux | `~/.local/share/<name>`, `~/.local/bin`, XDG des Benutzers | `/opt/<name>`, `/usr/local/bin`, `/usr/local/share` |
| macOS (später) | `~/Applications/<Name>.app` | `/Applications/<Name>.app` |

Rechte braucht nur der Teil, der schreibt: das Fenster läuft ohne, für den Schritt "Installieren" startet sich das Programm erhöht (`Process.StartElevated`, gibt es) mit `--apply <plan> --hash <sha256>`. Der Hash
steht in der Befehlszeile, die der Benutzer bestätigt hat, damit niemand den Plan dazwischen austauscht; die Nutzlast liest es aus sich selbst. Fortschritt und Abbruch gehen über zwei Dateien, weil ein
erhöhter Prozess unter Windows nicht in unsere Pipes schreiben kann. Ein Update nimmt den Umfang der vorhandenen Installation.

### Das Package `platform`

Import `platform`, Namespace `Platform`, ohne Fenster und Grafik (der stille Installer braucht es auch). `setup` bleibt, was es ist: der Assistent des ersten Starts.

| Klasse | kann | gibt es schon |
|---|---|---|
| `Folders` | `Get(Place, Scope)`: Programme, Daten, Einstellungen, Cache, Desktop, Menü, Autostart; `AllowUsersWrite`, `SetExecutable`, `DeleteAtRestart` | verstreut: `ai.models`, `dialogs` und spark lesen `XDG_*`/`APPDATA` selbst; nach dem Umbau nur hier |
| `Shortcut` | anlegen in Menü, Desktop, Autostart: `.lnk` bzw. `.desktop` | den Eintrag für Linux schreibt forge; `.lnk` neu (COM) |
| `FileTypes` | die `fileTypes` des Projekts registrieren | aus spark umgezogen; dort bleibt die Auswahl je Typ (`Platform.FileTypeSet`); `Setup.FileType.Declared()` bleibt |
| `InstalledProgram` | der Eintrag in "Apps", finden über die Kennung | Registry; Linux: nur das eigene Verzeichnis `~/.local/share/fire/installed` |
| `SearchPath` | PATH des Benutzers oder der Maschine | Registry; Linux: Verknüpfung in `bin` statt Änderung der Shell-Dateien |
| `RunningProgram` | wer benutzt Dateien des Ordners; freundlich schließen | Restart Manager; `/proc` |
| `Installation` | Manifest, Ablauf mit Rückweg, Entfernen | neu |
| Rechte | - | `Process.IsElevated`, `RunElevated`, `StartElevated` |

Abweichend vom Entwurf gebaut: unter Linux bekommt der Menüeintrag die Dateitypen nicht; dafür legt `FileTypes` einen eigenen, im Menü verborgenen Eintrag an, damit sich beides einzeln zurücknehmen lässt.
Unter X11 schließt `RequestClose` die Fenster wie ein Klick auf das Kreuz; sonst (auch unter Wayland) bleibt `SIGTERM`, und ein Programm, das darauf nicht achtet, endet ohne Frage nach dem Speichern.
`RunningProgram.HasWindow` sagt das vorher, und der Installer schließt nur nach Zustimmung (`ClosePrograms`).

Der Ablauf (Stufe 10) weicht an diesen Stellen vom Entwurf ab:

* **Ein Merkzettel außerhalb des Ordners** (`fire/installing/<id>` in den Daten, Registry `Software\fire\installing`) sagt, wo eine Installation läuft. Ein Journal, zu dem es keinen gibt, wird nicht ausgeführt: es könnte
  von jemand anderem stammen. Er nennt auch die Ordner, die es vorher nicht gab.
* **Zurück geht es nach dem, was da ist**, nicht nach dem, was als erledigt vermerkt ist; so darf auch der Rückweg abbrechen. Hat seit dem Absturz jemand PATH oder eine Verknüpfung geändert, bleibt seine Fassung.
* **Für alle** nur, wo niemand sonst die Programme austauschen kann, die andere starten (`FolderProblem.WeakRights`, ohne Ausweg). Einen vorhandenen Ordner dürfen allein Administratoren ändern können; ein neuer bekommt
  solche Rechte von uns und erbt nichts, darum geht auch `D:\Shop`. Die Ordner darüber darf niemand sonst umbenennen, löschen oder ersetzen. Das gilt auch für das Entfernen.
* **Der erhöhte Prozess schreibt nie an einen Ort des Benutzers.** Seinen Fortschritt meldet er in einem Ordner, den er selbst und neu anlegt; vom Benutzer sieht er nur nach, ob die Datei für den Abbruch da ist. Der Plan
  wird einmal gelesen (Hash und Inhalt aus denselben Bytes) und nennt auch einen Hash über alle Dateien, falls sie aus `--from` kommen.
* Programme schließt der Prozess des Benutzers, der ihre Fenster sieht, bevor er nach den Rechten fragt.
* Warum es fehlschlug, steht in `Reason` und `FailedFile`, auch wenn es im erhöhten Prozess geschah.

Jede schreibende Methode gibt eine `Platform.Change` mit `Undo()` und einer Zeile Text fürs Manifest. Die Registry der Maschine braucht neue Natives: `UserRegistry` in `windows` kann mit Absicht nur
HKCU, und `windows` zöge die Grafik mit. Lücken daneben: das Recht zum Ausführen geht beim Zip-Schreiben verloren (jede Datei `rw-r--r--`) und wird beim Entpacken von Tar nicht
gesetzt, Tar kann nur lesen - `Script.Pack` und `Installation` brauchen beides.

### Größe

| Gemessen (Linux x64) | |
|---|---|
| kleines Fensterprogramm (Template *Desktop*), VM eingepackt | 3,2 MB, gepackt 1,3 MB |
| dasselbe nativ, gcc release | 8,5 MB, gepackt 3,3 MB |
| Verteilung von forge und VM (1455 Dateien, 88 MB; ohne spark, ember und Doku) als `.zip` / `.tar.gz` | 28 / 27 MB |
| dieselbe mit xz | 16 MB |

Der Installer kostet also wenige MB über der Nutzlast. Vorgabe der Templates ist die eingepackte VM (kleiner, schnell gebaut, kein C-Compiler nötig); für ein fremdes System wird er nativ gebaut, die VM gibt es
nur für die eigene Maschine. Gegen InnoSetup (LZMA) wird die Nutzlast mit Deflate rund zwei Drittel größer; ein LZMA-Entpacker für `compression` ist eine eigene, spätere Arbeit.

### fire und spark selbst

**Gebaut (Stufe 12); `setup-fire.iss` und `update.cmd` bleiben, bis der neue Installer auf einem echten Windows einmal installiert und aktualisiert hat.** Für den Benutzer: [BUILDING](../BUILDING.md#the-installer).
Genauer oder anders als unten:

* Beide Projekte liegen in **einer** Solution, `tools/setup/setup.firesln`, mit `Setup/` und `Uninstall/`. Eigen sind `Product.fire`, das Build-Skript, Lizenz und Bilder; alles andere ist eine Kopie der Templates, die `sync-templates.sh`
  erneuert und `tests/ide/setup-fire` vergleicht.
* `Setup/automation/build.fire` packt `out/spark` und den Uninstaller **ohne Kopie** in eine Datei (`Script.Pack` nimmt dafür mehrere Ordner und einen Filter). Eine Kopie im Publish-Ordner ginge nicht: die Samples und
  Templates haben Projektdateien, und die sind für ein Build-Skript geschützt. Nicht dabei sind `Packages`, `Toolchains`, `Toolchain` (die füllen forge und spark) und unter Windows `packages`: das wäre derselbe
  Ordner wie `Packages`, und die zwei Header darin braucht nur `forge build-embed`. `make setup` und `build.bat --setup` rufen Publish auf; ohne diesen Wunsch bauen sie wie bisher.
* `Packages` ist nicht `Shared`, sondern wie `Toolchains` ein **offener Ordner** (`Product.OpenFolders`): er kommt leer, und "für alle" darf jeder hinein schreiben. Der Installer bringt dorthin nichts, denn was jeder
  ändern kann, darf ein erhöhter Prozess nicht als Programm ablegen; forge installiert die Standard-Packages aus `Source` selbst.
* Der Wechsel von InnoSetup steckt im Package `platform` (`Product.Predecessor`), steht also jedem Installer aus dem Template offen. Er läuft durchs Journal: nach einem Fehler, *Abbrechen* oder Absturz ist die alte
  Installation wieder ganz da, mit Eintrag und Verknüpfungen. Nichts von InnoSetup wird gestartet.
* Angefasst wird dabei nur, was die alte Version **brachte** (`Predecessor.Brought`: die Namen oben im Ordner), was die neue unter demselben Namen hat, und der Uninstaller von InnoSetup. Alles andere bleibt, auch wenn
  der Ordner ein ganzes Laufwerk ist. Gelöscht wird nur dieser Uninstaller: was die neue Version nicht hat, und jede ersetzte Datei, die nach dem letzten Lauf des alten Installers geändert wurde, kommt nach
  `.install/changed`; das löscht niemand, auch das Entfernen nicht. Die Seite zeigt beides vorher, das Log nennt jede Datei.
* Das Entfernen nimmt auch die Dateitypen zurück, die spark selbst eingetragen hat.
* Die **Version** steht an einer Stelle, in der Solution; `automation/build.fire` gibt sie als Ressource `version` weiter, der Uninstaller liest sie aus dem Manifest. Das gilt auch für die Templates.
* `alpha-2611` hat keine Zahl vor dem Strich. Eine Version, die mit einem Wort beginnt, zählt darum vor allen anderen und wird nach der Zahl dahinter verglichen.

Der Entwurf:

`tools/setup` und `tools/uninstall` sind die beiden Templates mit eigenem `Product.fire` und ersetzen `setup-fire.iss` und `update.cmd`:

* `Shared`: `Packages` (forge installiert dort selbst). `Toolchains` wird nur angelegt, bei "für alle" mit Schreibrecht für alle Benutzer, wie heute.
* `RunningProgram` findet spark, `forge serve` und laufende VMs. Dateitypen, Toolchains und Sprache fragt weiter der erste Start von spark.
* **Der erste Wechsel von InnoSetup:** der Eintrag `{6D4B3DC7-04D7-47A4-B766-EE0DD166DBAE}_is1` nennt den Ordner. Ein Manifest gibt es dort nicht; gelöscht wird wie heute in `update.cmd` alles außer `Packages`, `Toolchains`
  und `Toolchain`, danach `unins000.*` und der alte Eintrag. Vorher zeigt der Installer die Liste.
* `build.bat` und `make` bauen den Installer als letzten Schritt aus `out/spark`. Für die Entwicklung ersetzt `setup --from out\spark --silent` das `update.cmd`.

## Kollisionen

| # | Punkt | Stößt sich mit | Vorschlag |
|---|---|---|---|
| 1 | "Nur biscuits brauchen wir wohl nicht" (Automation) | "Sim-Output": eigene Biscuits für die Simulation, "Ordner automation bzw BuildAction" | `automation` nimmt `.biscuit` (und `.fsim`) an; Skripte lassen sie aus, die Simulation nimmt sie |
| 2 | "Action ist nicht Ignore oder Asset, dann Action des Überordners" | wörtlich bliebe `a.fire` nach einem Umweg über `old/` für immer `ignore`, und ein `logo.png` (automatisch `ignore`) würde in `data/` nie Asset | die Ausnahme gilt nur für Actions, die jemand **gesetzt** hat |
| 3 | "Sonst Ignore" | eingebettete Bilder, die Prüfung vor dem Publish, blasse Zeilen im Explorer | `new Resource` gilt weiter, Eingebettetes wird gemerkt, blass nur Gesetztes |
| 4 | `.rc`/`.res` bekommen "Build" | Dateien, die heute unbeachtet im Projekt liegen, kämen ins Programm; `native/` gibt sonst "Native" | `forge migrate` trägt `ignore` ein; auch unter `native/` sind sie `build` |
| 5 | `out/debug` hat kein Ziel | Debug für PC und ESP32 im Wechsel | der letzte gewinnt; das IDF-Projekt liegt je Ziel getrennt |
| 6 | `out/$arch$` hat weder Engine noch Modus | heute `linux-rel`, `linux-perf`, `vm-rel` nebeneinander | der letzte gewinnt, der Stempel verhindert Verwechslung; `obj/` hält je Buildtyp einen Stand |
| 7 | `out/` wird von *Clean* gelöscht | die `sdkconfig` des ESP32 liegt heute in `native/out/` und überlebt | nach `native/esp32/` in den Quelltext |
| 8 | alle Projekte in ein `pub/$arch$/` | zwei Projekte mit gleichnamigen Dateien; Packages ohne Prozessor | Fehler mit beiden Namen; `pub/packages/` |
| 9 | das **Build**-Skript des Installers holt den Publish-Ordner | bei *Build Solution* oder F5 gibt es ihn nicht; ruft das Skript selbst Publish, ist es ein Kreis | die Reihenfolge macht forge; gepackt wird nur im Publish, sonst Testmodus (Abschnitt 7) |
| 10 | Signieren nach `Build` | eine geänderte Datei in `out/` gilt als veraltet, das Programm würde jedes Mal neu gebaut | die Kopie in `pub/` signieren (Beispiel 2) |
| 11 | sicherer Rahmen | Signieren braucht ein fremdes Programm, und das hat keinen Rahmen | `run` nennt das Programm, die Frage sagt, was das heißt |
| 12 | "Herausgeber nicht bekannt" | es gibt nichts, woran fire einen Herausgeber prüfen könnte | eigen / bekannt / unbekannt nach Herkunft; Signaturen später |

## 8. Bauplan

Jede Stufe lässt sich einzeln übernehmen. Aufwand: S klein, M mittel, L groß.

| Stufe | Inhalt | Aufwand | Braucht | Prüfung |
|---|---|---|---|---|
| 1 **gebaut** | Build-Actions in forge: Regeln, alte Namen, Win32-Ressourcen, `items` im Plan, eingebettete Dateien im Stempel, `forge migrate` | L | - | `tests/ide/plan-actions` (die Tabellen oben), die Fälle `plan`, `plan-folders`, `plan-build-output`; `win32-resources` ohne Einträge, mit eingebundener `.rc`, `.res` daneben und Bibliothek; alle Projekte des Repositorys mit gleicher Quellenliste vor und nach dem Umbau |
| 2 **gebaut** | Ordner `out/`, `obj/`, `pub/`: `$arch$`, Stempel, *Clean*, `sdkconfig`, F5 nach `out/debug` | M | - | `tests/ide/build-folders`: Wechsel von Engine, Modus und Ziel im selben Ordner; Clean mit altem `bin/` und `native/out/`; gcc und MinGW |
| 3 **gebaut** | spark: Action zeigen und ändern, Einträge wandern mit, verwaiste melden | M | 1 | Klassen des Explorers, ein Bild |
| 4 **gebaut** | `tag`, gemeinsamer Ordner der Solution, Reihenfolge `uninstaller`/`installer` ohne Skript | S | 1, 2 | `tests/ide/publish-tags`: Ordner, Reihenfolge, gleicher Name zweimal |
| 5 **gebaut** | Rahmen in der VM: Listen für Pfade, Hosts, Programme; Umgebung, `NO_NEW_PRIVS`, geschützte Pfade | M | - | `tests/ide/frame-files`, `frame-run`, `frame-net`, `frame-natives`: Links nach außen, `..`, `sudo`, Umleitung zu anderem Host, Natives; Windows unter Wine: `tests/wine/frame` |
| 6 **gebaut** | Package `automation`: finden, übersetzen, starten, Protokoll, Fehler, Abbruch, `needs`, `forge trust`, `--no-scripts`; Code-Templates | L | 4, 5 | **derselbe Ordner mit und ohne Standard-Skript, Datei für Datei**; Rekursion, Kreis, Abbruch, Fehler mit Zeile; plan und serve starten nichts; Bestätigung nach jeder Art von Änderung; forge als Umweg: `tests/ide/automation-standard`, `automation-scripts`, `automation-publish`, `automation-trust` |
| 7 **gebaut** | spark: die Frage, die Liste des Vertrauens, Log, Skript anlegen und debuggen, `Secret` | M | 6 | headless mit Bildern; geschwärztes Log: `tests/ide/automation-secrets`, `trust_tests.fire` in `services` und `app` |
| 8 **gebaut** | `Pack`, Rechte in Zip und Tar, Tar schreiben; `BuildOptions.Resources`, `Resource.Find`/`Open`, große Ressourcen ohne C-Array | M | 6 | hin und zurück mit `tar`/`unzip`; 100 MB einbetten mit begrenztem Speicher; VM und nativ, gcc und MinGW |
| 9 **gebaut** | Package `platform`: Ordner, Verknüpfung, Dateitypen (aus spark), PATH, Eintrag, laufende Programme - Windows und Linux | L | - | gegen ein umgelenktes `HOME` und `XDG_*`; Windows unter Wine und **von Hand auf echtem Windows** |
| 10 **gebaut** | `Platform.Installation`: Manifest, Ablauf, Rückweg | L | 8, 9 | Abbruch nach **jedem** Schritt des Journals, danach alter oder neuer Stand vollständig; Update mit fremden, geänderten und entfallenen Dateien; `tests/ide/platform-elevation` (zwei Prozesse), `tests/wine/platform-install`; **echtes Windows von Hand fehlt noch** |
| 11 **gebaut** | Templates *Installer* und *Uninstaller* | L | 4, 6, 10 | headless durch alle Seiten mit Bildern, still, erhöht mit Attrappe |
| 12 **gebaut** | Installer von fire, Wechsel von InnoSetup; `setup-fire.iss` und `update.cmd` erst nach der Prüfung weg | M | 11 | `tests/ide/setup-fire`, `tests/wine/setup-fire`; **fehlt noch:** Installation und Update einer alten Version auf echtem Windows |
| 13 | später: macOS (`.app`), LZMA, Projekte parallel, Rahmen für gestartete Programme, Signaturen von Herausgebern | L | - | |

1, 2, 5 und 9 hängen nicht voneinander ab. Stufe 5 kommt vor 6, damit es nie eine Fassung gibt, die Skripte ohne Rahmen ausführt. Die [Simulation](SIM_OUTPUT.md) braucht nur Stufe 1. Nach Stufe 7 ist das Thema
"Publish-Skripte" erledigt, nach 12 der Installer.

## Antworten des Besitzers

Die vier Fragen des Entwurfs sind am 27.12.2026 beantwortet (wörtlich in [DECISIONS.md](../DECISIONS.md)), jede mit Ja:

| Frage | Entschieden | Steht in |
|---|---|---|
| Darf der letzte Build den vorigen im selben Ordner ersetzen? | ja; die Objektdateien aber je Buildtyp behalten | [2. Ordner der Ausgabe](#2-ordner-der-ausgabe) |
| Soll spark auch vor dem Starten eines fremden Programms warnen, nicht nur vor Skripten? | ja, dieselbe einmalige Warnung beim ersten F5 | [4. Der Rahmen](#herausgeber-und-bestätigung) |
| Was macht *Build* ohne Publish mit dem Installer? | ein Lauf ohne Nutzlast; er erkennt es selbst und geht in den Testmodus | [7. Installer](#seiten) |
| Installiert sich spark künftig ohne Administrator nur für den Benutzer? | ja, "für alle" bleibt wählbar; vorhandene Installationen bleiben, wo sie sind | [7. Installer](#für-mich-oder-für-alle) |
