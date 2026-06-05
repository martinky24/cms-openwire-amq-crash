# amq-pubsub-crash

Minimal reproduction of a crash in a STOMP (`stomp.py`) consumer when a C++
ActiveMQ-CPP (CMS / OpenWire) publisher sends a message whose body is **not
valid UTF-8**.

## Topology

```
  publisher (C++ / ActiveMQ-CPP, OpenWire 61616) ──▶ broker ──▶ consumer (python / stomp.py, STOMP 61613)
                                              apache/activemq-classic:6.1.5
```

Three containers, wired together by `docker-compose.yml`:

| service     | image / build                     | role                                              |
|-------------|-----------------------------------|---------------------------------------------------|
| `broker`    | `apache/activemq-classic:6.1.5`   | stock broker, OpenWire + STOMP connectors enabled |
| `publisher` | `./publisher` (ActiveMQ-CPP 3.9.5)| CMS producer, publishes invalid-UTF-8 to a topic  |
| `consumer`  | `./consumer` (stomp.py 8.x)       | STOMP topic subscriber that crashes on the bad body |

Pub/sub is over a **topic** (`test.topic` / STOMP `/topic/test.topic`), matching
the real app.

## Run it

```bash
podman-compose up --build          # or: docker compose up --build
```

(The first `publisher` build compiles ActiveMQ-CPP from source and takes a few
minutes; it is cached afterwards.)

Watch the `consumer` logs. You will see it connect, subscribe, print normal
heartbeats, then the receiver thread dies the moment the bad message arrives.

> **Topic timing:** a non-durable topic subscriber only receives messages
> published *while it is connected*, so the consumer must be up before the
> publisher sends. The compose file orders `publisher` after `consumer` and the
> publisher waits `STARTUP_DELAY` (12s) before its first send; it then publishes
> every `PERIOD_SECONDS`, so even a missed first message is followed by more.

## The mechanism (confirmed)

The real publisher uses `createTextMessage`, so the default here is
`MSG_TYPE=text`. The crash is **broker-side, during dispatch to the
subscriber** — the bad bytes never reach `stomp.py` at all:

1. The C++ publisher builds a `TextMessage` whose `std::string` contains bytes
   that are not valid Java *modified-UTF-8* (e.g. `0xC3 0x28`: `0xC3` opens a
   2-byte sequence but `0x28` is not a valid continuation byte). ActiveMQ-CPP
   marshals the string onto the OpenWire connection **without validating it**.
2. The broker **accepts the publish** — the publisher's connection stays up and
   keeps sending. The malformed string is now stored in the topic message.
3. When the broker dispatches that message to the subscriber it must
   materialize the text (`getText()` → `DataInputStream.readUTF`). `readUTF`
   rejects the malformed sequence and throws **`java.io.UTFDataFormatException`**.
4. The broker reacts to the exception on that transport by **closing the
   subscriber's connection**:
   ```
   WARN | Transport Connection to: tcp://<consumer-ip>:<port> failed: java.io.UTFDataFormatException
   ```
5. `stomp.py` sees its socket closed, its receiver loop ends, and it reports
   `is_connected=False`. The consumer **never receives the message**
   (`messages_seen=0`); there is no Python-side decode error.

So neither a `stomp.py` `UnicodeDecodeError` nor a STOMP framing desync is
involved — the broker tears down the consumer while trying to render the text.
The consumer logs `frame.headers` and the body `repr` for any message that
*does* get through, which is how you can confirm nothing arrives in the failing
case.

## Knobs (`docker-compose.yml` → `publisher.environment`)

| var              | default       | meaning                                              |
|------------------|---------------|------------------------------------------------------|
| `MSG_TYPE`       | `text`        | `text` (matches the real app) or `bytes`             |
| `PAYLOAD_HEX`    | _(unset)_     | hex string to override the body, e.g. `70 72 C3 28 00 78`; lets you paste your app's real bytes (incl. NULs) without rebuilding |
| `PERIOD_SECONDS` | `3`           | seconds between messages                             |
| `DEST`           | `test.topic`  | topic name (consumer uses `/topic/<name>`)           |
| `STARTUP_DELAY`  | `12`          | seconds to wait for the broker on boot               |

## Notes on fixes / variations

Because the failure is the broker rejecting malformed modified-UTF-8 while
rendering a `TextMessage`, the fix belongs on the **publisher** side — don't put
non-UTF-8 / non-text bytes into a `TextMessage`:

- Send arbitrary bytes as a **`BytesMessage`** instead (`MSG_TYPE=bytes` here).
  The broker no longer tries to `readUTF` the body, so it dispatches without the
  `UTFDataFormatException`. (The bytes then reach `stomp.py` as-is — at that
  point `stomp.py`'s `auto_decode=True` becomes the thing to watch, which is a
  *separate* consumer-side concern you can probe with `MSG_TYPE=bytes`.)
- Or ensure the producer only ever puts valid UTF-8 text into a `TextMessage`.

Use `PAYLOAD_HEX` to reproduce with your app's **actual** bytes and confirm they
trip the same `java.io.UTFDataFormatException` in the broker log.

## Cleanup

```bash
podman-compose down
```
