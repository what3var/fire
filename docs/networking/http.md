# HTTP (`#import "http"`)


Written in fire on top of `net`: a connection is a `Net.IConnection` (a `Net.TcpClient`, or a `Tls.Stream` for https). Everything is in `namespace Http`; the package needs `net` (and with it `io`, `time`).

```
var client = new Http.Client()
var r = client.Get("http://example.org/")
print(r.Status + " " + r.Reason + " " + r.Text())

var server = new Http.Server("127.0.0.1", 8080)
server.Route("GET", "/hello", func (req) => Http.Response.FromText("hello " + req.Query("name", "world")))
server.Route("POST", "/echo", func (req) => req.Text())            // a text becomes a 200 text response, undefined a 204
server.Run()                                                       // or ServeOne(timeout) in a loop of your own
```

| class | |
|---|---|
| `Http.Client` | `Get(url)`, `Head`, `Delete`, `Post(url, body, contentType = undefined)`, `Put`, `Request(method, url, body, headers)`; a body is a text (UTF-8) or a byte buffer; `headers` an `Http.Headers` or undefined. Settings: `Timeout` (connecting and every read and write, [a time limit](../language/20-time.md#time-limits): `5s`, a `TimeSpan` or milliseconds; 30 s, `undefined`: none), `FollowRedirects` (true), `MaxRedirects` (5), `MaxBodyBytes` (16 MiB), `UserAgent`, `Headers` (sent with every request), `Tls` (a `Tls.Options` for `https://`: an own CA, a client certificate; undefined: the system's certificates). Redirects 301/302/303 become a GET without body, 307/308 keep method and body. Sends `Connection: close`. Understands `Content-Length`, chunked bodies (trailer fields in `response.Trailers`) and bodies that end with the connection; sends no `Accept-Encoding`, so bodies come uncompressed. `Send(method, url, body, headers)` streams the body instead of reading it (below), `GetFile(url, path, headers)` writes it into a file. |
| `Http.Response` | `Status`, `Reason`, `Headers`, `Body` (bytes), `Url` (the final URL), `Ok` (2xx), `Length`, `Text()` (UTF-8), `Header(name)`; of `Send`: `Stream` (the body as it arrives), `SaveTo(path)`, `ReadBody()`, `Close()`; for routes: `FromText(text, status = 200, contentType)`, `FromHtml`, `FromJson`, `Error(status, message)`, `Redirect(location, status = 302)` and `new Http.Response(status, body)` |
| `Http.Request` (server side) | `Method`, `Target`, `Path` (percent decoded), `Version`, `Headers`, `Body`, `RemoteHost`, `Query(name, fallback)` (percent decoded, `+` is a space), `Text()`, `Header(name)` |
| `Http.Server(host, port)` | host `""`: every interface - IPv6 with IPv4, or IPv4 alone without IPv6 (networking/README.md, *Every interface*); `Route(method, path, handler)` (method `"*"` = any; a path ending in `*` matches the prefix; HEAD uses the route of GET and sends no body), `Fallback(handler)` (default 404), `OnError(lambda<Exception>)` (a route's lambda threw: the handler gets the exception, `server.OnError((Exception e) => ...)`; the client gets a 500), `ServeOne(timeout = undefined)` (true if a connection was served), `Run()` (until `Stop()`), `Handle(connection)` (answers one request on a `Net.IConnection` you accepted yourself and closes it), `Port`, `Close()`; a read waits at most `ReadTimeout` (10 s; `5s`, a `TimeSpan` or milliseconds), a body has at most `MaxBodyBytes` (1 MiB; more is a 413 without the handler) |
| `Http.Headers` | `Get(name)` (not case sensitive), `Set`, `Add`, `Has`, `Remove`, `Count`; `Set`/`Add` return the headers |
| `Http.Url` | `Parse(text)` (http and https, IPv6 in brackets), `Scheme`, `Host`, `Port`, `Path`, `Resolve(reference)` (RFC 3986 section 5.2: absolute, `//host/...`, `/path`, relative with `./` and `../`, `?query`, `#fragment`; the dot segments are removed - `Http.Url.Parse("http://a/b/c/d;p?q").Resolve("../../g")` is `http://a/g`), `RemoveDotSegments(path)` |
| `Http.Uri` | `Encode(text)`, `Decode(text, plus = false)` (UTF-8 percent encoding) |

The server answers one connection after the other with `Connection: close`: simple and light enough for a microcontroller. For parallel requests run several servers (on different ports) in fire threads; a route's lambda
runs in the thread of its server. A route's lambda must not fail with a *runtime error* (`x.y` on undefined ends the thread, like anywhere): throw an exception of your own class; `OnError` sees it. Errors of the library are `Http.HttpException`
(`Code`: 1 bad URL, 2 malformed message, 3 too many redirects, 4 too large, 5 not supported; for 4 `Length` is what the `Content-Length` announced - `The message has 300000 bytes, more than the limit of 1000 bytes.` - and -1 when the body was cut off while it came: `The message is larger than 1000 bytes.`); network errors are the `Net.NetException`s of the net package. `https://` URLs work through the `tls` package ([TLS](tls.md)): the client trusts the certificates of the system; `server.UseTls(certPem, keyPem)` serves HTTPS.

## Streaming a body: `Client.Send`

`Get`, `Post`, ... and `Request` keep the body of the answer in memory (up to `MaxBodyBytes`). `Send` gives the response as soon as its header is
there and leaves the body to `response.Stream`, an `Http.BodyStream` (an `IO.Stream`) that reads it from the connection as it arrives - with a
`Content-Length`, chunked or up to the end of the connection, through the redirects `Send` follows like `Request`:

```fire fragment
var client = new Http.Client()
var r = client.Send("GET", "https://example.org/big.bin", undefined, headers)
if (r.Ok) { r.SaveTo("/tmp/big.bin") }      // a piece at a time; the file is deleted when it fails
else { r.ReadBody(); print(r.Text()) }      // or r.Stream.Read(buffer, 0, buffer.length) until it gives 0, then r.Close()
```

`MaxBodyBytes` still holds: a `Content-Length` above it is refused by `Send` itself (code 4, with the announced length in `Length`), a body without
one when it grows beyond it while it is read. The stream owns the connection: `SaveTo` and `ReadBody` close it, a body that is not read to its end
needs `r.Close()`. `client.GetFile(url, path, headers)` is `Send` with `SaveTo` for a 2xx answer (another one keeps its body in memory and writes
nothing). For own headers per hop (a token only for one host) set `FollowRedirects = false` and follow the `Location` with `Url.Resolve` yourself.

## Large files: `Http.Download`

`Http.Client` keeps a body in memory (up to `MaxBodyBytes`) or streams it (`Send`); a large file that should survive an interrupted connection goes into a file with `Http.Download`:

```fire fragment
var d = new Http.Download("https://example.org/big.bin", "/tmp/big.bin")
d.OnProgress(func (Http.Download x) => print(x.Received + " of " + x.Total))   // Total is -1 while the size is not known
d.Run()                                                         // or: while (d.Step()) { ... } in the timer of a window
if (d.Error != "") { print(d.Error) }
```

It writes into `<path>.part` and renames it when the file is complete; a file that is there already counts as done.

**The body** may come with a `Content-Length`, **chunked** (`Transfer-Encoding: chunked`) or up to the end of the connection (neither). Chunks are
decoded as they come, however the network splits them (a size line in two reads, CR and LF apart): chunk extensions (`1a;name=value`) are ignored,
the trailer fields after the last chunk (size 0) are in `Trailers`, and while the size is not known `Total` is -1 - progress then shows `Received`
alone, and at the end `Total` is the size. A connection that breaks inside a chunk (or before `Content-Length` bytes) is an error that says so
(`The connection ended inside a chunk (n bytes of it missing).`), a chunk longer than its size or a bad size line as well. The download asks for
`Accept-Encoding: identity`: the file is the bytes the server has, never a compressed form of them.

**Resuming.** A `.part` that is there is continued with `Range: bytes=<size of the part>-`. The validator of the file - its ETag (a strong one), else
its `Last-Modified` - is kept next to the part in `<path>.part.etag`, and a continuation sends it as `If-Range`, so a file that changed on the server
comes all again instead of a piece of the new one being glued to the old one. The answers:

| answer | what happens |
|---|---|
| `206` with `Content-Range: bytes <part size>-...` | the part goes on (`Resumed` is true, `Total` from the Content-Range) |
| `200` | the server ignored the range (or the file changed): the part is started again from the beginning (`Restarted` is true) |
| `206` of another range, another ETag than the one kept | the part is thrown away and the file asked for again from the beginning (`Restarted`) |
| `416` | the part is complete already (unless the `Content-Range: bytes */<size>` says another size: then again from the beginning) |

`Resume = false` throws a part away and starts from the beginning. `PieceSize = n` (bytes, default 0: one request) asks for the file in pieces: a
request with `Range: bytes=a-b` for each, until `Total` is reached (a server that answers the first with `200` simply sends all of it).

| member | |
|---|---|
| `Start()` | connects and reads the head of the answer (`Status`, `ResponseHeaders`, `Chunked`, `Total`) |
| `Step(maxBytes = 1 MiB)` | writes about that much into the file (waits for the network at most `Timeout`); true while it goes on |
| `Run()` | all of it, waiting; false (and `Error`) when it failed; stops when the running task's token is cancelled |
| `OnProgress(handler)` | called with the download after every `Step` that wrote something and once at the end (also after an error or `Cancel`) |
| `Cancel()` | stops it - from the progress lambda, between steps, or through the task's token in `Run()`: `Cancelled` is true, `Error` says it was cancelled, the part stays |
| `Retry()` | starts again after an error or `Cancel`, from the part |
| `Close()` | stops it without an error (the part stays: `Start` continues it) |
| `Received`, `Total`, `Done`, `Error`, `FinalUrl` | the bytes so far, all of them (-1: not known yet), finished (also after an error), why it failed (`""`), the URL after redirects |
| `Resumed`, `Restarted`, `Status`, `ResponseHeaders`, `Trailers`, `Chunked`, `Validator` | what the last answer was (see above) |
| `Resume` (true), `PieceSize` (0), `Timeout` (30 s; `5s`, a `TimeSpan` or milliseconds), `MaxRedirects` (8), `UserAgent`, `Tls` (a `Tls.Options`) | settings, before `Start` |

Errors leave the part (and its `.part.etag`) in place, so `Retry()` - or a new `Http.Download` of the same path, in a later run of the program -
continues it. `Http.Client` decodes chunked bodies the same way; their trailer fields are in `response.Trailers` (undefined for answers that were not
chunked).

## Proxies

The client and `Http.Download` go through a proxy when the environment names one: `HTTPS_PROXY` for https, `HTTP_PROXY` for http (or the lower case names) - a `CONNECT` tunnel, for https with TLS inside it -
with `user:password@` in the URL for `Proxy-Authorization: Basic`. `NO_PROXY` lists the hosts that do
not (a name, `.suffix` or `suffix`, `*` for all); `localhost` and `127.0.0.1` never go through one. `Http.Transport.ProxyFor(url)` says which proxy a URL
takes.

## A server and a client in one program

```fire
#import "http"

var server = new Http.Server("127.0.0.1", 0)            // port 0: any free port
server.Route("GET", "/hello", func (Http.Request req) => { return Http.Response.FromText("hello " + req.Query("name", "world")) })
server.Route("POST", "/echo", func (Http.Request req) => { return req.Text() })   // a text becomes a 200 text response
var port = server.Port

fire taking port {                                      // a client in a thread of its own
    var client = new Http.Client()
    var r = client.Get("http://127.0.0.1:" + port + "/hello?name=fire")
    print(r.Status + " " + r.Text())                    // 200 hello fire
    var p = client.Post("http://127.0.0.1:" + port + "/echo", "ping", "text/plain")
    print(p.Text())                                     // ping
}

server.ServeOne(5s)                                     // answer two requests, then stop
server.ServeOne(5s)
server.Close()
```

The other way round works too: `fire handover server { server.Run() }` moves the server with its routes to a thread, and the main program is the
client. `server` is `undefined` in the main program from then on.

## The application server: `Http.AppServer`

A server for many clients at once (docs/ROADMAP_HTTP.md step 1): every connection is a **task of its own** (natively light tasks on all cores; the waits on
the network go through the poller of the runtime), it serves **request after request** (keep-alive, also several requests sent at once), and every request
runs through a **chain of routers**.

```fire
#import "http"
class Stamp : Http.IRouter {                                    // a link of the chain: hands on and works on the answer
    public Http.Response Handle(Http.Context ctx, Http.Next next) {
        Http.Response r = next.Invoke(ctx)
        r.Headers.Set("X-Number", "" + ctx.Number)
        return r
    }
}
class Hello : Http.IRouter {                                    // answers itself, or hands on
    public Http.Response Handle(Http.Context ctx, Http.Next next) {
        if (ctx.Request.Path == "/hello") { return Http.Response.FromText("hello " + ctx.Request.Query("name", "world")) }
        return next.Invoke(ctx)                                 // the end of the chain: 404
    }
}
var server = new Http.AppServer("127.0.0.1", 8080)
server.PushTo(new Stamp()).PushTo(new Hello())
server.Run()                                                    // until Stop() or the task's token is cancelled
```

| class | |
|---|---|
| `Http.AppServer(host, port, backlog = 128)` | `PushTo(router)` (the server owns it; returns the server), `Use(func (Http.Context ctx, Http.Next next) => ...)` (a `LambdaRouter`), `UseTls(certPem, keyPem)` (the handshake runs in the task of the connection: a client that never completes it does not hold up the others), `Run()` (until `Stop()` or the token of the running task: `await server.Run() until source.Token`), `AcceptOne(timeout)` (accepts one connection and starts its task; true if one came), `Port`, `Connections`, `Settings`, `Close()` |
| `Http.ServerSettings` | `ReadTimeout` (10 s, every read and write inside a request), `KeepAlive` (5 s an idle connection waits for its next request), `MaxRequests` (1000 per connection), `MaxBodyBytes` (1 MiB), `ServerName`. The two times take a time value, a `TimeSpan` or milliseconds and read as milliseconds |
| `Http.IRouter` | `Http.Response Handle(Http.Context ctx, Http.Next next)`: answer, or `next.Invoke(ctx)` and maybe change its answer |
| `Http.Next` | `Invoke(ctx)`: the answer of the rest of the chain (404 when nothing is left) |
| `Http.Context` | `Request`, `Number` (the request's number on its connection), `Item(name, fallback)` / `SetItem(name, value)` (what a router notes for the ones behind it: the user, the session) |
| `Http.Routes` | the explicit routes as a link: `Map(method, path, func (Http.Context ctx) => ...)` (returns the routes; a text is a 200 text response, undefined a 204; a path ending in `*` is a prefix); what no route matches goes on |
| `Http.LambdaRouter(handler)` | a router from a lambda (`Use`) |
| `Http.Response.FromStream(stream, contentType, length = -1, status = 200)` | a body read from a stream while it is sent (the response owns the stream; the server closes it); without a length it goes chunked |

* **Every connection gets a copy of the chain** when its task starts (`taking`): routers are configuration. What they share - counters, caches, sessions -
  lives in an actor they ask with `await` (docs/ROADMAP_HTTP.md). A router that throws gives the client a 500.
* **Lambdas in the chain** (`Use`, `Routes`) go to the task of the connection like everything else (they may go to other threads since
  docs/ROADMAP_TASKS.md step 8 (e)); what they capture they capture with `taking`/`handover`. A chain that cannot be copied for a task (a `[NoCopy]`
  object in a router) is served in the accepting task, one request per connection without keep-alive.
* `Http.Server` (above) stays the small server for one connection after the other.

### Static files: `Http.Files`

```fire
server.PushTo(new Http.Files("wwwroot", "/", true).CacheFor(3600))   // the folder, the path it serves, "/about" finds about.html
```

`Http.Files(root, prefix = "/", omitExtensions = false)` is a link of the chain: the path of a GET or HEAD request maps 1:1 to a file under the folder
(`prefix` is the part of the path that maps to it, e.g. `"/static"`); a folder answers with its `index.html` (or `index.htm`); what is not there goes on to
the next link. The body is streamed from the file, with `Content-Type` from the extension (`Http.Mime.Of`), `ETag` and `Last-Modified` (a request with
`If-None-Match` or `If-Modified-Since` gets a 304), `Accept-Ranges` and ranges: one (`bytes=5-9`, `bytes=-3`: 206 with `Content-Range`, streamed from
the file) or several (`bytes=0-1,10-12`: 206 `multipart/byteranges`, each part with its `Content-Range`; a range outside the file is left out, all
outside: 416; more than 16: the whole file); `If-Range` with the ETag or the date asks for the range only when the file is that one. `CacheFor(3600)`
or `CacheFor(1h)` adds `Cache-Control: max-age` (a plain number is seconds).

`Map(pattern, func (Http.Request r) => path)` names the file for the paths of a pattern (`"/download/*"`, `"/logo"`) with a lambda - a path under the
folder, or undefined to go on (`files.Map("/v/*", func (Http.Request r) => "releases/" + r.Query("v", "latest") + ".zip")`). The maps come before the
plain paths and keep their rules: inside the folder, no part with a dot at its start, no sources of fire.

Never served: a path with `..` (also percent-encoded), a backslash, a colon or a part that starts with a dot (`.git`, `.env`), anything that resolves outside
the folder, and the sources of fire (`.fire`, `.fxml`, `.fireproj`, `.firesln`). A symbolic link inside the folder is followed (the file system API cannot
tell it yet). `Http.Files.Serve(file, request)` answers with one file from anywhere (a route of your own), `Http.LimitedStream(stream, count)` reads a part
of a stream.

### Sessions: `Http.Sessions`

```fire
class Counter : Http.IRouter {
    public Http.Response Handle(Http.Context ctx, Http.Next next) {
        Http.Session s = ctx.Item("session")!Http.Session
        int n = Http.Num.Parse(s.Get("n", "0")) + 1
        s.Set("n", n)
        return Http.Response.FromText("visit " + n)
    }
}
var server = new Http.AppServer("127.0.0.1", 8080)
server.PushTo(new Http.Sessions(20 * 60000, new Http.FileSessionStore("sessions"))).PushTo(new Counter())
server.Run()
server.Close()                                   // also ends the home of the sessions
```

`Http.Sessions(timeoutMs = 20 min, store = undefined, cookie = "fire-session", secure = false)` is a link of the chain: it finds the session of the request by
its cookie (or starts one), puts an `Http.Session` into the context (`ctx.Item("session")`) and sets the cookie on the answer when the session is new or got a
new id (`HttpOnly; SameSite=Lax`, with `secure` also `Secure`; an ended session clears it).

* **The home of the sessions** is an actor (`Http.SessionHome`) on a thread of its own: every access is a message to it (`await`), so they run one after
  the other and every connection sees the same state of a session, without locks. A session that no request touches for `timeoutMs` (`20min`, a `TimeSpan`
  or milliseconds) ends (and is deleted from the store). `Http.AppServer.Close()` ends the home (`Http.IClosable`).
* `Http.Session`: `Id`, `Get(name, fallback)`, `Set(name, value)` (a text; other values as their text; undefined removes), `Remove(name)`, `Renew()` (a new
  id for the same values - after a login, so that an id someone may have seen is no longer good), `End()`.
* **Ids** are 32 hex digits from the random source of the operating system (`Net.SecureRandom`); a cookie that is not such an id starts a new session.
* **Stores** (`Http.ISessionStore`: `Load(id)`, `Save(id, data)`, `Delete(id)`; the home calls them one after the other): `Http.MemorySessionStore` (the default:
  the sessions end with the program), `Http.FileSessionStore(folder)` (one file `<id>.session` per session: a restarted program finds them again). Databases
  implement the same interface later. A store keeps the values as text (`name=value&...`); live objects of a session (RPC instances) are for step 4.

### RPC: `#import "http.rpc"`

Methods and properties of classes marked `[Remote]` are called over HTTP with JSON (docs/ROADMAP_HTTP.md step 4). The package brings `reflection` and `json`;
`http` stays without them.

```fire fragment
#import "http.rpc"
[Remote]
[Lifetime "session"]                         // one instance per session (Http.Sessions before Http.Rpc); "request" (default), "single"
[Timeout 600]                                // seconds without a call until the instance ends (default 300)
class Cart {
    List<string> items = new List<string>()
    [Remote] public int Put(string name) { this.items.Add(name); return this.items.Count }
    [Remote] public List<string> Items() { return this.items }
}
var server = new Http.AppServer("127.0.0.1", 8080)
server.PushTo(new Http.Sessions()).PushTo(new Http.Rpc("/rpc", services))
```

| request | |
|---|---|
| `POST /rpc/<Name>/<Method>` (`<Name>`: the nickname or the full name) | body: the arguments as a JSON array (empty: none); `{"result": ...}` |
| `GET /rpc/<Name>/<Property>` | `{"result": ...}` |
| `POST /rpc/<Name>/<Property>` | body `[value]`: writes it |

* **Only with a session:** `Http.Sessions` must come before `Http.Rpc`, and only a client that already has a session may call - a request without the
  cookie of a living session is a 401 (it gets a session cookie with the answer; `Http.Session.IsNew` tells a session that began with the request).
* **Only what is marked is reachable:** a class with `[Remote]`, and of it only the `public` members with `[Remote]` (not static ones). Everything else is a 404; a `[Remote]` member that is
  not `public` answers with a 500. `[Remote]`
  also keeps the class and the members in a native build (like `[Keep]`), since they are only reached by their name.
* **Public names:** a class is reached by its full name (`Shop.Cart`), or - with `[Nickname "cart"]` - only by its nickname: the names of the program stay
  hidden, and two classes of the same name in different namespaces can both be offered. Two classes with the same public name are an `ArgumentException`
  when the `Http.Rpc` is made.
* **Arguments** are converted to the parameter types: numbers, texts, `bool` and arrays as they are, a JSON object to an instance of the parameter's class
  (`Json.Deserialize`). A wrong number of arguments or text that is no JSON is a 400. The result is written with `Json.Serialize` (without `$type`).
* **Errors:** what the member throws is a 500 `{"error": message, "type": class}`; another HTTP method a 405; no session a 401.
* **Lifetimes:** `request` - a new instance for every call, in the task of the connection; `session` - one per session and class; `single` - one for the
  server. Session and single instances live at the home of the RPC instances, an actor on a thread of its own (`Http.RpcHome`), so their calls run one after the
  other; `Http.AppServer.Close()` ends it.
* **Dependency injection:** `new Http.Rpc(prefix, services)` - the first constructor of the class whose parameters all come from `services` (a list; matched
  by type, a subclass or an interface) makes the instance. Actors are shared by every call; other services are copied for every connection and once for the
  home.
* `Http.ServerSettings.ShowErrors` (false): a 500 of the server tells the message of what a router threw - for development.

### WebSocket: `Http.WebSockets`, `Http.WebSocket`

```fire
class Echo : Http.IWebSocketHandler {
    public undefined Serve(Http.WebSocket ws) {                 // runs in the task of the connection, as long as it wants
        while (true) {
            var m = ws.Receive()                         // undefined: closed
            if (m == undefined) { break }
            ws.Send("echo: " + m.Text())
        }
    }
}
server.PushTo(new Http.WebSockets("/chat", new Echo()))       // for browsers add .AllowOrigin("https://example.org")

var ws = Http.WebSocket.Connect("ws://127.0.0.1:8080/chat")   // the client side (wss:// over TLS)
ws.Send("hello")
print(ws.ReceiveText(5000))
ws.Close()
```

* `Http.WebSockets(path, handler)` is a link of the chain: a GET on `path` with `Upgrade: websocket` gets the 101 (RFC 6455: `Sec-WebSocket-Accept` from SHA-1 and
  Base64), then the task of the connection gives the connection to `handler.Serve(ws)` until it returns; a request without the upgrade gets a 426, a bad
  handshake a 400. `AllowOrigin(origin)` (any number): only pages of these origins may open it (403 otherwise, also for a client that sends no origin, as `Connect` does) - the check against other sites; without
  one every origin may.
* `Http.WebSocket`: `Send(text)`, `SendBytes(data)`, `Ping()`, `Receive(timeout = -1)` (the next `Http.WebSocketMessage` - `IsText`, `Text()`, `Data`; pings are
  answered and fragments joined on the way; undefined when the other side closed it, or when `timeout` - `5s`, a `TimeSpan` or milliseconds, -1: none -
  ran out: then `IsOpen` is still true),
  `ReceiveText(timeout)`, `Close(code = 1000, reason)`, `IsOpen`, `CloseCode`. A message of more than 16 MiB closes with 1009.
* **Sending from other tasks:** a WebSocket is written by the task that owns it (over TLS the encryption is one state). `ws.Outbox` gives an end of its
  outbox (`Channel<string>`) - another task gets it with `fire with` and sends texts there; the owning task writes them while it waits in `Receive` /
  `ReceiveText`, at once: the wait is one wait for the socket and the channel (poll on the socket, woken by the channel), no turns.
  `Receive(timeout, sendFrom)` / `ReceiveText(timeout, sendFrom)` does the same for a channel of your own (a `Channel<string>`, an end of a
  `Channel.Pair<string, string>`, a `Net.Channel<string>`): what it receives goes out as text messages. A `sendFrom` that is closed and empty ends
  the wait like a timeout (undefined, `IsOpen` still true; `sendFrom.IsClosed` tells them apart): the task that sent through it has ended.
  ```fire
  var out = ws.Outbox
  fire with out { out.Send("tick") }      // another task
  var m = ws.ReceiveText()                 // "tick" goes out while this waits
  ```
  `Http.WebSocket.Connect(url, timeout, headers, compress = true)` is the client (it masks its frames, the server does not). `Http.Base64.Encode(data)`.
* **Compression** (permessage-deflate, RFC 7692): the client offers it, the server agrees (`Compression(false)` on `Http.WebSockets` says no), every
  message on its own (no context takeover in either direction - nothing is kept between messages); a message of `ws.CompressFrom` (64) bytes or more goes compressed,
  smaller ones as they are. A message of more than `ws.MaxMessageBytes` (16 MiB) closes the connection (1009). `ws.Compressed` says whether it was agreed. Browsers offer it: tried with Chromium.
* The handler is a copy for every connection, like every router. What several connections share (a chat room) is an actor that the handlers send to.

### Pages: `#import "http.pages"`

FXML views as web pages (docs/ROADMAP_HTTP.md step 6). The code-behind of a View with `[Page "/path"]` is a page:

```fire fragment
#import "http.pages"
#include "Hello.fxml"                 // <View Class="Hello"> with a TextBox nameBox, a Button OnClick="Greet", a Label title, ...
[Page "/hello"]
class HelloPage : HelloBase {
    public override undefined Greet(any sender) { this.title.Text = "Hello " + this.nameBox.Text }
}
var server = new Http.AppServer("", 8080)
server.PushTo(new Http.Sessions()).PushTo(new Http.Pages("My site"))
server.Run()
```

The sample `samples/Network and Devices/Pages` shows most elements on one page, a dialog, and a page with a parameter in its path.

* **A circuit per page view:** a GET of the path makes the page in a task of its own (an actor, `Http.PageCircuit`: the UI root without a window, the
  page, its elements, bindings and handlers) and answers with the HTML. The page belongs to the session of the request (`Http.Sessions` must come before).
  `[Page]` keeps the class in a native build.
* **Events:** the script of the pages (`/_fire/fire.js`, its style is `/_fire/fire.css`) opens the WebSocket `/_fire/ws` of the circuit with the session
  cookie of the page and sends what the user does; the circuit runs the handlers and answers with what changed: the properties of every element are
  compared with what the browser has. An element whose structure changed is sent as HTML anew - only that one, the rest of the page (its focus, what is
  typed, what is scrolled) stays. An event that changes nothing gets no answer. A tenth of a second without an event, the circuit looks itself what
  changed (another task, a timer, a `Continuous` canvas).
* **Nothing from the browser is trusted:** an event for an element that is unknown, not visible, disabled, below a dialog or of another kind does nothing, and
  neither does a number out of range. A socket of another session is closed with 4401, one for a circuit that does not exist with 4404. All texts and
  values of the page are escaped in HTML, CSS and JS.

**Paths**

| `[Page ...]` | Meaning |
| --- | --- |
| `[Page "/hello"]` | this path |
| `[Page "/user/{id}"]` | a path with a part of its own: `browser.Route("id")` is its text (decoded; `/` in it only as `%2F`). A page with the exact path (`/user/me`) goes first, then the one with more fixed parts |
| `[Page "/docs/{*rest}"]` | the last part takes the rest of the path, slashes too |
| `[Page]` | the path is the name of the class: `Shop.Cart` is `/shop/cart` (and `/shop/cart.fxml`), a class `Index` is the start of its folder - `/` or `/shop` (and `/index.fxml`) |

Two pages with the same path are an exception when `Http.Pages` is made. The classes are compiled with the project: a `.fxml` file in `wwwroot` is not read while
the server runs (`Http.Files` never serves it), it has to be included like every other view.

**The browser in the code of the page:** a page with a field `public Http.Browser browser` gets it set when it is made (after its constructor).

| Member of `Http.Browser` | Meaning |
| --- | --- |
| `Path`, `Route(name, fallback)`, `Query(name, fallback)` | the path as it was asked for, a part of it, a parameter (`?tab=2`) |
| `Title` | the title of the page: read and set |
| `Navigate(url)` | goes to another page: a path of the server, `?...`, `#...` or an http(s) address (anything else is an `ArgumentException`) |
| `Focus(element)`, `OnKey(handler)` | the focus from the server, the keys of the whole page (below) |
| `OnPointer(element, handler)` | the pointer on an element (below) |
| `ShowMessage(text, caption, buttons, icon)`, `ShowDialog(dialog)` | a dialog over the page (below) |
| `Root` | the `UI.Root` of the page: `Root.Dark`, `Root.Accent`, `Root.Resources` |
| `Call(name, args, callback, limit)`, `Run(code)`, `Vector(canvas)` | JS and drawing (below) |

The values of the markup are those of a window, with [units](../ui/markup.md) where a member has one (`Delay="2s"`); what does not fit is an error of the build.

The events of a `<View>` ([markup](../ui/markup.md#events-of-the-window-and-of-a-view)) work on a page: `OnLoaded` before its first HTML (what it changes is in it), `OnUnloaded` when the
page has ended, `OnKeyPreview` for the keys the browser reports. A page is a `<View>`, so there is no `OnClosing`.

A page that implements `Http.IPage` gets `Opened(Http.Browser browser)` once, before its first HTML: the place to read the route and to set the title.

```fire fragment
[Page "/user/{id}"]
class UserPage : UserBase, Http.IPage {
    public undefined Opened(Http.Browser browser) {
        this.name.Text = browser.Route("id")
        browser.Title = "User " + browser.Route("id")
    }
}
```

**The elements** - layout by the browser with CSS, the model (properties, events, bindings) is that of the UI library:

| Element | In the browser |
| --- | --- |
| `StackPanel`/`Stack`, `ToolBar`, `WrapPanel` | flex boxes (direction, `gap`, padding, wrapping) |
| `Grid` | a CSS grid (`auto`, pixels, `*` as `fr`; row, column and spans) |
| `DockPanel` | nested flex boxes, the last child fills |
| `Panel`/`Canvas` | the children at their places |
| `Border`, `ScrollViewer`, `Separator` | a frame (thickness, corner radius, padding), a scrolling box, a line |
| `SplitPanel` | two panes; the splitter follows the pointer, the server hears of its end (`Position` or `Ratio`, `OnSplitterMoved`) |
| `TabControl` | the row of tabs (select, close - `OnClosing` may keep it -, pin) and the selected page |
| `FlowPanel`, `Run`, `LineBreak` | HTML text, broken by the browser, with elements in it |
| `Label`, `Button` (with `Icon`, `Image`, an accent button), `CheckBox` | text, `<button>`, a check box; with a `ControlTemplate` the HTML of the template |
| `TextBox`, `TextArea` | `<input>` (`PasswordChar`: a password field; `MaxLength`, `ReadOnly`), `<textarea>`; the text comes 150 ms after the last key (`Text`, `OnChange`, TwoWay bindings), and before a click or Enter |
| `AutoSuggestBox` | an `<input>`; its list floats below it (arrows, Enter, Escape, a click) |
| `ComboBox`, `RadioButtons` | `<select>`, a group of radio buttons |
| `Slider`, `Stepper`, `ProgressBar` | `<input type="range">` (sends while it is dragged), two buttons and a text, a bar (`IsIndeterminate`: moving) |
| `ListBox`, `ListView`, `TreeView` | rows: a click selects, a double click activates; a `ListView` with columns has a header that sorts; the arrow of a node opens and closes it. All rows are there, the browser scrolls them |
| `DataGrid` | a table: sorting, selection, check boxes, the width of the columns, editing a cell with a double click (Enter writes it - `OnCommit` may refuse -, Escape does not). It shows a window of 120 rows at a time and fetches more while scrolling |
| `MenuBar`, `ContextMenu` | below |
| `Image`, `DrawingCanvas` | a PNG (`Stretch` as `object-fit`), below |
| everything else - `Ellipse`, `Rectangle`, `Line`, `Path`, `PropertyGrid`, an element of your own with `Draw` | painted by the UI library on the server and sent as a transparent PNG when it changed; pointer, wheel and keys go to it like on the desktop |

A view inside a view is its elements (`Attach`). Common to all: `Width`, `Height`, the min/max sizes, `Margin`, the alignment, `Font`, `FontSize`, `Visible`,
`Enabled`, `ToolTip` and the colours. An `ItemTemplate` makes the rows of a list; elements in it that take events (a button) have them, and the row is
selected before its button is clicked.

**The look**

* The colours of the UI theme are CSS variables, light and dark. A page follows the setting of the browser; `pages.Look = Http.PageLook.Dark` (or `Light`) is
  one look for all pages, `browser.Root.Dark = true` that of this page. `browser.Root.Accent` is the accent colour.
* Hover, pressed, focused and disabled of the standard look are CSS, without a round trip. The elements have `Background`, `Foreground`, the colours and the
  corners of a `Border`, and what a `Style` sets.
* **Triggers of a style or template** go over the server: an element with a trigger on `Hover` or `Pressed` is marked, only those tell the browser's pointer, and
  the values of the trigger come back as a change. Triggers on `Focused` and `IsChecked` follow the property.
* Not in the model of `ui`, so not here: gradients, opacity, shadows. A font of `Fonts.Add` is not sent to the browser (its name is used when the
  browser has it).

**Pointer:** `browser.OnPointer(element, func (Http.PointerEvent e) => ...)` hears of `Enter`, `Leave`, `Down`, `Up`, `Move` (about 30 a second) and `Wheel`: `Kind`, `X` and
`Y` in the element, `Button`, `Modifiers`, `Delta`. Only elements with a handler send them.

**Dialogs:** `browser.ShowMessage("Delete it?", "Sure", UI.MessageButtons.YesNo)` shows a message over the page and waits for the answer, like
`UI.Root.ShowMessage` on the desktop; `browser.ShowDialog(dialog)` does it with a `UI.DialogWindow` of your own. While it waits, the events of the dialog run and
changes of the page are still sent; the page below takes no events. Escape and the cross give the cancel answer - so does a browser that leaves the page.
`root.ShowMessage` of the page's root comes to the same; `dialog.RunModal()` would open a window on the server. Not possible in the constructor or in
`Opened`: the browser does not have the page yet.

**A lost connection:** the page stays on the server for `pages.KeepFor` (default 30 s; `2min`, a `TimeSpan` or milliseconds) with its state. The script connects again (after 0.25 s, then with
growing pauses up to 5 s; a bar says so from the second attempt on), and the browser gets the whole page anew, since what was on its way may be
lost. When the page is gone meanwhile, the bar offers a reload. A second connection to a circuit takes it over, the older one is closed (1001). The
script says something every 25 seconds: a connection that is silent for 100 seconds counts as lost. A browser that leaves the page or closes it (1000,
1001) ends the circuit at once, one whose browser never connected ends after a minute, all end with `Http.AppServer.Close()`.

**More**

* **Errors of a page:** an exception that the code of a page does not catch - in an event handler, a timer or binding the circuit runs, a callback of
  `browser.Call`, a `TimeoutException` of a waiting `browser.Call` - ends **that circuit only**: its WebSocket is closed with **4500** ("page error" -
  the text of the exception stays on the server), the directory forgets it (a new socket for its id gets 4404), its thread ends and with it the page,
  its UI root, window and framebuffer. The other pages, the session and the server go on; the script of the page shows a bar "This page ended with an
  error. Reload" (nothing reconnects). `pages.OnError(func (Http.PageError error) => ...)` gets every such error as an `Http.PageError` (the handler is a `lambda<Http.PageError>`): `Page` (the class),
  `Path`, `Circuit` and `Session` (their ids), `Phase`, `Type` (the class of the exception) and `Message` - texts, the exception object stays in the
  thread that ended. The handler is handed over to a thread of its own (one of a variable, given without `take`: a copy of it) and runs there, one error after the other, never on the thread of a page or a
  connection (bound with `on` to an object it runs where the object lives; set it before the server runs; a handler that throws is a line on standard
  error). **Without a handler** every error is one line on standard error (`IO.Stdio.ErrorLine`):
  `Http.Pages: page 'HelloPage' (/hello), circuit <id>: a handler of the page threw Boom: bang`.
  ```fire
  var pages = new Http.Pages("My site")
  pages.OnError(func (Http.PageError error) => { print(error.Phase + " " + error.Page + " " + error.Type + ": " + error.Message) })
  ```
  The phases: `"event"` - what is described above. `"start"` - the constructor of the page threw: there is no circuit, the request that asked for the
  page gets the exception (a 500, like every exception of a router) and OnError hears of it. `"html"` - the first HTML could not be made: the circuit
  ends, the request gets the 500. A **runtime error** in the code of a page (`x.y` on undefined, an index out of range, a division by zero, a
  wrong type, calling a value that is not a lambda) is an exception of the runtime (`ArgumentException`, `IndexOutOfBoundsException`, ...) and is
  treated the same, in the VM and in a native build - an exception out of the *constructor* of a page too (the page is made through reflection,
  `Type.New`: its exception reaches the request, which answers 500).
* **Drawing:** a `DrawingCanvas` paints on the server (its `OnPaint`, its framebuffer) and goes to the browser as a PNG image (`<img>`); a new picture is sent
  when it changed (a checksum). Pointer down, move (at most every 30 ms while pressed) and up on it are its `OnMouseDown`, `OnMouseMove`, `OnMouseUp`.
  With `[Vector]` on the field of the canvas (or `browser.Vector(canvas)` later) it goes as its **drawing calls** instead: the renderer records them
  (`Renderer.Recording`, in pixels) and the browser replays them on a `<canvas>` - rectangles, ellipses and circles, lines, paths and polygons, rounded
  rectangles, points, text (in the browser's fonts: monospace for the console font), clipping. Less to send for a big canvas or one that changes often;
  a frame with a call the browser cannot replay (an image, a blur, a shadow, a material, a flood fill) goes as a PNG.
* **JS in the browser:** a page with a field `Http.Browser browser` gets it set. `any v = browser.Call("name", [args])` calls `window[name](...args)` (a
  Promise is waited for) and waits for the result (JSON: numbers, texts, bool, arrays, JsonObjects; undefined when the function threw; a TimeoutException
  after `limit`, 10 s by default: `browser.Call("name", [args], undefined, 2s)`). The call goes out on the channel at once; the socket keeps running meanwhile (it
  never waits for the circuit) and gives the answer to the page directory, which sets the wait.
  While it waits the circuit serves its messages: other events of the page can run in between (like the handlers of a window that waits). With a callback,
  `browser.Call("name", [args], func (any result) => ...)` does not wait: the call goes out with the next answer and the callback runs later, on the page's
  thread like an event. `browser.Run(code)` runs code (no result).
* **Menus:** a MenuBar shows its titles; the browser opens and closes the popups itself (a click on a title, moving to another title while one is open,
  submenus on hover), only the choice of a row goes to the server - it runs the row's `Activate` (the check mark of a `Checkable` row, its `OnClick`).
  Separators, check marks, disabled rows and the `Shortcut` text are shown.
* **Focus and keys:** the focus of the browser is that of the page's UI root (`Focused`, the element that gets the keys). A key goes to the root like on
  the desktop, to the element with the focus: the arrows, Home/End and PageUp/PageDown move in a list or a tree, Enter activates a row or is the
  `OnEnter` of a TextBox (with the text typed so far), Escape, Delete, Space, F1-F12 and shortcuts (Ctrl, Alt, Cmd with a letter) go too. A text field keeps
  its own editing: from it only Enter, Escape and the shortcuts are sent, and Ctrl+A/C/V/X/Y/Z stay the browser's (a shortcut that is sent is not the
  browser's: Ctrl+S does not save the page). `browser.Focus(element)` gives an element the focus from the server, `browser.OnKey(func (UI.Keys key, UI.KeyMods mod)
  => ...)` gets every key of the page first (true: taken), e.g. for shortcuts:
  `this.browser.OnKey(func (UI.Keys key, UI.KeyMods mod) on this => { if (UI.Keyboard.Shortcut(mod) && key == UI.Keys.S) { this.Save(); return true }; return false })`.
* **Context menus:** an element with a `ContextMenu` (a list of `UI.MenuItem`) - or one inside it - gets its menu on a right click: the server sends the rows,
  the browser shows them where the pointer is (submenus on hover, Escape or a click elsewhere closes it), the choice runs the row's `Activate`.
* **The way between socket and circuit:** when the browser connects, its WebSocket makes a `Channel.Pair` and hands the circuit the other end (an in-process
  channel - `Net.Channel` is the same between programs). The events go in on it, the answers and pushes of the circuit come out on it. The socket
  waits for the browser and the channel at once (`ws.ReceiveText(30000, link)`): what the circuit sends goes out without a delay.
* **What belongs to the program, not to a page:** a page runs in a thread of its own, statics belong to the main program. The culture (`I18n.Culture`) is one for
  the server: the buttons of a message speak its language, not that of the browser. Set `UI.PropertyGrid.AddEnumType` and the like before the server runs.
* **Not there:** drag & drop, several selected rows, moving tabs with the pointer, check boxes in a tree, the text selection of a field on the server
  (`SelectedText`), `ui.docking` (its elements are painted as one picture; the page does not import it) and `ui.code`.
