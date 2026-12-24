# HTTP serving - roadmap (brainstorm)

Status: **steps 0 to 6 built** (see [Steps](#steps); this page is the design behind them, revised for the tasks, `await` and the lambda rules of docs/ROADMAP_TASKS.md). Collected ideas for an application
server on top of `fire-http` (docs/networking/http.md): a chain of routers, sessions,
static files from `wwwroot`, RPC on classes and FXML pages that run on the server and show in the browser (in the spirit of Blazor, but simpler).
Open points are marked **open**.

## 1. Tasks, connections and sessions

fire threads share no memory; since docs/ROADMAP_TASKS.md a fire thread is a light task on a pool of system threads (all cores in a native build), `await`
waits for results (also of actors), lambdas capture only with `taking`/`handover` and may go to other threads.

* **Every connection is a task of its own.** The accept task only hands the connection over: `fire handover tcp { ... }`. Thousands of connections
  (keep-alive, WebSockets of FXML pages) cost no system thread each. In the VM every fire thread is still a system thread: good for development, the
  native build is the target for many connections.
* **Every session has a home**: an actor (or a task) that owns the session object and everything that lives with it (session data, RPC instances of
  lifetime Session). A connection task sends the part of a request that needs the session there - `await session.Handle(req)` or `await on session { ... }` -
  and gets the response back (handed over). All work on a session runs one after the other at its home: the state is always consistent, without locks.
  A session that nobody uses ends at its home (`Sleep`/`until` with its time limit).
* **Single instances are actors**; the way back is `await single.Method()`.
* Time limits per request with `until`: `await endpoint.Invoke(ctx) until server.requestTimeout`.

## 2. Router chain

A request runs through a chain of routers; the last element is an endpoint that resolves the real target.

```
var server = new Http.AppServer("", 8080)
    .PushTo(take new Http.SessionResolver(store, 20min))
    .PushTo(take new Http.Authenticator(users))
    .PushTo(take new Http.Router("/app"))
    .PushTo(take new Http.EndpointSelector())
server.Start()
```

* A router returns a **response object** (no hidden state): `Http.Response Handle(Http.Context ctx, Http.Next next)`. It answers itself or calls
  `next`, and can work on the answer of the rest of the chain (cookies, compression, logging, timing).
* `PushTo` returns the server, so the declaration ends with the server and `Start()` is on the right object; the server owns the chain (`take`).
* **Routers are configuration: every connection task gets a copy of the chain** when it starts (with keep-alive the copy serves many requests). Lambdas
  of routers go along; what they need of locals or globals they capture with `taking`. **Shared state** (rate limits, caches, counters) is not kept in a
  router but in an actor that the router asks with `await`. (A first approach, decided by the user; to be measured.)
* `Http.Context`: the request plus `Session`, `User`, route values, `Items`.
* Order: session before authentication (a login lives in the session). The router *authenticates* (who); the endpoint *authorizes* (may), because
  only it knows the target: `[Authorize "admin"]` on the class.

## 3. Paths and `wwwroot`

* By convention the project has a folder `wwwroot` (any other can be set). The standard router maps paths 1:1; a parameter allows leaving out the
  extension of rendered or executed things (`.html`, classes, `.fxml`).
* Musts: no path traversal (`..`, encoded forms, symlinks), **never serve `.fire` sources**, default documents (`index.html`, `index.fxml`), MIME table,
  `ETag`/`304`, ranges, streamed bodies (`IO.IStream` as a response body, not only `byte[]`).
* A native build has no compiler at run time: `.fxml` pages and classes in `wwwroot` are **compiled with the project**; the router maps the path to the
  generated class (`Type.Named`). What is cached at run time is the HTML template of a class. Static files are copied to the output.

## 4. RPC

* Functions are called, properties changed and events raised on classes and FXML pages. Only what is marked is reachable (`[Remote]`).
* Lifetime by attribute: `[Lifetime Request]` (lives in the connection task), `[Lifetime Session]` (lives at the session's home), `[Lifetime Single]`
  (an actor), see section 1. Instances die at their timeout: idle time since the last call, default 5 min, longer with `[Timeout 30min]`.
* Dependency injection is automatic: constructor parameters by type (reflection `Constructors()`, `ParamTypes`) from a container on the server. What is
  injected across tasks are actor references (they may be shared); anything else is made where the instance lives.
  Arguments come as JSON and are checked against the parameter types.
* Instance ids are random tokens; every access checks that the id belongs to the session.

## 5. FXML in the browser

* First request: full HTML (fast, readable for search engines); then a small `fire.js` connects over a **WebSocket** and attaches to the instance.
* A page (circuit) has two tasks: one reads the WebSocket and passes events on (`on page`), the other owns the page instance - the probes and bindings
  fire at its home and write the updates to the socket themselves.
* No virtual DOM: probes and bindings tell the server exactly which property of which element changed. An update is `(element, property, value)`,
  lists get insert/remove.
* Layout `Stack`/`Grid`/absolute to flex, CSS grid, `position:absolute`; styles and triggers to CSS classes (hover etc. without a round trip). Text
  input is sent debounced.
* Drawing: the draw calls are recorded on the server (rect, text, path, image), sent as a list and replayed on a canvas 2D; unchanged frames are
  skipped by hash, images cached by id.
* JS from the server: `var r = await Js.Call("fn", args)` - the call sends the request and waits on a **`Completion`** (built, docs/ROADMAP_TASKS.md);
  the reading task sets it when the answer comes over the WebSocket (`c.Set(value)`); `until 5s` or the page's token end the wait.
* A lost WebSocket keeps the instance for a grace period (short loss of network) - built: `Http.Pages.KeepFor`, 30 s. A reload of the page is a new page:
  the browser says goodbye to the old one.

## 6. Session store

* Sessions have a time limit (set in the router's constructor) and are thread safe through their home (section 1).
* `ISessionStore` (`Load`, `Save`, `Touch`, `Delete`); `FileSessionStore` first, databases implement the same interface later.
* Only the serializable data is stored; live instances end with a restart. Written at the end of a request (milliseconds). Several processes on one
  store need versions (optimistic locking) - later.
* Cookies `HttpOnly`, `Secure`, `SameSite`; a new id after login; origin check for WebSockets.

## 7. Endpoint selector

Resolves in this order: explicit routes (lambdas), RPC/FXML, static files, fallback. The file client works with lambdas:
`Map(pattern, func(req) => path)` (URL to real path) or `Map(pattern, func(ctx) => response)` (does the request itself).

## 8. Waiting on the network (step 0)

The net package waits by polling: it sleeps 1 to 10 ms between attempts (`net.fire`). In a task that is a switch, but a server with many idle
keep-alive or WebSocket connections would wake every task up to a hundred times a second. Before the server: **a poller in the scheduler** -
epoll (Linux), kqueue (macOS), IOCP or `WSAPoll` (Windows), `select` (lwIP) - a task registers its socket and sleeps until it is ready, its time limit
ran out or its token is cancelled. **Built** (poll()/WSAPoll, not yet epoll/kqueue/IOCP): `__fd_wait(fd, events, ms)` of the runtime - natively a poller thread
(fire_rt.h `fire_fd_wait`, the waiting task parks with `blockUntil` and is woken by its address), in the C# VM of the time poll()/WSAPoll in short slices (fire.Runtime.FdWait; the VM in C calls the runtime's `fire_fd_wait`, `native/vm/vm_threads.c`);
`Net.Clock.WaitFor` in net.fire uses it, -1 (no poller) falls back to the old pause. For many thousands of sockets epoll/kqueue can replace poll() later.

## Steps

0. Poller in the scheduler (waits of the network without polling) and `Completion` - built.
1. Server core: a task per connection, keep-alive, router chain (a copy per connection), `Http.Context`, streamed bodies, limits - **built**
   (`Http.AppServer`, docs/networking/http.md). A chain with lambdas goes to the tasks since step 8 (e) (lambdas to other threads). The TLS handshake runs in the
   task of the connection (`Tls.Server.AcceptOn` with the server's context).
2. File client and `wwwroot` (safety, caching, MIME) - **built** (`Http.Files`, docs/networking/http.md). Built since: `Map(pattern, lambda)` (the file of a
   request from a lambda), several ranges in one request (multipart/byteranges), If-Range. Open: symbolic links (the file system API cannot tell them).
3. Sessions (their home, time limit) and `ISessionStore` (files) - **built** (`Http.Sessions`, docs/networking/http.md): one home actor for all sessions of a
   server on a thread of its own, ids from `Net.SecureRandom`, `Renew`, `End`, memory and file stores. Found on the way: `taking` copied an actor that it
   reached through a field (VM and native) - now its reference goes along. Open: one home per session (when one home becomes the bottleneck), live objects
   in a session (step 4).
4. RPC with DI and lifetimes - **built** (package `http.rpc`, docs/networking/http.md): `[Remote]` classes and members, JSON, lifetimes request/session/
   single (one home actor for session and single instances), `[Timeout]`, constructor injection from a list of services; `[Remote]` keeps them in a native
   build. Only a client that already has a session may call (401 otherwise); `[Nickname]` gives a class its public name (decided by the user). Found on the way (VM): `list.Add(actor)` and the assignment of an actor to a field posted a message `tryTakeTo` to the actor - ownership calls on an
   actor are no messages now. Open: events (with step 5), the random instance ids of the roadmap (instances are addressed by class and session for now).
5. WebSocket - **built** (`Http.WebSockets`, `Http.WebSocket`, docs/networking/http.md): RFC 6455 server and client, fragments, ping/pong, close, origins. Built since:
   compression (permessage-deflate without context takeover, tried with Chromium). Sending from another task: built - `ws.Outbox` (an end of a channel
   for another task) and `Receive(timeout, sendFrom)`; the owning task writes while it waits, one wait for "the socket or a channel" (`__fd_wait` with
   the node of a channel: poll in the VM, the keyed wait of the native runtime woken by the channel).
6. FXML to HTML/CSS, `fire.js`, live updates - **built** (package `http.pages`, docs/networking/http.md): a circuit per page (an actor that owns the
   UI root without a window), HTML with CSS layout (decided by the user: the browser lays out - flex, grid, nested flex for DockPanel, HTML text for the new
   `UI.FlowPanel`), events over the WebSocket, the changes found by comparing the properties. Tried in headless Chromium (Playwright).
   Built since: images, pushes without an event, lists with templates and the columns of a ListView (header, sorting), menus (MenuBar), trees.
   Focus and keys (to the focused element through the UI root, `browser.Focus`, `browser.OnKey`). Hover (the elements with a trigger
   on Hover) and context menus (a right click, the menu of the element or one around it) - built.
   Errors (decided by the user: the framework catches them): an exception out of the code of a page - a runtime error is one - ends only its circuit
   (WebSocket closed with 4500, forgotten by the directory, the browser offers a reload) and goes to `Http.Pages.OnError(handler)` (an `Http.PageError`;
   the handler has a thread of its own), without a handler as a line to standard error - built. An exception out of the constructor of a page
   (called through `Type.New`) ends only its request with a 500 and reaches OnError (phase "start"), in the VM too; the call of a value that is not a
   lambda is an `ArgumentException` natively as well - built.
   Then: the other elements of `ui` as native HTML (TextArea, ComboBox, RadioButtons, Slider, Stepper, ProgressBar, AutoSuggestBox, TabControl, SplitPanel,
   ScrollViewer, ToolBar, DataGrid with sorting and editing), everything else painted by the UI library as a transparent PNG; events only for elements that can be
   reached; clicks inside item templates; `browser.OnPointer`; dialogs (`browser.ShowMessage`, `ShowDialog`); paths with parts (`/user/{id}`) and by the name of the
   class, `Http.IPage`, `Route`, `Query`, `Title`, `Navigate`; the look of the theme as CSS variables, light and dark; the script and the style as files of
   their own (cached); a lost connection comes back to the same page (section 5).
   Open: a `.fxml` file in `wwwroot` without a class of its own (the compiler would have to collect the folder: today every page is included and has
   its class), drag & drop, several selected rows, moving tabs, `ui.docking` and `ui.code` in the browser, the fonts of `Fonts.Add`.
7. Canvas recording, JS calls - **built**: a `DrawingCanvas` paints on the server and goes as a PNG (exact, simpler than recording the calls;
   or - with `[Vector]` / `browser.Vector` - as its recorded drawing calls, replayed on a canvas 2D), its pointer events; pushes without an event (the circuit looks after a tenth of a second without one);
   `browser.Call(name, args, callback)` / `browser.Run(code)`; **the waiting form** `any v = browser.Call(name, args)` is built: the socket never waits for
   the circuit, the waiting call registers a `Completion` in the PageDirectory that the browser's answer sets (an answer that comes before the
   registration waits there for it).
   **Socket and circuit are joined by a `Channel.Pair`** (made by the socket, its other end handed to the circuit as an actor message): events in,
   answers and pushes out, no actor round trip per event. The socket waits for the WebSocket and the channel at
   once (`ws.ReceiveText(30000, link)`, no 20 ms turns any more).

## Open

* Stage 2 of the waiting: a general `await any [...]` over sockets, channels and completions (built is the wait for one socket and one channel).

* Whether the copy of the router chain per connection is cheap enough (measure; else one per worker).
