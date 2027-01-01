# The assistant of spark

A small helper at the edge of the editor, in the spirit of the office assistants of the nineties - but **off unless the user wants it**, quiet, and
backed by a small language model that runs on the user's own computer ([the package `ai`](README.md)). Nothing leaves the machine.

It is written in fire and talks to the editor over the **Model Context Protocol** (MCP): spark is an MCP server, the assistant an MCP client. So the
assistant does not depend on how spark is built - a spark written in fire offers the same server, and any other MCP client (an agent, another tool)
can use spark the same way.

```
 spark (MCP server)                                   assistant (fire program, its own window)
   tools:     editor_state, selection, diagnostics,  <-- JSON-RPC 2.0 -->   package `mcp` (client)
              open_file, insert_text, build, run                             package `ai` (the model)
   resources: the files of the solution, the help                            package `ui` (character, bubble)
   notifications: build finished, program failed, file changed
```

spark starts the assistant (`forge run Assistant/assistant.fire`, the package `assistant`) when it is switched on, and the assistant connects to spark's
MCP server (HTTP on localhost, with the token of the connection file, [spark as an MCP server](../tools/spark-mcp.md)). It ends with spark. Its first start
builds the packages it uses for this machine (a minute or two); spark's status bar shows that with a small bar. The code is `tools/spark/app/Assistant.fire` ([spark.md](../tools/spark.md)); spark ships the script as
`Assistant/assistant.fire` next to itself.

**Native.** Where a C toolchain is found, the assistant runs as a native program: spark builds it (`forge build Assistant/assistant.fire --engine native`,
at a low priority - the status bar shows "Building the assistant as a native program") into `assistant-native/` beside its settings and starts it as soon as the build is done - it does not start in the virtual machine meanwhile,
which is far too slow for it. From then on that binary starts at once instead of `forge run`. It is built again only when what it is made of changes: the
script, the sources of the packages it imports (directly or through other packages) or the compiler (the key in `assistant.key`). Only without a C
toolchain, or when the build failed (remembered in `assistant.failed` for that key, not tried again), does the assistant run in the virtual machine; the
Output says why. `FIRE_ASSISTANT_ENGINE=vm` keeps it in the VM. The first start of spark does this build as a step of its preparation (see "Or in the
first start" below), so the assistant is ready when the first start is through.

**Early events.** The assistant opens the stream of spark's events (MCP `GET`) right after the session began, before it subscribes and before it
registers that spark; a poke spark sends before the assistant has a session at all (Ctrl+^ in the second after it was started) waits in spark until the
assistant has connected (at most two minutes) - neither is lost.

The compiler is not the Build compiler of Tools > Options when that is TinyCC: TinyCC does not optimise, and the model's engine computed 8-14 times
slower with it (Qwen3.5 0.8B on four cores: the prompt 2.8 instead of 41 tokens a second, the answer 1.6 instead of 14) - reading the instructions at
the start kept three cores busy for ten minutes. With GCC spark builds the program without optimisation (`-O0`: about a minute; `-O2` takes four),
while the engine optimises itself (fire_ai_engine.h); with Clang or MSVC as for publishing; with TinyCC only when there is no other compiler. The
compiler and its flags are part of the key. `FIRE_ASSISTANT_FPS=1` writes once a second the cycles, the pictures of the character and where the time
of a cycle went (stdout).

**Idle.** While nothing happens the assistant costs next to nothing: the character is painted again only when its next picture is due (30 a second while
it thinks or talks, 15 while it waits with the bubble open, 4 while it sleeps), the bubble only when something changed, and between the cycles the view
rests until that picture is due (at most 0.1 s with the bubble open, 0.25 s while it sleeps; an event of the window makes it cycle at full speed again for a
second). The animations and the look at the open sparks go by the clock, not by the cycles. Its window is
small, without a frame, above the other windows and transparent where the desktop allows it: only the character and its bubble are seen, at the
bottom right of the desktop. Dragging the character moves it; a click pokes it.

## Several sparks

One assistant serves every open spark: the spark that starts it writes its process id (`assistant.pid`), and the others do not start a second one. It
connects to each spark (their files in `spark-mcp/`, looked at every two seconds; a spark that does not answer is let go). Ctrl+^ in a spark calls it to
that spark - its tools and its folder; the right click on the character has the open sparks under *spark*. It ends when the last spark has closed (its
"closing", its file removed, or it no longer answers - so also after a crash of spark), and when it never saw a spark within two minutes of its start. That is
its lifeline: it is not an owned process of the spark that started it (that would end it with the first spark while others still use it); a spark that closes
ends the process it started only when no other spark is open. `FIRE_MCP_FOLDER` moves the files it looks at, as spark's.

For the tests of spark (`AssistantTests`) the assistant has a probe (`Assistant.Probe`, never set otherwise): `FIRE_ASSISTANT_TRACE=<file>` writes a line for each
spark it connects, each event of a spark, each spark it lets go and its end; `FIRE_ASSISTANT_FAKE_MODEL=1` loads no model and answers a poke with what spark's
tool `spark_state` says - the way of a question to spark and back without a model.

## Sessions, the folder, the tools

* **Sessions** (`sessions/<id>.json` beside the settings): the conversation and the folder; the assistant goes on with the last one. The arrows at the top of
  the bubble open the list - a new session, or another one (its conversation comes back).
* **The folder** it works in is in the header (in a git repository its name and the branch, in bold). With spark it begins in spark's folder for projects (`spark` in
  the user's folder), not in the one of its last session; when a solution or project is opened in the spark it works with, it goes to that folder as soon as it is idle (no
  answer runs, no change waits for *Allow*) and stays there when the solution is closed. The right click on the character changes it until then.
* **The open tabs** of spark, wherever their files are - also text that was never saved: each question goes to the model with the folder, the active tab and the names of the
  others, so "the open document" is the active tab and another one is meant by its name. Reading a tab needs no *Allow*; changing lines in one (`replace_lines`) does, and can
  be undone in spark. A file outside the folder that is no open tab stays out of reach.
* **Circuits** (`.biscuit`): the circuit that is active, or open when the question is about one, goes with the question in words (parts, values, nodes, voltages), so that also a small model
  knows it. It can look again (`describe_circuit`) and, after *Allow*, change a value (`set_circuit_value`) or add, remove and wire parts (`change_circuit`; the
  question shows the changes, one a line, and spark has tried them on a copy before: what cannot be done goes back to the model and is not asked). All of it is one step of the undo. Tried with both models on the sample
  *timer555-blinker*: Qwen3.5 0.8B names the circuit and its values but explains it badly and rarely calls the tool that changes something; LFM3 1.7B explained it and
  changed the value it was asked to.
  Adding and wiring parts asks more of a model: in the trials LFM3 1.7B took a part out and corrected a refused change, but failed at most of the others, and Qwen3.5 2B made none of four.
  A wrong call changes nothing, and *Allow* shows what would be done - read it: a change that can be made need not be the one that was meant.
* **Tools** without spark too: `list_files`, `read_file` at once; `write_file`, `run_command`, `git` (what changes the repository - reading like `status`,
  `log`, `diff` runs at once) and `change_folder` only after the user's *Allow* in the bubble. Without git it says how to install it (on Windows: with winget,
  after asking).
* **The right click** on the character: change the folder, the spark, the history, git (status, log, pull, commit all, push - the last three after asking),
  another character, quit.

## Principles

* **Off by default.** The setup has its own, unchecked task "The assistant" (spark takes it over once, at its first start). In spark it can be switched
  on and off at any time (*Tools > Assistant > Enabled*).
* **Chosen in spark too.** *Tools > Assistant* in spark in fire has, besides *Enabled*, the character (the submenu is named after the one chosen - *Sparky*
  -, with Sparky, Flint and Wick), *Model* (the models that are there; *Download Models...* opens the page of the assistant of the Setup Wizard) and *Settings...*
  (*Tools > Options > AI Tools*). spark writes the choice into `assistant.json`; a running assistant hears it at once - the MCP event `{"event": "settings",
  "character": "flint", "model": "lfm3-1.7b", "apply": "answer"}` (a character alone: without `model` and `apply`): it changes its character as with its own
  menu. **Another model while it runs** (connected to this spark): spark asks first - *After the next answer*, *With the next session* or *Cancel* (the model
  stays, nothing is written); the same question comes after the page of the assistant of the first start (*Help > Setup Wizard*, *Download Models...*) when a
  model other than the one in `assistant.json` was chosen there. `"apply": "answer"` takes the model as soon as no answer runs - at once when the assistant is
  idle, else when the answer (its thinking, a download, a load) is through; `"apply": "session"` keeps the model it has until **another session begins** -
  *New session* or another one of the list (below), or its next start, which loads the model of `assistant.json` anyway. An event without `apply` counts as
  `answer`. Either way the model is in `assistant.json` at once. The trace of the tests has `character <id>`, `model <id> answer|session` (heard) and
  `model taken <id>` (taken; also at the start) for it.
* **Poked, not pushing.** At its very first start it says "Just poke me when you have a question: a click on me, or Ctrl+^ in spark." Afterwards it
  starts quietly (only the character, asleep). A poke - a click on it, or **Ctrl+^** in spark (the key left of 1) - opens the bubble with the question
  line; a second poke closes it.
* **The model only after asking.** The first poke without a model offers the one that fits the machine ([the models](models.md): Qwen3.5 0.8B, 507 MB;
  on a good machine also LFM3 1.7B, with its license shown first) and waits for "Download"; the download shows its progress, can stop and go on, and
  is checked by its SHA-256. Without a model it still gives the tips that need none (the rules below).
* **Or in the first start.** spark's first start (and *Help > Setup Wizard*) shows the catalog of `ai.models` on the page of the assistant: each model with its size, license and the memory it needs, the one for this machine chosen (its memory, threads and
  AVX2/NEON - the model runs on the processor, the memory of a graphics card does not count), a model this machine does not have the memory for cannot be
  chosen, *No model now* leaves it to the first poke. *Finish* then downloads the chosen model as a step of spark's preparation - a program of its own
  (`forge run`, the window never waits for the network) with its progress, Cancel, Retry that goes on from the `.part` (Range), a few attempts when the
  network goes away and the SHA-256 checked (a wrong file is removed) - into the folder the assistant reads (`FIRE_MODELS`, else `fire/models` of the
  application data; `FIRE_MODELS_MIRROR` as for the package), and builds the assistant natively (the build of its start, below; a failure shows forge's
  messages, *Continue anyway* leaves it in the virtual machine). The choice goes into `assistant.json` (`model`). Closing the window while it downloads
  asks first; what came stays for the next time.
* **Quiet.** It does not interrupt typing. It speaks when it is asked, when something went wrong (a build failed, the program threw) or at a pause -
  and a tip it gave is not given again.
* **No history on screen.** A question gets an answer in the bubble; the chat behind it is kept (the cache makes follow-up questions cheap) but not
  shown. "Show history" shows it, "New topic" forgets it.

## The model

Qwen3.5-0.8B (Apache 2.0, 507 MB) by default; LFM3-1.7B (1.05 GB, LFM Open License: free below 10 million USD revenue a year) as the stronger choice in
the settings - it is trained for tools, the right one when the assistant acts in spark through MCP.

## The characters

Three own characters, drawn with `graphics` (vector shapes, so they scale): **Sparky** (a small flame, the default - lively), **Flint** (a stone with
a spark, calm and short in its answers) and **Wick** (a little candle, friendly and patient). Each has the same animations - idle (breathing,
blinking), appear and disappear, think (while the model works), talk (while the answer comes), point (at a place of the editor), wave, sleep - and
its own way of speaking (a line in the system prompt). They are not, and do not look like, the assistants of other products.

## The bubble

* small buttons at its top right: the history, a new topic, another character, close;
* as high as what it shows - from a small bubble up to Min(screen height - 120, 480) pixels; beyond that the text scrolls (and fades at the bottom edge). It grows
  upwards: the character stays where it is. Closed, the window is only the character;
* a text that grows while the model writes - as high as the bubble when there are no choices and no question line;
* while the model works and nothing of the answer came yet, a thought bubble: how far it is ("Reading: 812 of 3120 tokens (26%)" while it reads its
  instructions, the conversation and what the tools said - on a slow or busy machine the longest part; then "Writing: 154 tokens, 3.9 per second", also for
  what it thinks and the calls of tools, which are not shown) and the tools it called. An answer cut at the most tokens says so;
* up to four **choices** as buttons ("Download", "Explain it", "Not now"); a long one breaks into lines;
* after a poke, the question line ("Ask me..."; Enter asks).

## What it knows

* **Rules without a model**: tips at the right moment ("You can run the program with F5", "This error: a `take` is missing - see Ownership"), from
  the error codes (docs/tools/errors.md), the file kinds and the first steps of the help.
* **The context** spark hands in: the kind of file, the word at the caret, the selected text, the last error and build result. The prompt gets only
  what the question needs.
* **The documentation**: search_docs and read_doc - spark's tools when it is connected, else its own (the package's `Assistant.Docs`: the pages of
  `Help/Docs` beside spark, `FIRE_DOCS`, or the `docs` of a checkout; loaded in about a second, a search takes some 60 ms in the VM). The model looks up what it needs (a few
  sections at a time), so it answers about fire and not about a language it guesses.

## Later

* **Code completion**: the Coder models (`qwen2.5-coder-0.5b`) write the rest of a line or a small function (fill in the middle: `<|fim_prefix|>`,
  `<|fim_suffix|>`, `<|fim_middle|>`), shown grey after the caret.
* **Small tasks**: "write a function that ...", "explain this function", "make this a loop" - the answer as a change the user can take or leave.
* A larger model (Qwen2.5-1.5B) for those who want it, chosen in the settings.

## Steps

| Step | | State |
| --- | --- | --- |
| 1 | The package `ai`: GGUF; qwen2, qwen3, qwen35 (gated delta net), lfm3 (short convolutions, window attention), llama; Q8_0/Q4_0/Q4_K/Q5_K/Q6_K/F16/F32, the tokenizers, the cache and checkpoints, sampling, multiple choice, threads, AVX2/NEON | built |
| 1b | The package `ai.agent`: an agent with instructions, tools (lambdas or the tools of an MCP server), the loop of tool calls, choices | built |
| 2 | The package `mcp`: JSON-RPC 2.0, client and server, stdio and HTTP (Streamable HTTP) | built |
| 2b | The package `ai.models`: the catalog, the choice by the machine, the download (resumable, SHA-256) | built |
| 3 | The package `assistant`: characters, bubble, choices, the question line, tips, the model setup, build errors explained | built |
| 4 | spark as an MCP server (tools, resources, notifications), *Tools > Assistant*, Ctrl+^, the setup task | built |
| 4b | A window without a frame that stays on top, at the bottom right of the desktop; dragging the character moves it; no button in the task bar, the character as its picture (`Window.Frameless`, `TopMost`, `SetPosition`, `WorkArea`, `BeginMove`, `ShowInTaskbar`, `SetIcon`) | built |
| 5 | Code completion and small tasks | |
