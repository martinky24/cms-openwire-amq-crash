#!/usr/bin/env python3
"""Minimal STOMP consumer that mirrors the deployed python consumer.

It subscribes to a topic and prints every message. The point of the harness is
to show what happens to this consumer when the C++ publisher sends a
TextMessage whose body is not valid Java modified-UTF-8: the broker throws
java.io.UTFDataFormatException while rendering the text for dispatch and closes
this subscriber's connection. The message never arrives here -- the consumer
just sees its socket drop (is_connected becomes False). See README.md.
"""
import logging
import os
import sys
import time

import stomp

# stomp.py logs receiver-thread exceptions (the "crash") via the logging
# module. Surface them. LOG_LEVEL=DEBUG additionally dumps every raw frame and
# its headers as they come off the wire -- handy for seeing exactly what the
# broker bridged the TextMessage into.
logging.basicConfig(
    level=getattr(logging, os.environ.get("LOG_LEVEL", "INFO").upper(), logging.INFO),
    format="%(asctime)s %(levelname)s %(name)s: %(message)s",
)

HOST = os.environ.get("STOMP_HOST", "broker")
PORT = int(os.environ.get("STOMP_PORT", "61613"))
DEST = os.environ.get("DEST", "/topic/test.topic")
USER = os.environ.get("STOMP_USER", "admin")
PASSWORD = os.environ.get("STOMP_PASSWORD", "admin")


def log(*args):
    print("[consumer]", *args, flush=True)


class Listener(stomp.ConnectionListener):
    def __init__(self):
        self.messages = 0

    def on_connecting(self, host_and_port):
        log("connecting to", host_and_port)

    def on_error(self, frame):
        log("ON_ERROR frame:", repr(frame.body))

    def on_message(self, frame):
        self.messages += 1
        body = frame.body
        log(f"ON_MESSAGE #{self.messages} "
            f"headers={frame.headers} "
            f"type={type(body).__name__} "
            f"len={len(body) if body is not None else 0} "
            f"repr={body!r}")

    def on_disconnected(self):
        log("ON_DISCONNECTED  <-- broker closed the socket / connection dropped")

    # stomp.py 8.x invokes this with a single positional arg; accept anything
    # so listener signature drift never masks the real disconnect.
    def on_receiver_loop_completed(self, *args, **kwargs):
        log("ON_RECEIVER_LOOP_COMPLETED  <-- the receiving loop has stopped")


def connect_with_retry():
    listener = Listener()
    while True:
        try:
            conn = stomp.Connection(
                [(HOST, PORT)],
                heartbeats=(0, 0),
                # auto_decode=True is the default; left explicit to make the
                # failure mode obvious. Flip to False to keep bodies as bytes.
                auto_decode=True,
            )
            conn.set_listener("main", listener)
            conn.connect(USER, PASSWORD, wait=True)
            conn.subscribe(destination=DEST, id="1", ack="auto")
            log(f"connected (stomp.py {stomp.__version__}) and subscribed to {DEST}")
            return conn, listener
        except Exception as exc:  # broker may not be up yet
            log(f"connect failed ({exc!r}); retrying in 2s")
            time.sleep(2)


def main():
    log(f"starting; stomp.py version {stomp.__version__}")
    conn, listener = connect_with_retry()
    try:
        while True:
            time.sleep(2)
            log(f"heartbeat: is_connected={conn.is_connected()} "
                f"messages_seen={listener.messages}")
    except KeyboardInterrupt:
        pass
    finally:
        try:
            conn.disconnect()
        except Exception:
            pass


if __name__ == "__main__":
    sys.exit(main())
