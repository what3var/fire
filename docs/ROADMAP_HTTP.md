# HTTP serving - roadmap

**Steps 0 to 7 are built**; how to use them is in [http.md](networking/http.md). This page keeps the ideas behind them, the decisions and what is open.

## What is built

| Step | What | Where |
|---|---|---|
| 0 | the poller in the scheduler: a task registers its socket and sleeps until it is ready, its time limit ran out or its token is cancelled (`__fd_wait`, `fire_fd_wait` in `fire_rt.h`: poll()/WSAPoll in a thread of its own; `Net.Clock.WaitFor`), and `Completion` | `packages/net` |
| 1 | the server core: a task per connection, keep-alive, the router chain, `Http.Context`, streamed bodies, limits (`Http.AppServer`) | `packages/http` |
| 2 | files and `wwwroot`: safety, caching, MIME, ranges, `Map(pattern, lambda)` (`Http.Files`) | `packages/http` |
| 3 | sessions with their home and time limit, `ISessionStore` in memory and in files (`Http.Sessions`) | `packages/http` |
| 4 | RPC with dependency injection and lifetimes: `[Remote]`, `[Lifetime]`, `[Timeout]`, `[Nickname]` | `packages/http.rpc` |
| 5 | WebSocket server and client, compression, sending from another task (`ws.Outbox`) | `packages/http` |
| 6 | FXML pages in the browser: HTML with CSS layout, events and updates over the WebSocket, dialogs, routes, errors (`Http.Pages.OnError`), a lost connection comes back to its page (`KeepFor`, 30 s) | `packages/http.pages` |
| 7 | `DrawingCanvas` as a PNG or as recorded drawing calls (`[Vector]`), `browser.Call`, `browser.Run` | `packages/http.pages` |

## The ideas behind it

* **Every connection is a task of its own.** The accept task only hands the connection over. A native build carries thousands of connections (keep-alive,
  WebSockets of pages) without a system thread each; in the VM every fire thread is a system thread: good for development, the native build is the target for
  many connections.
* **Every session has a home**: an actor that owns the session. All work on it runs one after the other there - consistent without locks.
* **A router returns a response object** (no hidden state): `Http.Response Handle(Http.Context ctx, Http.Next next)`. It answers itself or calls `next`, and can
  work on the answer of the rest of the chain.
* **Routers are configuration: every connection task gets a copy of the chain.** Shared state (rate limits, caches, counters) is not kept in a router but in an
  actor that the router asks with `await`. (A first approach, decided by the user; to be measured.)
* **Order:** the session before the authentication (a login lives in the session). The router *authenticates* (who); the endpoint *authorizes* (may), because only
  it knows the target.
* **`wwwroot`:** no path traversal, **never serve `.fire` sources**. A native build has no compiler at run time: pages and classes are compiled with the project.
* **RPC:** only what is marked is reachable; only a client that has a session may call (401 otherwise); arguments are checked against the parameter types.
* **Pages** (decided by the user: the browser lays out): no virtual DOM - the server compares the properties of the elements and sends `(element, property, value)`.
  An exception out of the code of a page ends only its circuit (decided by the user: the framework catches them).
* **Socket and circuit are joined by a `Channel.Pair`:** events in, answers and pushes out, no actor round trip per event; the socket waits for the WebSocket and the
  channel at once.
* A cookie of a session is `HttpOnly`, `Secure`, `SameSite`; a new id after the login; the origin is checked for WebSockets.

## Open

* **Poller:** poll()/WSAPoll is enough for hundreds of sockets; for many thousands epoll (Linux), kqueue (macOS) and IOCP (Windows) can replace it.
* **Waiting, stage 2:** a general `await any [...]` over sockets, channels and completions (built is the wait for one socket and one channel).
* **The copy of the router chain per connection:** measure whether it is cheap enough; else one per worker.
* **Files:** symbolic links (the file system API cannot tell them).
* **Sessions:** one home per session, when one home becomes the bottleneck; several processes on one store need versions (optimistic locking); a store in a database
  (the interface `ISessionStore` is there).
* **RPC:** events; the random instance ids (instances are addressed by class and session for now).
* **Pages:** a `.fxml` file in `wwwroot` without a class of its own (the compiler would have to collect the folder: today every page is included and has its class);
  drag & drop, several selected rows, moving tabs, `ui.docking` and `ui.code` in the browser, the fonts of `Fonts.Add`.
