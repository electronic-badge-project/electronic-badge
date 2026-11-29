import test from "node:test";
import assert from "node:assert/strict";
import {
  BadgeSerial,
  crc32,
  parseSavedUploadError,
  UPLOAD_CHUNK_BYTES,
} from "../docs/console/badge_serial.mjs";

const enc = new TextEncoder();
const dec = new TextDecoder();

// In-memory Web Streams mock port compatible with BadgeSerial.connect(port).
function createMockPort(onHostWrite) {
  let rxController = null;
  let closed = false;
  let openedOptions = null;

  const port = {
    readable: null,
    writable: null,
    get closed() { return closed; },
    get openedOptions() { return openedOptions; },
    push(data) {
      if (closed || !rxController) return;
      const bytes = typeof data === "string" ? enc.encode(data) : data;
      rxController.enqueue(bytes);
    },
    pushFragmented(data, step = 3) {
      const bytes = typeof data === "string" ? enc.encode(data) : data;
      for (let i = 0; i < bytes.byteLength; i += step) {
        this.push(bytes.subarray(i, Math.min(i + step, bytes.byteLength)));
      }
    },
    eof() {
      if (rxController) {
        try { rxController.close(); } catch (_) {}
      }
    },
    errorRx(err) {
      if (rxController) {
        try { rxController.error(err); } catch (_) {}
      }
    },
    async open(opts) {
      openedOptions = opts;
      closed = false;
      this.readable = new ReadableStream({
        start(controller) { rxController = controller; },
      });
      this.writable = new WritableStream({
        async write(chunk) {
          if (closed) throw new Error("port closed");
          if (onHostWrite) await onHostWrite(chunk, port);
        },
      });
    },
    async close() {
      closed = true;
      this.eof();
    },
  };
  return port;
}

test("crc32 matches standard IEEE 802.3 test vector", () => {
  assert.equal(crc32(enc.encode("123456789")), 0xcbf43926);
  assert.equal(crc32(new Uint8Array(0)), 0x00000000);
});

test("parseSavedUploadError parses post-commit display/NVS errors cleanly", () => {
  const e1 = parseSavedUploadError("ERR saved_preferences_write 7");
  assert.ok(e1);
  assert.equal(e1.saved, true);
  assert.equal(e1.savedSlot, 7);
  assert.equal(e1.deviceCode, "saved_preferences_write");

  const e2 = parseSavedUploadError("ERR saved_display_failed 0");
  assert.ok(e2);
  assert.equal(e2.saved, true);
  assert.equal(e2.savedSlot, 0);
  assert.equal(e2.deviceCode, "saved_display_failed");

  assert.equal(parseSavedUploadError("ERR storage_commit"), null);
  assert.equal(parseSavedUploadError("OK 3"), null);
});

test("command and json serialize through run() FIFO queue with fragmented CRLF responses", async () => {
  const order = [];
  const port = createMockPort((chunk, p) => {
    const line = dec.decode(chunk).trim();
    order.push(line);
    if (line === "PING") {
      p.pushFragmented("OK\r\n", 1);
    } else if (line === "STATUS") {
      p.pushFragmented('{"firmware":"picture-badge-2","ok":true}\n', 5);
    }
  });

  const serial = new BadgeSerial({ serialTimeoutMs: 500 });
  await serial.connect(port);
  assert.equal(serial.open, true);

  const [p1, p2] = await Promise.all([serial.command("PING"), serial.json("STATUS")]);
  assert.equal(p1, undefined);
  assert.deepEqual(p2, { firmware: "picture-badge-2", ok: true });
  assert.deepEqual(order, ["PING", "STATUS"]);

  await serial.close();
  assert.equal(serial.open, false);
});

test("upload sends PUT header, 4096-byte chunks with per-chunk ACK, and verifies final OK slot", async () => {
  const payload = new Uint8Array(UPLOAD_CHUNK_BYTES * 2 + 123);
  for (let i = 0; i < payload.length; i++) payload[i] = (i * 31) & 0xff;

  let phase = "header";
  let receivedChunks = 0;
  let receivedBytes = [];
  let headerLine = "";

  const port = createMockPort((chunk, p) => {
    if (phase === "header") {
      headerLine = dec.decode(chunk).trim();
      phase = "chunks";
      p.push("READY\n");
      return;
    }
    receivedChunks += 1;
    receivedBytes.push(new Uint8Array(chunk));
    p.push("ACK\n");
    const total = receivedBytes.reduce((sum, b) => sum + b.length, 0);
    if (total === payload.length) {
      p.push("OK 4\n");
    }
  });

  const serial = new BadgeSerial({ transferTimeoutMs: 1000 });
  await serial.connect(port);

  const saved = await serial.upload(4, payload);
  assert.equal(saved, 4);
  assert.equal(headerLine, `PUT 4 ${payload.length} ${crc32(payload)}`);
  assert.equal(receivedChunks, 3);
  assert.equal(receivedBytes[0].length, UPLOAD_CHUNK_BYTES);
  assert.equal(receivedBytes[1].length, UPLOAD_CHUNK_BYTES);
  assert.equal(receivedBytes[2].length, 123);

  await serial.close();
});

test("upload propagates saved_* post-commit errors with saved=true and savedSlot", async () => {
  const payload = new Uint8Array([0xff, 0xd8, 1, 2, 3, 4, 0xff, 0xd9]);
  let phase = "header";

  const port = createMockPort((chunk, p) => {
    if (phase === "header") {
      phase = "chunk";
      p.push("READY\n");
    } else {
      p.push("ACK\n");
      p.push("ERR saved_preferences_write 2\n");
    }
  });

  const serial = new BadgeSerial({ transferTimeoutMs: 1000 });
  await serial.connect(port);

  await assert.rejects(
    () => serial.upload(2, payload),
    (err) => err.saved === true && err.savedSlot === 2 && err.deviceCode === "saved_preferences_write"
  );
  // Connection remains healthy after device-level ERR so console can immediately refresh catalog!
  assert.equal(serial.open, true);
  await serial.close();
});

test("download reassembles fragmented DATA payload, verifies separator/OK and CRC, rejects bad CRC", async () => {
  const payload = new Uint8Array(600);
  for (let i = 0; i < payload.length; i++) payload[i] = (i * 17 + 5) & 0xff;
  const goodCrc = crc32(payload);

  const port = createMockPort((chunk, p) => {
    const cmd = dec.decode(chunk).trim();
    if (cmd === "GET 0") {
      p.pushFragmented(`DATA ${payload.length} ${goodCrc}\n`, 4);
      p.pushFragmented(payload, 37);
      p.push("\nOK\n");
    } else if (cmd === "GET 1") {
      p.push(`DATA ${payload.length} ${(goodCrc ^ 1) >>> 0}\n`);
      p.push(payload);
      p.push("\nOK\n");
    }
  });

  const serial = new BadgeSerial({ transferTimeoutMs: 1000 });
  await serial.connect(port);

  const ok = await serial.data("GET 0", payload.length);
  assert.equal(ok.crc, goodCrc);
  assert.deepEqual(ok.bytes, payload);

  await assert.rejects(() => serial.data("GET 1", payload.length), /CRC/);
  await serial.close();
});

test("ACK timeout cancels reader and rejects promptly", async () => {
  const payload = new Uint8Array(64);
  let phase = "header";

  const port = createMockPort((_chunk, p) => {
    if (phase === "header") {
      phase = "stall";
      p.push("READY\n");
    }
    // Intentionally never send ACK!
  });

  const serial = new BadgeSerial({ transferTimeoutMs: 60 });
  await serial.connect(port);

  await assert.rejects(() => serial.upload(null, payload), /超时/);
  await serial.close();
  assert.equal(serial.open, false);
});

test("mid-transfer disconnect rejects cleanly and allows safe close()", async () => {
  const payload = new Uint8Array(UPLOAD_CHUNK_BYTES + 16);
  let phase = "header";

  const port = createMockPort((_chunk, p) => {
    if (phase === "header") {
      phase = "chunk1";
      p.push("READY\n");
    } else if (phase === "chunk1") {
      phase = "drop";
      p.push("ACK\n");
    } else {
      // Simulate sudden USB cable unplug mid-second-chunk!
      p.eof();
    }
  });

  const serial = new BadgeSerial({ transferTimeoutMs: 1000 });
  await serial.connect(port);

  await assert.rejects(() => serial.upload(null, payload), /断开/);
  await serial.close();
  assert.equal(serial.open, false);
});
