# Networking

fire talks to the network with these packages, each imported on its own:

| Import | Package | What |
| --- | --- | --- |
| `#import "net"` | `fire-net` | TCP clients and servers, UDP, DNS - this page |
| `#import "net.channel"` | `fire-net.channel` | `Net.Channel<T>`: a channel between programs over TCP, values as JSON, lent frozen objects - [Net.Channel](net-channel.md) |
| `#import "http"` | `fire-http` | an HTTP/1.1 client and server, written in fire on top of `net` - [HTTP](http.md) |
| `#import "tls"` | `fire-tls` | TLS 1.2/1.3 over a TCP connection; `http` uses it for `https://` - [TLS](tls.md) |
| `#import "wifi"` | `fire-wifi` | the radio of a board: scan, join, access point - [WiFi](wifi.md) |

They work the same in the VM and in a native program, on Windows, Linux, macOS and the ESP32 (over lwIP); a platform without a network (`freertos`
without a board package) throws a `NetException` with code `Net.NetCodes.Unsupported` at the first call.

## A TCP client and server

```fire
#import "net"

var listener = new Net.TcpListener("127.0.0.1", 0)      // port 0: any free port
var port = listener.Port

fire handover listener {                                // the server runs in a thread of its own
    var client = listener.Accept(5s)
    var buffer = new byte[64]
    var n = client.Read(buffer, 0, 64)
    client.Write(buffer, 0, n)                          // echo
    client.Close()
    listener.Close()
}

var c = new Net.TcpClient("127.0.0.1", port)
c.WriteString("hello")
var reply = new byte[64]
var n = c.Read(reply, 0, 64)
print(IO.Utf8.GetString(reply).Substring(0, n))         // hello
c.Close()
```

`fire handover` gives the listener to the thread ([threads](../language/15-threads-and-actors.md#handing-over-handover)) - a socket must not be copied.

## UDP and DNS

```fire
#import "net"

var a = new Net.UdpSocket("127.0.0.1", 0)
var b = new Net.UdpSocket("127.0.0.1", 0)
b.SendString("ping", "127.0.0.1", a.Port)
var buffer = new byte[32]
var n = a.ReceiveFrom(buffer, 0, 32, 2s)
print(n + " bytes, from b: " + (a.FromPort == b.Port))   // 4 bytes, from b: True
print(Net.Dns.First("localhost"))                         // 127.0.0.1
```

## How it works


```
program        #import "net"      TcpClient, TcpListener, UdpSocket, Dns, NetAddress   (fire, package fire-net)
bridge         fire_bridge_net.h     handles, errors, timeouts, policy                  (C99, shared by VM and native; TinyCC is enough)
platform       fire_net_*            connect/listen/accept/send/recv/poll/resolve       (packages/net/native: posix BSD sockets, windows Winsock, esp32 lwIP; freertos/wasm none)
```

* **Handles, not objects:** a socket is an integer handle in a table of the bridge, like the streams of `io`. The fire classes own the handle (`Close()`, destructor closes it).
* **Streams:** a connected TCP socket is an `IO.Stream` (`Read`, `Write`, `ReadByte`, ..., not seekable) so everything that works with streams works with the network
  (`IO.Stdio`, text readers, a future HTTP package). `UdpSocket` is message based: `SendTo(buffer, host, port)`; `ReceiveFrom(buffer, offset, count)` gives the size, the sender is `FromHost`/`FromPort`.
* **Blocking with a timeout, and waiting:** every call that waits takes an optional [a time limit](../language/20-time.md#time-limits) - `5s`, a `TimeSpan` or milliseconds - (`Read`, `Accept`, `Connect`, `ReceiveFrom`); `Available()` / `Poll(read, write, timeout)` ask without
  waiting. Waiting is **not deaf** like `Sleep`: the natives are only asked (a timeout of 0), never made to wait. Between two attempts the fire code waits with `__fd_wait` of the runtime: in a
  program with fire threads a **poller thread** of the runtime (poll()/WSAPoll) wakes the task when the socket is ready - nobody polls, an idle connection costs nothing (docs/ROADMAP_HTTP.md step 0);
  the wait follows the task's token (`until`, cancelling) and gives the worker to other tasks. Without fire threads, with TinyCC and on the boards it sleeps 1 to 10 ms between the attempts as before.
  Either way `terminate`, threads and the main queue keep working (THREADING_DESIGN.md section 7). No hidden background threads on small targets.
* **Errors:** `NetException` with a `Code` (`Refused`, `TimedOut`, `Unreachable`, `AddressInUse`, `Closed`, `Unsupported`, ...), never a crash; an error text from the OS goes into `Message`.
* **Addresses:** a host - a name or an IPv4 or IPv6 address as text - and a port, always two arguments; `Net.Dns.Resolve("example.org")` returns the addresses of a name as a list.
* **Policy:** the host can restrict the network, as it can the files: it is asked for every host and port (`fire_host.net_allow`, see *The host decides* below). `fire` allows everything, but for a script in a [frame](../spec/SANDBOX.md#the-frame).
* **Tests:** loopback only (a listener and a client in the same program, in threads) - no real network in the test suite. UDP: loopback datagrams. DNS: `localhost` and literal addresses.

## Reference

Everything is in `namespace Net`. The package needs `io` and `time` (they come with it). Time limits are a `TimeSpan`, a time value (`500ms`, `5s`) or a number (milliseconds); `undefined` means "no limit".

| class | |
|---|---|
| `Net.TcpClient(host, port, timeout = 10000)` | connects; an `IO.Stream` (`Read`, `Write`, `ReadByte`, `ReadBytes`, `CopyTo`, ...), plus `WriteString(text)` (UTF-8), `ReadTimeout`/`WriteTimeout` (settable), `RemoteHost`, `RemotePort`, `LocalHost`, `LocalPort`, `Available`, `WaitReadable(timeout = 0)`, `WaitReadableOr(timeout, channel.__Node())` (1 readable, 4 the channel has something or is closed, 0 the time ran out: one wait for both), `NoDelay`, `KeepAlive`, `Shutdown(0 receive \| 1 send \| 2 both)`, `Close()`. `Read` returns 0 when the other side has closed its end. |
| `Net.IConnection` (interface) | what a network connection can do, implemented by `Net.TcpClient` and `Tls.Stream`: it extends `IO.IStream` (`Read(buffer, offset, count)`, `Write(buffer, offset, count)`, `Flush()`, `Close()`) and has the properties `ReadTimeout`, `WriteTimeout` (`get`/`set`, milliseconds or a time like `5s`, `undefined` for no limit) and `RemoteHost`, `RemotePort`, `LocalHost`, `LocalPort` (`get`). Code that works with any connection (like `Http.Server`) takes a `Net.IConnection`; since it is an `IO.IStream`, it goes without a cast to code that only reads and writes (`IO.IStream s = connection`, a parameter of type `IO.IStream`). |
| `Net.TcpListener(host, port, backlog = 16)` | host `""` listens on every interface (see *Every interface* below), port 0 takes a free port: `Port`, `Host`; `Accept(timeout = undefined)` returns a `TcpClient` (`Net.TimeoutException` when the limit runs out), `TryAccept(timeout)` returns undefined instead, `Pending(timeout = 0)`, `Close()` |
| `Net.UdpSocket(host = "", port = 0)` | `SendTo(buffer, offset, count, host, port)`, `SendTo(buffer, host, port)`, `SendString(text, host, port)`, `ReceiveFrom(buffer, offset, count, timeout = undefined)` returns the size of the datagram (a longer one is cut), the sender is `FromHost`/`FromPort`; `Port`, `Available` (size of the next datagram), `WaitReadable(timeout = 0)`, `Broadcast`, `Close()` |
| `Net.SecureRandom` | random bytes of the operating system, for keys and tokens (not the `random` package): `Fill(buffer, offset = 0, count = -1)`, `Bytes(count)`, `Hex(count)` (2 * count hex digits). Linux and the other Unixes `/dev/urandom`, macOS `arc4random_buf`, Windows `RtlGenRandom`, ESP32 `esp_fill_random`; a `Net.NetException` (`Net.NetCodes.Unsupported`) without a source |
| `Net.Dns` | `Resolve(host)` returns a list of the addresses as text (IPv4 and IPv6; a literal address gives itself), `First(host)` |

**Every interface:** host `""` (`Net.TcpListener`, `Net.UdpSocket`, `Http.Server`) listens on IPv6 with IPv4 in it (dual stack, `::`) where the system has IPv6, and on IPv4 alone
(`0.0.0.0`) where it has none - a container or a machine with IPv6 switched off (the IPv6 socket fails with "Address family not supported", or no IPv6 address can be bound): the
listener works either way, `Host` says which. Only a port that is taken or not allowed is an error of the IPv6 attempt itself; then IPv4 is not tried. The environment variable
`FIRE_NET_NO_IPV6=1` makes the IPv6 attempt fail as on such a machine (to test the fallback).

Errors: `Net.NetException` (`Message`, `Code`) and its subclasses `RefusedException` (`Refused`), `TimeoutException` (`TimedOut`), `ClosedException` (`InvalidHandle` handle closed, `Closed` reset or ended, `NotConnected`), `PermissionException` (`Denied` the host's policy, `Permission` the operating system), `ResolveException` (`ResolveFailed`);
the other codes (`InvalidArgument`, `Unreachable`, `AddressInUse`, `Unsupported`, `Other`) come as a plain `NetException`. `Code` is a value of the enum `Net.NetCodes` (`e.Code == Net.NetCodes.TimedOut`; printed it shows its name, `e.Code!int` is the number of the bridge: 1 `InvalidArgument` to 15 `Certificate`, `Tls` 14 and `Certificate` 15 are those of `Tls.TlsException`). A destructor closes what is left open, and so does the end of the program.

The host decides: the library asks through `fire_host.net_allow` (native/abi/fire_pkg_abi.h); `fire`, the VM in C, allows everything unless the program runs in a [frame](../spec/SANDBOX.md#the-frame). A native build is
unrestricted unless the target defines `FIRE_NET_POLICY` (a C function `int(const char* host, int port, int access, char* reason, size_t size)`, 1 allowed). A platform without a network (`freertos` until a board package provides one) throws `NetException` with `Net.NetCodes.Unsupported` on the first call.

**Byte buffers:** the methods that take `byte[]` need a byte buffer (`new byte[n]`, `"text".ToBytes()`, `IO.Utf8.GetBytes(text)`, what `Read` and
the other methods return). A declared `byte a[] = [1, 2, 3]` is a buffer as well, and a method that sends takes an array literal of numbers
from 0 to 255. A method that fills its argument needs a real buffer: an array is copied into a new one, and what is written there does not come back
(the warning `TC032`).
