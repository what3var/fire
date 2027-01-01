# Roadmap: databases and ORM (`Data`)

**Built**: all 13 steps of the plan. How to use it: [Data](data/README.md) and [the designer](data/designer.md). This page keeps the decisions and what is open.

## What is built

| Step | What |
|---|---|
| 1 | `data` and `data.sqlite`: connection, bound parameters, `Query`/`Execute`, rows as objects, frozen or not, transactions, errors; awaitable |
| 2 | the mapping: attributes, convention, in code (`Data.Mapping.Entity<T>()`), `Ensure`, `Insert/Update/Delete/Save` per object, `Data.Entity` for `p.Save(db)` |
| 3 | `data.memory`, with a subset of SQL (decided by the user: the same code as with a real database) |
| 4 | the query builder on [expression trees](ROADMAP_EXPRESSIONS.md): `Data.Query<T>`, `ToSql`, `Include`, `Select`, `GroupBy`, `Join`/`LeftJoin` |
| 5 | `Data.Session`: identity map, snapshots, `Save` in one transaction, generated keys, `[Version]` (`Data.ConcurrencyException`) |
| 6 | relations: `[HasMany]`, `[HasOne]`, `[BelongsTo]`, `[ManyToMany]`, `Include`/`Load`, `Any`/`All` as EXISTS, writing through lists |
| 7 | `Data.Pool` (an actor home), `Http.Database` in `http.data`, the connection as a constructor parameter of an RPC class |
| 8 | `data.mysql` in fire on `net`/`tls`; tested against MariaDB 10.11 and MySQL 8.0 |
| 9 | `data.sqlserver`: TDS in fire, TLS inside TDS (`Tls.Engine`), MARS over SMP, named instances; tested against SQL Server 2022 on Linux |
| 10 | migrations: `[Migration]`, `db.Migrate/MigrateTo/Applied/Schema`, `forge data status/migrate/diff/import`, on all five databases |
| 11 | the `.fdata` format and forge's generator (classes, model, context, DDL), views, checks, types per database |
| 12 | the designer in spark (the extension `spark.datamodel`): diagrams, properties, import from a database, generate database/migration, preview |
| 13 | `data.postgres` in fire (protocol 3.0, SCRAM-SHA-256/MD5/password, streamed rows); tested against PostgreSQL 16 |

Tests: every driver runs the same suite - SQLite and memory in the normal tests (VM == native), the servers when one is configured (`FIRE_TEST_MYSQL`,
`FIRE_TEST_SQLSERVER`, `FIRE_TEST_POSTGRES`).

## Decisions that hold

- Values go into a statement only as parameters; there is no call that puts a value into the SQL text. The marker is always `?` in fire, the driver turns it into its
  own.
- The password does not belong in the URL.
- Everything that differs between the databases is in the `Data.Dialect` of the driver; the query builder and the migrations only ask it.
- A connection belongs to the thread that opened it, like any object; two tasks never use the same connection at once. A network driver waits in the poller, SQLite
  marks its worker as blocked - so `await` and `fire` scale without a thread per query.
- The connection is a class (`new Data.Connection(url)`), not a function `Data.Open(url)`: a namespace has no functions of its own.
- Frozen objects have only the writes per object: they do not change, so a session has nothing to track.
- `data.memory`: `memory:name` is shared by the connections of the program (a transaction locks it for the others); threads open their own.
- What forge generates from a `.fdata` is not edited by hand; own methods come in an extension (`extension Person { ... }`).

## Open

- SQL Server: the Windows login (NTLM/Kerberos); the strict encryption (TDS 8) is written but untried.
- PostgreSQL: COPY, LISTEN/NOTIFY and cancel.
- Queries: `db.FromSql<T>(...)` (raw SQL as the start of a query), `Distinct`, an update of many rows (`Update(p => ...)`).
- `data.memory`: writing and reading a snapshot as JSON.
- Change notifications (the update hook of SQLite, the query notifications of SQL Server) for live lists - later, with the bindings of the UI library.
