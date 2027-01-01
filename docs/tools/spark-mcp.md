# spark as an MCP server

spark can offer its editor to AI tools on the same computer over the **Model Context Protocol** (MCP, [the package `mcp`](../networking/mcp.md)): the
documents, the errors, the output, the commands Check, Run and Stop - and the documentation and the samples of fire. The assistant of spark
([docs/ai/assistant.md](../ai/assistant.md)) works this way, and so can any other MCP client.

It is **off** until it is switched on: *Tools > MCP Server (for AI Tools)* (or by switching on the assistant).

The server is part of spark (`tools/spark`, [below](#spark-in-fire)).

## Connecting

The server listens on `127.0.0.1` only (a free port each time spark starts) and speaks Streamable HTTP (versions 2025-11-25 down to 2024-11-05). Every
request needs a token. spark writes both into a file only the user can read, and removes it when it closes:

| | |
| --- | --- |
| Windows | `%AppData%\fire\spark-mcp.json` |
| Linux | `~/.config/fire/spark-mcp.json` |
| macOS | `~/Library/Application Support/fire/spark-mcp.json` (the ApplicationData folder of macOS) |

With several sparks open, `spark-mcp.json` is the one started last; each spark also writes its own file beside it, `spark-mcp/<pid>.json`, with `project`
(the solution's name) and `folder` (its folder) as well, `open` (whether a solution or project is open; else `folder` is the one of the active document) and
`root` (where spark puts new projects: `spark` in the user's folder) - a client that serves all of them (the assistant) reads that folder.

```json
{"url": "http://127.0.0.1:40155/mcp", "token": "abcd...", "pid": 8405, "server": "spark"}
```

A client sends `Authorization: Bearer <token>`; a request without it is answered with 401, one from a web page (an `Origin` that is not localhost) with
403. From fire:

```fire
#import "mcp"
#import "json"
#import "filesystem"

any conn = Json.Parse(IO.File.ReadAllText("/home/me/.config/fire/spark-mcp.json"))   // (the file of the table above)
var transport = new Mcp.HttpTransport(conn.Get("url")!string)
transport.Headers.Set("Authorization", "Bearer " + conn.Get("token"))
var spark = new Mcp.Client(transport)
spark.Initialize("my-tool")
print(spark.CallTool("get_diagnostics").Text)
```

## Tools

| Tool | |
| --- | --- |
| `spark_state` | the solution, the active document (path, caret line and column, selection), the open documents, whether a program runs or a build goes on, the number of errors and warnings (JSON) |
| `read_document` | the text of a document - the open one as it is in the editor, else the file; `firstLine` / `lastLine`; each line with its number. `path` can also be the title of an open tab (one outside the solution, or never saved); `openOnly: true` refuses what is no open tab |
| `get_selection` | the selected text with its file and lines; in a circuit the selected parts |
| `describe_circuit` | a circuit (`.biscuit`) in words: the parts with their values and the node each pin is on, the voltages when its simulation ran, what is wrong ([`Schematic.Netlist`](../circuits/README.md)); without `path` the active one, else the first that is open |
| `set_circuit_value` | one value of a part (`part`, `property`, `value`), as the Properties panel does - one step of the undo |
| `change_circuit` | parts added, removed and wired: `changes`, one a line ([the lines](../circuits/README.md#changing-a-circuit-by-names)) - all of them or none, one step of the undo; the answer is the circuit as it is then. `try: true` only says whether it can be done |
| `get_diagnostics` | the error list: one line per error or warning (severity, code, file:line, message) - a finding that the editor and the last build both report is there once, with the full path |
| `open_file` | opens a file (or shows it) at a line |
| `replace_selection` | replaces the selection (or puts text in at the caret) |
| `replace_lines` | replaces lines of a document (opens it when it is not); `lastLine = firstLine - 1` inserts |
| `list_files` | the projects of the solution and their files |
| `check` | compiles like Start, without running; the result and the errors (no dialog) |
| `run`, `stop`, `get_output` | starts the program (F5), stops it, what it wrote |
| `search_docs` | searches the documentation of fire (the language, the libraries, the tools): three sections with file and heading |
| `read_doc` | one section of a page (without a heading: the headings of the page) |
| `list_samples`, `list_sample_files`, `read_sample_file` | the sample programs, the files of one, one file |

Every change goes through the editor: the user sees it and can undo it (Ctrl+Z); nothing is saved by a tool. The tools give back little at a time (a few
hits, one section, one file) - small models have a small context.

Resources: `spark://state` (the state as JSON; subscribe to it - it changes with the active document, a build and a run) and `spark://output`.
Notifications (`notifications/message`, logger `spark`): `{"event": "build", "ok": ..., "errors": ..., "warnings": ...}`, `run started`, `run ended` - on the
stream of the session (GET), or with the next answer.

## Other clients

Any MCP client that speaks Streamable HTTP with a header can connect, e.g. an agent on the command line:

```
claude mcp add --transport http spark http://127.0.0.1:40155/mcp --header "Authorization: Bearer <token>"
```

(The port and the token change when spark starts again: take them from the connection file.)

## spark in fire

spark in fire (`tools/spark/app/Mcp.fire`) serves the same tools, resources and events with [`Mcp.HttpHost`](../networking/mcp.md#a-server-in-a-program-with-a-window)
of the package `mcp`:

* *Tools > MCP Server (for AI Tools)* switches it on and off and is kept (`spark.mcpServer` in spark's settings: it starts with the next spark). *Tools > Options >
  AI Tools* has the same switch and the **port** (`spark.mcpPort`; 0, the default, takes a free one at every start; a fixed port that another program - or another spark -
  has is refused, and the status bar says why). The status bar shows the URL and the file of the token when it starts.
* Nothing waits in the window: the server is a job of the window's dispatcher (`Pump` reads what came, answers, sends the events), and `check` is an answer that
  comes later - the request stays open until the build has ended.
* `check` is *Run > Build virtual...* (`forge build --engine vm` with the unsaved texts of the editors); `run` starts the program without the debugger (a
  breakpoint does not stop it) with its output in the Output panel, also for a console program; `kind` in `spark_state` is the editor of the document (`text`,
  `markdown`, ...).
* The connection file is written only readable by the user (`chmod 600` outside Windows). spark removes `spark-mcp.json` only when it still names this spark (with
  several sparks the one started last keeps its file), and at the start the files `spark-mcp/<pid>.json` of sparks that are no longer running.
* It also runs while the assistant is on (*Tools > Assistant*, `spark.assistant`; switching the assistant off stops it unless *MCP Server* is on); the assistant's poke
  (Ctrl+^) and "closing" are its events (`{"event": "poke"}`, `{"event": "closing"}`, logger `spark`).
* `FIRE_MCP_FOLDER` puts the connection files into another folder (the tests use it; normally unset) - also `assistant.pid` and `assistant-native/`, and the
  assistant looks for the sparks there.
