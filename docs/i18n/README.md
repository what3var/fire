# Translations: `i18n`

The package `i18n` gives a program its texts in the language of its user: translated texts from resources, plural forms after the rules of CLDR, the
current culture (from the operating system, switchable while the program runs) and numbers, percentages, sizes, dates and times written the way the
culture writes them. It is pure fire (no ICU, no natives), the same in the VM and in a native program. `ui`, `ui.docking`, `ui.code` and `dialogs` take
all their texts from it (English, German, French, Spanish; `ui` and `dialogs` also Polish and Russian).

```fire fragment
#import "i18n"

I18n.Add("app", "en", new Resource("i18n/app.en.json").Text())
I18n.Add("app", "de", new Resource("i18n/app.de.json").Text())

print(I18n.Text("app", "menu.open"))                            // Open / Öffnen
print(I18n.Format("app", "file.missing", "file", "a.txt"))      // The file 'a.txt' does not exist.
print(I18n.Plural("app", "files", 3))                           // 3 files / 3 Dateien
print(I18n.Number(1234.5) + " " + I18n.Date(DateTime.Now))       // 1,234.5 11/29/26 / 1.234,5 29.11.26
I18n.Culture = "fr"                                             // everything bound follows, the roots of ui lay out again
```

## Resources

A resource holds the texts of one **domain** in one **culture**: `<folder>/i18n/<domain>.<culture>.json`, for example `packages/ui/i18n/ui.de.json` or
`i18n/app.fr.json` of a program. It is a JSON object; the keys are stable ids (they never change when a text changes), the values the texts:

```json
{
  "menu.copy": "Kopieren",
  "file.missing": "Die Datei „{file}“ gibt es nicht.",
  "files.one": "{count} Datei",
  "files.other": "{count} Dateien",
  "find": { "hint": "Suchen", "none": "Keine Treffer" }
}
```

- An object as a value adds its members with its key and a dot in front: `"find": {"hint": ...}` is the key `find.hint` (flat and nested files both work;
  translation tools know both as "JSON key-value").
- The escapes are those of JSON: `\"`, `\\`, `\/`, `\n`, `\t`, `\r`, `\b`, `\f` and `\uXXXX` (a character by its code - handy for the invisible ones: the narrow
  no-break space before a French `:` is ` `). A line break inside a text is written `\n`.
- **Placeholders** are names in braces: `{file}`, `{count}`. The program gives the values by name, so a translation may put them in any order. `{{` and
  `}}` are a brace itself; a placeholder the program gives no value for stays as it is.
- **Plural forms** are keys with the category of CLDR after a dot: `files.zero`, `files.one`, `files.two`, `files.few`, `files.many`, `files.other`. A
  language uses only some of them (below); `other` is always there.
- **English is the fallback**: the English resource has every key. A culture needs only the keys whose text differs (a German resource without
  `button.ok` shows the English "OK").
- A resource that is not a JSON object of texts is an `I18nResourceException` with the line and column when it is first read (`ui.de(12,5): ',' or '}'
  expected`).

Why JSON rather than `key=value` lines: translation tools (Weblate, Crowdin, Lokalise, POEditor) read and write it directly, the escapes are known to
everybody, there is no question about the encoding (UTF-8) or about spaces at the ends of a line, and nested keys keep big files readable.

### Into the program: `new Resource`

The texts travel inside the program, in the VM and natively, without files next to it: `new Resource("i18n/ui.de.json")` embeds the file when the
program is compiled ([Resources](../stdlib/resources.md)), also in a package. Each package adds its resources once, when the program starts (a static
field of its `Texts` class):

```fire fragment
namespace UI {
    class Texts {
        static bool added = UI.Texts.Register()
        static bool Register() {
            I18n.Add("ui", "en", new Resource("i18n/ui.en.json").Text())
            I18n.Add("ui", "de", new Resource("i18n/ui.de.json").Text())
            ...
            return true
        }
    }
}
```

A resource is read (parsed) only when its culture is first needed. Texts from somewhere else - files next to the program, a download - come through
`I18n.Loader`: a lambda that gets the domain and the culture name and gives the JSON text or `undefined`; it is asked once per domain and culture, after the
resources added with `I18n.Add` (so a file can override single texts):

```fire
#import "filesystem"
I18n.Loader = (string domain, string culture) => {
    var path = IO.Path.Combine(IO.Path.GetDirectoryName(Environment.ProgramPath), "i18n", domain + "." + culture + ".json")
    return IO.File.Exists(path) ? IO.File.ReadAllText(path) : undefined
}
```

## Domains

Every package, program and spark extension brings its own texts under a domain of its own, so that keys never collide: `ui` (buttons, the edit
menu, the property grid), `ui.docking`, `ui.code`, `dialogs`, and `app` for the program (the domain of `I18n.Text(key)` without one;
`I18n.DefaultDomain` changes it). The domain comes first in every call; `I18n.Domain("ui")` gives an object with the same methods without it
(`var t = I18n.Domain("ui"); t.Text("menu.copy")`).

## The API

| | |
|---|---|
| `I18n.Text(domain, key)`, `I18n.Text(key)` | the text in the current culture; the lookup goes culture (`de-AT`) → language (`de`) → English → the key itself (and the key is noted in `I18n.Missing()`) |
| `I18n.Format(domain, key, "name", value, ...)` | the text with values in its placeholders - one to three pairs of name and value, or a `Dictionary<string, any>` (`I18n.Format(domain, key, args)`); numbers are written for the culture (`{count}` of 1234 is "1.234" in German) |
| `I18n.Plural(domain, key, count)`, `I18n.Plural(domain, key, n, "name", value)` | the plural form of `key` for the count `count` (`key.one`, `key.other`, ...), with `{count}` = `count`; a form the resource lacks falls back to `key.other`, then to `key` |
| `I18n.Has(domain, key)` | whether a text is there (in the chain or in English) |
| `I18n.Culture` | the name of the current culture (`"de-AT"`); setting it (`"de"`, `"fr_FR.UTF-8"`, `"zh-Hans-CN"`) switches - names are normalized |
| `I18n.Info` | the current culture as an `I18nCulture`: `Name`, `Language`, `Script`, `Region`, `NativeName`, separators, patterns, month and day names |
| `I18n.Get(name)` | the `I18nCulture` of a name (one object per name, valid while the program runs) |
| `I18n.Subscribe(handler)`, `I18n.Unsubscribe(id)` | a lambda called after every change of the culture; bind it to its object (`func () on this => { ... }`) |
| `I18n.Bind(object, "Property", domain, key)` (and with a `Dictionary` of values) | sets a text property now and again after every change; a second `Bind` of the same property replaces the first, `I18n.Unbind(target, property)` ends it, one whose object is gone is dropped |
| `I18n.Version` | counts the changes of the culture (a `UI.Root` compares it and lays itself out again) |
| `I18n.Number(value)`, `I18n.Number(value, decimals)` | 1234.5 → `1,234.5` (en), `1.234,5` (de, es), `1 234,5` (fr, U+202F), `1’234.5` (de-CH); without `decimals` at most three, trailing zeros left out |
| `I18n.Percent(share)`, `I18n.Percent(share, decimals)` | 0.25 → `25%` (en), `25 %` (de, es: U+00A0), `25 %` (fr: U+202F) |
| `I18n.Size(bytes)` | `512 B`, `1.5 KB`, `12 MB` (1 KB = 1024 bytes; one decimal below 10; French `ko`, `Mo`, `Go`) |
| `I18n.Date(date)`, `I18n.Date(date, style)`, `I18n.Date(year, month, day, style)` | a date (an object with `Year`, `Month`, `Day` - a `DateTime` of `time`) in the style `"short"` (the default), `"medium"`, `"long"`, `"full"`, or a pattern |
| `I18n.Time(date)`, `I18n.Time(date, "long")`, `I18n.DateAndTime(date)` | the time without and with seconds, and the short date with the short time |
| `I18n.PluralCategory(count)`, `I18nPluralRules.Category(language, n)` | the category itself (`"one"`, `"few"`, `"many"`, `"other"`, ...) |
| `I18n.Missing()`, `I18n.ClearMissing()` | the keys asked for that had no text (`"ui:menu.copy"`) |
| `I18n.Untranslated(domain, culture)` | the keys the English resource has and the culture's own resource lacks - for translators and tests |
| `I18n.Cultures(domain)` | the cultures that have a resource of the domain (`"en|de|fr|es"`) |

### The culture of the system

At the start `I18n.Culture` is the culture of the system: `FIRE_CULTURE` (fire's own, also for tests), then on POSIX `LANGUAGE` (the first of its list, as
gettext; not when the locale is `C`), `LC_ALL`, `LC_MESSAGES`, `LANG`; on Windows the language of the user interface (`GetUserDefaultUILanguage`, a LANGID
turned into a name for the languages listed in `I18nSystem.FromLangId`); on macOS the current `CFLocale` (when no variable says). Nothing - or `C`,
`POSIX` - is English. `I18n.SystemCultureName()` gives it again after the program changed the culture.

### Plural rules

The cardinal rules of CLDR, for whole numbers and for numbers with a fraction (`I18nPluralRules.Category(language, i, v, f)` with the written digits;
a float counts with the digits it has):

| language | categories | |
|---|---|---|
| en, de, nl, sv, nb, fi, ... | one, other | one: 1 (not 1.0 or 1.5) |
| fr, pt | one, many, other | one: 0 and 1 (also 1.5); many: a million and its multiples (`1 000 000 de fichiers`) |
| es, it, ca | one, many, other | es one: 1 (1.0 too); it one: 1; many: millions |
| zh, ja, ko, th, vi | other | one form |
| ru, uk, pl | one, few, many, other | the Slavic rules (21 one, 22 few, 25 and 11 many) |
| cs, sk | one, few, many, other | 1 one, 2-4 few, a fraction many |

### Formats

The data of CLDR for en, de, fr, es, pl, ru and zh and the regions where they differ (en-GB/IE/AU/NZ/IN/ZA, en-CA, de-AT with `Jänner` and a no-break space as the
group, de-CH/LI with `’`, fr-CA, fr-CH, es-MX/US/419, zh-Hant/TW/HK); other languages get the English formats. The patterns use the letters of CLDR:
`y` (`yy` two digits), `M` (`MM`, `MMM` abbreviated, `MMMM` the name), `d`, `dd`, `E` (`EEEE` the day), `H`, `HH`, `h`, `hh`, `m`, `mm`, `s`, `ss`, `a`, text in
`'...'` (`''` is a `'`).

| | en | de | fr | es | pl | ru | zh |
|---|---|---|---|---|---|---|---|
| short date | 11/29/26 | 29.11.26 | 29/11/2026 | 29/11/26 | 29.11.2026 | 29.11.2026 | 2026/11/29 |
| long date | November 29, 2026 | 29. November 2026 | 29 novembre 2026 | 29 de noviembre de 2026 | 29 listopada 2026 | 29 ноября 2026 г. | 2026年11月29日 |
| time | 9:05 AM | 09:05 | 09:05 | 9:05 | 09:05 | 09:05 | 09:05 |
| number | 1,234.5 | 1.234,5 | 1 234,5 | 1.234,5 | 1 234,5 | 1 234,5 | 1,234.5 |

Spanish and Polish: CLDR does not group four digits (`minimumGroupingDigits` 2: "1234,5" but "12.345,5"); fire groups them as .NET does (`1.234,5`) -
`I18nCulture.MinGroup` is the setting (2 gives CLDR's rule).

## In `ui` and the markup

The controls of `ui` take their texts from the domain `ui` (`UI.Texts.Get(key)`, `UI.Texts.Bind(target, property, key)`): the edit menu that a right
click opens on a `TextBox`, a `TextArea` and the editor of `ui.code` (Undo, Redo, Cut, Copy, Paste, Select all - `UI.Texts.EditMenu`), the buttons of
`dialogs` (`button.ok`, `button.cancel`, `button.yes`, `button.no`), the category "Misc" of the `PropertyGrid`. `ui.docking` has the menu of the
document tabs and the menu of the caption of a tool window pane (Float/Dock, Close), `ui.code` the find bar, `dialogs` the file and folder dialogs
(labels, columns, places, messages; sizes and dates in the culture).

When the culture changes, the texts bound with `I18n.Bind` change at once and every `UI.Root` lays itself out again at its next update (it compares
`I18n.Version`); a menu built when it opens (the edit menu) is in the new culture anyway.

In the **markup** a text property takes a key with the extension `{I18n domain:key}`, or `{I18n key}` for the domain `app`:

```xml
<Button Text="{I18n ui:button.ok}" ToolTip="{I18n app:save.tip}"/>
<Label Text="{I18n welcome}"/>
<MenuItem Header="{I18n ui:menu.copy}"/>
```

The generated code binds the property (`I18n.Bind(e1, "Text", "ui", "button.ok")`), so the window follows a change of the culture; the design view
shows the text of the current culture. Only text properties take it (`Width="{I18n ...}"` is an error of the markup); `{}{I18n ...}` is the plain text.
The program adds the resources of `app` before it makes the window; the domains of the packages are there when the program imports them.

## Adding a language

1. Copy the English resource of each domain, `<package>/i18n/<domain>.en.json`, to `<domain>.<culture>.json` (`ui.it.json`; a region only where it
   differs from the language: `ui.pt-BR.json` next to `ui.pt.json`) and translate the values. Keep the keys and the placeholders (`{file}`); reorder the
   placeholders as the language needs. For counts, give the forms of the language (`files.one`, `files.many`, `files.other` in Italian - see the table above).
2. Add the file to the `Register()` of the domain's `Texts` class (`I18n.Add("ui", "it", new Resource("i18n/ui.it.json").Text())`).
3. Formats: a language without data in `I18nCulture.FillLanguage` gets English separators and dates. Add a `case` with its separators, patterns and
   names from CLDR (`common/main/<lang>.xml`), and its plural rule in `I18nPluralRules.Of` if it is not there yet.
4. Check that nothing is left: `I18n.Untranslated("ui", "it")` gives the keys still missing (the tests of each package do it for the languages they have).

Chinese (simplified, `zh`) has its formats and plural rule; its texts come next (they need the fallback fonts of `graphics`).

## Notes

- Names of types: the package's classes are global and start with `I18n` (`I18nCulture`, `I18nPluralRules`, `I18nNumberFormat`, `I18nDateFormat`,
  `I18nResourceException`, ...) rather than a namespace `I18n`: a namespace and the class `I18n` of the same name run in the VM and natively, but the type
  checker then reads `I18n.X` as a member of the class and warns (TC008).
- Shortcuts in menus (`Ctrl+C`) stay as they are: the menus of `ui` match keys by that text.
- The texts of a domain are found only when its package is part of the program (`{I18n ui.code:...}` needs `#import "ui.code"`).
