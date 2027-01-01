# Error codes and warnings

Every error of the compiler has a **code**: `E` and four digits, `E3012`. The first digit is the part of the compiler it comes from (below), the rest numbers the messages of that part. The editor
shows the code in the **Error List** and in the **Build Log**, the command line prints it (`error E4022: Unknown identifier 'x' (line 3)`). A code stays with its message: when the wording of a message is
improved the code is the same, so a search for `E4022`, a note in a bug report or a link keeps working. A message that is not in the list has the general code of its part (`E1000`, `E2000`, ... `E7000`).

A **warning** is something that the developer writes into the code, `warn 123: "text"` (SPEC 8.1.8): it is reported with the code `W123` and the text; it is no code, so nothing of it is compiled.
A `warn` in a class or in a member is reported where the class or the member is **used** (`new`, a call, a property access) - never when it is not:

```
class Cache {
    public Flush() {
        warn 204: "Flush is obsolete, use Clear() - it goes away in the next version"
        this.Clear()
    }
}

var c = new Cache()
c.Flush()                // warning W204 here: Flush is obsolete, use Clear() ... (Cache.Flush)
```

Native builds add their own: `E7001` (the generator cannot translate something for the target), `E7002` (the C++ compiler reported errors - its messages are in the Build Log), `E7003` (the
configuration of the native build, a toolchain that is missing).

A warning that is meant is switched off by its code, for a file or a project: [Switching warnings off](warnings.md).

## The list

### E1xxx - Lexer: the text of the program (characters, literals, comments)

| Code | Message |
|---|---|
| `E1000` | Another error in the text of the program (general) |
| `E1001` | Unterminated block comment |
| `E1002` | Expected at least one valid digit after '…' |
| `E1003` | Unterminated string literal |
| `E1004` | String literals must not span multiple lines |
| `E1005` | Unterminated format string |
| `E1006` | Format strings must not span multiple lines |
| `E1007` | Unterminated expression in a format string |
| `E1008` | Unterminated format specifier in a format string |
| `E1009` | Unterminated char literal |
| `E1010` | A char literal must contain exactly one character |
| `E1011` | Unexpected character '…' |
| `E1012` | The C body of an 'inline c' function is not closed ('}' missing) |

### E2xxx - Preprocessor: directives (`#include`, `#if`, `#import`, ...)

| Code | Message |
|---|---|
| `E2000` | Another error in a directive (general) |
| `E2001` | '#include' expects a string as the path, not … (line …). |
| `E2002` | '#include "…"' - file not found: '…' (line …). |
| `E2003` | Circular include of '…' (chain: … -> …). |
| `E2004` | '…' could not be read: … |
| `E2005` | '#using' expects a (possibly dotted) namespace name, not '…' (line …). |
| `E2006` | Resource file not found: '…' ('…', line …). |
| `E2007` | '#…' expects no parameters (line …). |
| `E2008` | Invalid parameters for '#…' (line …): … |
| `E2009` | Unexpected token '…' in the parameters of '#…' (line …). |
| `E2010` | '#…' expects … parameters, got … (line …). |
| `E2011` | Expected a number after '-' in the parameters of '#…' (line …). |
| `E2012` | Expected a literal value (string/number/char/bool/undefined) in the parameters of '#…', not '…' (line …). |
| `E2013` | '#if' expression '…': unexpected character '…' (line …). |
| `E2014` | '#if' expects a condition (line …). |
| `E2015` | '#if' expression '…': unexpected '…' (line …). |
| `E2016` | '#if' expression '…' ends too early (line …). |
| `E2017` | '#if' expression '…': ')' is missing (line …). |
| `E2018` | '#elif' after '#else' (line …). |
| `E2019` | A second '#else' for the '#if' of line … (line …). |
| `E2020` | '#endif' without '#if' (line …). |
| `E2021` | '#…' expects a name (line …). |
| `E2022` | #error … (line …) |
| `E2023` | The '#if' of line … has no '#endif'. |
| `E2024` | '#…' without '#if' (line …). |
| `E2025` | A **warning**: `'#nowarn': 'X' is not the code of a warning - it switches nothing off (an error cannot be switched off)`; `settings.noWarn: ...` for the list of a project; `'#nowarn' expects the codes of the warnings it switches off` ([Switching warnings off](warnings.md)) |

### E3xxx - Parser: syntax

| Code | Message |
|---|---|
| `E3000` | Another syntax error (general) - among them 'class extends …': an extension of an interface may only contain methods (SPEC 5.5.2), There is no cast to an array of '…': an array cast names int, float, bool, char, string, a class, an interface or an enum (`x!byte[]`, `x!word[]`), and the misplaced patterns: The pattern '... is of … …' declares '…': it stands only in the condition of an 'if' or a 'while' / The pattern variable '…' is bound only by a test that decides the condition: alone, joined with '&&', or negated with '!' (…) / In a 'while' a pattern binds its variable '…' in the loop body: it cannot be negated / A pattern binds a class, an interface, an enum or a value type, not '…' (test it with 'is of …' alone) (The messages about `generic X` and `class extends` have codes of their own since 22.12.2026: `E3187`-`E3198`.) |
| `E3001` | 'class extends …' - class '…' is not known in the same program (extensions cannot create a new class). |
| `E3002` | …static method '…' is not allowed - extensions of base types consist of instance methods only. |
| `E3003` | …Operators cannot be overloaded for base types. |
| `E3004` | …field '…' is not allowed - extensions of base types may only contain methods. |
| `E3005` | …property '…' is not allowed - extensions of base types may only contain methods. |
| `E3006` | …a constructor is not allowed - extensions of base types may only contain methods. |
| `E3007` | …a destructor is not allowed - extensions of base types may only contain methods. |
| `E3008` | …only methods are allowed. |
| `E3009` | 'try' needs at least one 'catch' block or 'finally' |
| `E3010` | Expected 'var' or a type declaration after 'readonly' |
| `E3011` | 'byte' already has a fixed width of 8 bits - no additional '[...]' may follow |
| `E3012` | For variables, fields and parameters an array is written with the brackets after the name ('int values[]'); 'int[]' as a type only exists as the return type of a method or property |
| `E3013` | Unknown preprocessor directive '#…' (known: '#extern "libName"', '#noshadow', '#nosync', '#globaljobs safepoints\|sleep\|sync', '#stacktrace off\|calls\|lines', '#timeout value') |
| `E3014` | Multiple 'case default' in one switch are not allowed |
| `E3015` | 'with' does not exist for 'fire global' |
| `E3016` | 'with' was already used in this 'fire' |
| `E3017` | 'where …' does not refer to a declared type parameter (declared: …) |
| `E3018` | Multiple 'where …' clauses for the same type parameter |
| `E3019` | Expected 'of' or 'in' after 'is' in a where condition |
| `E3020` | 'get' is already defined for property '…' |
| `E3021` | 'set' is already defined for property '…' |
| `E3022` | Expected 'get' or 'set' in the property body |
| `E3023` | Property '…' needs at least 'get' or 'set' |
| `E3024` | 'readonly' is only valid for fields, not for methods |
| `E3025` | A generic type parameter head '<...>' must be followed by a parameter list '(...)' |
| `E3026` | 'readonly' is not valid for properties - a property without 'set' is already read-only |
| `E3027` | An array field is written with the brackets after the name ('int values[]'); 'int[]' as a type only exists as the return type of a method or property |
| `E3028` | 'operator[]' needs either 1 parameter (read access: index) or 2 parameters (write access: index, value) |
| `E3029` | 'operator…' needs exactly 1 parameter (the right operand - 'this' is the left one) |
| `E3030` | Expected an overloadable operator after 'operator' ('[]', '+', '-', '*', '/', '%', '^', '&', '\|', '#', '<<', '>>', '==', '!=', '<', '<=', '>', '>=') |
| `E3031` | 'ref' parameters are only possible in methods, constructors and lambdas |
| `E3032` | A 'ref' parameter cannot have a default value |
| `E3033` | Invalid assignment target |
| `E3034` | Expected 'in', 'of', 'from', 'under', 'alive', 'temporary', 'local' or 'global' after 'is' |
| `E3035` | 'try sync globals' does not exist |
| `E3036` | 'try' in an expression stands before 'sync', 'process', 'take', 'delete' or a call of TakeTo, TakeLocal, TakeUpwards or TakeGlobal; an exception is caught with 'catch' ('catch F()' gives undefined when F throws) or 'try { ... } catch (e) { ... }' |
| `E3037` | '.' at the start of an expression is only valid inside a 'with' block |
| `E3038` | Expected '[' after 'byte' in 'new' |
| `E3039` | 'new byte[...]' expects exactly ONE size (no multidimensional byte buffer, no unspecified size) |
| `E3040` | Expected '[' after the array element type in 'new' |
| `E3041` | Unexpected token '…' (…) |
| `E3042` | Invalid expression in a format string: … |
| `E3043` | Unexpected further tokens after the expression in a format string interpolation (is an operator missing, or is a ':' not enclosed in parentheses by mistake?) |
| `E3044` | 'probe' expects a member: 'probe object.member changed ...' (or 'object.*' for all) |
| `E3045` | Expected 'changed' or 'changing' after the target of 'probe' |
| `E3046` | Expected ';' or a line break between statements |
| `E3047` | Expected '}' at the end of the block |
| `E3048` | Expected 'catch' |
| `E3049` | Expected '(' after 'catch' (the handler of the 'try' block: 'catch (e) { ... }') |
| `E3050` | Expected an identifier in catch(...) |
| `E3051` | Expected ')' after the catch parameters |
| `E3052` | Expected 'try' |
| `E3053` | Expected 'readonly' |
| `E3054` | Expected 'var' |
| `E3055` | Expected a variable name |
| `E3056` | Expected a unit name after ':' |
| `E3057` | Expected an identifier |
| `E3058` | Expected a type name |
| `E3059` | Expected '>' after the type of 'lambda …<...>' |
| `E3060` | Expected a bit width (8/16/32/64) |
| `E3061` | Expected ']' after the bit width |
| `E3062` | Expected '>' after the lambda parameter types |
| `E3063` | Expected ']' |
| `E3064` | Expected 'if' |
| `E3065` | Expected '(' after 'if' |
| `E3066` | Expected ')' after the if condition |
| `E3067` | Expected 'while' |
| `E3068` | Expected '(' after 'while' |
| `E3069` | Expected ')' after the while condition |
| `E3070` | Expected 'for' |
| `E3071` | Expected '(' after 'for' |
| `E3072` | Expected ';' after the for initializer |
| `E3073` | Expected ';' after the for condition |
| `E3074` | Expected ')' after the for clauses |
| `E3075` | Expected 'foreach' |
| `E3076` | Expected '(' after 'foreach' |
| `E3077` | Expected 'in' in foreach |
| `E3078` | Expected ')' after the foreach clauses |
| `E3079` | Expected 'return' |
| `E3080` | Expected 'throw' |
| `E3081` | Expected 'extern' |
| `E3082` | Expected a function name after 'extern' |
| `E3083` | Expected '#' |
| `E3084` | Expected a library name (string) after '#extern' |
| `E3085` | Expected 'unsafe' |
| `E3086` | Expected 'with' |
| `E3087` | Expected '}' at the end of the with block |
| `E3088` | Expected 'switch' |
| `E3089` | Expected '(' after 'switch' |
| `E3090` | Expected ')' after the switch expression |
| `E3091` | Expected 'case' in the switch body |
| `E3092` | Expected ':' after 'case default' |
| `E3093` | Expected ':' after the case condition |
| `E3094` | Expected '}' at the end of the switch |
| `E3095` | Expected 'fire' |
| `E3096` | Expected 'sync' |
| `E3097` | Expected an identifier after 'taking' |
| `E3098` | Expected an identifier after 'with' |
| `E3099` | Expected '(' after '…' |
| `E3100` | Expected ')' after 'fire …(...)' |
| `E3101` | Expected 'terminate' |
| `E3102` | Expected '(' after 'terminate' |
| `E3103` | Expected ')' after the terminate argument |
| `E3104` | Expected 'process' |
| `E3105` | Expected '(' after 'catch terminate' |
| `E3106` | Expected a parameter name in 'catch terminate(...)' |
| `E3107` | Expected ')' after 'catch terminate(...)' |
| `E3108` | Expected 'threads' or 'terminate' after 'catch' |
| `E3109` | Expected '(' after 'catch threads' |
| `E3110` | Expected a type name in 'catch threads(...)' |
| `E3111` | Expected a parameter name in 'catch threads(...)' |
| `E3112` | Expected ')' after 'catch threads(...)' |
| `E3113` | Expected 'actor' |
| `E3114` | Expected 'class' |
| `E3115` | Expected a class name |
| `E3116` | Expected '}' at the end of the class |
| `E3117` | Expected '>' after the type parameter list |
| `E3118` | Expected '>' after the nested type argument list |
| `E3119` | Expected a type parameter name after 'where' |
| `E3120` | Expected 'is' in a where condition |
| `E3121` | Expected a unit name (as a string) after 'is in' |
| `E3122` | Expected 'extends' |
| `E3123` | Expected the name of the class to extend |
| `E3124` | Expected '}' at the end of the extension |
| `E3125` | Expected 'namespace' |
| `E3126` | Expected '}' at the end of the namespace |
| `E3127` | Expected … after '.' |
| `E3128` | Expected 'interface' |
| `E3129` | Expected an interface name |
| `E3130` | Expected a method name |
| `E3131` | Expected '}' at the end of the interface |
| `E3132` | Expected 'enum' |
| `E3133` | Expected an enum name |
| `E3134` | Expected an enum member name |
| `E3135` | Expected '}' after the enum members |
| `E3136` | Expected '}' at the end of the property |
| `E3137` | Expected a field or method name |
| `E3138` | Expected 'operator' |
| `E3139` | Expected ']' after 'operator[' |
| `E3140` | Expected 'construct' |
| `E3141` | Expected 'base' after ':' in the constructor |
| `E3142` | Expected 'destruct' |
| `E3143` | Expected '(' after 'destruct' |
| `E3144` | 'destruct' takes no parameters |
| `E3145` | Expected a parameter name |
| `E3146` | Expected '(' |
| `E3147` | Expected ')' after the parameter list |
| `E3148` | Expected ')' after the argument list |
| `E3149` | Expected a unit name after 'is in' |
| `E3150` | Expected a name after '.' |
| `E3151` | Expected ']' after the index |
| `E3152` | Expected ']' after the array literal |
| `E3153` | Expected ')' after the parenthesized expression |
| `E3154` | Expected 'func' |
| `E3155` | Expected a member name after '.' |
| `E3156` | Expected '=>' in the lambda |
| `E3157` | Expected the text of the warning (a string) after 'warn <id>:' |
| `E3158` | The id of a warning ('warn <id>: "text"') is a whole number from 0 to 99999 |
| `E3159` | The target of '{*}' must not contain a call, '++', '--' or an assignment (write the assignment out) |
| `E3160` | '#globaljobs' expects safepoints, sleep or sync |
| `E3161` | A property of an interface has no body: write '…;' (the class that implements it has the code) |
| `E3162` | Property '…' of an interface needs a type (use 'any' if every type is allowed) |
| `E3163` | Expected a function name after 'inline c' |
| `E3164` | Expected the C body '{ ... }' of the 'inline c' function |
| `E3165` | 'replace' needs an assignment with '=': replace this.field = value (`replace x += 1`, `replace f()`) |
| `E3166` | 'replace' assigns a field (replace this.field = value, replace Class.field = value) - not an element or a pointer (`replace a[i] = v`) |
| `E3167` | '#stacktrace' expects off, calls or lines |
| `E3168` | `[RuntimeOnly]` / `[DesignOnly]` take no arguments |
| `E3169` | `[RuntimeOnly]` stands before a class, a method or a constructor - not before a field or a property ([code at design time](../ui/markup.md#code-at-design-time-and-at-run-time)) |
| `E3170` | `[DesignOnly]` stands before a method - not before a class, a constructor, a field or a property |
| `E3171` | `[RuntimeOnly]` and `[DesignOnly]` on the same member exclude each other |
| `E3172` | A `[DesignOnly]` method returns nothing (`undefined`): at run time it does nothing, so it has no result to give |
| `E3173` | `[DesignAllow ...]` stands before a class |
| `E3174` | `[DesignAllow ...]` names at least one capability category |
| `E3175` | `[DesignAllow ...]` takes the names of capability categories as text (`[DesignAllow "device", "audio"]`) |
| `E3176` | `'…'` is no capability category of the sandbox (the list is in [SANDBOX.md](../spec/SANDBOX.md#capability-categories)) |
| `E3177` | An 'if' has at most one 'undefined' branch |
| `E3178` | '…' never stands alone - write '…' (a cast follows the value directly: '…') (`!` or `$` with a space where it touches its value: `x ! int`, `x !int`, `x! int`, `x $ byte`, `copy ! x`; [SPEC 3.1.1](../spec/SPEC.md#311--depends-on-the-context-by-position-prefix-vs-suffix)) |
| `E3179` | '$' cuts a number: its target is int, a bit width (int[8], byte), word, char or float - not '…' (a class or a text has nothing to cut; '…' is the cast that checks) |
| `E3180` | '$' cuts a single number - a whole array is cut by a typed copy ('…') (`x$int[]`) |
| `E3181` | Expected the type of the copy after '…' ('…List<int> x') or a space before the value ('… x') |
| `E3182` | Expected the value to copy after '…' (a typed copy: '…List<int> x'; the copy of a negation is '… !x') |
| `E3183` | Only the type parameter of an interface declares a variance ('interface I<… T>') - a class or a method reads and writes its '…' |
| `E3184` | 'is of …' tests an array of that width: write 'is of …[]' (a single number is tested with 'is of …') |
| `E3185` | An array test names the element's class without type arguments ('is of List[]') |
| `E3186` | An interface declares only the indexer 'operator[]' - the other operators belong to a class |
| `E3187` | 'generic …' is a … with whatever type arguments - it names none: write 'generic …', or the type with its arguments without 'generic' (`generic List<int> x`) |
| `E3188` | 'is generic …' tests for a … with whatever type arguments - it names none: write 'is generic …' or 'is of …<...>' |
| `E3189` | The pattern '... is generic … …' declares '…': it stands only in the condition of an 'if' or a 'while' |
| `E3190` | 'new generic …': an object is made with its type arguments ('new …<int>()') - 'generic …' is the type of a … whatever its type arguments are |
| `E3191` | 'class extends …[]': an extension of arrays names a type parameter for the element type, not a type - write 'class extends T[]' (`class extends int[]`; [Extensions](../language/11-extensions.md#extending-base-types), SPEC 5.5.1) |
| `E3192` | 'class extends …[]': '…' is a type of this file - an extension of arrays names a type parameter for the element type, not a type: write 'class extends T[]' (`class extends Dog[]` of a class, an interface or an enum of the same file) |
| `E3193` | 'class extends …[][]': an extension of arrays is written 'class extends …[]' - it extends every array, also an array of arrays ('…' is 'int[]' for an 'int[][]') |
| `E3194` | 'class extends array' is written 'class extends T[]': it extends every array, and 'T' names the element type inside the block |
| `E3195` | 'class extends …': '…' is a generic class - the extension names its type parameters: 'class extends …<…>' |
| `E3196` | 'class extends …<...>': '…' is not generic, so the extension names no type parameters |
| `E3197` | 'class extends …<...>': '…' has … type parameter(s), the extension names … |
| `E3198` | 'class extends …<…>': '…' is a type - the names in '<...>' are the type parameters of '…' as the block calls them, not type arguments (an extension for one type argument is not supported): write 'class extends …<T>', it extends every … (`class extends List<int>`, `class extends List<Dog>` of a class, an interface or an enum of the same file) |
| `E3199` | `[RawList]` stands twice before the same field |
| `E3200` | `[RawList]` stands before a field, the array that holds the elements - not before a class, a constructor, a method or a property ([RawList](../language/09-interfaces-and-generics.md#rawlist)) |
| `E3201` | `[RawList]` stands before an array of the object with one dimension (`private T items[]`) - '…' is none (no array, `static`, an array of arrays) |
| `E3202` | `[RawList]` takes the name of the field with the number of elements as a text (`[RawList "count"]`) - or nothing: then all elements of the array count |
| `E3203` | `[RawAdd]` stands twice before the same method |
| `E3204` | `[RawAdd]` stands before a method of the object (`public undefined Add(T value)`) - not before a class, a constructor, a field, a property, an operator, a static method or a specialization (`Add<int>`: the attribute of `Add` counts for it) ([RawAdd](../language/09-interfaces-and-generics.md#rawadd)) |
| `E3205` | `[RawAdd]` takes nothing behind its name - the array and the number of elements are those of `[RawList "count"]` |
| `E3206` | `[RawAdd]` stands before a method with one parameter, the new element - '…' has … |
| `E3207` | `[RawAdd]` before '…': the parameter '…' is a reference - the new element is a value |
| `E3208` | The result of a lambda type has no width: write '… lambda' without '[…]' and give the width where the result is stored ('…[…] x = f()') |
| `E3215` | A comparison alone does nothing: '…' assigns, '…' assigns with a checked cast ('!' touches its value, a space before the '=') (`b!=1` or `b == 1` as a statement of its own) |
| `E3216` | Expected an expression after 'catch' on its line ('catch F()', 'catch IOException F()'); a block is handled with 'try { ... } catch (e) { ... }' (`catch` alone, `catch { ... }`) |
| `E3217` | 'catch (e) { ... }' handles a block and has none here: it stands behind 'try { ... }' or inside a block whose rest it handles ('catch' in front of an expression has no block) |
| `E3218` | 'catch …(...) { ... }' stands at the top level of a file, not inside a block, a class or a namespace (`catch threads`, `catch terminate`) |
| `E3219` | A declaration cannot stand behind 'catch': write 'var x = catch F()' |
| `E3220` | 'record' is called 'frozen': write 'frozen … { ... }' (the word for an unchangeable class until 1.1.2027) |
| `E3221` | 'frozen' comes first: 'frozen defined int xs[]' - a frozen array whose elements are never undefined (`defined frozen int xs[]`) |
| `E3222` | 'frozen' stands once in front of an array type (`frozen frozen int xs[]`) |
| `E3223` | 'frozen' stands in front of an array type - '…*' is a pointer (`frozen int* p`) |
| `E3224` | 'frozen' stands in front of an array type: 'frozen … xs[] = [...]' - a variable that is set once is 'readonly', a class whose objects never change is 'frozen Name { ... }' (`frozen int x = 1`) |
| `E3225` | A frozen array gets its elements when it is made, not its length: 'frozen … …[] = [...]', or fill an array without 'frozen' and copy it ('copy!frozen …[] x') (`frozen int xs[5]`) |
| `E3226` | A frozen array has an element type: 'any' elements could be anything, also what changes ('frozen int xs[]', 'frozen string names[]') (`frozen any xs[]`) |
| `E3227` | Something is missing at the end of the line: the next one begins with 'print' (`int y = 3 +`; only in the editor - a build reports `E3041` at the token of the next line) |

### E4xxx - Resolver: names, types, declarations

| Code | Message |
|---|---|
| `E4000` | Another error in names, types or declarations (general) |
| `E4001` | '…' is already declared as extern |
| `E4002` | '…' is already declared as an enum |
| `E4003` | '…' is already declared as a class |
| `E4004` | Enum member '….…' is already declared |
| `E4005` | Enum member '….…': the value must be an int literal (arbitrary expressions are not evaluated here). |
| `E4006` | Class '…' is already defined |
| `E4007` | Interface '…' is already defined |
| `E4008` | Class '…' cannot have multiple base classes ('…' and '…') |
| `E4009` | '…' of class '…' is neither a known class nor a known interface |
| `E4010` | Class '…' does not implement interface '…' completely (missing method '…' with … parameter(s)) |
| `E4011` | Class '…' is not generic, so it does not accept type arguments in angle brackets |
| `E4012` | Class '…' is generic with … type parameter(s) - 'new …<...>' needs explicit type arguments for it (got: …) |
| `E4013` | Type argument '…' for type parameter '…' of '…' does not satisfy any of the 'where' conditions (…) - at `new`, at a base, at the call of a generic method, at a declared type, a cast and `is of` (reported by the type checker, in lax mode too); '…' is a method of arrays 'where … is …' - the element type '…' of this array does not satisfy it; '…' is a method 'where … is …' - the type argument '…' for '…' does not satisfy it |
| `E4014` | 'lambda …<...>' (selector) needs the reflection library: #import "reflection" |
| `E4015` | Unknown type '…' in 'lambda …<…>' |
| `E4016` | Unknown type '…' |
| `E4017` | A bit width is only valid for 'int'/'float', not for '…' |
| `E4018` | Invalid bit width … (allowed: 8/16/32/64) |
| `E4019` | '…' is already declared in this scope |
| `E4020` | (no longer reported: `try Name(...)` for functions registered as "tryable" is gone, see `E3036`; the code is not used again) |
| `E4021` | '…' is an instance member - it is not reachable in a static method or static field initializer without a bound 'this' |
| `E4022` | Unknown identifier '…' |
| `E4023` | 'readonly …' needs an initializer (or an array size) |
| `E4024` | '…[…]' expects … elements, but the array literal initializer has … |
| `E4025` | 'return' outside of a function/method |
| `E4026` | 'break' outside of a loop ('while'/'for'/'foreach') |
| `E4027` | 'break' cannot be used to leave a 'finally' block |
| `E4028` | 'continue' outside of a loop ('while'/'for'/'foreach') |
| `E4029` | 'continue' cannot be used to leave a 'finally' block |
| `E4030` | Unknown exception type '…' |
| `E4031` | Internal error: 'class extends …' was not merged (the program must be produced by Parser.Parse()/ParseMultiple()). |
| `E4032` | Unexpected statement … at this position |
| `E4033` | A constructor with … parameter(s) is already defined in this class (an overload needs a different number of parameters). |
| `E4034` | Method '…' with … parameter(s) is already defined in this class (an overload needs a different number of parameters). |
| `E4035` | Parameter '…' without a default value must not follow an optional parameter (optional parameters must be contiguous at the end). |
| `E4036` | 'base(...)' is only valid in a class with a base class |
| `E4037` | 'this' is not valid in a static method or static field initializer (no instance bound) |
| `E4038` | 'base' is not valid in a static method (no instance bound) |
| `E4039` | 'base' is only valid inside a class with a base class |
| `E4040` | 'take' is only valid as an argument of a call or on the right of '=' / 'var x =' (SPEC 2.2) |
| `E4041` | '…' is only valid inside an 'unsafe' block |
| `E4042` | '…' has no member '…' |
| `E4043` | 'take' needs a holder: a variable, a field or an array element (not a pointer) |
| `E4044` | Unknown class '…' |
| `E4045` | '…' is not generic, so it does not accept type arguments in angle brackets |
| `E4046` | 'new Type[...]' needs a size at least for the first dimension (e.g. 'new int[3]' or 'new int[3][]' - not 'new int[]'). |
| `E4047` | Unknown expression type … |
| `E4048` | 'try …(...)' expects … |
| `E4049` | (no longer reported: `try Name(...)` for functions registered as "tryable" is gone, see `E3036`; the code is not used again) |
| `E4050` | '…' is a COPY of the outer variable inside the lambda (capture) and cannot be assigned there (declare a new local variable with a different name) |
| `E4051` | '…' is 'readonly' and cannot be assigned after its declaration; a `readonly` variable given to a `ref` parameter (copy the value to a variable) |
| `E4052` | '….…' is 'readonly' and can only be assigned inside a constructor of its class or of a class derived from it (`this.f = ...` outside a constructor; `obj.f = ...` where the class of `obj` is known - the type checker checks the member of that class, an error in lax mode too); a `readonly` field, also a static one, given to a `ref` parameter (copy the value to a variable) |
| `E4053` | '*' as an assignment target is only valid inside an 'unsafe' block |
| `E4054` | Invalid assignment target |
| `E4055` | '…' was already captured in this 'fire' |
| `E4056` | Class '…' has no static member '…' |
| `E4057` | '….…' is an instance member - it needs an object, not the class name |
| `E4059` | Field '…' of class '…' needs a type: a field is not declared with 'var' (use the type it holds, or 'any' if every type is allowed) |
| `E4060` | Property '…' of class '…' needs a type (use the type it holds, or 'any' if every type is allowed) |
| `E4061` | '…' is generic with … type parameter(s), not … |
| `E4062` | '…' is ambiguous: … (more than one '#using' or imported library brings it); write the full name |
| `E4063` | Method/Property '…' of class '…' implements interface '…' and must be public, not … (a member of an interface is public) - also one without an access modifier: it is private, write `public` |
| `E4064` | Class '…' does not implement interface '…' completely (missing property '…' with '…') (also a property without the `set` or `get` the interface names) |
| `E4065` | '…' of class '…' is a field - interface '…' wants a property '…' with '…' |
| `E4066` | Property '…' of class '…' is '…', interface '…' declares it as '…' (a type that does not fit: another value type or unit, a class the getter's type does not derive from, a different type with `get; set;`, `defined` missing on a getter; since phase 2 of TYPING type arguments by the interface's declared variance, invariant without one: a `List<Dog>` getter for `List<Animal> A { get; }`) |
| `E4067` | '…' of interface '…' is not a known interface (an interface can only extend interfaces) |
| `E4068` | Interface '…' extends itself (… -> … -> …) |
| `E4058` | 'var …' needs an initializer: the type of a 'var' comes from its value (or declare it with a type: 'int …') |
| `E4069` | The parameter '…' of the inline C function '…' cannot be 'ref' (take a pointer) |
| `E4070` | The parameter '…' of the inline C function '…' needs a type (int, float, bool, char, string, byte[], any or a pointer) |
| `E4071` | The parameter '…' of the inline C function '…' has a type C cannot take (int, float, bool, char, string, byte[], any or a pointer) |
| `E4072` | The inline C function '…' has a result type C cannot give (int, float, bool, char, string, any, a pointer or undefined) |
| `E4073` | The initialiser of the static field '…' reads the field itself - it is still undefined there |
| `E4074` | (no longer reported: static initialisers run in the order of their dependencies, a field may read one declared later - a cycle is `E4078`) The initialiser of the static field '…' reads '…', whose initialiser only runs later ... |
| `E4075` | '…' is in several imported libraries (…) - write the full name |
| `E4076` | '…' of class '…' is both a static method/field/property and an instance method/field/property (the other one: line …) - give one of them another name (a name is static or for instances, for every kind of member; also over base classes; in a package the package is not built) |
| `E4077` | '…' is declared twice in class '…' (the other one: line …) - a field or a property has one declaration (two fields, two properties, or a field and a property of one name, both static or both for instances) |
| `E4078` | The initialisers of static fields need each other in a cycle: … - each one needs the value of the next one first; break the cycle (set one of them later, e.g. in a static method) (`static int x = B.y` and `static int y = B.Get()` with `Get() { return A.x }`: `A.x -> B.y -> (through B.Get()) A.x`; [static fields](../language/08-classes.md)) |
| `E4079` | The initialiser of the static field '…' reads the top-level variable '…' - static fields are initialised before the top-level code runs, so it is still undefined there (make it a static field, or set the static field in the top-level code) |
| `E4080` | 'replace' assigns a field - '…' is a variable (its old value goes with its scope; to destroy it now: 'delete …' and then the assignment) |
| `E4081` | '….…' is 'static readonly' - only its initializer sets it (`ClassName.field = ...` or `this.field = ...` of a `static readonly` field) |
| `E4082` | 'this' in a lambda without 'on' - a lambda does not capture 'this' (bind it: 'func (...) on this => ...') ([lambdas](../language/12-lambdas.md#on-a-lambda-with-an-object); a nested lambda does not see the binding of the lambda around it; `(() => this.n) on obj` is bound) |
| `E4083` | 'base' in a lambda without 'on' - a lambda does not capture 'this' (bind it: 'func (...) on this => ...') |
| `E4084` | '…' is an instance member - a lambda without 'on' has no 'this' (bind it: 'func (...) on this => ...') (a field, property or method of the class around used without `this.` in a lambda without `on`) |
| `E4085` | Method/Property '…' of class '…' is 'override' without an access modifier - an override writes the access of the member it overrides: '… override ...' (SPEC 5.1.1) |
| `E4086` | Method/Property '…' of class '…' is …, but the member it overrides in '…' is … - an override has the access of the member it overrides |
| `E4087` | Method/Property '…' of class '…' overrides the one of '…', which is private - a private member cannot be overridden (make it protected or public there) (also a member without a modifier: it is private) |
| `E4088` | Cannot assign a value of type '…' to '…' of type '…': an array of int[8] cannot be stored where an array of … is declared - an array keeps the element type it was made with (an array of `int`, `float`, `bool` or `char` that has its element type already - made by `new int[n]`, or the value of a variable, field, parameter or call that declares one, not a literal - goes only where the same kind, width and unit are declared: `int[8] w[] = new int[2]`, `float f[] = new int[2]`, `int:cm c[] = plain`; write `int[8] w[2]` or `new`-less allocation with the declared type. Always an error; where the type of the array is not known (`any`) the same is the `ArgumentException` "An array of int cannot be stored where an array of int[8] is declared." at run time. SPEC 8.4.2) |

### E5xxx - Bytecode compiler

| Code | Message |
|---|---|
| `E5000` | Another error while the bytecode is made (general). `This function is too long: ...`: the operands of the bytecode have 16 bits - a jump reaches 65535 bytes, a function has at most 65536 constants (numbers, texts, names; the top level of a program is one function). Split it. The code of a script outside of its classes is one function too and has a message of its own: `The code of the script outside of its classes is too long: ...` - move parts of it into methods. The constants of a long array literal do not count |
| `E5001` | Only the first 16 parameters of a method can be 'ref'. |
| `E5002` | Internal error: 'class extends …' was not merged (the program must be produced by Parser.Parse()/ParseMultiple()). |
| `E5003` | Statement … is not supported. |
| `E5004` | 'base' is only valid as 'base.Method(...)', not as a standalone value. |
| `E5005` | (no longer reported: `try Name(...)` for functions registered as "tryable" is gone, see `E3036`; the code is not used again) |
| `E5006` | Expression type … is not supported. |
| `E5007` | A lambda can capture at most 255 outer variables. |
| `E5008` | A 'ref' argument is only possible for the first 16 arguments of a call. |
| `E5009` | `flat`/`copy` as an argument is only possible for the first 16 arguments of a call. |
| `E5011` | 'base.Method(...)' outside of a class with a base class - the resolver should have caught this. |
| `E5012` | '…' is a native function and can only be called directly (…(...)), not used as a value. |
| `E5013` | '…' is a function declared extern and can only be called directly, not used as a value. |
| `E5014` | Invalid assignment target for the bytecode compiler. |
| `E5015` | Cannot assign to '…' - it is a native function. |
| `E5016` | Cannot assign to '…' - it is a function declared extern. |
| `E5017` | 'take' needs a holder: '…' is not a variable or a field. |
| `E5018` | Invalid target for '++'/'--' in the bytecode compiler. |
| `E5019` | '++'/'--' on '…' is not possible. |
| `E5020` | '&' can only be applied to local/global variables or object fields. |
| `E5021` | '&' can only be applied to variables or object fields (not a valid address target). |
| `E5022` | Coercion target … is not supported. |

### E6xxx - Linker: the program and its libraries put together

| Code | Message |
|---|---|
| `E6000` | Another error while the program and its libraries are put together (general) |
| `E6001` | The library '…' is not available on the target '…' (available: …). |
| `E6002` | The native function '…' of a package is written in C++: it is only available in a native build (`fire native`), not in the virtual machine. |
| `E6003` | '…' uses a member of a class of another module that this version of the module does not have: the field or property, the method (its name or its number of arguments) or the constructor (its number of arguments) - with the module, the class and the member, and where to look (a package of the store older than the source that uses it: `forge install-standard`). See [the link check](#the-link-check-e6003). |
| `E6004` | The package '…' has device drivers (…), but the program adds none of them: DeviceManager.AddDriver(new …()) - importing a package registers no driver. A **warning**, in lax and strict mode (the build goes on), at the `#import` line. See [device drivers that are imported, not added](#device-drivers-that-are-imported-not-added-e6004). |

#### The link check (`E6003`)

A program is checked in one go with everything it uses - the prelude, the packages it imports, the libraries of the project - but the type checker reports only the errors of
the program's own files: the rest was checked when it was built. That holds while the libraries and packages are of one build. It does not when a package of the store is older
(or newer) than the library that uses it - typically `spark.circuit` of a checkout, which writes `this.Schematic.ReadOnly = x` on a `UI.CircuitView`, with a `circuits.ui` in the
store from before the member was renamed (`readOnly`). The build used to go through and the program ended at the first use with `Field 'ReadOnly' does not exist on an instance of
'UI.CircuitView' (and there is no 'set_ReadOnly' property either)`.

Now the build ends: **`E6003`**, in lax mode too (it is no judgment about types - the program would be wrong whatever one thinks of its types), in the VM and natively, with `source`,
`static` and `shared`, with the file and line of the **first** use, one error for each module, class and member:

```
spark.circuit/circuit.fire(267): error E6003: 'spark.circuit' assigns the field or property 'ReadOnly' of 'UI.CircuitView' (module circuits.ui), which this version of circuits.ui does not have - the installed package is probably older than the source it was built against: run 'forge install-standard' (or 'forge install <folder>')
```

What is checked is what the type checker says of a source of one module about a class (or interface) of **another** module: a field or property that the class - or one of its base classes,
also in a third module - does not have (read or assigned), a method of a name it does not have, a method or a constructor that takes other numbers of arguments than the use gives.
The static type of the receiver decides, as in a single script. What is not checked: `any` and values whose type is not known (the run time decides, as before), `Reflect.*`, JSON,
markup bindings, expression trees, and the sources of one module among themselves. The message names the module and what to do: for a package of the store, to install the current
one (`forge install-standard` for a standard package; when forge has a `Source/` folder next to it the message says that this folder can be older than the checkout, or that it
differs from what is installed); for a library project of the solution, that the two do not fit and one of them has to change; for the prelude, that this forge is older than the sources.
A missing static member is `E4056` of the resolver, as before.

#### Device drivers that are imported, not added (`E6004`)

A package can offer drivers of the device framework (`"drivers": ["UsbDriver"]` in its project, the standard packages `usb`, `gpio`, `i2c`, `spi`). Importing it
**registers nothing**: the program adds the driver itself, `DeviceManager.AddDriver(new UsbDriver())` ([Devices](../devices/README.md#drivers-in-packages-and-the-device-manager-of-spark)).
A program that forgets it finds no device of the package (`DeviceManager.Get("usb:sim")`). So a program that imports such a package and makes none of its objects gets
the warning at the `#import` line:

```
warning E6004: The package 'usb' has device drivers (UsbDriver), but the program adds none of them: DeviceManager.AddDriver(new UsbDriver()) - importing a package registers no driver (line 2)
```

(in a project with the file, `main.fire(2): warning E6004: ...`; forge serve shows it in the Error List of spark). The rule is static and looks at the whole program - its
files, the libraries of the project, the other packages it imports, not the driver package itself: no warning when somewhere a **`new`** makes a class of the package
or a class derived from one - `AddDriver(new UsbDriver())`, a driver kept in a variable or a field and added later, a method that adds it (also one that is not called),
a class derived from the driver, a library of the project that adds it - or when a **static member** of a class of the package is used with the class's name
(`Gpio.Board.Chips()`): a program that uses the package directly (`new Gpio.Pin("sim", 1)`, `new I2c.Bus("sim")`, `new Spi.Device("sim")`) needs no driver.
Not looked at: a driver made with `Reflect.New` or by a native - there the warning stays.

The warning is only for **programs** (a single file, a project of type app, console or gui) and only for the `#import`s of the program's **own files**, once per
package (its first `#import`): a library project may import the package for its types and leave the registration to the program that uses it, and a package that a
library or another package imports (`circuits` needs `gpio`, `i2c`, `spi`) is not the program's choice. `devices` itself has no drivers of a package (its
`SerialDriver` is the default). There is no switch to silence it; a program that means to use only the types of the package (and gets its devices otherwise) can
live with it, or make the driver (`new UsbDriver()`) where it would add it.

### E7xxx - Native build

| Code | Message |
|---|---|
| `E7000` | Another error of the native build (general) |
| `E7001` | The native generator cannot translate this program |
| `E7002` | The C++ compiler of the native build reported errors |
| `E7003` | The configuration of the native build cannot be used |

### E8xxx - Markup (`.fxml`, [docs/ROADMAP_FXML.md](../ROADMAP_FXML.md))

The problems of a `.fxml` file: `forge ui` and the build print `Name.fxml(line,column) E8030 message` (the column counts characters from 1: the tag or the attribute the problem belongs to), serve's `markupModel` reports
`{"line","column","code","message"}`, the Error List of the editor and `forge generate` show the code. One file gives all its problems at once, in the order of the file. The **warnings** of a markup file (`E8053` and `E8056`, below) are printed by the build in the form of the other warnings with the column: `Name.fxml(line,column): warning E8053: message` (`forge ui` prints `Name.fxml(line,column) warning E8053 message`); the build goes on. The elements of the markup are the annotated classes of the packages
([phase 8 of the roadmap](../ROADMAP_FXML.md): there is no other table and no old reader): where forge cannot find their sources, no markup file can be translated (`E8090`, below).

**The text itself (the parser; the rest of the file is still read):**

| Code | Message |
|---|---|
| `E8001` | An end tag without an open element. |
| `E8002` | An end tag that is not the one of the innermost open element. |
| `E8003` | The text ends inside open elements. |
| `E8004` | An attribute value without its closing quote. |
| `E8005` | A mistake in a start tag (a value without quotes, no space between attributes, a [switch](../ui/markup.md#switches) with a value: `!Enabled="true"`). |
| `E8006` | An attribute that is there twice (also as a switch: `Docked !Docked`). |
| `E8007` | A character that does not belong in a name, a `<` that starts no name. |
| `E8008` | No root element, or several. |
| `E8009` | An entity that is not one of the five (`&amp;` `&lt;` `&gt;` `&quot;` `&apos;`) or a character reference that is no number. |
| `E8010` | A comment, a CDATA section, an instruction or a declaration without its end. |
| `E8011` | More elements nested than a markup file may have. |
| `E8012` | A prefix that no `xmlns:` declares (not issued any more: it belonged to the old reader; Bind says `E8031`). |

**The document (the root):**

| Code | Message |
|---|---|
| `E8020` | The root cannot be: a part of another element (a `ToolWindow`, a `Document`, ...). The root is `Window`, `View` or any element that stands for itself (`<Stack Class="Toolbar">`). |
| `E8021` | The root has no attribute 'X' (known: Class, Base, namespace, namespace:prefix, Binding, DataType, Title, Width, Height, UIRoot.X). |
| `E8022` | The root needs `Class="..."`, or the class name is no name. |
| `E8023` | A namespace (`namespace="..."`, `namespace:p="..."`) that is no name, or the prefix `local` bound again. |
| `E8024` | `Width` or `Height` of the root is no positive whole number. |

**Elements:**

| Code | Message |
|---|---|
| `E8030` | Unknown element 'X' (with `Did you mean 'Y'?` when a name is near). A prefixed element is a class of the namespace the prefix stands for that has `[Markup]`. |
| `E8031` | Unknown prefix 'p': bind it on the root (`namespace:p="Name.Space"`); `local` is the namespace of the markup. |
| `E8032` | 'p:X' is no markup element: the class exists, give it the attribute `[Markup]`. |
| `E8033` | A part where it does not belong ('X' can only be inside Y), an element in a container that holds only parts. |
| `E8034` | 'X' cannot contain elements / contains at most N elements / contains only one element. |
| `E8035` | 'X' cannot have text content, or the text is given twice (attribute and content). |
| `E8036` | An element of a package other than `ui` written without its prefix (`<DockManager>`, `<CodeEditor>`): bind the namespace on the root (`namespace:dock="UI.Docking"`) and write `<dock:DockManager>`. The hint names the prefix that is bound already. |
| `E8037` | A class that contains itself or derives from itself: the markup of `A` uses `B` (or has `B` as its root) and `B` leads back to `A` (the chain is in the message). |

**Attributes:**

| Code | Message |
|---|---|
| `E8040` | 'X' has no attribute 'Y' (with a hint at the nearest name). |
| `E8041` | The attribute has a new name ('Y' is now called 'Z'). |
| `E8042` | A name (`Name="..."`) that is no name, is used twice, or is taken by the generated class; a `Name` on the root element of an element root (the root is the object itself). |
| `E8043` | A handler (`OnClick="..."`) that is no method name, is a name that is already used, or one method that handles events with different parameters. |

**Values:**

| Code | Message |
|---|---|
| `E8050` | The text is no value of the attribute's kind ('Visible' needs true or false, not 'maybe'; `Binding` of the root needs `lax` or `strict`), or a number whose unit does not fit the member (`A value in 'kg' does not fit 'HoverDelay' in 'ms'`, [values with a unit](../ui/markup.md)). A **warning**: a whole number that may lose its fraction in the unit of the member. A text that a converter class reads (`static T Parse(string)`) is not checked here: only the program knows it, see [converters](../ui/markup.md#converters-lax-and-strict). |
| `E8051` | The syntax of `{...}` or `[Type ...]` is wrong (a converter, a mode, an argument that is missing; `RelativeSource=` that is none of `Self`, `Parent`, `TemplatedParent`, `Ancestor:Type[:n]`, a level that is no whole number from 1, `ElementName` and `RelativeSource` together). |
| `E8052` | The kind of value does not fit the attribute, or it has none and is no `bool` property ([switches](../ui/markup.md#switches)) (`{I18n ...}` for a number, a plain text for a list, for code or for `DataContext`). |
| `E8053` | A reference to something that is not there: a style, a template, a data template, a view, a converter, an element of `ElementName`, a type of `RelativeSource=Ancestor:Type` that is no element. A **warning** (the file is built nevertheless; printed as `win.fxml(5,23): warning E8053: ...` by `forge ui` and by the build of a project, in the report with `severity`, `line` and `column`, shown by the editor service as a warning in the Error List and as a yellow squiggle): an ancestor of that type that is not in the file (window roots), a first step of a binding path that the class of `Self` / `ElementName` / `Ancestor` does not have - in the strict mode (`Binding="strict"`) that one is an error for `Self` and `ElementName` ([binding sources](../ui/markup.md#binding-sources-the-data-context-elementname-relativesource)). A path that names no member of a source that the translator does not know (the data context, unless `DataType` declares it: `E8056`) is no message in the lax mode and a `MissingMemberException` at run time in the strict mode ([broken bindings](../ui/markup.md#broken-bindings-what-happens)). |
| `E8054` | A binding where there can be none (no path, in a template where it belongs to the item or the control, on an attribute that is set by a method; `RelativeSource=TemplatedParent` outside a `ControlTemplate`, `RelativeSource` on a `CollectionView`, `TwoWay` without a path). |
| `E8055` | `DataType="..."` (on the root or a `DataTemplate`) names no class: the class does not exist in the project or its libraries, it is an enum, the text is empty (a prefix that is not bound is `E8031`). A document that is bound without the classes of a project (`forge ui` on a file without `--project`) cannot tell and says nothing ([a declared data type](../ui/markup.md#a-declared-data-type)). |
| `E8056` | A binding path that names no member of the declared data type (`DataType` of the root, of a `DataTemplate`, the element type of the list's `ItemsSource`, an inner `DataContext`): `'App.Cart' has no member 'Totl'`. A **warning** in the lax mode (printed like `E8053`), an **error** in the strict mode. Only where the class is completely known; the paths of `ElementName` / `RelativeSource` bindings are `E8053`. |

**Resources (`<Resources>`):**

| Code | Message |
|---|---|
| `E8060` | A resource that is none, or without its key or type, or a key that is used twice. |
| `E8061` | A style that cannot be: no target, a setter or trigger that does not fit it, two styles without a key for one target, `BasedOn` that does not exist or is a circle. A `Target` is `Button`, `prefix:Tag` of an element of a bound package (`dock:DockManager`) or of a class of the project with `[Markup]` (`local:Toolbar`). |
| `E8062` | A control template or data template that cannot be: not exactly one root element, a part that does not exist, a rule that is not allowed inside it. |

**Property elements (`<Owner.Member>`):**

| Code | Message |
|---|---|
| `E8070` | A property element that cannot be: written without `Owner.Member`, at a place where no element has the member (the root, or inside another owner), of an owner that is not the element or one of its bases (`<Button.Text>` inside a `StackPanel`), a member that does not exist, with attributes, or given twice (as an attribute and as an element, or as two elements). |
| `E8071` | The content of a property element does not fit the member: empty, text and elements together, elements for a member that holds a text or a number, more than one element for a member that holds one object, an element of the wrong class (`'Label' is no App.Series`). |

**The sources of the packages (the environment of the markup):**

| Code | Message |
|---|---|
| `E8090` | The sources of the packages `windows`, `ui`, `ui.docking`, `ui.code`, `ui.host`, `markdown` and `circuits.ui` were not found: put them in `Source/` next to forge, or set `FIRE_MARKUP_SOURCES` to the folder that has them (the `packages/` of the repository). The elements of the markup are the annotated classes of these packages, so without their sources forge translates no `.fxml` - it does not fall back to anything. It is one problem at line 1, column 1 of every markup file (`Name.fxml(1,1) E8090 ...`), also in the build of a project, in `forge generate`, in serve's `markupModel` (nothing is offered then), and `forge markup-schema` exits with 2. A `FIRE_MARKUP_SOURCES` that is set must itself have `ui/00_core.fire`; it is then the only place looked in, and the message says so. A distribution (`package-dist`) ships `Source/`; a forge built from the repository finds the `packages/` next to `native/`. |

### TCxxx - Type checker ([Gradual typing](../spec/TYPES.md))

Which mode decides (`--types`, the project setting `typeChecking`, `#lax` / `#strict` in a file) depends on what the checker knows:

- **A value of a type the checker knows does not fit where it is stored: always an error, in lax mode too (since 13 December 2026).** `TC001` (variable, field, property, element of an array or a list, return of a lambda stored in a typed variable), `TC002` (argument, also the parameter of a lambda), `TC003` (return value): `int n = "x"`, `int k = 2.5`, `K.Twice("two")`, `a[0] = "x"` for an `int[]`, `bool b = 3`, an enum value into an `int` and back (`int n = Color.Red` - write `Color.Red!int`; `Color c = 1` - write `1!Color`). What lax mode converts silently stays silent (an int into a float, a number into a string by `TC034`/`TC037`, an `int` literal into a `byte`); only the cases that were a `TC001`-`TC003` warning are errors now. An array that is stored where another element type, width or unit is declared is `E4088`. Since phase 2 of [TYPING](../spec/TYPING.md) (one relation) the same codes cover the type arguments and the arrays, with the reason after a colon: invariant type arguments (`List<Dog>` into `List<Animal>`: "its type argument 'Dog' is no 'Animal' - the type arguments of 'List' are invariant; a reader takes an 'IReadOnlyList<Animal>' or an 'IEnumerable<Animal>'"), an interface's declared `out T`/`in T` ("('out Dog' of 'ISource': a downcast ...)"), invariant arrays ("an array of 'Dog' is no array of 'Animal' - arrays are invariant: an array keeps the element type it was made with"), an array, a buffer or a string into an `IEnumerable<T>` or an `IReadOnlyList<T>` of another element type ("an array of 'int' is an 'IEnumerable<int>', no 'IEnumerable<float>' - no conversion inside a container"; the same with 'IReadOnlyList' since 21.12.2026), an array into another interface ("an array of 'int' is an 'IReadOnlyList<int>' and a 'class', no 'IComparable'"), a string into `class` ("'class' takes an object, an array or a buffer - a string is none"), and lambda types `<in P…, out R>` ("parameter 1 is 'Dog', the target's 'Animal' - a lambda takes at least what its target is called with"). No new code.
- **A value whose type is not known** (`any`, `class`, an element of a raw `List`, a call on `any`, ...) into a specific type without a cast (`int n = anyValue`; since phase 2 of TYPING also `class` into a `string` and `any` into a byte buffer `byte b[]`): a warning in lax mode, an error in strict mode (the texts "... without a cast - write 'x!int'"). The program is still checked at run time (`ArgumentException`).
- A condition that is no `bool`, a range bound that is no number, a unit that does not fit (`TC006`), a generic method whose type arguments do not fit, and the other codes below that do not say "an error in lax mode too": a warning in lax mode, an error in strict mode; the code is the same.

| Code | Message |
|---|---|
| `TC001` | Cannot assign a value of type '…' to '…' of type '…' (assignment, initializer, field, element, property: an error in lax mode too since December 2026, see above) / Cannot assign a value of type 'int' to 'b' of type 'byte': an 'int' is not proven to fit a 'byte' (0 to 255) - write 'n!byte' (throws if it does not fit) or 'n$byte' (cuts it) / … is not proven to fit an 'int[32]' (…): 0xFF202020 is the number 4280295456 in an 'int' - declare 'int[32] c', or write 'c$int[32]' (its low 32 bits) (a variable, parameter, field or property whose declaration is all that is missing: it has no initializer, or one that fits; without a pattern with the top bit: … - declare 'int[32] n', or write 'n$int[32]' (cuts it) or 'n!int[32]' (throws if it does not fit)) / … 3000000000 never fits the 'int' of this program (-2147483648 to 2147483647) - declare 'int[64]', or write '3000000000$int' (cuts it) (with `#intwidth 32` or `16`; the operand of `+=` too) / … goes into a 'word' only by a cast … / a float goes into an 'int' only by a cast … / 256 never fits a 'byte' (0 to 255) - write a value in range, or '256$byte' / a number becomes a char only by a cast … / … nothing is converted inside a container: write 'copy!byte[] x' … or 'copy$byte[] x' (a narrowing store of a number without a cast - a narrower width, `word` ↔ `int`, `word` → `byte`/`float`, `float` → `int`, `int` → `char` - and an array or a list of another number kind; [TYPING](../spec/TYPING.md) 4.1, 4.2, since phase 3 (December 2026) an error in both modes; the same texts as `TC002`/`TC003` for an argument and a return value) / Cannot assign a value of type 'any' to an operand of '&&' of type 'bool' without a cast - write 'x!bool' ... (an operand of type `any` of `&&`/`||`: a warning in lax mode, an error in strict mode, since 14 December 2026) / Cannot assign a value of type 'any' to a condition of type 'bool' without a cast - ... / ... to the operand of '!' of type 'bool' without a cast - ... (a condition - `if`, `while`, `for`, `do`, `?:` - or the operand of `!` of type `any`: the same, since 14 December 2026; before, nothing was reported there; a condition or a `!` of a known type that is no `bool` is `TC002`). The comparison of an object (`x != undefined` of an interface, `a == b` of two classes) is a `bool`, not `any`, unless a class that can be the object declares that operator (`operator==` for `==`, `operator!=` for `!=`; the same for `<`...): the type checker reads every source of the run - the prelude, the packages, the libraries and the program - and knows the operators up front; for an interface it asks the interface and every class that implements it, for a class itself and the classes derived from it, for an `any` or `object` on the left every class; only then the result is `any` (the operator may return anything), and a condition of it is `TC001` ([SPEC 5.11](../spec/SPEC.md#511-operator-overloading), DECISIONS Nachtrag 14.12.2026 (5) G). For a value whose type is a class or an interface and a target that is a class or an interface it is not, does not derive from and does not implement (or extend), always an error, in lax mode too since December 2026: Cannot assign a value of type '…' to '…' of type '…' without a cast (a downcast: '…' derives from / implements / extends '…') - write 'x!…' where the value certainly is one (an interface or a base class into a class below it: `Circle c = shape`), or Cannot assign a value of type '…' to '…' of type '…': '…' does not derive from / does not implement / does not extend '…' [- write 'x!…' where the object certainly is one] (no relation; the hint where a cast could succeed). The same texts are `TC002` for an argument and `TC003` for a return value. Arrays and generic objects, always an error: Cannot assign a value of type 'Shape[]' to '…' of type 'Circle[]' (a downcast: … / '…' does not derive from '…'): an array of '…' is no array of '…' - the element type of an array stays at run time; make a '…[]' and copy the elements [with 'x!…'] / Cannot assign a value of type 'List<Shape>' to '…' of type 'List<Circle>': its type argument '…' is no '…' (…) - the type arguments of an object stay at run time; make a '…' and copy the elements [with 'x!…']. A `List<any>` is no `List<int>` (since 19 December 2026, [DECISIONS](../DECISIONS.md) Nachtrag 19.12.2026 option 1, [SPEC 5.8](../spec/SPEC.md#58-generic-classes-class-namet)), always an error where a `new` or a class that is not generic itself goes where a type argument is fixed: Cannot assign a value of type 'List<any>' to '…' of type 'List<int>': 'new List<any>()' makes a List<any>, and an object keeps the type arguments it was made with - write 'new List<int>()' (another class: … makes an IEnumerable<any> here, … - give 'List' its type arguments). Out of a `generic X` (since 21.12.2026 (7)): Cannot assign a value of type 'generic List' to '…' of type 'List<int>' without a cast: a 'generic List' has whatever type arguments - write 'g!List<int>' where it certainly is one (the cast checks the type arguments), or test it: 'if (g is of List<int> l)' (a warning in lax mode, an error in strict mode; also TC002, TC003) / Cannot assign a value of type 'RawBag' to '…' of type 'List<int>': every 'RawBag' is a List<any> (the type arguments its class gives 'List') - give the base its type arguments (': List<int>') (`class RawBag : List`); a variable, field or parameter declared `List` or `List<any>` is the `ArgumentException` of D10 at run time: Variable '…' is of type List<int>, not List<any> (an object keeps the type arguments it was made with: write 'new List<int>()'). A value whose type is not known - declared `any`, `class`, or a value the checker has no type for (an element of a raw List, a member or call on `any`, a native without a declared type) - into a class, an interface, an enum, `int`, `float`, `bool`, `char`, `word`, `string`, an array of these or a lambda type (a warning in lax mode, an error in strict mode): Cannot assign a value of type 'any' (or: a value whose type is not known here ('any')) to '…' of type '…' without a cast - write 'x!…' where the value certainly is one (or test it: 'if (x is of … y)'); for a generic class or interface with a fixed type argument the cast names the whole type, the test the class (since 19 December 2026, [DECISIONS](../DECISIONS.md) Nachtrag 19.12.2026 (3): `x!List<int>` checks the type arguments at run time - "Cannot convert a value of type 'List<any>' to 'List<int>'.") - write 'x!List<int>' where the value certainly is one (or test it: 'if (x is of List<int> l)'); for an array - write 'x!…[]' where the value certainly is one (the cast checks at run time that it is an array of '…'); for a lambda type - write 'x!lambda' where the value certainly is one (or test it: 'if (x is of lambda<int> l)'): the cast checks the number and the types of the parameters at run time (since 21.12.2026, [DECISIONS](../DECISIONS.md) Nachtrag 21.12.2026 (5); `lambda<T>` with the type argument of `T` - `raw!lambda<string>` at `new Box<string>(raw)`); for a number or a char the hint says that the cast converts - 'x!int' converts it (2.6!int is 3), or test that it is one: 'if (x is of int i)' (`!float`: an int becomes a float, `!char`: 65!char is 'A', `!word`: a number becomes its bits, another width: a float is rounded). Not reported: a value whose expression has an error already, a `throw`. Where `x is of …` narrowed `x` none of these is reported ([SPEC 5.1](../spec/SPEC.md#51-declaration--inheritance)) / Cannot assign the array literal to '…' of type 'string[]': its element N (…) is no string - a literal takes only values of its element type; 'copy!string[] [...]' converts the elements to their text (since 22.12.2026, lax and strict; `TC002` for an argument) / … an array of 'int' is no array of 'any' ('any' is an element type of its own: an array of 'any' is one without an element type, and takes only such an array) (since 22.12.2026; `TC002`, `TC003` at their places) / … 'generic List' is no 'List<int>' - 'generic List' is the type with whatever type arguments, a type of its own inside another type: a cast says which is meant (since 22.12.2026) |
| `TC001` | Element N of the array literal does not fit an 'int' in '…', the finest unit of the elements (it is in '…') (`[9000000000000000000m, 5cm]`; [SPEC 8.4](../spec/SPEC.md)) |
| `TC002` | 'resume' takes no argument: the program goes on behind the 'throw' - what the handler has to say goes into a field of the exception ('e.Port = 8080; e.resume()') / Cannot pass a variable of type '…' to the 'ref' parameter '…' of '…': it must have the type '…' - the method reads and writes the variable itself (`ref` is invariant: also `any`, a base class, an interface, `defined` in both directions, another width - `int[8]`, `byte`, an element of an `int[8][]` for a `ref int`, `float[32]` for a `ref float`, since 26 December 2026 -; an error in lax mode too - use a generic method, `Swap<T>(ref T a, ref T b)`, for every type) / '…' is a property, so it cannot be passed to the 'ref' parameter '…' / Cannot assign a value of type 'any' to parameter '…' of '…' of type 'T' ('where T is of …') without a cast - write 'x!…' (a parameter whose type uses a type parameter with a condition; a warning in lax mode, an error in strict mode) / '…' is a method 'where T is …', and 'T' is 'any' here - cast the elements, 'x!…', or declare their type (a call on a `List<any>`, an `any[]`; the same levels) / '…' asks 'where T is of …', and no argument says what 'T' is - write the type arguments, '…<...>(...)' (a direct call of a method no parameter of which shows `T`; the same levels) / Cannot assign a value of type '…' to parameter '…' of '…' of type '…' (an argument that does not fit: an error in lax mode too since December 2026) / '…' of '…' takes N argument(s), not M / No constructor of '…' takes N argument(s) - it takes … (a method of a fully known class or interface, or `new`, with a number of arguments nothing of that name takes: an error in lax mode too, except a call inside an expression tree); on a string, a char, a number, an enum value, an array or a lambda the same: a built-in method or one of `class extends string` (...) with a number of arguments it does not take - `s.Substring()`; a lambda value whose type is known called with a number of arguments its type does not take - '…' (…) takes N argument(s), not M / takes N to M argument(s) for a lambda with default values: an error in lax mode too, since December 2026) / No overload of '…' of '…' takes (…) - the candidates are …(…), …(…) / No constructor of '…' takes (…) - the candidates are new …(…), … (the type of every argument is known and no overload of that number of arguments takes them - the run time's scores, [SPEC 5.4.3](../spec/SPEC.md#543-overloading-by-parameter-type); an error in lax mode too since 14 December 2026, of the mode in an expression tree; not reported for an argument of type `any`, an object of a base class or an interface where a parameter wants a class below it, a generic parameter, or a virtual call that a derived class's method of that name may take: there the values decide at run time - the `ArgumentException`); the single method of a name of a base-type extension (`class extends string`) gets the argument check of every call for the arguments whose type is known (`"a".Y("s")` with only `Y(int n)`: Cannot assign a value of type 'string' to parameter 'n' of 'Y' of type 'int'; since 14 December 2026) / the operators of a class, where the types of the operands are known (an error in lax mode too since 14 December 2026, [SPEC 5.11](../spec/SPEC.md#511-operator-overloading)): No operator '*' of 'Box' takes (Shade) - the candidates are operator*(int), operator*(Color) (several overloads, none takes the right operand - for `operator[]` the index, for a write the index and the value; a compound assignment `b *= x` the same) / Cannot assign a value of type '…' to parameter '…' of 'operator…' of '…' of type '…' (one operator whose parameter never takes it; a number for a `string` parameter is `TC037`) / No operator '…' of '…' takes (…) - '…' declares no 'operator…', and the built-in '…' takes no object (an object whose class - and no class derived from it - has no such operator; not for `==`/`!=` and a `+` with a string on the right) / The built-in operator '…' takes no object ('int' * 'Box') - an operator of a class is chosen by its left operand only: write the object on the left (an object on the right only; not `==`/`!=` and the `+` of a string). Not reported for an operand of type `any` to several overloads or of a class the checker does not fully know, an interface on the left, a derived class with an overload that takes it; an operand of type `any` to the single operator of its symbol (and an argument of type `any` to the single method of a base-type extension) is what a single method says of it - Cannot assign a value of type 'any' to parameter '…' of 'operator…' of '…' of type '…' without a cast - …, a warning in lax mode, an error in strict mode (since 14 December 2026) / the built-in operators between built-in types, where both types are known (an error in lax mode too since 14 December 2026, [SPEC 1.1](../spec/SPEC.md#11-operators-arithmetic-bitwise--precedence)): The built-in operator '-' takes no string ('string' - 'int') - only '+' joins texts (a string in anything but `+` and the order of two strings) / The built-in operator '<' compares a string only with a string (…) / The built-in operator '*' takes no bool ('bool' * 'int') - write 'b!int' for its number (true is 1, false 0) (`&`/`|`/`#` of two bools: write '&&' for the logical and / '||' / '!=') / The built-in operator '&' takes no float (…) - it takes int, word and char / The built-in operator '+' takes no array / takes no lambda (…). A `char` is its code (an `int`) and goes with numbers; not judged: `==`/`!=` (`TC043`), `??`, `any`, objects, `undefined` / The built-in operator '&&' takes only bools ('int' && 'bool') - write 'n != 0' (an operand of `&&`/`||` whose type is known and no `bool`; the hint `s != ""` for a string, `o != undefined` for an object, an array or a lambda; an error in lax mode too since 14 December 2026) / A condition must be a 'bool', not 'int' - write 'n != 0' (a condition - `if`, also one with an `undefined` branch, `while`, `for`, `do`, `?:` - whose type is known and no `bool`) / The built-in operator '!' takes only a bool ('int') - write 'n == 0' (the operand of `!`; for a string `s == ""`, for an object, an array or a lambda `o == undefined`) - both an error in lax mode too since 14 December 2026, before `TC001` and a warning in lax mode; a `bool` that may be undefined and `undefined` are no error there (three-valued, [SPEC 5.10.1](../spec/SPEC.md#5101-a-condition-that-is-undefined-the-undefined-branch-of-an-if)). A write `b[1] = 5` that only a `string` parameter could take (the run time would make the number its text) stays `TC002`: pass the text explicitly (`5.ToString()`, `"" + 5`) / (since 24 December 2026, [SPEC 4.3](../spec/SPEC.md#43-lambda-types-with-a-signature):) The lambda gets the variable for its parameter '…' by 'ref' ('…'): write '(ref …) => ...' / Parameter '…' of the lambda is a 'ref' parameter, but the lambda is called with a value / Parameter '…' of the lambda is of type 'ref …', but the lambda is called with 'ref …' / Write the type of the 'ref' parameter '…' of the lambda (it has a width or a unit) / Cannot pass a variable of type '…' to the 'ref' parameter N of the lambda '…': it must have the type '…' / Parameter '…' of the lambda is of type '…', but the lambda is called with '…'[: why] - a lambda takes at least what it is called with (a typed parameter of a lambda literal that goes to a lambda type whose parameter does not fit it - lambda types are `<in P…, out R>`, [TYPING](../spec/TYPING.md) 3.3; also a typed parameter where the lambda type passes `any`: 'any' passes every value, a parameter of type '…' does not take them all - give it the type 'any' and narrow it inside, or declare the type it takes (`any lambda<any> f = (int x) => …`; owner, 21.12.2026: strict). An error in lax mode too) |
| `TC003` | Cannot assign a value of type '…' to the return value of type '…' (also with the reason of a narrowing, `TC001`) / 'return' with a value in a method declared 'undefined': it gives no value - write the expression as a statement of its own and 'return' without a value (since 22.12.2026, lax and strict; also 'in a lambda that goes into an 'undefined lambda<...>'' for the `return` statement of a block lambda written for such a declaration) |
| `TC004` | Parameter '…' of '…' has no type and is assumed to be 'any'. Please add a type (use 'any' if every type is allowed). |
| `TC005` | Method '…' has no return type and is assumed to return 'any'. Please add one (use 'undefined' if it returns nothing). |
| `TC006` | A value in '…' does not fit '…' in '…' / '…' and '…' cannot be combined with '…' (another dimension) (units of another dimension, a unit where none is declared, or none where one is; for the result of a lambda written where its lambda type stands an error in lax mode too: `int lambda<int> k = x => 3m`) / The two values of '?:' have the units '…' and '…', which cannot be converted into each other (or of '??'; the target does not take any unit: an error in lax mode too, [SPEC 5.10](../spec/SPEC.md)) |
| `TC007` | A whole number in '…' converted into '…' may lose its fraction (a warning also in strict mode; also `a:` that takes a coarser unit from its anchor or its declaration; not for a constant that is a whole number in the new unit, `200cm` in `m`) / … (element N of the literal; …) (`int:m a[] = [1m, 50cm]`; a constant of a literal made in the finest unit of its elements, `[1ft, 1cm]`) |
| `TC008` | '…' has no field, property or method '…' / '…' has no field or property '…' - it cannot be assigned / '…' has no method '…' / '…' has no method 'resume' - only an Exception (a class derived from it, or an interface derived from IException) can be resumed / A value of enum '…' has no field, property or method '…' - '…' is a member of the enum type, not of its values [(here '…' is the variable, not the enum)] (a member of an enum used on a value of it: `m.Off`, or `Mode.On` where `Mode` is a variable - "Color Color", [SPEC 4.1.1](../spec/SPEC.md#411-a-name-that-is-a-variable-and-a-type-color-color)) (a member a fully known class or interface does not have - read, assigned or called - is an error in lax mode too, except a call inside an expression tree; so is `resume` on a value of a known type that is no `Exception`; through `any` they stay dynamic) (a member that a fully known class does not have - or that an interface type does not declare, itself or over the interfaces it extends: `s.radius` with `IShape s`; a cast `(s!Circle).radius` reaches it; the ownership methods `TakeTo`/`TakeLocal`/`TakeUpwards`/`TakeGlobal` every object has are always allowed). Since December 2026 the same holds for every static type that is not `any`: a string, a char, an int, a float, a bool, a word, an enum value, an array (a buffer) and a lambda have only their built-in members (`Length`, `ToString()`, `ToBytes()`, `HasFlag`, the buffer methods, ...), the methods of the base-type extensions (`class extends string` of the prelude and the program, linq's `class extends T[]`) and the ownership methods - `"x".Foo()`, `arr.Nope`, `n.Round()` are errors (`'string' has no method 'Length' - it is a property: '.Length' without '()'`); reading an unknown member inside an expression tree or the body of a selector (`lambda field<C>`) is an error as well, a call there stays of the mode |
| `TC009` | An assignment as a condition - did you mean '=='? (`if (a = b)`; `if ((a = b))` says the assignment is meant; a warning also in strict mode) |
| `TC010` | The switch over '…' has no case for … (add the cases or a 'case default') (a `switch` over an enum value; a warning also in strict mode) |
| `TC011` | '…' has no parameter '…' / The parameter '…' of '…' gets no value (it has no default value) (named arguments, `f(size: 2)`; an error also in lax mode) |
| `TC012` | Field '…' of '…' is private and cannot be accessed from here. / Method '…' of '…' is protected and cannot be called from here. / Constructor of '…' is … (a `private`/`protected` member used where the class of the object is known; the text of the `AccessDeniedException` at run time; an error also in lax mode) |
| `TC013` | A value of type '…' can never be a '…': the cast '!…' always fails at run time (only undefined passes) (`x!Dog` where the static type of `x` and `Dog` are unrelated classes, or a class and an interface that no class of the program joins; an array cast `x!int[]` of a value that is certainly no array - a number, a string, a lambda, an object - or of an array whose element type can never be the cast's; since phase 2 of TYPING also a cast whose type arguments can never meet - `dogs!List<Animal>` of a `List<Dog>`, "- its type argument 'Dog' is no 'Animal' (the type arguments of 'List' are invariant)") / A value of type '…' is never converted to '…' by '!': the conversion always fails at run time (`x!` whose anchor is a string or a bool, `x!string` / `x!bool` of a value of another type - errors in lax mode too, the conversion certainly throws; a bool, string or object that certainly is not undefined next to a number anchor) |
| `TC014` | The method/property/operator '…' of '…' replaces the one of its base class '…' - mark it 'override' (…) (a member that replaces an inherited one without `override`, SPEC 5.1) |
| `TC015` | The method '…' of '…' is marked 'override', but no base class of '…' has a method '…' [with these parameters] - nothing is overridden (`override` on a member that replaces nothing: a mistyped name, other parameter types, an interface method; an error also in lax mode). When the base class is made from a markup file: "... - the markup Greeter.fxml has no event that names 'Ok'": the event was taken out or names another method - give it back, or drop `override` (spark does that when the event is cleared in its designer or its Properties panel) |
| `TC016` | The property '…' of interface '…' has no 'set' - it cannot be assigned through '…' / … has no 'get' - it cannot be read through '…' (through a value of an interface type; an error also in lax mode) |
| `TC017` | A value in '…' cannot be stored in … of type 'byte'/'word': 'byte' and 'word' are raw data without a unit / '…' is a 'byte'/'word': raw data without a unit - it cannot be declared in '…' (`byte b = 5m`, `word w : s`, `byte data[] = [1m]`, a field or parameter; SPEC 8.10; an error also in lax mode - take the number with `::unitless`. At run time a value stored in a `byte` or `word` loses its unit) |
| `TC018` | The setter of '…' passes a new value to this call only on some paths: where another path assigns 'value' to a field or property, the call does not take it - on the paths without that assignment a new value dies with the setter (a setter that hands `value` on in one branch and stores it in another; always a warning) |
| `TC019` | The type of '…' cannot be derived: … - give it a type ('int … = ...'), or 'any … = ...' if every kind of value is meant / '…' has no type: …. It becomes 'any' (a `var` whose initializer has no known type - `var x = someAny[i]`, or `var x = undefined` that no assignment gives a type; an error in strict mode, in lax mode the variable becomes `any` with this warning) / '…(...)' gives nothing - '…' is an 'undefined lambda': the value here is 'undefined'. Call it as a statement, or give the lambda type the result it gives ('int lambda<...>') / '…(...)' gives nothing - '…' is declared 'undefined': the value here is 'undefined'. Call it as a statement, or give '…' the type of its result (the result of a call that gives nothing where a value stands - an argument, an operand, an initializer, a condition, an interpolation, an element, an assignment, `return f()` of a method with a result; since 22.12.2026, [DECISIONS](../DECISIONS.md) Nachtrag 22.12.2026 (3); the value at run time is `undefined`; not for the call as a statement or `return f()` of a method that gives nothing) |
| `TC020` | The values of '…' have unrelated types (…): it becomes 'any' / '…' becomes 'any' (its initializer is declared 'any') / '…' becomes 'any' by its first assignment (a value declared 'any'), not by its declaration / '…' is an empty array literal: its elements have no type, it becomes an 'any[]' / The elements of '…' have unrelated types (…): it becomes an 'any[]' (a `var` whose type was found late or is `any`: `var x = undefined; x = 5`, `var x = c ? 1 : "one"`, `var a = []`, `var a = [1, "one"]`; always a warning). Neither this nor `TC019` is given for the variable the compiler makes for the subject of a `switch` or `with` (`__switchN__`, `__withN__`): `switch (a)` over an `any` is no warning |
| `TC021` | An int[…] goes into …, a plain int of … bits in this program: it is cut - declare int[…], or cut it on purpose ($int) (an `int[64]` value into a plain `int` of a program with `#intwidth 32` or `16` by a compound assignment with a bit operator, `n |= big`, which cuts at run time; since phase 3 of [TYPING](../spec/TYPING.md) a plain store of such a value is `TC001`, which wants `!int` or `$int`) |
| `TC022` | undefined goes into …, which is 'defined …': that is an ArgumentException at run time / … may be undefined, but … is 'defined …': it is checked at run time - give it a value that is defined, or write 'trust …' if it certainly is (a parameter, field or variable declared without `defined`, where `defined` is declared) / The condition of '?:' may be undefined, then the result is undefined too - but … is 'defined …': say what an undefined condition means, '(… ?? false) ? ... : ...' (an error in lax mode too; [SPEC 5.10.1](../spec/SPEC.md#5101-a-condition-that-is-undefined-the-undefined-branch-of-an-if)) |
| `TC023` | The lambda uses '…' of the code around it: it gets a copy of it, made with the lambda - a change does not reach '…' outside, and a later change outside is not seen. Write 'taking …' (a copy), 'handover …' (moved) … / The thread uses the local '…' of the code around it: it gets a copy of it (a lambda or a `fire` block that uses a local without a word; a number is copied silently) |
| `TC024` | 'take' gives the ownership to '…', which is an implicit copy (TC023): what it takes dies with the copy, not with the variable outside. Write 'taking …' or 'handover …' if that is meant. (a warning also in strict mode) |
| `TC025` | '…' has no member '…' (nor a class derived from it) - '??.' would always skip it (`x??.name` where the type of `x` proves that the member is never there; an error) |
| `TC026` | '…' is a field of the frozen class '…': a frozen object is written only while it is constructed (in its constructor) - a changed copy is 'copy r with { .… = ... }' (an error also in lax mode; also when the field is given to a `ref` parameter; through `any` the same write is the InvalidOperationException at run time) |
| `TC027` | The field '…' of the frozen class '…' is a '…': a frozen object holds only what does not change - numbers, texts, enums, frozen objects, lambdas (a field that is an object of a class, an array or a list; an error also in lax mode) |
| `TC028` | 'with' without 'copy' or 'flat' is for frozen objects - '…' is not frozen: write 'copy x with { ... }' (a deep copy) or 'flat x with { ... }' (an error) |
| `TC029` | An object goes into a channel only with a word: 'Send(copy x)' (a copy) or 'Send(take x)' (moved) - or fresh ('new', 'new T[n]', an array literal, the result of a call) (`ch.Send(x)` with an object, an array or a frozen object; an error also in lax mode) |
| `TC030` | '…' is an expression tree: it takes a lambda written here with an expression body ('x => ...') or a tree (LambdaExpression), not … / An expression tree cannot hold … (a parameter `lambda expression<T>` given a lambda from a variable or one with a block, or a body with an assignment, `++` or `take`; an error also in lax mode) |
| `TC031` | '…' is a temporary of this statement: the constructor of '…' (or '….…', a method) keeps it in the field '…' without taking it, so it is destroyed at the end of the statement and the field refers to a destroyed object / 'take …' hands its value over to the call, but … keeps only a reference to it in … without taking it: what the call owns is destroyed when the call ends, and … refers to a destroyed array (object, buffer, list) (`new Holder(new Part())` or `new Holder(take a)`, `h.Set(take a)`, where the constructor or method only stores its parameter - in a field (`this.f = p`, `f = p`), a static field (`Holder.cache = p`), an element of a field's array (`this.f[i] = p`) or a field's List/Dictionary/HashSet without `Owns.Values` (`this.items.Add(p)`), or passes it on with `take` to a method that does, or with `base(p)`/`base(take p)` to a base constructor that does; keep it in a variable or let the callee take it - `this.f = take p`, `p.TakeTo(this)`, `try p.TakeTo(this)`, `this.items.Add(take p)`, `return p`; a warning also in strict mode) |
| `TC032` | The parameter '…' of '…' is a byte/word buffer, the argument an array: the method gets a new buffer with its elements, and what it writes does not reach the array (an array of a variable or a field given to a `byte`/`word` parameter; pass a buffer; a warning also in strict mode). Since TYPING phase 3 an `int[]` into a `byte[]` parameter is the error `TC002` (no conversion inside a container: `copy!byte[] x`), so this warning is hardly reached any more |
| `TC033` | An index must be an int, not a value of type '…': the access always fails at run time / The size of an array (a byte buffer) must be an int, not a value of type '…': 'new' always fails at run time / '*' needs a pointer, not a value of type '…': the dereference always fails at run time (an error also in lax mode; through `any` it is the ArgumentException at run time) |
| `TC034` | A value of type '…' goes into …, which is a 'string': it becomes its text (ToString()) - write '.ToString()' or '"" + ...' where that is meant (a value that is certainly no string - a number, a bool, an enum value, an object - where `string` is declared: a variable, a field, a parameter, a return value; reported in strict mode only, and there as a warning - the conversion is the rule of the language, DECISIONS D14) |
| `TC035` | '….TakeLocal()' gives '…' to this inner block, and … keeps it: it is destroyed when the block ends, and what keeps it refers to a destroyed object / '….TakeLocal()' gives '…' to the inner block it is called in: it is destroyed when the block ends, and '…' is used after it (line …) - the caller gets a destroyed object (`x.TakeLocal()` as a statement in an inner block - the body of an `if`, a loop, a `{ }`, `try`/`catch` - and x leaves that block: stored in a field (`this.f = x`, `h.f = x`), an element (`arr[i] = x`), a variable or a container from outside the block (`outer = x`, `list.Add(x)`, `Insert`, `Set`, `Push`, `Enqueue`), or used after the block (`if (c) { x.TakeLocal() } return x`). Not reported for TakeLocal at the top level of a function, a lambda or the program, for a `return x` inside the block itself (the return gives x to the caller), nor once x is moved on (`take x`, `x.TakeTo(...)`, `x.TakeUpwards()`, `x.TakeGlobal()`) or gets another value; [Ownership](../language/13-ownership.md#a-reference-does-not-keep-anything-alive); a warning also in strict mode) |
| `TC036` | '…' holds a new value of its block, and the field '…' only refers to it: the value is destroyed when the block ends, and the field '…' then holds a destroyed object (DestroyedException at its next use). Give it to the field with '= take …' (or '….TakeTo(...)'), or make it where it is kept (`var x = new ...` - an object, an array, a buffer, an array literal - and `obj.f = x` or `obj.arr[i] = x` where `obj` is `this`, a parameter, a variable from outside the block or a class; not when x is moved on in the block - `take x`, `x.TakeTo(...)`, `return x`, an argument of a call or a constructor (it may take it) - or gets another value, not for a property, not when the holder is declared in the same block, not at the top level of the program; [Ownership](../language/13-ownership.md#a-reference-does-not-keep-anything-alive); a warning also in strict mode) |
| `TC037` | A … is passed as text to parameter '…' of '…', which is a 'string' - write '"" + x' (or 'x.ToString()') if the text is meant / A … is the default value of parameter '…', which is a 'string': it is passed as text - write a string ("...") if the text is meant (a number - with a unit or without -, a `char` or a `bool` whose type is known, given to a parameter declared `string`: of a method, a constructor, an operator, an indexer - the index and the value of `operator[]` -, the setter of a property (`x.Title = 5`), a typed lambda, a generic parameter whose type argument is `string`, a named argument, a default value. Not for concatenation, interpolation, `print`, `"" + x`, `x.ToString()`, an argument of type `any` or unknown, an overload that takes the number, nor for storage - a variable, a field, an element, a return value (strict mode: `TC034`). The value still becomes its text (DECISIONS D14); [Types](../language/02-types.md#string-holds-a-text); a warning in lax and strict mode) |
| `TC038` | '…' is a method: used as a value it needs a lambda type to go to (…), which chooses the overload - call it with '…(...)' / No overload of '…' fits '…': the target type chooses the method a reference refers to (…) / '…' does not fit '…': its parameter '…' is '…', the target's '…' … (one method that does not fit, with the reason - lambda types are `<in P…, out R>`, since phase 2 of TYPING) / '…' is ambiguous for '…': … overloads fit - declare the target with the parameter types of the one that is meant / The type parameters of '…' cannot be inferred from '…': the target type must give each of them (…) (a method reference - a method named without a call in any form it can be called in (`obj.Method`, `Class.StaticMethod`, `obj.StaticMethod`, a bare `Method` in its class, `base.Method`) - whose target is no lambda type (`var`, `any`, `print(...)`, an operand of `==`), whose lambda type fits no overload of the method (the number of parameters - fewer when the others have defaults -, their types, the result) or several of them equally, a method whose parameter is `ref` where the lambda type's is not (or the other way round) or a `ref` parameter of another type (since 24 December 2026), a generic method whose type parameters the target type does not give; a method with a typed parameter where the lambda type passes `any` (`any lambda<any> f = Tools.Twice` with `Twice(int x)`: 'any' passes every value - since 21.12.2026); an error in lax and strict mode; [SPEC 4.2.2](../spec/SPEC.md#422-method-references), DECISIONS D18) / The method '…' fits none of the lambda types the overloads declare for argument N (…) (a method reference in an overloaded call, since 22.12.2026) |
| `TC039` | Only an Exception (a class derived from it, or an interface derived from IException) can be thrown, not a value of type '…' [- interface '…' does not derive from IException: declare it 'interface … : IException', or cast the value to its exception class ('x!ClassName')] (`throw x` - statement or expression - where the static type of `x` is known and is not `Exception`, a class derived from it, `IException` or an interface derived from it: another class, another interface, a string, a number, an array, a lambda, `undefined`. An error in lax mode too, since December 2026. Through `any` the run time checks a `throw`: it throws a catchable `ArgumentException` instead, [SPEC 7.1-7.2](../spec/SPEC.md#72-throwing). Before December 2026 the two errors that are now `TC040` and `TC049` had this code too) |
| `TC040` | A catch of '…' never catches anything: only an Exception (a class derived from it, or an interface derived from IException) can be thrown [- interface '…' does not derive from IException: declare it 'interface … : IException', or catch its exception class] (`catch (T e)`, `catch threads(T e)` - also with a qualified name - and the implicit block catch of a known type that is not `Exception`, a class derived from it, `IException` or an interface derived from it: since only exceptions are thrown, it never catches anything. An error in lax mode too, since December 2026 (until then `TC039`); [SPEC 7.3](../spec/SPEC.md#73-catching)) |
| `TC041` | Class '…' implements interface '…', but none of its methods '…' takes the parameters of the interface's '…' (it has …) - add '…'; overloads for more specific types may stay / Class '…' implements interface '…', but its method '…' does not return what the interface's '…' returns (it has …): the result of an implementation is the interface's type, or a class derived from it / The method '…' of '…' replaces the one of its base class '…', which gives '…' - its own gives '…': the result is the type of the method it replaces, or a class derived from it / … - its own names no result type, so it may give anything: write the type (since 26 December 2026; not where the replaced one gives `any` or `undefined`) / The property '…' of '…' replaces the one of its base class '…', but is '…' where that one is '…': an override has the same type (a class that implements an interface - itself, not through its base class - has no method of the name and number of parameters whose parameters take the interface's types: per parameter the same class, interface or enum by its fully qualified name, the same kind of number, an array of the same element type, with the interface's type arguments put in, or `any`/no type/a type parameter in the class, or a class or an interface the interface's class derives from or implements (contravariance, through a chain of bases too - not a class that only shares a base); an interface's `any` wants `any`. Or such a method's result does not fit the interface's, or it names no result type where the interface promises one; or that of an override the one of the base class's method, or that of a method of the class the one of the `class extends IFoo<T>` method it replaces ([5.1](../spec/SPEC.md#51-declaration--inheritance), 5.5.2). Also: the result of the interface's or the base class's method is never undefined - `defined int`, a `T` -, and the one of the method that takes its place may be: `int`, `undefined T` (for a written `defined int` a warning in lax mode). An error in lax mode too, since December 2026; [SPEC 8.5](../spec/SPEC.md#85-ienumerableienumerator--interface)) / The field '…' of '…' is the one of its base class '…', but is '…' where that one is '…': it has the same type, or another name / The field '…' of '…' is …, but its base class '…' has a … one of that name: give the field another name |
| `TC042` | '…' is the variable of a pattern ('... is of … …'): it is bound only where the test succeeded - inside the 'if' or the 'while', or after an 'if' that leaves when a negated test fails (the variable of `x is of T y` read where the test may have failed: the `then` of a negated test, after an `if` that does not leave. Always an error; [SPEC 6](../spec/SPEC.md#6-test-operators-is-in-is-of-is-from-is-alive)) |
| `TC043` | '…' == '…' is undefined at run time, not false: … and … are never equal [- hint] / '…' == '…' is always false: an object and … are never equal (`!=`: always true; an object against a number, a bool or a string, where its class has no `operator==`, one that takes only objects - `TimeSpan == 1s`: write `TimeSpan.Of(1s)` - or the object is on the right; since 28 December 2026) / '…' != '…' is undefined at run time, not true: … / The case never matches: the switch is over '…', the case is '…' - … and … are never equal (`==`/`!=` of two kinds that are never equal, where the types of both operands are known: a number - `int`, `float`, `word`, `char`, an enum value -, a `bool`, a `string`, an array, a lambda; `"1" == 1`, `true == 1`, `'a' == "a"`. The run time makes `undefined` of such a comparison, for `==` and `!=` alike - as a condition neither true nor false ([SPEC 5.10.1](../spec/SPEC.md#5101-a-condition-that-is-undefined-the-undefined-branch-of-an-if)); a case of a `switch` of another kind never matches. Not for `undefined`, objects, `any`. Always a warning, in strict mode too; since 14 December 2026, [SPEC 1.1](../spec/SPEC.md#11-operators-arithmetic-bitwise--precedence)) / 'any' != 'int' may be undefined at run time, not true: when 'x' is not a number (a number and a value of another kind are never equal) - cast it first ('x!int') where it certainly is one, or test it ('x is of int') / !('any' == 'string') may be undefined at run time, not true: ... / for a bool: ... - 'if (x == true)' is the safe test (its 'else' takes false, undefined and every other kind) (a `!=`, or `!(a == b)`, that *may* meet two kinds that are never equal: one operand of type `any` - wherever it comes from -, the other of one of the five kinds; `x != false` on a value of JSON. Not for `==`: an undefined `==` goes into the `else` like the `false` that is expected, an undefined `!=` goes there too where `true` was expected. Not for `undefined`, objects, `any` on both sides, the cases of a `switch`. Always a warning; since 14 December 2026, DECISIONS Nachtrag 14.12.2026 (5) E) |
| `TC044` | The 'undefined' branch never runs: the condition is a 'defined bool', it is never undefined (`if (c) { } undefined { }` where `c` is a `defined bool` - a comparison `<`, a test `is of`, an equality of two values of one kind, `!`/`&&`/`||` of `defined bool`s, a `defined bool` variable. Always a warning, in strict mode too; since 14 December 2026, [SPEC 5.10.1](../spec/SPEC.md#5101-a-condition-that-is-undefined-the-undefined-branch-of-an-if)) |
| `TC045` | '…' is a generic class - it is named with its type arguments: write 'List<int>' (with the type for 'T'), or 'generic List' for one with whatever type arguments / 'new List()': … an object is made with its type arguments: write 'new List<int>()' ('new List<any>()' takes values of every type) / '…' is a generic class - a base is named with its type arguments: write ': List<int>' (or a type parameter of the class, ': List<T>') / 'x!List': … write 'x!List<int>' (the cast checks the type arguments), or 'x!generic List' … / 'is of List': … write 'is generic List' for one with whatever type arguments, or 'is of List<int>' for one with these / 'is of List': … a condition is written 'is of generic List' … (`where T is of List`, since 23.12.2026) (type arguments are required since 21.12.2026, lax and strict: a declared type - variable, field, property, parameter, return type, type argument, lambda type -, `new`, a base class or interface, a cast, `is of`. Not the element class of `new X[n]`, `x!X[]`, `is of X[]`, and not a static access `X.M()`. [SPEC 5.8](../spec/SPEC.md)) |
| `TC046` | 'generic …': '…' is not a generic class - it has no type arguments to leave open, write '…' / 'generic …': 'generic' stands before the name of a generic class or interface - '…' is not known as one (`generic X` is the type of an object of the generic class `X` with whatever type arguments. The parser reports with `E3000`: `new generic List()`, `generic List<int>` - one or the other -, and the extension of a generic class without names for its type parameters, `class extends List` for `class extends List<T>`) |
| `TC049` | Class '…' implements IException (or '…' (an IException)) but does not derive from Exception - only an Exception can be thrown: derive it from Exception ('class … : Exception, …') (a class that implements `IException` - directly or through an interface derived from it - and does not derive from `Exception`: every thrown object is an Exception, so the variable of an untyped `catch (e)` stays one. An error in lax mode too, since December 2026 (until then `TC039`); [SPEC 7.1](../spec/SPEC.md#71-base-class)) |
| `TC050` | A typed copy that cannot be made: 'copy!…': a typed copy makes a List, a Dictionary or an array (with its type arguments), not '…' / '$' cuts numbers - '…' has nothing to cut / A typed copy to '…' copies a List, not a value of type '…' / 'copy! x' takes its type from the variable, field, parameter or return value it goes to - here there is none (`copy!T x`, `flat!T x`, `copy$T x`, `copy! x`; an error in lax mode too; [SPEC 2.4](../spec/SPEC.md#24-copying-flat-and-copy)) |
| `TC051` | 'x$' takes its type from the declaration it goes to - a number, a bit width, a word or a char[, not '…']: write the type ('x$int', 'x$byte') (the cutting cast without a type where no such declaration takes it; an error in lax mode too; [SPEC 3.1](../spec/SPEC.md#31-syntax)) |
| `TC052` | '… T' of interface '…' stands …: an 'out' type parameter only gives values out … / an 'in' type parameter only takes values in … (a type parameter declared `out` or `in` where its variance does not let it stand: an `out T` in a parameter or a `get; set;` property, an `in T` in a return value; an error in lax mode too; [SPEC 8.5](../spec/SPEC.md#85-ienumerableienumerator--interface)) |
| `TC053` | '…:cm' converts a value in '…' into '…', another dimension: ':' takes the number in the base unit and gives it the unit '…' ('5kg:cm' is '5000cm') - to give the number the unit as it is, relabel it: '::cm' / ':' to the unit of the other operand (of the declaration) converts a value in '…' into '…', another dimension: … relabel it: 'x::…' (a unit conversion by `:` into a unit of another dimension where the type checker knows both units - `x:unit`, `x!int:unit`, `x!float:unit`, the anchor form `x:` ([SPEC 3.2](../spec/SPEC.md#32-target-unit-in-operations-anchor-rule)) and `x:` going to a declaration with a unit. Allowed - it is a cast - and a warning in lax and strict mode (owner, 21.12.2026). Not for `::` (relabel), a value without a unit (`7:s`), the target `unitless` (`12mm:unitless` calculates the dimension out) or a value from `any` (no static unit; the run time converts it the same way); [SPEC 3.1](../spec/SPEC.md#31-syntax)) |
| `TC054` | A lambda type names its return type: write 'undefined lambda<int>' if it gives nothing, else what it gives ('bool lambda<int>', 'any lambda<int>') (a lambda type without a return type in a declaration - a variable, a field, a property, a parameter, a return type, a type argument, a parameter type of another lambda type; not the cast `x!lambda<int>` and the test `x is of lambda<int>`, not a selector or an expression tree; an error in lax mode too, owner 21.12.2026: "Pflicht machen"; [SPEC 4.3](../spec/SPEC.md#43-lambda-types-with-a-signature)) |
| `TC055` | 'raw!lambda' takes the return type and the parameters from the lambda declaration it goes to - here there is none: write the whole type ('raw!(any lambda<…>)', 'raw!(undefined lambda<…>)') / 'raw!lambda<int>' takes the return type from … (a lambda cast that does not name its return type - `x!lambda`, `x!lambda<int>` - where no lambda declaration takes the value: `var`, `any`, an `any` parameter, an operand; an error in lax mode too; the whole type is written `x!(int lambda<string>)`; DECISIONS Nachtrag 21.12.2026 (6), [SPEC 4.3](../spec/SPEC.md#43-lambda-types-with-a-signature)) |
| `TC056` | Argument … of '…' does not say which overload is meant: the empty literal '[]' / the literal, which takes the element type of its parameter, / a lambda whose parameters have no types fits more than one of them - write a cast ('[]!int[]') or pass a variable of the type / write the types of its parameters ('(int x) => ...') or a cast ('f!(int lambda<int>)') (an argument without a type of its own where two overloads differ in that parameter by their full type - `F([])` with `F(int a[])` and `F(string a[])`; in lax mode too, SPEC 5.4.3) / Argument N does not say which overload is meant: the method '…' fits more than one of their lambda types (…) - pass a variable of the lambda type that is meant, or a lambda that calls the method (a method reference, since 22.12.2026) |
| `TC057` | '…' is a plain array ('int[]'), but … is a defined array ('defined int[]'): the array would have to change for everyone who holds it - write 'copy …' (a copy that becomes the defined array), or declare the array 'defined' where it is made. An error: a named array never becomes a defined one in place ([DEFINED_LITERALS](../spec/DEFINED_LITERALS.md) section 7). A value that nobody holds (a literal, `new int[n]`, what a call gives) is not reported; behind `any` the run time throws the `ArgumentException` |
| `TC058` | '…' is a defined array (its literal holds no undefined) and … is a plain 'int[]': it is copied - give '…' its type where it is declared ('int a[] = [...]') if one array is meant. A warning in both modes, for the literal of a `var` that goes into a plain declaration; reported at the end of the scope, when the `var` stayed a defined array |
| `TC059` | '…' is a defined array and parameter '…' of '…' is a plain 'int[]' that the method writes into: the method gets a copy, the array of the caller does not change - declare the parameter 'defined', or give the method an array declared with its type. A warning in both modes |
| `TC060` | 'is temporary' / 'is local' / 'is global' asks who owns a value, but a value of type '…' has no owner (only objects, arrays, buffers and lambdas have one) - the test would always be false. An error; behind `any` the test is `false` at run time ([SPEC](../spec/SPEC.md) 6) |
| `TC061` | '…(...)' is a message to the actor '…': its thread runs it later and would write into the variable given to the 'ref' parameter '…', which may be gone by then - write 'await' in front of the call, or let the method return the value. An error in both modes ([SPEC](../spec/SPEC.md) 5.4.2) |
| `TC062` | A `ref` parameter that probably goes over the border of a thread. A warning in both modes: '…' of the actor '…' has the 'ref' parameter '…' (at the declaration of a public method) / a reference to such a method, a lambda with `ref` bound to an actor / '…(...)' is a message to the actor itself: it runs later, when the local variable '…' may be gone / the 'await' may end by its 'until' before the method does / 'fire …(...)' gives the thread copies of its arguments. `#nowarn TC062` switches it off |
| `TC064` | `[RawList]` stands before '…' and '…' of '…' - a class has one array `foreach` reads. An error in both modes, like `TC065` and `TC066` ([RawList](../language/09-interfaces-and-generics.md#rawlist)) |
| `TC065` | `[RawList]` before '…': its elements are '…', those of the `IEnumerable` of '…' are '…' - both have to be the same type (with width and unit). Or: the class is no `IEnumerable<T>` |
| `TC066` | `[RawList "…"]` before '…': the class has no field of that name (one of a base class or a property does not count), or it is no `defined int` of the object (a unit, a width, `static`, one that may be undefined) |
| `TC067` | `[RawAdd]` before '…': '…' has no array with `[RawList "count"]` - the run time stores the element there and counts the number up (the field of a base class does not count, nor does `[RawList]` without a name). An error in both modes, like `TC068` ([RawAdd](../language/09-interfaces-and-generics.md#rawadd)) |
| `TC068` | `[RawAdd]` before '…': the parameter '…' is '…', the elements of '…' are '…' - both have to be the same type (with width, unit and `defined`). Or: the method returns something - an element the run time appends itself gives `undefined` |
| `TC070` | … is larger than an 'int' of 64 bits can be (at most 9223372036854775807): a decimal literal from 2^63 on. Right behind a minus (`-9223372036854775808`), as a `word`, and where a cast cuts it (`…$int`, `…$word`); a hexadecimal literal is a bit pattern and may fill all 64 bits. An error in both modes |
| `TC071` | An array of … elements is longer than this program allows (32767: int has 16 bits) - write '#arraywidth 32' (with an `int` of 32 bits: 2147483647, '#arraywidth 64'; also: a text, the resource '…') / … is longer than one can be (281474976710655): the size of `new T[n]`, of a declaration `T a[n]`, of a literal or of `new Resource("f").Bytes()` is known and too large. An error in both modes ([long arrays](../language/07-arrays-and-lists.md#long-arrays-in-a-program-with-a-narrow-int)) |
| `TC072` | '…' is an 'int' of … bits and ends at …, a length is an 'int[…]' in this program - write 'int[…] …': the counter of a `for` over an array in a program with `#arraywidth`; behind its last number `i++` throws an `OverflowException`. A warning in both modes |
| `TC073` | 'trust …': '…' is undefined here - it was given no value, or a test says so: 'trust' of it always throws: a local variable or a parameter that was last given `undefined`, never got a value, or stands where `x == undefined` is true. Only where it is certain; `trust` of something that may be undefined stays silent. An error in both modes ([SPEC 8.10b](../spec/SPEC.md)) |
| `TC074` | The private field '…' of '…' has the name of a private field of its base class '…': these are two fields, which is easily confused - give it another name. Each class uses its own ([classes](../language/08-classes.md)). A warning in both modes |
| `TC075` | 'map!…': …: a mapping that cannot be made (always an error): a field of the target has more than one source, none at all, a type that does not fit, is `readonly` without a constructor that takes it; the type of the value is not known; no constructor can be used. See [Mapping objects](../language/13-ownership.md#mapping-objects-mapt) |

`…` stands for a part of the message that varies (a name, a number).

## Messages without a code

What the package commands of forge say when something is not right; they have no code, the exit code and the text are what a tool reads (`forge build` of a library is the same for the packing). Exit code 2: a wrong command line or an input that is not there, 1: it is not done.

### `forge install` ([forge](forge.md))

| Exit code | Message |
|---|---|
| 2 | `usage: forge install <package.fpk \| project.fireproj \| solution.firesln \| folder> [-p <project>] [-o <folder>]` (no input) |
| 2 | `Unknown option '…' of install.` / `install takes one package file, project, solution or folder.` |
| 2 | `File not found: …` |
| 2 | `install takes a package file (.fpk), a library project (.fireproj), a solution (.firesln) or a folder with one: …` |
| 2 | `The folder '…' has no project (.fireproj) or solution (.firesln).` / `The folder '…' has more than one project (…): name one of them.` |
| 2 | `There is no project '…' (projects: …).` (`-p`) and the other errors of opening a project or solution |
| 1 | `'…' is a program: only a library is installed (a solution: -p <library>).` |
| 1 | `'…' is not a package file (.fpk).` / `'…' has no package.json in its root.` / `The package '…' has problems: …` |
| 1 | `The import '…' already belongs to the package '…'.` (installed under another name) |
| 1 | the errors of the compile of the library, as `build` prints them (`error E4022: … (line 3)`), and `<project>: settings.versionAutoIncrement …` ([the version](projects.md#the-version)) |
| 1 | `Could not install the package into '…'.` |

A `warning:` (exit code 0): `warning: <package> needs the package <name>, which is not installed (ember install <name>)`, and `warning: the version … could not be written into …`.
