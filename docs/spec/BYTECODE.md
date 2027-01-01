# fire – Der Bytecode

forge übersetzt ein Programm in Bytecode (`native/forge/compiler*.c`). Die VM führt ihn aus (`native/vm/vm_run.c`), der native Generator liest denselben und macht C daraus (`native/forge/gen/`). Dieses Dokument beschreibt die Befehle, was sie voneinander erwarten, und die Datei, in der ein Programm steht (`.fbc`). Wie die VM arbeitet, steht in [VM_C.md](VM_C.md), wie der
Generator arbeitet, in [NATIVE_BACKEND.md](NATIVE_BACKEND.md), was die Sprache tut, in [SPEC.md](SPEC.md).

Was ein Befehl tut, macht zum größten Teil die Laufzeit `native/runtime/fire_rt.h`, für VM und nativen Code dieselbe. Darum gilt fast alles hier für beide.

## 1. Aufbau eines Chunks

Ein Chunk ist der Code einer Funktion, eines Lambdas oder der obersten Ebene:

* **Code**: Bytes aus Opcode und Operanden (`u16` Little Endian, `u8`).
* **Konstanten**, **Einheiten** und **Funktionen**, die der Code über einen Index nennt. Namen (Felder, Methoden, Klassen, Texte von Typen) sind String-Konstanten.
* **Handler** der `try`-Blöcke, **Zeilentabelle** und **Namen** der Variablen.

## 2. Opcodes

Die Tabelle, mit der gebaut wird, ist `native/tables/opcodes.def`: Name, Nummer, Größen der Operanden, Feature. Ein neuer Opcode kommt ans Ende und bekommt eine neue [Feature-Stufe](#formatversion-und-feature-stufe). Die Nummern hinter dem letzten nimmt die VM im Speicher für ihre [verbundenen Befehle](VM_C.md#verbundene-befehle); in einer Datei stehen sie nie. Eine Zahl hinter dem Namen ist unten nur genannt, wo der Opcode eine Stufe über 1 braucht.

`a, b -> c` heißt: der Befehl nimmt `a` und `b` vom Stack (`b` oben) und legt `c` hin. „Oben“ heißt: der Wert oben auf dem Stack, der dort bleibt.

### Stack, Variablen, Konstanten

| Opcode | Operanden | Wirkung |
|---|---|---|
| `LoadConst` | u16 Konstante | legt die Konstante hin |
| `Pop`, `Dup`, `Swap` | – | wirft oben weg; verdoppelt; vertauscht die zwei obersten |
| `RotateUnderTop` | – | `a, b, c -> b, a, c` (für `x++` als Ausdruck auf Feldern und Zeigern) |
| `LoadLocal`, `StoreLocal` | u16 Tiefe, u16 Slot | Variable eines Scopes, `Tiefe` Scopes nach außen; Speichern lässt den Wert oben |
| `LoadGlobal`, `StoreGlobal` | u16 Slot | dasselbe für eine globale Variable |
| `StoreLocalPop`, `StoreGlobalPop` | wie oben | Speichern ohne Rest auf dem Stack |
| `DeclareLocal` | – | legt den nächsten Slot des laufenden Scopes mit dem Wert an |
| `ArithLocalConstPop` | u16 Tiefe, u16 Slot, u16 Konstante, u8 minus | Variable `+=` oder `-=` Konstante (`i = i + 1`, `i++`) |
| `ArithGlobalConstPop` | u16 Slot, u16 Konstante, u8 minus | dasselbe für eine globale Variable |
| `EnterScope`, `ExitScope` | – | öffnet und schließt einen Scope; was ihm gehört, stirbt mit ihm |

### Rechnen und Vergleichen

| Opcode | Operanden | Wirkung |
|---|---|---|
| `Add`, `Sub`, `Mul`, `Div`, `Mod`, `Power` | – | `a, b -> a OP b`; ist `a` ein Objekt mit dem Operator, läuft seine Methode (`operator+`) |
| `PowerFloat` | – | `a ^ b` als `float`, wo der Exponent nicht als positive Zahl bewiesen ist |
| `BitAnd`, `BitOr`, `BitXor`, `ShiftLeft`, `ShiftRight`, `ShiftRightLogical` | – | Bits; `ShiftRightLogical` ist `>>>` |
| `StepAdd`, `StepSub` | – | `++` und `--`: die 1 nimmt die Einheit der Variablen an |
| `ArithChecked` (185) | u8 Opcode | rechnet wie `Add`, `Sub`, `Mul`, `Div`, `Power`, `StepAdd`, `StepSub` oder prüft wie `CheckElementWidth`, für `x += y`, `x++`, ...: passt das Ergebnis nicht, eine `OverflowException` (Stufe 15). `StepAdd` und `StepSub` gehen bei einem Enum zum nächsten Eintrag, bei einem `char` zum nächsten Zeichen |
| `IncDecIndex` | u8 plus, u8 davor | `Array, Index -> Wert`: `a[i]++`; `davor`: `++a[i]` |
| `Neg`, `LogicalNot`, `BitNot` | – | ein Operand |
| `Eq`, `NotEq`, `Lt`, `LtEq`, `Gt`, `GtEq` | – | `a, b -> bool`. `Eq`/`NotEq` zweier Arten, die nie gleich sind (eine Zahl und ein string), geben `undefined` (SPEC 5.4.3) |
| `EqCase` | – | der Vergleich eines `case`: eine andere Art ist `false`, nie `undefined`; `case != v` ist `EqCase` und `LogicalNot` |
| `AndRight`, `OrRight` | – | `a, b -> b`, nur `undefined && true` und `undefined \|\| false` sind `undefined`: das Ende von `&&` und `\|\|`, wenn die rechte Seite lief (SPEC 5.10.1) |
| `FormatValue` | u16 Format | `$"{x:format}"` |

### Umwandeln

| Opcode | Operanden | Wirkung |
|---|---|---|
| `CoerceUnit` | u16 Einheit | rechnet in die Einheit um |
| `CoerceUnitDynamic` | – | `Anker, Wert -> Anker, Wert`: der Wert bekommt die Einheit des Ankers |
| `RelabelUnit`, `RelabelUnitDynamic` | u16 Einheit / – | ersetzt die Einheit, ohne umzurechnen |
| `CheckUnit` | u16 Einheit | ein Speichern mit deklarierter Einheit: rechnet um oder wirft |
| `CoerceType` | u8 Art | wandelt in die Art (`Bool=0, Int=1, Float=2, Char=3, String=4`). Mit dem Bit `0x40` (Stufe 2, nur `int` und `char`) **geprüft**: was nicht passt (`1e30!int`, `70000!char`), ist die `ArgumentException` - der Cast `!`; ohne das Bit wird gekürzt (`$`) |
| `CoerceTypeDynamic` | – | `Anker, Wert -> Anker, Wert`: der Wert bekommt die Art des Ankers, geprüft |
| `ConvertWidth` | u8 Bits, u8 Flags | bringt eine Zahl auf eine Breite. Flags: 1 float, 2 vorzeichenlos (`byte`), 4 Speichern (nur eine Zahl der Art wird umgewandelt, alles andere bleibt; mit 16 auch, was die Prüfung der Art danach zu einer solchen Zahl macht: ein Zeichen für `int`, eine ganze Zahl für `float`), 8 `word`, 16 geprüft (Stufe 2): was nicht passt, wirft - der Cast `!` und jedes Speichern, das der Compiler nicht beweisen konnte. Ohne 16 wird gekürzt (`$`, `+=`, `++`) |
| `CastTo` | u16 Typ | `x!Klasse`, `x!T`: der Wert bleibt, oder es ist die `ArgumentException`; der Text wie bei `IsOfType` |
| `ToEnum` | u16 Konstante | eine Zahl als Wert des Enums der Konstanten |

### Springen

| Opcode | Operanden | Wirkung |
|---|---|---|
| `Jump` | u16 Adresse | springt. Rückwärts ist es ein sicherer Punkt (Abschnitt 9) |
| `JumpIfFalse` | u16 Adresse | nimmt die Bedingung; `undefined` springt wie `false` |
| `JumpIfFalsePeek`, `JumpIfTruePeek` | u16 Adresse | für `&&` und `\|\|`: die Bedingung bleibt; `undefined` springt nie, dann läuft die rechte Seite |
| `JumpIfNotLt`, `JumpIfNotLtEq`, `JumpIfNotGt`, `JumpIfNotGtEq`, `JumpIfNotEq`, `JumpIfNotNotEq` | u16 Adresse | `a, b ->` springt, wenn `a OP b` nicht gilt: Vergleich und `JumpIfFalse` in einem |
| `Halt` | – | Ende |

`foreach` über ein Array oder eine Klasse mit `[RawList]` (SPEC 8.5, Stufe 13) zählt einen Index. Auf dem Stack liegen während der Schleife drei Werte: die Kollektion, die Anzahl und der
nächste Index. Die Anzahl ist `-1`, wenn doch ein Enumerator läuft; dann liegt er an der Stelle der Kollektion.

| Opcode | Operanden | Wirkung |
|---|---|---|
| `ForeachBegin` (181) | u16 Klasse, u16 Feld des Arrays, u16 Feld der Anzahl, u16 Adresse | `Kollektion ->` bei einem lebenden Array oder Buffer und bei einem Objekt der Klasse (oder einer Unterklasse ohne eigenes `GetEnumerator` und `operator[]`) mit lebendem Array: `Kollektion, Anzahl, 0`, und es springt. Alles andere fällt durch: dahinter stehen `CallMethod GetEnumerator` und die Konstanten `-1` und `0`. Klasse `0xFFFF`: ein Array; Anzahl `0xFFFF`: alle Elemente. Ein Actor und ein Objekt des Hauptprogramms in einem Thread außerhalb einer Sektion fallen ebenfalls durch |
| `ForeachNext` (182) | u16 Adresse des Rumpfs, u16 Adresse des Endes | bei Anzahl `>= 0`: springt zum Rumpf, solange der Index kleiner ist, sonst zum Ende. Bei `-1` legt es den Enumerator noch einmal oben auf und fällt durch zu `CallMethod MoveNext`, `JumpIfFalse` |
| `ForeachItem` (183) | u16 Adresse | bei Anzahl `>= 0`: liest das Array (bei einem Objekt jedes Mal aus dem Feld), legt das Element oben auf, zählt den Index weiter und springt. Bei `-1` legt es den Enumerator oben auf und fällt durch zu `CallMethod GetCurrent` |

`RawAdd` steht als erste Instruktion einer Methode mit `[RawAdd]` (SPEC 8.5, Stufe 14) und ihrer Spezialisierungen. Gelesen wird sie vom Aufruf, bevor die Methode beginnt; läuft die Methode, tut die
Instruktion nichts.

| Opcode | Operanden | Wirkung |
|---|---|---|
| `RawAdd` (184) | u16 Feld des Arrays, u16 Feld der Anzahl, u8 Typparameter | der Aufruf mit einem Argument, das keinen Besitzer haben kann und unverändert in das Array passt: er legt es an den Platz `Anzahl`, zählt sie hoch, und das Ergebnis ist `undefined`. In jedem anderen Fall läuft die Methode. Typparameter: der wievielte der Klasse der Parameter ist; `0xFF`: er ist `any`; `0xFE`: ein anderer Typ |

### Aufrufe

| Opcode | Operanden | Wirkung |
|---|---|---|
| `Call` | u8 Argumente | ruft das Lambda unter den Argumenten |
| `CallMethod` | u16 Name, u8 Argumente | ruft die Methode des Objekts unter den Argumenten, gesucht in seiner Klasse |
| `CallBaseMethod` | u16 Klasse, u16 Name, u8 Argumente | `base.M(...)`: ab der genannten Klasse |
| `CallStaticMethod` | u16 Klasse, u16 Name, u8 Argumente | statische Methode |
| `CallNative` | u16 Native, u8 Argumente | Native der Laufzeit oder eines Packages |
| – | | die Nummer 43 (`CallTryableNative`, nie in einem Programm geschrieben) ist entfallen und wird nicht neu vergeben |
| `CallExtern` | u16 Name, u8 Argumente | `extern`-Funktion (SPEC 8.1) |
| `CallProtoWithThis` | u16 Funktion, u8 Argumente | ruft eine Funktion des Chunks mit `this` (Initialisierer eines Felds) |
| `Return` | – | nimmt den Rückgabewert und kehrt zurück |
| `MakeLambda` | u16 Funktion, u8 mit `on` | erzeugt ein Lambda (nimmt das `on`-Ziel) |
| `MakeLambdaCapturing` | u16 Funktion, u8 mit `on`, u8 Zahl | dazu die eingefangenen Werte vom Stack |
| `RebindLambda` | – | `Lambda, Ziel -> Lambda`: `f on x` |
| `MethodRef` | u16 Methode | das Lambda oben ist eine Methodenreferenz (SPEC 4.2.2): nach der genannten Methode und dem Ziel werden zwei Referenzen verglichen |
| `MethodTarget` | u16 Name, u8 Argumente | das Objekt einer Methodenreferenz `obj.M` (oben): ist es `undefined` oder zerstört, wirft es, was der Aufruf werfen würde |

**Vor einem Aufruf** stehen Befehle, die der nächste Aufruf abholt:

| Opcode | Operanden | Wirkung |
|---|---|---|
| `CopyArgs` | 4 x u16 | 4 Bits je Argument (die ersten 16): 1 `flat`, 2 `copy`, 3 eine Adresse (`ref`), 4 ein Wert, der noch niemandem gehören kann (er geht an den Aufruf), 5 `take`, 6 dasselbe wie 4 für den Wert eines Setters, 7 ein `new`, 8 `try take` |
| `ArgNames` | u16 Namen | die Namen der letzten, benannten Argumente, durch `\|` getrennt |
| `OverloadHint` | u16 Text | welche Überladung der Typprüfer gefunden hat. Beginnt der Text mit `\x02`, ist er **bindend** (Methodenreferenz; ein Aufruf oder ein `New`, den nur der Typ eines Lambdas entscheidet): genau die Überladung mit dieser Signatur oder die, die sie überschreibt. `\x03<Deskriptor>` (Stufe 12) hinter einer Adresse nennt den deklarierten Typ ihrer Variable, für die Wahl unter Überladungen mit `ref`-Parametern und, bei einem Aufruf, dessen Methode der Compiler nicht kennt, für den Vergleich in `RequireRefParam`; die VM schreibt eine Nummer dafür in das Byte `wide` der Adresse. Sonst spart er dem Generator nur die Wahl |
| `SetTypeArgs` | u16 Text, u8 wofür | die Typargumente (`\|` dazwischen): 0 des nächsten `new`, sonst des nächsten Aufrufs; 3 geschriebene |
| `TakeCallTypeArgs` | – | am Anfang einer generischen Methode: hier hat der Aufruf seine Typargumente |
| `AwaitReply` | – | der nächste Aufruf ist eine Nachricht an einen Aktor und wartet auf die Antwort |
| `Dedicate`, `Undedicate` | – | der Aufruf dazwischen läuft nicht auf dem Pool der Aufgaben, weil er blockiert (nativ; die VM hat eigene Threads) |

### Objekte und Felder

| Opcode | Operanden | Wirkung |
|---|---|---|
| `NewObject` | u16 Klasse, u8 Argumente | erzeugt ein Objekt; es gehört den Temporären der Anweisung |
| `NewObjectOwned` | u16 Klasse, u8 Argumente | dasselbe mit dem Besitzer unter den Argumenten. forge erzeugt ihn nicht (`SetFieldClaim` tut dasselbe) |
| `ConstructBase` | u16 Klasse, u8 Argumente | ruft den Konstruktor der Basisklasse auf `this` |
| `LoadThis` | – | `this` |
| `GetField`, `SetField` | u16 Name | Feld oder Property; `SetField` lässt den Wert oben |
| `SetFieldOnThis` | u16 Name | ein Feld von `this`, ohne Rest auf dem Stack |
| `SetFieldClaim` | u16 Name, u8 Flags | `SetField`, und das Objekt übernimmt einen Wert, der noch niemandem gehört. Flag 2: im Setter |
| `SetFieldAccessor` | u16 Name, u8 im Getter | `SetField` im Accessor einer Property: ein Objekt, das dem Accessor gehört, bekommt den Halter als Besitzer |
| `GetStaticField`, `SetStaticField`, `SetStaticFieldOnInit` | u16 Klasse, u16 Name | statische Felder; das letzte im Initialisierer (darf `readonly` schreiben; es nimmt seinen Wert vom Stapel, `SetStaticField` lässt ihn als Wert der Zuweisung liegen) |
| `HasMember` | u16 Name | oben ist das Objekt; legt hin, ob es das Mitglied hat (`x?.name` ohne bekannten Typ) |
| `InitNext` | – | das nächste `SetField` darf ein frozen Objekt schreiben, das gerade entsteht (`with`) |
| `FrozenCheck` | u8 | 1: der Wert oben muss ein frozen Objekt sein; 0: das neue frozen Objekt ist gültig (seine Prüfungen laufen) |

### Besitz

| Opcode | Operanden | Wirkung |
|---|---|---|
| `ReleaseTemps` | – | Ende einer Anweisung: was sie erzeugt hat und niemand hält, stirbt |
| `ClaimToScope` | u16 Tiefe, u8 Flags | der Wert oben geht an einen Scope (`0xFFFF` der globale): Flag 1, wenn er noch niemandem gehört; Flag 2, wenn er einem inneren Block desselben Aufrufs gehört |
| `ClaimToObject`, `ClaimToArray` | – | dasselbe für einen Halter: `Objekt, Wert -> Wert`; `Array, Index, Wert` bleiben |
| `TakeToScope`, `TakeToObject`, `TakeToArray` | u16 Tiefe / – | `take x`: der Wert wechselt den Besitzer |
| `TryTakeToScope`, `TryTakeToObject`, `TryTakeToArray` | wie oben | `try take x`: nur, wenn der Aufrufer ihn besitzt |
| `TookResult` | – | ob das letzte `try take` genommen hat |
| `TakeCheck` | – | `f(take x)`: ein totes `x` wirft vor dem Aufruf |
| `CopyValue` | u8 tief | `flat x` (0), `copy x` (1) |
| `Delete` | – | `delete x` |
| `TryDelete` (180, Stufe 11) | – | `try delete x` (SPEC 2.5): gehört der Wert dem Aufrufer (den Scopes des laufenden Aufrufs oder `this`), wird er wie bei `delete` zerstört und das Ergebnis ist `True`; alles andere (`undefined`, kein Objekt, schon zerstört, fremder Besitz) ist `False` ohne Wirkung |
| `ReplaceOld` | u8 statisch | das Ende von `x.f = replace y`: der alte Wert stirbt, wenn der Halter ihn besaß und er nicht der neue ist; nichts bleibt auf dem Stack (eine Anweisung) |
| `Trust` | – | tut nichts; steht nur in Programmdateien von vor dem 29.12.2026. `trust x` ist jetzt ein `GuardTopType`, das bei `undefined` wirft |
| `CopyValueOwned`, `OwnValue`, `HoistValue` | u8 / – | forge erzeugt sie nicht (`ClaimTo...` tut dasselbe); die VM kennt sie |

### Prüfungen von Deklarationen

| Opcode | Operanden | Wirkung |
|---|---|---|
| `GuardLocal` | u16 Slot, u8 Art, u16 Name, u16 Einheit | am Anfang einer Funktion: der Parameter hat die deklarierte Art (und Einheit) |
| `GuardTop` | u8 Art, u16 Name | dasselbe für den Wert oben |
| `GuardLocalType`, `GuardTopType` | u16 Slot / –, u16 Typ, u16 Name | dasselbe für eine Klasse, ein Interface, einen Typparameter (der Text: Abschnitt 6). Ein Text `\x07`: die Klasse ist bewiesen, geprüft wird nur, ob das Objekt lebt |
| `CheckLambdaSignature` | u8 Parameter | oben liegt ein Lambda mit so vielen Parametern |
| `CheckLambdaTypes` (Stufe 3) | u16 Text | dahinter: es nimmt die Typen, die seine Deklaration übergibt. Der Text nennt je Parameter (`;`) die Deskriptoren, die ihn nehmen (`,`; leer: nicht geprüft), siehe [Lambda-Typen](#lambda-typen). Ein Parameter ohne Typ, `any` oder ein Interface geht durch, eine Klasse auch als Basisklasse; `t:$k@Klasse` und `t:$k@` stehen für einen Typparameter, für den der laufende Code sein Typargument einsetzt |
| `CheckWhere` (Stufe 8) | u16 Text | am Anfang einer Methode: eine Bedingung `where` eines Typparameters, die der Typprüfer nicht beweisen konnte, siehe unten |
| `FirstValue` (Stufe 10) | u16 Text | der Anfangswert eines Typparameters (`$k@Klasse`): `defined int` 0 in der Einheit, `defined bool` False, `char` 0, `string` `""`, ein Enum sein erster Wert, eine Klasse hat keinen (`ArgumentException`); ohne `defined` `undefined`. Steht vor dem Speichern eines `T v` ohne Anfangswert |
| `RequireRefParam` | u16 Slot, u16 Name | der Parameter ist eine Adresse (`ref`) |

**Der Text von `CheckWhere`** hat sechs Teile, durch `\x01` getrennt: Methode; Typparameter; die Bedingungen, wie geschrieben; das Token (`$k@` des Aufrufs, `$k@Klasse` des Empfängers); die Bedingungen (Alternativen `|` aus `&`; je ein Buchstabe und sein Text: `W` Zahl einer Art und Breite, `I` Einheit, `C` class, `L` lambda, `A` irgendein Array, `T` Typargument, hinter `T$k@\x02` die
Stelle, an der sich dieser Typparameter zeigt); und die Stellen, an denen sich der Typparameter zeigt (`;`): `V<slot>` ein Wert, `E<slot>,<rang>` ein Array, `G<slot>,<k>,<klasse>` ein Objekt, `D<Schritte>\x03<Stelle>` tiefer in einem Typargument (`/k@Klasse` das k-te Typargument als diese Klasse, `/[` die Elemente), `L<slot>,<k>,<Arten>` der k-te Parameter eines Lambda-Typs
(`-1` das Ergebnis). Ist das Typargument bekannt, wird es verglichen und das Ergebnis an der Stelle gemerkt; sonst entscheiden die Werte an den Stellen (`fireWhere...` in `fire_rt.h`).

### Arrays, Puffer, Zeiger

| Opcode | Operanden | Wirkung |
|---|---|---|
| `NewArray` | – | `Größe -> Array` |
| `NewJagged` | u8 Ränge | `new int[3][4]`: nimmt so viele Größen |
| `MakeBuffer` | – | `Größe -> Puffer` (`new byte[n]`, `new word[n]`) |
| `MakeArrayLiteral` | u16 Zahl | `[a, b, c]` |
| `MakeArrayLiteralParts` | u16 Zahl, u32 Maske | dasselbe mit frischen inneren Arrays: ein Bit je Element, das dem äußeren als Teil gehört |
| `ArrayLiteralPart` (189, Stufe 19) | u32 Platz, u16 Zahl | `Array, a, b, ... -> Array`: ein Stück eines langen Literals, siehe unten |
| `ArrayGet`, `ArraySet` | – | `Array, Index -> Wert`; `Array, Index, Wert -> Wert`. Auf einem Objekt `GetIndex`/`SetIndex` |
| `CheckElementWidth` (Stufe 3) | – | vor `ArraySet`: hat das Array Zahlen einer Breite, muss der Wert hineinpassen - für ein Array, dessen Typ der Compiler nicht kennt |
| `TypeArray` | u8 Element, u8 Rang, u16 Einheit | typisiert das Array oben oder prüft es, siehe unten |
| `TypeArrayOfParam` | u16 Text | dasselbe mit dem Typargument eines Typparameters (`new T[n]`, `T v[]`) oder mit der Einheit, die seine Elemente haben (`$=int=1/*`, Stufe 13) |
| `AddressOfLocal`, `AddressOfGlobal`, `AddressOfField`, `AddressOfIndex` | u16 Tiefe, u16 Slot / u16 Slot / u16 Name / – | `&x` |
| `AddressOfStatic` | u16 Klasse, u16 Feld | ein statisches Feld als `ref`-Argument: der Zeiger auf seinen Wert (ab Stufe 24) |
| `PtrRead`, `PtrWrite` | – | `*p`, `*p = x` |

**Lange Literale.** Ein Array-Literal mit bis zu 4096 Werten ist eine Instruktion (`MakeArrayLiteral`). Ein längeres legt zuerst das ganze Array an (`NewArray`) und füllt es in Stücken von
höchstens 1024 Werten (`ArrayLiteralPart`; Elemente ohne Besitzer gehören danach dem Array). Ein Stück aus Konstanten ist eine eigene Funktion: `CallProtoWithThis` mit dem Array als `this`,
darin `LoadThis`, die Konstanten, `ArrayLiteralPart`, `Return`. So zählen sie weder zu den 65536 Konstanten der umgebenden Funktion noch zu ihrem Code; nativ wird aus einem Stück Zahlen eine Tabelle.

**Grenzen.** Ein Operand mit 16 Bits fasst einen Sprung bis 65535 und einen Index bis 65535. Braucht eine Funktion mehr, ist das ein Fehler des Compilers (`E5000`, "This function is too long"; für den Code eines Skripts außerhalb der Klassen "The code of the script outside of its classes is too long"). forge teilt ihn nicht von selbst auf.

**`TypeArray`.** Das Bit `0x80` im Element heißt `frozen` (Stufe 26, [FROZEN_ARRAYS](FROZEN_ARRAYS.md)). `Element` ist die Art (1-4 `int` mit 8, 16, 32, 64 Bits, 5-8 `float` ebenso, 9 bool, 10 char, 11 `byte`, 12 `word`, 13 eine Klasse, 14 `any`, 15 `int[64]` in einem Programm, dessen `int` schmaler ist (Stufe 17; mit 64 Bits ist es die 4)), `0x40` dazu heißt `defined`; `Einheit` `0xFFFF` heißt keine. Ein Array hat seinen Elementtyp fürs Leben: eine Deklaration mit einem anderen ist die `ArgumentException` („An array of int cannot be stored where an array of int[8]
is declared.“). Bei Rang über 1 (Stufe 4) gilt das für die inneren Arrays dieser Tiefe. Für `List<T> l[]` (Stufe 12) steht der ganze Typ der Elemente im Text, mit `$k@Klasse` oder `$k@` für den Typparameter und einem leeren Typargument, wo keines bekannt ist: dort passt jedes. Ein Array vom Rang über 1 mit einem Typparameter (`T a[][]`) ist ein `TypeArray` vom Rang 1 mit dem Kopf `.` und dem Typargument seiner Elemente (`[$0@Box`).

Unterscheiden sich Array und Deklaration nur in `defined` (Rang 1, Stufe 5, [DEFINED_LITERALS](DEFINED_LITERALS.md) Abschnitt 7), wird ein defined-Array für eine Deklaration ohne `defined` **kopiert** - die Kopie liegt oben -, und ein Array ohne `defined` für eine Deklaration mit `defined` ist die `ArgumentException`. Nur ein Array, das niemand hält, ändert sich an Ort und Stelle.
Über dem Rang (untere 4 Bits) steht die Art der Stelle: `0x10` ein Parameter oder ein `return`; `0x20` die Stelle behält ein defined-Array (ein Parameter, der nachweislich nur gelesen wird, eine Methodenreferenz, der Empfänger einer Methode aus `class extends T[]`); `0x40` ein Literal, das nach seinen Werten typisiert wird. `Element` 14 (`any a[]`) typisiert nichts und wirft bei einem
typisierten Array.

### Typtests

| Opcode | Operanden | Wirkung |
|---|---|---|
| `IsOfType` | u16 Typ | `x is of Typ`. `lambda\x01<n>\x01<Text von CheckLambdaTypes>` (Stufe 3) prüft ein Lambda, `$k@Klasse` und `$k@` (Stufe 10) den Typ, für den ein Typparameter steht, `=Text` einen Text, der schon eingesetzt ist (Code aus `class extends IFoo<T>`) |
| `TypeParamIsOf` | u16 Typparameter, u16 Typ | `T is of Typ` |
| `IsInUnit` | u16 Einheit | `x is in Einheit` |
| `IsFrom` | u8 Frage | `Wert, Besitzer -> bool`: 0 `is from`, 1 `is under`, 2 `is local`, 3 `is global`, 4 `is alive`, 5 `is temporary` (Stufe 6). Ab 2 ist der Besitzer ein `undefined` und zählt nicht |

### Ausnahmen

| Opcode | Operanden | Wirkung |
|---|---|---|
| `RegisterHandler`, `UnregisterHandler` | u16 Handler / – | Anfang und Ende eines `try` |
| `Throw` | – | wirft; nach einem `resume` geht es dahinter weiter (auf dem Stapel liegt `undefined`) |
| `Resume` (187) | – | `Ausnahme -> undefined`: `e.resume()` (Stufe 18) |
| `ResumeAt` (188) | u16 von, u16 bis, u8 Art, u8 Operanden, u16 Index, u16 Slot | kein Befehl, sondern eine Tabelle hinter dem Code einer Funktion, die nie läuft: [die Stellen für `resume`](#die-stellen-für-resume). Nur in Programmen mit `x.resume()` oder `x.CanResume`, wo `x` eine Ausnahme sein kann (Stufe 18) |
| `ResumeException`, `ResumePlace` (186) | wie früher | aus Dateien vor Stufe 18, als `resume` einen Wert hatte. `e.resume(undefined)` läuft wie `Resume`, ein anderer Wert ist eine `ResumeException` mit der Bitte, das Programm neu zu bauen; die Tabelle wird nicht gelesen |
| `ClearPendingResume` | – | `Ausnahme ->`: Ende eines `catch`, die Wurfstelle wird abgebaut |
| `EnterFinallyNormal`, `PushJump`, `EndFinally` | – / u16 Adresse / – | siehe „finally“ |
| `FinallyHold` | u8 | 0 am Anfang eines `finally`, 1 am Ende, siehe dort |

### Threads und Sandbox der Zeit

| Opcode | Operanden | Wirkung |
|---|---|---|
| `Fire` | u16 Funktion, u16 Globals, u8 `taking`, u8 Flags, u8 `handover` | startet einen Thread mit den Werten vom Stack. Flags: 1 mit `with`, 2 `dedicated`, darüber die Zahl der `with`-Werte |
| `Sync` | u8 | bits: 1 `try`, 2 `flat` (`sync x` is 0) |
| `SyncGlobals` | – | `sync globals`; legt die Zahl der erledigten Aufträge hin |
| `SectionEnter`, `SectionExit` | – | `sync global { }` |
| `PostGlobal` | u8 Flags, u8 `with` | `fire global`: Argumente und Lambda vom Stack. Die unteren 6 Bits sind die Zahl der Argumente; `0x80` mit `on`, `0x40` `await on` |
| `CancelPush`, `CancelPop` | u8 Zahl / – | `until`: ab hier brechen die Werte vom Stack ein Warten ab; `0x80`: für den Thread, der gleich startet |
| `Leave`, `Terminate` | – | `leave`; `terminate code` |
| `RegisterThreadsCatch` | u16 Funktion, u8 mit Typ, u16 Typ (nur mit 1) | `catch threads` |
| `RegisterTerminateCatch` | u16 Funktion | `catch terminate` |
| `Process`, `TryProcess` | – | ein Aktor bearbeitet eine Nachricht; mit `try` nur, wenn eine da ist |
| `SetAutoSync` | u8 | `#globaljobs`: 0 `sync`, 1 `safepoints`, 2 `sleep` |
| `SetTimeout`, `SetEndWait` | – | `#timeout`; wie lange das Ende auf Threads wartet |

### Probes

| Opcode | Operanden | Wirkung |
|---|---|---|
| `Probe` | u16 Name, u8 Flags | `Objekt, Handler -> Nummer`: 1 `changing`, 2 alle Mitglieder |
| `SilenceMember` | u16 Name, u8 alle | `silence obj.name` |
| `SilenceValue` | – | `silence x`: eine Nummer oder ein Objekt |

## 3. Scopes

Jeder Block hat einen echten Scope, keinen Bereich in einem flachen Rahmen: ein Scope **besitzt** Objekte (SPEC 2), und sein Ende zerstört sie. `EnterScope` und `ExitScope` stehen darum immer paarweise, und ein Sprung aus Blöcken heraus schließt vorher jeden dazwischen. Ein leerer Block bekommt keinen. Eine VM darf einen Block billiger ausführen, solange niemand einen Unterschied sieht ([VM_C.md](VM_C.md#blöcke-ohne-eigenen-scope)).

Neben dem, was dem Scope gehört, hat er eine Liste der **Temporären** der laufenden Anweisung: ein neues Objekt steht dort, bis es jemand übernimmt (`ClaimTo...`) oder `ReleaseTemps` es zerstört.

Ein Scope wird wiederverwendet, wenn nichts mehr auf ihn zeigt: kein Zeiger auf einen Slot, keine eingefrorene Wurfstelle.

## 4. Die Anker-Regel (SPEC 3.2)

Verlangt ein Operand mit `:` oder `!` ohne Ziel die Einheit oder Art des anderen, ist der andere der **Anker**. Der Compiler weiß, welcher Operand der Anker ist, oft aber nicht, welche Einheit er trägt: das liest `CoerceUnitDynamic` zur Laufzeit ab. Ist es bekannt, steht `CoerceUnit` da.

* **Erst die Art, dann die Einheit.** Sonst ginge beim Übergang von `int` zu `float` die Nachkommastelle verloren (`500m` würde `1km` statt `0.5km`).
* Verlangen es beide, fällt die Einheit auf `unitless`; die Art bleibt, `int` und `float` rechnen ohnehin als `float`.
* Operanden werden immer von links nach rechts ausgewertet, auch wenn der Anker rechts steht (`Swap`).

## 5. Aufrufe

Auf dem Stack liegt erst, was gerufen wird, dann die Argumente in ihrer Reihenfolge. Der Aufruf legt einen Scope an, dessen Eltern der **globale** Scope ist; die Argumente sind seine ersten Slots, eingefangene Werte eines Lambdas die nächsten. Fehlende Argumente füllen die Standardwerte (je einer eine Funktion ohne Parameter, mit `this`).

* **Lambdas** brauchen keine Verweise auf äußere Variablen: sie halten Kopien (SPEC 4.2.1). Jeder Rumpf wird einmal übersetzt; das `on`-Ziel wird im umgebenden Code ausgewertet.
* **`Return`** verlässt alle Scopes des Aufrufs, den innersten zuerst. Ein zurückgegebenes Objekt, das einem davon gehört, geht vorher an die Temporären des Aufrufers.
* **Bewohner des Stacks**: ein `foreach` hält seinen Enumerator auf dem Stack, ein `finally` seinen Abschluss. Ein `return` oder ein Sprung darin räumt sie weg (`Swap`, `Pop`), sonst verschöben sie die Operanden des Aufrufers.
* **Welche Überladung** ein Aufruf trifft, wertet die Laufzeit nach den Werten (SPEC 5.4.3), wenn der Typprüfer es nicht bewiesen hat; siehe [Überladungs-Deskriptoren](#überladungs-deskriptoren).

## 6. Klassen

* **Konstruktor.** Jede Klasse hat einen, auch ohne geschriebenen: erst `ConstructBase`, dann die Initialisierer der Felder, dann der Rumpf. Ein Feld ohne Initialisierer bekommt keinen Code, außer etwas könnte es vorher geschrieben haben.
* **`base.M()`** nennt die Basisklasse der Klasse, in der der Code **steht**, nicht die des Objekts: bei `C : B : A` ist `base` in `B` immer `A`.
* **Properties** sind Methoden `get_Name` und `set_Name(value)`; `GetField` und `SetField` suchen erst das Feld, dann sie. Eine Property ohne Rumpf hat ein Feld `_AutoName`.
* **Operatoren** sind Methoden `operator+`, `operator==` ...; `[]` sind `GetIndex` und `SetIndex`. Ob ein Array oder ein Objekt dasteht, entscheidet der Befehl zur Laufzeit.
* **`foreach`** ruft `GetEnumerator()`, `MoveNext()` und `GetCurrent()` nach Namen.
* **Interfaces** haben keine Methodentabellen; ein Programm trägt nur, welche Klasse welche nennt (für `is of`, `catch`, Typargumente).

**Der Text eines deklarierten Typs** (`GuardTopType`, `GuardLocalType`, ein Feld mit einer Klasse, eine Überladung `g:...`): der Name für Meldungen, `\x01`, bei einem Typparameter `@k@Klasse` (`@k@` des Aufrufs) und `\x03`, dann die Alternativen (`|`) aus Bedingungen (`&`; `in:` vor einer Einheit), dahinter `\x05` und die Typargumente (`\x06` dazwischen). Marken davor: `\x04`
`defined`, `\x0e` `undefined T` (Stufe 10: `undefined` passt immer), `\x0f` das Ergebnis eines Natives (Stufe 15: der Name ist der des Natives, die Meldung "The result of '__x' is a string, not Int."), `\x06` allein: ein Feld `defined Dog`, das vor seinem Objekt gelesen werden kann (Stufe 15:
`undefined` wirft, der Name ist die ganze Meldung), `\x10` und eine Zahl allein: der Zeiger, den `&x` gerade gemacht hat, bekommt den Typ seiner Variablen (Stufe 15; Art + 1 in den Bits 0-2, Breite 3-5, ohne Vorzeichen 6, ohne Einheit 7, `defined` 8);
statt der Zahl `=` und ein Typtext (Klasse, Enum, Lambda) oder `[Code,Rang,Text` wie bei `TypeArray`, oder `T`, der Typ als Typargument (wie bei `SetTypeArgs`), `\x11` und ein Typtext, dessen `@0@` dieses Typargument ist. Hinter `AddressOfField` sagt die Marke (`\x10` und `0`), dass es ein `&` ist und kein `ref`: `PtrWrite` ist dann die Zuweisung an das Feld,
`\x05` das Ergebnis einer Rechnung mit `T` (Stufe 8: ein `int` aus schmaleren Zahlen bleibt einer).

**Der Text eines Typarguments** (`SetTypeArgs`, `is of`, Parameter, Felder): `int[16]`, `byte`, `float[32]`, mit Einheit `int[16]:m` (Stufe 7), `int[64]` in einem Programm, dessen `int` schmaler ist (Stufe 17); Arrays `int[8][]`, `float:m[]` (Stufe 9); `!int` für `defined int`, `int![]` für `defined int[]`, `?$0@Box` für `undefined T` (Stufe 10); `$k@Klasse` und `$k@` für einen Typparameter; `[$0@Box` für `T[]`, ein `[` je Rang (`List<[$0@Box>`, `[[$0@`; `defined T[]` ist `![$0@Box`; Stufe 12): die Laufzeit macht daraus, wenn `T` bekannt ist, den Text des Arrays (`Dog[]`, `int![]`), sonst ist das Typargument nicht bekannt. `$=int=1` (Stufe 13, nur in `SetTypeArgs`, auch `$=float[32]=…`, in `List<…>` und hinter `!`) ist eine Zahl mit der Einheit, die ein Argument beim Aufruf hat: hinter dem zweiten `=` stehen die Plätze (`;` dazwischen), der erste mit einem Wert entscheidet, ohne Wert hat die Zahl keine Einheit. `[$=int=1/*` ist ein Array mit der Einheit seiner Elemente (`int:cm[]`); im Text von `TypeArrayOfParam` ist Platz 1 das Array selbst. Ein Platz ist der Abstand des Arguments vom Ende des Stacks (1 = das letzte) und der Weg hinein: `/*` ein Element eines Arrays, `/0:List` das Typargument 0 des Objekts als diese Klasse (`$=int=2;1/0:List`). Ein Lambda-Typ mit Typparametern ist `lambda/<n>/<Typen><$0@Box>` (Stufe 12): im Text der Typen steht an jeder Stelle, die einen Typparameter nennt, ein Platz (`\x01p` ein Parameter, `\x01&` ein `ref`-Parameter, `\x01r` das Ergebnis), dahinter in `<...>` je Platz das Typargument. Die Laufzeit setzt ein (`lamTemplateFill`) und hat den Text, den der Compiler für `undefined lambda<Dog>` schreibt, oder `lambda/<n>`.

## 7. Was keine eigenen Befehle hat

`with`, `switch`, `readonly`, Enum-Mitglieder (Konstanten), `class extends` (die Mitglieder wandern vor dem Übersetzen in die Klasse; `class extends IFoo<T>` in jede Klasse, die das Interface nennt), Bedingungen `where`, soweit der Typprüfer sie beweist, `unsafe` und `sync global { }` (`SectionEnter`, `try`, `finally`, `SectionExit`).

**Methoden auf Basistypen** (`class extends string`) stehen in Sammelklassen `$string`, `$array`, `$int` ...; `$array` hat den Typparameter `T`, den Elementtyp des Arrays. Ein Aufruf auf einem Array sucht erst dort, dann die eingebauten Methoden.

**Fusionierte Befehle** (`StoreLocalPop`, `JumpIfNotLt`, `ArithLocalConstPop` ...) macht der Compiler beim Ausgeben aus häufigen Folgen, nur wenn kein Sprung zwischen die Teile führt. Sie tun immer dasselbe wie die Folge, auch bei Einheiten, Operatoren und Fehlern.

## 8. Ausnahmen

`RegisterHandler` merkt sich Aufruf, Scope und Höhe des Stacks. `Throw` sucht von innen nach außen den ersten Handler, dessen `catch`-Typ passt; `finally`-Blöcke unterwegs laufen. Ein `try`, das nur `catch` für andere Typen hat, wird übersprungen: es bleibt mit seiner Wurfstelle stehen, bis der passende `catch` endet.

**Der Wurf friert die Wurfstelle ein**, statt sie abzubauen: `resume` kann dort weitermachen. Der `catch` läuft auf der Höhe des Stacks, die der `try` hatte; was darüber lag, wird aufgehoben. `e.resume()` verlässt den `catch`, stellt die Wurfstelle samt Stack wieder her, meldet den Handler neu an (die Stelle ist wieder im `try`) und geht hinter der Operation weiter, die geworfen hat. Endet der
`catch` anders (Ende des Blocks, `return`, `break`), baut `ClearPendingResume` die Wurfstelle ab und zerstört, was ihren Scopes gehört.

<a id="wichtige-falle"></a>

**`catch ausdruck`** (SPEC 7.7) braucht keinen eigenen Befehl: `RegisterHandler h`, der Ausdruck, `UnregisterHandler`, `Jump ende`; ab `h`: `LoadLocal 0 0`, `ClearPendingResume`, `ExitScope`, `LoadConst undefined`. Am `LoadConst` hinter dem `ExitScope` erkennen die VM und der
native Weg die Form (bei einem `try` steht dort ein Sprung oder `UnregisterHandler`). Sie steht mitten in einer Anweisung: was vor dem `catch` schon auf dem Stack lag, bleibt, und beim Landen sterben die Temporären, die der Ausdruck gemacht hat. Ein
Literal, eine lokale Variable, `this` oder ein Lambda bekommt keinen Handler. Als Anweisung wird `catch x = F()` ein gewöhnlicher `try` mit leerem `catch`.

**Eigentum der Exception.** Ohne Vorkehrung gehörte das Objekt noch dem Scope, der es wirft, und stürbe mit ihm. Darum:

* Der Wurf nimmt es seinem Besitzer (`excTravel`): solange es reist, gehört es niemandem.
* Der `catch`-Block bekommt es (`excCatch`): es gehört seinem Scope und stirbt mit ihm, **nach** den Scopes der Wurfstelle.
* `throw e` im Handler schickt es weiter; `return e`, `take e` und eine Zuweisung an eine Variable eines äußeren Blocks geben es weiter wie jedes Objekt.
* **Nicht gefangen**: das Hauptprogramm meldet es, gibt es dem globalen Scope und baut dann ab wie an jedem Ende; Destruktoren und `finally` laufen, der Exitcode ist 1. Eine weitere Ausnahme beim Abbau wird verworfen (im Debug-Modus mit einer Zeile), der Abbau geht weiter.
* **In einem Thread oder einem Auftrag** (`fire global`): der Thread baut erst fertig ab, dann reist die Ausnahme zum Hauptprogramm und läuft in dessen `catch threads` wie in einem `catch`. Ohne passenden Handler endet das Programm wie bei einer eigenen. Was am Ende noch wartet, wird gemeldet.
* **In einem Callback, auf den niemand wartet**, wird sie gemeldet und zerstört. Ruft ein Native zurück, wirft der Aufruf des Natives sie weiter, sobald es zurückkehrt; bis dahin laufen keine weiteren Callbacks dieses Natives (SPEC 8.1.4).

### `finally`

Einen `finally`-Block gibt es einmal. Jeder Weg hinein legt einen **Abschluss** auf den Stack (Nutzlast, Art), `EndFinally` wertet ihn aus:

| Art | Weg hinein | `EndFinally` |
|---|---|---|
| 0 normal | `try` oder `catch` lief durch (`EnterFinallyNormal`) | weiter |
| 1 Ausnahme | kein passender `catch`, oder eine Ausnahme aus dem `catch` | wirft weiter |
| 2 `return` | `Return` findet einen offenen `finally` in diesem Aufruf | kehrt zurück oder geht in den nächsten |
| 3 Sprung | `break`, `continue` (`PushJump`) | springt: hinter dem `try` steht dafür ein Stück Code, das außerhalb weitermacht |
| 4 `leave`, `terminate` | der Abbau | der Abbau geht weiter |

* Der Rückgabewert liegt schon auf dem Stack: ändert das `finally` die Variable, ändert es ihn nicht mehr.
* **`FinallyHold`**: verlässt ein eigenes `throw` oder `return` das `finally`, fiele der alte Abschluss weg und sein Objekt bliebe liegen. `FinallyHold 0` gibt ein Objekt ohne Besitzer deshalb dem Scope des Blocks, `FinallyHold 1` nimmt es am normalen Ende zurück.
* `break` und `continue` **aus** einem `finally` heraus lehnt der Resolver ab (E4027, E4029).

### Die Stellen für `resume`

Was eine Stelle hat, wenn ihre Operation geworfen hat und fortgesetzt wurde, sagt SPEC 7.5. Im Code steht davon nichts: wo nichts geworfen wird, läuft kein Befehl mehr. Die Stellen stehen als
Tabelle **hinter** dem Code des Chunks, in Einträgen von der Form eines Befehls `ResumeAt`; der letzte (Art 255) sagt im Index, wie viele es sind.

* **von, bis**: die Operationen, die an einer Adresse in (von, bis] enden. Es gilt der erste Eintrag, der passt.
* **Index**: die Konstante, die die Stelle bekommt; 65534: `undefined`; 65535: kein Wert.
* **Art 5, Anweisung** (Stufe 22): ein Fehler der Laufzeit verlässt seine ganze Anweisung. Auf dem Stapel bleiben die **Operanden**, die unter ihr liegen (die der Schleifen und `finally`-Blöcke um sie herum, gezählt ab dem Frame; ein
  `catch`-Block hat einen eigenen), die Konstante kommt darauf, und es geht an der Adresse **Slot** weiter. Dort liegen dieselben Scopes wie am Anfang der Anweisung. Ein Teil, der sich selbst wieder abmelden muss (`catch Ausdruck`,
  `await ... until`, `dedicated`), hat eine eigene Stelle: ein Stück Code dahinter meldet ihn ab und springt hinter die Anweisung.
* **Art 0, Wert**: ein `throw` als Ausdruck, ein Element eines `foreach`, die Prüfung eines Parameters: die **Operanden** gehen vom Stapel (254: `ForeachItem`, die Schleife macht mit dem nächsten Element weiter), die Konstante
  tritt an ihre Stelle.
* **Art 1, Variable**: die Prüfung eines Parameters; die lokale Variable **Slot** bekommt die Konstante.
* **Art 2, dahinter**: nur in Dateien der Stufen 18 bis 21: eine Prüfung einer Zuweisung oder ihr Speichern, es ging an der Adresse **Slot** weiter. Die VM führt sie noch aus, `forge` übersetzt sie nicht mehr in C.
* **Art 3, noch einmal**: die Stelle braucht einen Wert, und ihr Typ hat keinen. Dieselbe Ausnahme wird dort noch einmal geworfen; diese kann nicht fortgesetzt werden.
* **Art 4, Setter**: die Prüfungen der Parameter eines Setters oder von `operator[](i, v)`. Der Setter läuft nicht, sein Aufruf endet, und es gilt die Stelle der Anweisung, die ihn aufgerufen hat.

Eine Operation ohne Eintrag macht hinter sich weiter. Die VM sucht die Stelle nur, wenn eine Ausnahme fortgesetzt wurde (`vmResumedPlace`): der Wurf kommt mit dem Zustand `UW_RESUMED` zurück, den die Abfrage
hinter der Operation ohnehin sieht. Der Generator schreibt dafür ein Stück Code ans Ende der Funktion, zu dem dieselbe Abfrage springt, eines je Anweisung (`native/forge/gen/resumed.c`).

## 9. Sichere Punkte

`leave`, `terminate`, Ausnahmen von Threads und Aufträge für das Hauptprogramm wirken nur an **sicheren Punkten**: dem Rücksprung einer Schleife, dem Anfang eines Aufrufs, nach einem Native und beim Warten. Eine Marke sagt, ob etwas ansteht, ein Vergleich je Punkt.

Aufträge (`fire global`, Sektionen, Callbacks anderer Threads) laufen am Rücksprung einer Schleife (`safepoints`) und beim Warten (`safepoints`, `sleep`), sonst nur bei `sync globals`; nie in Destruktoren, in Aufträgen und in den Handlern von `catch threads` und `catch terminate`. Regeln: [THREADING_DESIGN.md](THREADING_DESIGN.md).

## 10. Reflection, Selektoren, Probes

* **Metadaten** (`meta` einer Klasse in der Datei: Namen, Typen, Zugriff, Einheiten, Attribute der Mitglieder) schreibt der Compiler nur, wenn das Programm die Reflection benutzt.
* **Der Aufrufer** eines Zugriffs auf ein privates Mitglied ist der Code, der die Reflection ruft, nicht die Klassen `Reflect`, `Type`, `Member` und `Selector` dazwischen.
* **Ein Selektor** (`lambda field<T>` ...) ist ein Lambda, dessen Rumpf nur eine Kette von Mitgliedern liest; seine Funktion trägt den Pfad (`selectorPath`), und ein Parameter mit Selektor-Typ macht am Anfang der Methode daraus ein Objekt `Selector`.
* **Ein Objekt mit Probe** trägt eine Marke: sein Schreiben geht den langsamen Weg über die Handler - `changing` (ein `false` verhindert es), schreiben, `changed`, wenn sich der Wert geändert hat. Lesen kostet nichts. Ein Handler ruft sich für dasselbe Mitglied nicht selbst.

## 11. Zeilen und Namen

Die Zeilentabelle hat einen Eintrag, wo sich Quelle oder Zeile ändern; der Eintrag vor einer Adresse gilt. Das Weiterzählen, der Rücksprung und das Ende einer Schleife gehören zur Zeile der Schleife, nicht zur letzten Zeile ihres Rumpfs - sonst hielte ein Haltepunkt dort noch einmal an. Die Namen nennen Parameter mit Tiefe und Slot, andere Variablen mit der Adresse des Befehls, der sie anlegt.

<a id="48-das-dateiformat-fbc"></a>

## Das Dateiformat `.fbc`

Ein übersetztes Programm als Bytes. forge schreibt es (`native/forge/programfile.c`) und liest es (`programread.c`), die VM liest es (`native/vm/vm_load.c`). Ein gepacktes Programm trägt es hinter der VM, ein Plugin für die VM hinter seinem Kopf (`.fireplugin`, `FIREPLG2`). Kommentare im Code nennen diesen Abschnitt „section 48“.

`forge bytecode a.fire b.fire -o x.fbc` schreibt eine Datei; `forge dump x.fbc` (oder `forge dump a.fire b.fire`) gibt ein Programm als Text aus, eine Sache pro Zeile, zum Vergleichen gemacht.

**Regeln.**

* Schlichte Daten, Little Endian.
* **Dieselben Quellen, dieselben Bytes.** Alles steht in der Reihenfolge, in der der Compiler es gemacht hat (Tabellen in der Reihenfolge ihrer
  Einträge); nichts hängt am Lauf, der die Datei geschrieben hat.
* **Was das Programm doppelt hält, steht einmal da.** Eine Funktion oder ein Chunk, auf den zwei Stellen zeigen, und eine Klasse unter zwei Namen
  werden beim ersten Vorkommen geschrieben und danach über ihre Nummer genannt; die Basisklasse ist ein Verweis in die Klassentabelle. Das gelesene
  Programm hat die Gestalt des geschriebenen. Eine Funktion, die sich selbst enthält, gibt es nicht (der Schreiber lehnt sie ab).
* Nicht in der Datei: was nur beim Übersetzen gebraucht wird (Module, Symbol des Programms) und alles, was die VM beim Laufen anlegt (Caches).
* Eine Datei einer anderen Formatversion wird abgelehnt, ebenso jede beschädigte, mit einer Meldung und nie mit einem Absturz.
* Eine Datei, die eine höhere [Feature-Stufe](#formatversion-und-feature-stufe) braucht, als der Leser kennt, oder ein Flag-Bit setzt, das er nicht
  kennt, wird sofort beim Laden abgelehnt, mit dem, was zu tun ist - nie erst mitten im Lesen oder beim Ausführen.

**Bausteine.**

| Baustein | Bytes |
|---|---|
| `u8` | ein Byte |
| `uint` | vorzeichenlos, LEB128 (7 Bit je Byte, das höchste Bit: es folgt noch eines) |
| `int` | mit Vorzeichen, Zickzack (`(v << 1) ^ (v >> 63)`), dann wie `uint` |
| `f64` | 8 Bytes, IEEE 754 |
| `bytes` | `uint` Länge, dann die Bytes |
| `str` | `uint`: 0 = kein Name (`null`), sonst Index + 1 in die Tabelle der Namen |
| `list<X>` | `uint` Anzahl, dann die Einträge |
| `opt list<X>` | `uint`: 0 = keine Liste, sonst Anzahl + 1, dann die Einträge |
| `unit` | `uint`: 0 = keine, sonst Index + 1 in die Tabelle der Einheiten |
| `enum` | `uint`: 0 = keins, sonst Index + 1 in die Tabelle der Enums |
| `flags` | `u8`, Bit 0 zuerst in der genannten Reihenfolge |

**Aufbau.**

```
Datei     := 'F' 'B' 'C' 0x1A   version:u8 (= 2)   flags:u8 (Bit 0: mit Zeilentabellen, Bit 1: mit Quellen, Bit 2: Stack-Traces, Bit 3: Module,
                                                    Bit 4: Sandbox-Kategorien der Package-Natives, Bit 5: Varianzen, Bit 6: Breite von Arrays)
             level:u16 (Little Endian: die Feature-Stufe, die das Programm braucht)
             Namen Einheiten Enums Programm
Namen     := list< bytes (UTF-8) >
Einheiten := list< Einheit >
Einheit   := dims:list< symbol:str exponent:int >  scale:f64  symbol:str  offset:f64  converter:str  unitlessConverter:str
Enums     := list< name:str flags:u8 (1 = Flag-Enum)  list< name:str value:int > >

Programm  := mode:u8 (0 Debug, 1 Release, 2 Performance)  floatWidth:u8  intWidth:u8  wordWidth:u8  [ arrayWidth:u8 ]  firstUserSource:int
                                                 -- arrayWidth nur mit Bit 6: 32 oder 64, die Bits einer Länge, wenn es mehr sind als die von `int` (`#arraywidth`)
             nativeImports:list<str>
             packageNatives:opt list<str>   packageNativeLibraries:opt list<str>   graphicsNatives:opt list<str>
             [ packageNativeCapabilities:opt list<str> ]   -- nur mit Bit 4: die Kategorie der Sandbox je Package-Native (SANDBOX.md)
             customUnits:list< name:str symbol:str prefixed:u8 dims scale:f64 offset:f64 converter:str unitlessConverter:str >
             enumDecls:list< name:str flags:u8 list< name:str value:int > >
             resources:list< name:str data:bytes >
             externs:list< name:str Extern >
             classes:list< Klasse >                         -- jedes Klassenobjekt einmal
             classNames:list< name:str klasse:uint >        -- die Tabelle des Programms: Name -> Index in classes
             topLevel:Chunk
             [ sources:list< file:str hash:str > ]          -- nur mit Bit 1 der flags der Datei
             [ stackTrace:u8  traceFiles:list<str> ]        -- nur mit Bit 2 (docs/spec/STACKTRACE.md)
             [ modules:list< module:str interface:str > ]   -- nur mit Bit 3: die Schnittstellen der Library-Module (nach Namen geordnet),
                                                            -- wogegen die VM ein fire-Plugin prüft (VM_C.md "Plugins")
             [ variances:list< interface:str variance:str > ]  -- nur mit Bit 5: die Interfaces mit deklarierter Varianz oder Basis-Interfaces
                                                            -- (TYPING 3.2), je Typparameter ein Zeichen: '=' keine, '+' `out T`, '-' `in T`
                                                            -- (`interface IEnumerable<out T>`: "IEnumerable" "+"); bei Basis-Interfaces folgen
                                                            -- '\x05' und deren Texte mit `$k` für den k-ten Typparameter, getrennt durch '\x06'
                                                            -- (`interface IReadOnlyList<out T> : IEnumerable<T>`: "+\x05IEnumerable<$0>");
                                                            -- die Typrelation der VM folgt ihnen

Klasse    := name:str  base:uint (0 = keine, sonst Index + 1 in classes)
             flags (actor, frozen, reflectionHelper, keep, notSerializable, noCopy)
             meta:u8 (0 = keine) [ members:list< Member >  baseNames:list<str>  Attribute  declaredInterfaces:list<str> ]
             interfaces:list<str>  baseTypeArgs:opt list<str>  keptMembers:opt list<str>
                                                            -- ein Interface mit Typargumenten: "IEnumerable\x05$0", die Texte durch \x06 getrennt
                                                            -- (`$k` der k-te Typparameter der Klasse, verschachtelt "KeyValuePair<$0,$1>")
             fields:list< name:str init:Funktion >
             fieldInfo:list< name:str  requiredUnit:str requiredKind:u8 requiredType:str requiredArray:uint requiredArrayType:str arrayOfParam:str
                             flags (derivedDefined, static)  access:u8 (0 public, 1 private, 2 protected)  typeText:str
                             attrs:u8 (0 = keine) [ Attribute ] >
             staticValues:list< name:str Konstante >
             staticFields:list< name:str init:Funktion >
             readonlyStatics:opt list<str>
             methods:list< name:str list< Funktion > >
             constructors:list< arity:int Funktion >   extraConstructors:list< Funktion >   destructor:Funktion
             thisReads:opt list< name:str list<str> >
Member    := name:str kind:str typeName:str access:str  flags (static, readonly, canRead, canWrite)  unit:str
             paramNames:list<str> paramTypes:list<str> Attribute
Attribute := list< name:str argTexts:list<str> argsJson:str >

Funktion  := uint: 0 = keine; 1 = hier steht sie (und bekommt die nächste Nummer, ab 0); n >= 2 = die Funktion mit der Nummer n - 2
             [ Chunk  paramCount:int  paramDefaults:list< Funktion >  access:u8 (0 = keiner, sonst 1 + wie oben)  flags (static, readsOnly)
               refMask:uint captureCopyMask:uint captureMovedMask:uint
               selectorPath:opt list<str>  paramTypes:opt list<str>  fieldGetterOf:str  paramNames:opt list<str>  typeParamCount:int
               specializations:opt list< Funktion >  specOwner:str  specArgs:opt list<str>  specDefinedMask:int
               specParamKinds:uint (0 = keine, sonst Länge + 1) und die Bytes ]
Chunk     := uint: 1 = hier steht er (nächste Nummer); n >= 2 = der Chunk mit der Nummer n - 2
             [ code:bytes  constants:list< Konstante >  units:list< unit >  functions:list< Funktion >
               receiverTypeArgs:opt list< offset:int text:str >
               handlers:list< catches:list< type:str addr:int >  finally:int (0 = keins, sonst Adresse + 1) >
               lines:list< offset:int source:int line:int >            -- nur mit Bit 0 der flags der Datei
               names:list< depth:int slot:int name:str > ]             -- Namen von Variablen; depth -1: der Name, den ein DeclareLocal an dieser Adresse anlegt

Konstante := tag:u8, dann
             0 undefined   unit
             1 bool        u8
             2 int         value:int  width:u8 (8, 16, 32, 64)  wide:u8 (0, 32, 64)  unit  enum
             3 float       f64  width:u8  unit
             4 char        uint (eine UTF-16-Einheit)
             5 string      uint Anzahl, dann so viele UTF-16-Einheiten zu je 2 Bytes
             6 word        8 Bytes

Extern    := libName:str  paramTypes:list< Typ >  returnType:Typ  inlineC:str  paramNames:opt list<str>  inlineSource:int  inlineLine:int  displayName:str
Typ       := u8 (0 = keiner) [ baseName:str  bitWidth:int (0 = keine, sonst Breite + 1)  pointerDepth:int
               lambda:u8 (0 = keine) [ returnTypeName:str paramTypeNames:list<str> isSelector:u8 selectorKind:str isExpression:u8 ]
               namespaces:opt list<str>  unit:str  arrayRank:int  typeArgCount:int  typeArgs:opt list< Typ >  flags (1 unsigned, 2 defined, 4 undefined davor - Stufe 10) ]
```

Die Namen stehen als UTF-8 in einer Tabelle (ein Name, der kein gültiger Unicode-Text ist, wird nicht geschrieben); nur der Text einer
String-Konstanten steht als UTF-16, genau so, wie die Laufzeit einen String hält. Die Tags der Konstanten 0 bis 5 sind die Arten der C-ABI der
Packages (`fire_pkg_abi.h`).

### Überladungs-Deskriptoren

(`paramTypes` einer Funktion; SPEC 5.4.3, [ARRAY_OVERLOADS](ARRAY_OVERLOADS.md)). Je Parameter ein Text: die *Art*
(`k:int`, `k:float`, `k:bool`, `k:char`, `k:string`, `k:word`, `k:lambda`, `k:array`, `k:class`, `c:<Klasse>`, `i:<Schnittstelle>`,
`e:<Enum>`, `g:<Typ eines Typparameters>`, leer: nimmt jeden Wert). Bei einem Parameter (Stufe 4),
dessen Art nicht alles sagt, folgt hinter `\x07` die **Signatur** und, wo die Laufzeit danach prüfen kann, hinter `\x08` die **Probe**:
`Art\x07Signatur[\x08Probe]`. Die Signatur ist der volle Typ, an dem sich zwei Überladungen unterscheiden (`int[]`, `string[][]`, `byte[]`,
`List<string>`, `Dictionary<string,List<int>>`, `(int lambda<int>)`, `float:m`, `generic List`; ein Typparameter ist `$`); eine Methode und die,
die sie überschreibt, tragen denselben Text. Die Probe ist ein Buchstabe und sein Text:

| Probe | Bedeutung |
|---|---|
| `A<Typ>` | ein Array genau dieses Typs, wie `x is of <Typ>` es von einem typisierten Array oder Puffer sagt (`Aint[]`, `Abyte[]`, `AGeo.Dog[][]`) |
| `G` | ein Array eines Typparameters (`T a[]`): jedes Array, hinter jedem typisierten |
| `N` | `generic X`: ein Objekt von X mit beliebigen Typargumenten, hinter jedem `X<...>` |
| `D<spec>` | ein Objekt, dessen Typargumente passen (der Text des deklarierten Typs wie bei `GuardTopType`); `P<spec>`: mit einem Typparameter darin, hinter jedem `X<...>` |
| `L<n>` | ein Lambda-Typ: ein Lambda mit n Parametern; `L<n>\|<Typen>`: dazu der Text von `CheckLambdaTypes` mit Ergebnis (unten) - ein Lambda, das seine Typen trägt, wird nach ihnen gewertet (passt nicht: keine Überladung; passt: genau; ein Lambda ohne Typen: nach der Parameterzahl) |
| `X` | `any a[]`: ein Array ohne Elementtyp, kein anderes - ein typisiertes Array oder ein Puffer passt nicht |
| `U<Text>` | eine Zahl mit deklarierter Einheit (der Text von `CheckUnit`) |

Ein typisiertes Array vom Rang 1 trägt auch die Einheit seiner Zahlen, die Typargumente seiner Objekte und den Lambda-Typ seiner Lambdas; die Probe `A<Typ>` nennt sie (`Afloat:m[]`,
`AList<int>[]`, `A(int lambda<int>)[]`, `Aclass[]`, `Ageneric List[]`), ab Stufe 9 auch bei einem Array von Arrays. Ohne Probe bleibt ein Array von Zahlen mit Einheit vom Rang über 1 oder der Einheit
`: any` und ein `any a[][]`: es nimmt jedes Array. Die Wertung (VM `vmScoreFull`, nativer Code `OverloadScoreExpr`, beide mit den Funktionen
`ov...` aus `native/runtime/fire_rt.h`) steht in SPEC 5.4.3; ein Array ohne Elementtyp passt nur auf `any[]` (Probe `X`), immer (sonst die
`ArgumentException`, die den Cast verlangt), zwei Lambda-Typen gleicher Parameterzahl kann ein Lambda ohne Typen aus `any` nicht wählen
(ebenso eine `ArgumentException`). Ein **bindendes `OverloadHint`** (`"\x02Name\x1fArgumente\x1fParameter\x1fTypparameter\x1fTyp..."`) steht auch vor einem
Methodenaufruf und vor einem `New` (Name `#new`), bei dem die Typprüfung
unter Lambda-Typen gleicher Parameterzahl nach den Typen des Lambdas gewählt hat; seine Deskriptoren tragen dieselbe Form `Art\x07Signatur`.

### Lambda-Typen

`paramTypes` einer Lambda-Funktion (auch der einer
Methodenreferenz) hat einen Eintrag mehr als Parameter: der letzte ist der Deskriptor des **Ergebnisses** (leer: nicht bekannt); jeder Eintrag
hat die Form eines Überladungs-Deskriptors, `Art\x07Typtext` (`k:array\x07int[]`, `c:List\x07List<int>`, `k:lambda\x07(int lambda<int>)`).
`MakeLambda` gibt Arten und Typtexte dem Wert mit. Der Text von `CheckLambdaTypes` (und der Probe `L<n>|...`, der Lambda-Prüfung von `is of`/Cast) nennt je Parameter die
Alternativen, optional `\x07Typtext`, durch `;` getrennt, und hinter `\x08` das Ergebnis: seine Alternativen und `\x07Typtext`. Hat das Ergebnis eine Einheit, steht sie im Typtext (`k:int,k:float\x07float:m`, `float:any`, `float:any m`), in der
des Lambdas auch `:any`, wenn der Typprüfer sie nicht kennt; ein Parameter mit einer Einheit trägt sie genauso (ohne Einheit: das Lambda nimmt jede). Keine eigene Stufe: Eine ältere VM vergleicht den Text eines Ergebnisses mit Einheit wie bisher ohne sie.

**`ref`-Parameter** (Stufe 10): das Proto eines Lambdas trägt die `ref`-Maske wie das einer Methode, sein Deskriptor beginnt
mit `&` (`&k:int`, der Typtext `ref int`; `&` allein: ohne Typ), ebenso der Teil des Textes von `CheckLambdaTypes` (`&k:int\x07ref int`, `&a`, `&t:$0@Klasse`) - `ref` steht auf
beiden Seiten und der Typ ist derselbe, ohne Alternativen (`lamRefPart`). Vor `Call` sagt `CopyArgs` mit 3, welches Argument eine Adresse ist; ein
Lambda ohne `ref` an der Stelle bekommt den Wert. Auch der Deskriptor eines `ref`-Parameters einer Methode ist `&` und der seines Typs.

Ein Lambda passt, wenn jeder seiner Parameter nimmt, was die Deklaration übergibt, und sein Ergebnis unter dem ist, was die Deklaration
nennt; was nicht bekannt ist, passt (`lambdaSigFits`). **Als Typargument** ist ein Lambda-Typ `lambda/<n>/<Typen>` (der Text von oben, jedes
Zeichen außer Buchstaben und Ziffern als `_XX` hexadezimal) - `List<int lambda<int>>` und `List<string lambda<string>>` sind verschiedene
Typen; mit einem Typparameter darin siehe unten (`lambda/<n>/<Typen><...>`, Stufe 12).

### Zeilen und Quellen

**Zeilentabellen** stehen in der Datei, wenn der Schreiber es will: ein Plugin und `forge bytecode` schreiben sie, ein gepacktes Programm nur, wenn es Stack-Traces hat.

**Quellen** trägt ein Debug-Programm hinter dem Chunk der obersten Ebene (Bit 1): je Quelle die Datei und den SHA-256 ihres Texts, leer für den Prelude. Der Debugger der VM nennt sie in seinem `hello` ([NATIVE_DEBUG_PROTOCOL.md](NATIVE_DEBUG_PROTOCOL.md)), und spark setzt danach Haltepunkte.

### Formatversion und Feature-Stufe

Die Datei trägt zwei Nummern:

* Die **Formatversion** (das Byte hinter dem Magic, heute 2) ändert sich nur, wenn ein älterer Leser die Datei falsch lesen würde. Ein Leser liest genau seine Version.
* Die **Feature-Stufe** (`level`) ist eine laufende Nummer. Jede Neuerung, die eine ältere VM nicht ausführen könnte, bekommt eine: ein Opcode, ein Flag-Bit, eine Nummer eines Laufzeitaufrufs (`__MathCall`, `__EnvCall`, ...), ein Native. forge schreibt die **höchste Stufe, die das Programm wirklich benutzt**, nicht seine eigene. Jede VM kennt die letzte Stufe der Tabelle, mit der
  sie gebaut ist.

| Stufe | Name | was dazukam |
|---|---|---|
| 1 | `Base` | alles, was hier ohne Stufe steht |
| 2 | `CheckedWidths` | die geprüften Umwandlungen: `ConvertWidth` mit Flag 16, `CoerceType` mit `0x40` |
| 3 | `CheckedElements` | `CheckElementWidth`, `CheckLambdaTypes` |
| 4 | `FullTypeOverloads` | Überladungen nach dem vollen Typ: Signatur und Probe im Deskriptor, die Typen eines Lambdas mit Ergebnis, `int[]`, `lambda/<n>` und `any` als Typargument, `TypeArray` mit Rang über 1 und mit Element 14, das bindende `OverloadHint` vor `New` |
| 5 | `DefinedArrays` | `TypeArray` mit der Art der Stelle über dem Rang |
| 6 | `OwnerTests` | `IsFrom 5` (`is temporary`) |
| 7 | `TypeArgWidths` | Breite und Einheit einer Zahl im Text eines Typarguments: `byte`, `int[16]:m` |
| 8 | `Conditions` | `CheckWhere`, die Marke `\x05` von `GuardTopType` |
| 9 | `TypeArgArrays` | dasselbe wie 7 für Arrays: `int[8][]`, `float:m[]`; die Einheit in der Probe eines Arrays von Arrays; `ref`-Parameter in `CheckWhere` |
| 10 | `DefinedTypeArgs` | `defined` und `undefined` im Text eines Typarguments (`!int`, `int![]`, `?$0@Box`), die Marke `\x0e`, `FirstValue`, Typparameter in `IsOfType` und `CastTo`, `ref`-Parameter von Lambdas ([DEFINED_TYPE_ARGUMENTS](DEFINED_TYPE_ARGUMENTS.md)) |
| 11 | `TryDeletes`, `NumberTexts` | `TryDelete`; `__StringCall` 25 bis 27 (`int.Parse`, `float.TryParse`, ..., SPEC 8.12) |
| 12 | `ParamArrays` | Arrays, deren Elemente einen Typparameter in ihren Typargumenten haben (`List<T> l[]`, `T a[][]`, `undefined lambda<T> l[]`), `T[]` und Lambda-Typen mit Typparametern im Text eines Typarguments |
| 12 | `RefOverloads` | der Typ einer Adresse (`OverloadHint` mit `\x03`): Überladungen, die sich in `ref`-Parametern unterscheiden; Aufrufe unbekannter Methoden, die eine Variable an einen `ref`-Parameter geben können |
| 13 | `RawLists` | `ForeachBegin`, `ForeachNext`, `ForeachItem`: `foreach` über Arrays und Klassen mit `[RawList]` zählt einen Index (SPEC 8.5) |
| 13 | `ValueUnits` | `$=int=1` im Text von `SetTypeArgs` und `TypeArrayOfParam`: die Einheit eines abgeleiteten Typarguments kommt vom Wert (SPEC 5.8) |
| 14 | `RawAdds` | `RawAdd`: `[RawAdd]` vor einer Methode einer Klasse mit `[RawList]` (SPEC 8.5) |
| 15 | `NativeResults` | die Marke `\x0f`: das erklärte Ergebnis eines Natives wird am Rücksprung geprüft ([Natives](../packages/natives.md)); `\x06` (ein zu früh gelesenes `defined`-Objektfeld) und `\x10` (der Typ hinter einem Zeiger) |
| 15 | `Overflows` | `ArithChecked`; das Bit 4 im Modus der `Arith*ConstPop`; Bit 1 und die Schnittbreite (Bits 2 und höher) in `IncDecIndex` (SPEC 1.1) |
| 16 | `ResumedValues` | `ResumePlace`, bis Stufe 18: der Wert von `resume` passt an die Stelle, die geworfen hat |
| 17 | `WideElements` | nur in Programmen mit `#intwidth 32` oder `16`: das Element 15 (`int[64] a[]`) und `int[64]` im Text eines Typarguments (SPEC 8.2.2) |
| 18 | `Resumes` | `resume` ohne Wert: `Resume`, `ResumeAt`, `ResumeException` und `CanResume` (SPEC 7.5) |
| 19 | `LongLiterals` | `ArrayLiteralPart`: Array-Literale mit mehr als 4096 Werten |
| 20 | `WideArrays` | Bit 6 der Datei: Längen von Arrays, Puffern und Strings sind breiter als `int` ([SPEC 8.2.3](SPEC.md#823-width-of-arrays-arraywidth)); `__SbCall` 6: der Puffer eines `StringBuilder` in einem Programm mit 16-Bit-`int` |
| 21 | `ResourceStreams` | `__ResourceCall` 5 (eine Ressource nach ihrem Namen) und 6 (ein Stück einer Ressource in einen Puffer): `Resource.Find`, `Resource.Open` |
| 22 | `ResumeSkips` | `ResumeAt` der Art 5: nach einem Fehler der Laufzeit überspringt `resume` die ganze Anweisung (SPEC 7.5) |
| 23 | `PointedTypes` | die Marke `\x10` mit `0`, `[...`, `=...` oder `T...`: `*p = v` prüft jeden Typ und schreibt ein Feld wie die Zuweisung (SPEC 8.3) |
| 24 | `StaticAddresses` | `AddressOfStatic`: ein statisches Feld als `ref`-Argument (SPEC 5.4.2) |
| 25 | `PluginResources` | `__ResourceCall` 7: `Resource.Find` im Code eines Plugins sucht zuerst in dessen Dateien |
| 26 | `FrozenArrays` | `frozen int a[]`: das Bit `0x80` im Element von `TypeArray` (und überall, wo ein solcher Code steht), `~` vor den Klammern im Text eines Typarguments (`int~[]`, `int~![]`), `frozen int[]` in `is of` und Casts, `__EnvCall` 18 (friert ein neues Array ein) |
| 27 | `Mappings` | `map!T x`: `__EnvCall` 19 (die Nummer eines lebenden Objekts) für Objektgraphen mit einem Kreis; nur in Programmen, die so etwas abbilden |

Der Prelude benutzt vieles davon selbst (`List<T>`, Lambda-Typen); fast jedes Programm braucht darum mindestens Stufe 4.

Die VM (`vm_load.c`) und der Leser von forge (`programread.c`, `forge dump`; ein fire-Plugin für die VM über denselben Lader, `vm_plugin.c`) lehnen eine
Datei ab, bevor sie mehr als den Kopf lesen:

```
fire: x.fbc: This program needs fire feature level 14; this VM supports up to 11 - please update fire.
fire: x.fbc: The program file uses something this VM does not know (flag bits 0x40) - please update fire.
fire: x.fbc: The program file has another version of the format; this VM reads version 2.
```

`forge dump` zeigt die Stufe in der ersten Zeile (`program mode=... level=1`).

#### Eine Neuerung hinzufügen

Die Stufen stehen in **einer** Tabelle, `native/tables/features.def` (Name, Stufe, eine Zeile, was sie abdeckt), die forge,
die VM und der native Generator einbinden. Wer etwas hinzufügt, das eine ältere VM nicht ausführen könnte, schreibt eine Zeile
`FIRE_FEATURE(Name, <letzte Stufe + 1>, "...")` ans Ende und markiert die Verwendung:

* ein Opcode: seine Zeile in `opcodes.def` nennt das Feature in der vierten Spalte (`FIRE_OP(Neu, 181, "2", Name)`) - ohne Spalte oder mit einem Namen,
  der nicht in der Tabelle steht, übersetzt forge nicht; der Compiler hebt die Stufe des Chunks beim Ausgeben (`fcChunkOp`);
* ein Flag-Bit der Datei: `FIRE_FEATURE_FLAG(bit, name, Name)` - ein Bit ohne Zeile lehnt jeder Leser als unbekannt ab;
* eine Methodennummer eines Laufzeitaufrufs: `FIRE_FEATURE_CALL(__MathCall, 40, Name)` (der Compiler erkennt die Nummer, wenn sie als Literal das erste Argument ist);
* ein neues Native: `FIRE_FEATURE_NATIVE(__name, Name)`;
* sonst, wo der Compiler die Neuerung ausgibt: `fcChunkUseFeature(chunk, FC_LEVEL_Name)`.

Ein neuer Abschnitt der Datei kommt hinter einem neuen Flag-Bit (dann bleibt die Formatversion); nur was ein älterer Leser falsch lesen würde, statt es
abzulehnen, erhöht die Formatversion. Native Module und Plugins tragen dieselbe Stufe: [NATIVE_BACKEND.md](NATIVE_BACKEND.md#cache-und-schnittstelle).
