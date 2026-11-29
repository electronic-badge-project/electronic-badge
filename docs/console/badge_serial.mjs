// Native browser / Node ES module implementing the USB picture badge serial wire protocol.
// Zero dependencies; works over Web Serial, WebUSB CDC (WebUsbCdcPort), or mock streams in tests.

export const SERIAL_BAUD = 115200;
export const SERIAL_TIMEOUT_MS = 10000;
export const TRANSFER_TIMEOUT_MS = 90000;
export const MAX_DATA_BYTES = 64 * 1024 * 1024;
export const UPLOAD_CHUNK_BYTES = 4096;
export const SFX_MAX_SLOTS = 16;

const textEncoder = new TextEncoder();
const textDecoder = new TextDecoder("utf-8", { fatal: true });

const crcTable = new Uint32Array(256);
for (let n = 0; n < 256; n++) {
  let c = n;
  for (let k = 0; k < 8; k++) c = (c & 1) ? (0xedb88320 ^ (c >>> 1)) : (c >>> 1);
  crcTable[n] = c >>> 0;
}

export function crc32(bytes) {
  let c = 0xffffffff;
  for (let i = 0; i < bytes.byteLength; i++) {
    c = crcTable[(c ^ bytes[i]) & 255] ^ (c >>> 8);
  }
  return (c ^ 0xffffffff) >>> 0;
}

const BDGJ1_MARKER = [0xff, 0xfe, 0x00, 0x0f, 0x42, 0x44, 0x47, 0x4a, 0x31];

// Wrap a raw SOI..EOI JPEG in the firmware's 19-byte BDGJ1 length+CRC header.
export function tagBadgeJpeg(jpeg) {
  if (
    !(jpeg instanceof Uint8Array) ||
    jpeg.byteLength < 4 ||
    jpeg[0] !== 0xff ||
    jpeg[1] !== 0xd8 ||
    jpeg[jpeg.byteLength - 2] !== 0xff ||
    jpeg[jpeg.byteLength - 1] !== 0xd9
  ) {
    throw new Error("浏览器返回了无效 JPEG 数据。");
  }
  const tagged = new Uint8Array(jpeg.byteLength + 17);
  tagged.set(jpeg.subarray(0, 2), 0);
  tagged.set(BDGJ1_MARKER, 2);
  const view = new DataView(tagged.buffer);
  view.setUint32(11, tagged.byteLength, true);
  // Bytes 15..18 are zero-initialized by Uint8Array, matching firmware normalization.
  tagged.set(jpeg.subarray(2), 19);
  view.setUint32(15, crc32(tagged), true);
  return tagged;
}

// Compute the internal BDGJ1 CRC (bytes 15..18 normalized to zero) reusing crc32().
export function normalizedJpegCRC(bytes) {
  if (!(bytes instanceof Uint8Array) || bytes.byteLength < 19) return 0;
  const normalized = bytes.slice();
  normalized.fill(0, 15, 19);
  return crc32(normalized);
}

// Verify a downloaded slot JPEG against BDGJ1 integrity and the device catalog.
// Separates catalog integrity from screen display currency so a saved overwrite whose
// screen switch failed can still be previewed with an explicit stale-display notice.
export function verifyTaggedJpegReadback({ bytes, transferCrc, catalogEntry, state, slot }) {
  if (
    !(bytes instanceof Uint8Array) ||
    bytes.byteLength < 21 ||
    bytes[0] !== 0xff ||
    bytes[1] !== 0xd8 ||
    bytes[2] !== 0xff ||
    bytes[3] !== 0xfe ||
    bytes[4] !== 0x00 ||
    bytes[5] !== 0x0f ||
    String.fromCharCode(...bytes.subarray(6, 11)) !== "BDGJ1" ||
    new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength).getUint32(11, true) !== bytes.byteLength ||
    bytes[bytes.byteLength - 2] !== 0xff ||
    bytes[bytes.byteLength - 1] !== 0xd9
  ) {
    throw new Error("设备返回了无效的带校验 JPEG 图片。");
  }
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const storedCrc = view.getUint32(15, true);
  if (normalizedJpegCRC(bytes) !== storedCrc) {
    throw new Error("JPEG 文件内部 CRC 校验失败，请重新读取。");
  }
  if (!catalogEntry || catalogEntry.crc32 !== transferCrc || catalogEntry.bytes !== bytes.byteLength) {
    throw new Error("JPEG 文件与设备目录的 CRC 或长度不一致，请刷新目录后重试。");
  }
  const displayStale = Boolean(
    state &&
    state.current === slot &&
    Number.isInteger(state.current_crc32) &&
    state.current_crc32 !== transferCrc
  );
  return { storedCrc, transferCrc, bytesLength: bytes.byteLength, displayStale };
}

// Parse firmware post-commit partial failure: "ERR saved_display_failed 3" / "ERR saved_preferences_write 3".
export function parseSavedUploadError(line) {
  const match = /^ERR (saved_[a-z0-9_]+) ([0-9]+)$/.exec(line);
  if (!match) return null;
  const code = match[1];
  const savedSlot = Number(match[2]);
  if (!Number.isInteger(savedSlot) || savedSlot < 0 || savedSlot > 2147483646) return null;
  const reason =
    code === "saved_preferences_write"
      ? "写入当前槽位设置（NVS）失败"
      : code === "saved_display_failed"
        ? "切换屏幕显示失败"
        : code;
  const err = new Error(`图片已保存到槽位 #${savedSlot}，但${reason}；请以刷新后的目录为准。`);
  err.saved = true;
  err.savedSlot = savedSlot;
  err.deviceCode = code;
  return err;
}

export class BadgeSerial {
  constructor(options = {}) {
    this.port = null;
    this.reader = null;
    this.writer = null;
    this.chunks = [];
    this.chunkOffset = 0;
    this.buffered = 0;
    this.tail = Promise.resolve();
    this.closing = false;
    this.closePromise = null;
    this.serialTimeoutMs = options.serialTimeoutMs ?? SERIAL_TIMEOUT_MS;
    this.transferTimeoutMs = options.transferTimeoutMs ?? TRANSFER_TIMEOUT_MS;
    this.chunkBytes = options.chunkBytes ?? UPLOAD_CHUNK_BYTES;
  }

  get open() {
    return !!this.port && !!this.reader && !!this.writer && !this.closing;
  }

  async connect(port) {
    if (this.open) return;
    await this.close();
    await port.open({ baudRate: SERIAL_BAUD, bufferSize: 65536 });
    if (!port.readable || !port.writable) {
      await port.close().catch(() => {});
      throw new Error("浏览器未提供可读写的串口流。");
    }
    this.port = port;
    this.reader = port.readable.getReader();
    this.writer = port.writable.getWriter();
    this.chunks = [];
    this.chunkOffset = 0;
    this.buffered = 0;
    this.closing = false;
  }

  close() {
    if (this.closePromise) return this.closePromise;
    if (!this.port && !this.reader && !this.writer) return Promise.resolve();
    this.closing = true;
    const reader = this.reader;
    const writer = this.writer;
    const port = this.port;
    this.closePromise = (async () => {
      try { if (reader) await reader.cancel(); } catch (_) {}
      try { if (writer) await writer.abort(); } catch (_) {}
      try { if (reader) reader.releaseLock(); } catch (_) {}
      try { if (writer) writer.releaseLock(); } catch (_) {}
      try { if (port) await port.close(); } catch (_) {}
    })().finally(() => {
      if (this.reader === reader) this.reader = null;
      if (this.writer === writer) this.writer = null;
      if (this.port === port) this.port = null;
      this.chunks = [];
      this.chunkOffset = 0;
      this.buffered = 0;
      this.closing = false;
      this.closePromise = null;
    });
    return this.closePromise;
  }

  run(task) {
    const operation = this.tail.catch(() => {}).then(async () => {
      if (!this.open) throw new Error("徽章串口未连接。");
      return task();
    });
    this.tail = operation;
    return operation;
  }

  _deadline(timeout) {
    return performance.now() + timeout;
  }

  async _withDeadline(promise, deadline, cancel, label) {
    const remaining = deadline - performance.now();
    if (remaining <= 0) {
      cancel();
      throw new Error(label + "超时；串口连接已取消，请重新连接。");
    }
    let timer;
    try {
      return await Promise.race([
        promise,
        new Promise((_, reject) => {
          timer = setTimeout(() => {
            // Reject BEFORE calling cancel(), because reader.cancel() synchronously
            // resolves pending reader.read() with { done: true } and would otherwise
            // beat the timeout rejection in Promise.race().
            reject(new Error(label + "超时；串口连接已取消，请重新连接。"));
            cancel();
          }, remaining);
        }),
      ]);
    } finally {
      clearTimeout(timer);
    }
  }

  async _write(bytes, deadline) {
    if (!this.writer) throw new Error("串口写入流已断开。");
    try {
      await this._withDeadline(
        this.writer.write(bytes),
        deadline,
        () => { try { void this.writer?.abort("timeout").catch(() => {}); } catch (_) {} },
        "写入设备"
      );
    } catch (error) {
      if (/超时/.test(error.message)) throw error;
      throw new Error("串口写入失败或设备已断开。");
    }
  }

  async _writeLine(command, deadline) {
    if (!command || /[\r\n]/.test(command)) throw new Error("内部错误：串口命令格式无效。");
    await this._write(textEncoder.encode(command + "\n"), deadline);
  }

  async _readMore(deadline) {
    if (!this.reader) throw new Error("串口读取流已断开。");
    let result;
    try {
      result = await this._withDeadline(
        this.reader.read(),
        deadline,
        () => { try { void this.reader?.cancel("timeout").catch(() => {}); } catch (_) {} },
        "读取设备"
      );
    } catch (error) {
      if (/超时/.test(error.message)) throw error;
      throw new Error("串口读取失败或设备已断开。");
    }
    if (result.done) throw new Error("设备已断开串口。");
    if (result.value?.byteLength) {
      this.chunks.push(result.value);
      this.buffered += result.value.byteLength;
    }
  }

  _take(length) {
    if (length > this.buffered) throw new Error("内部错误：串口缓冲区不足。");
    const result = new Uint8Array(length);
    let output = 0;
    while (output < length) {
      const chunk = this.chunks[0];
      const count = Math.min(length - output, chunk.byteLength - this.chunkOffset);
      result.set(chunk.subarray(this.chunkOffset, this.chunkOffset + count), output);
      output += count;
      this.chunkOffset += count;
      this.buffered -= count;
      if (this.chunkOffset === chunk.byteLength) {
        this.chunks.shift();
        this.chunkOffset = 0;
      }
    }
    return result;
  }

  _newlineOffset() {
    let offset = 0;
    for (let i = 0; i < this.chunks.length; i++) {
      const chunk = this.chunks[i];
      const start = i === 0 ? this.chunkOffset : 0;
      for (let j = start; j < chunk.byteLength; j++, offset++) {
        if (chunk[j] === 10) return offset;
      }
    }
    return -1;
  }

  async _readLine(deadline, maximum = 65536) {
    while (true) {
      const newline = this._newlineOffset();
      if (newline >= 0) {
        const bytes = this._take(newline + 1).subarray(0, newline);
        const content = bytes.byteLength && bytes[bytes.byteLength - 1] === 13 ? bytes.subarray(0, -1) : bytes;
        try {
          return textDecoder.decode(content);
        } catch (_) {
          throw new Error("设备返回了无效的 UTF-8 文本。");
        }
      }
      if (this.buffered > maximum) throw new Error("设备返回的文本行过长。");
      await this._readMore(deadline);
    }
  }

  async _readExact(length, deadline) {
    while (this.buffered < length) await this._readMore(deadline);
    return this._take(length);
  }

  _fatal(message) {
    try { void this.reader?.cancel("protocol error").catch(() => {}); } catch (_) {}
    return new Error("串口协议错误：" + message);
  }

  _deviceError(line) {
    if (line.startsWith("ERR ")) {
      const err = new Error("设备拒绝命令：" + line.slice(4));
      err.deviceCode = line.slice(4);
      throw err;
    }
  }

  async _expectOk(deadline) {
    const line = await this._readLine(deadline);
    this._deviceError(line);
    if (line !== "OK") throw this._fatal("设备尾部应答无效：" + (line || "空行"));
  }

  async _data(command, expectedLength = null) {
    const deadline = this._deadline(this.transferTimeoutMs);
    await this._writeLine(command, deadline);
    const header = await this._readLine(deadline);
    this._deviceError(header);
    const match = /^DATA ([0-9]+) ([0-9]+)$/.exec(header);
    if (!match) throw this._fatal("设备 DATA 头格式无效。");
    const length = Number(match[1]);
    const expectedCrc = Number(match[2]);
    if (
      !Number.isSafeInteger(length) || length < 0 || length > MAX_DATA_BYTES ||
      !Number.isInteger(expectedCrc) || expectedCrc < 0 || expectedCrc > 0xffffffff
    ) {
      throw this._fatal("设备 DATA 长度或 CRC 无效。");
    }
    if (expectedLength !== null && length !== expectedLength) {
      throw this._fatal(`设备数据长度应为 ${expectedLength} 字节，实际为 ${length}。`);
    }
    const bytes = await this._readExact(length, deadline);
    if (await this._readLine(deadline) !== "") throw this._fatal("设备二进制数据后缺少换行分隔。");
    await this._expectOk(deadline);
    if (crc32(bytes) !== expectedCrc) throw this._fatal("设备 DATA CRC 校验失败。");
    return { bytes, crc: expectedCrc };
  }

  data(command, expectedLength = null) {
    return this.run(() => this._data(command, expectedLength));
  }

  json(command) {
    return this.run(async () => {
      const deadline = this._deadline(this.serialTimeoutMs);
      await this._writeLine(command, deadline);
      const line = await this._readLine(deadline);
      this._deviceError(line);
      try {
        return JSON.parse(line);
      } catch (_) {
        throw new Error("设备返回的 JSON 状态无效。");
      }
    });
  }

  command(command) {
    return this.run(async () => {
      const deadline = this._deadline(this.serialTimeoutMs);
      await this._writeLine(command, deadline);
      await this._expectOk(deadline);
    });
  }

  upload(slot, bytes) {
    return this.run(async () => {
      const deadline = this._deadline(this.transferTimeoutMs);
      const target = slot === null ? "AUTO" : String(slot);
      await this._writeLine(`PUT ${target} ${bytes.byteLength} ${crc32(bytes)}`, deadline);
      const ready = await this._readLine(deadline);
      this._deviceError(ready);
      if (ready !== "READY") throw this._fatal("设备未进入上传 READY 状态。");
      for (let offset = 0; offset < bytes.byteLength; offset += this.chunkBytes) {
        await this._write(bytes.subarray(offset, Math.min(offset + this.chunkBytes, bytes.byteLength)), deadline);
        const ack = await this._readLine(deadline);
        this._deviceError(ack);
        if (ack !== "ACK") throw this._fatal("设备未确认上传数据块。");
      }
      const final = await this._readLine(deadline);
      const savedErr = parseSavedUploadError(final);
      if (savedErr) {
        if (slot !== null && savedErr.savedSlot !== slot) {
          throw this._fatal("设备返回的槽位编号无效。");
        }
        throw savedErr;
      }
      this._deviceError(final);
      const match = /^OK ([0-9]+)$/.exec(final);
      if (!match) throw this._fatal("设备上传完成应答无效。");
      const saved = Number(match[1]);
      if (!Number.isInteger(saved) || saved < 0 || saved > 2147483646 || (slot !== null && saved !== slot)) {
        throw this._fatal("设备返回的槽位编号无效。");
      }
      return saved;
    });
  }

  uploadSfx(slot, bytes) {
    return this.run(async () => {
      if (!Number.isInteger(slot) || slot < 0 || slot >= SFX_MAX_SLOTS) {
        throw new Error(`音效槽位超出范围（0–${SFX_MAX_SLOTS - 1}）。`);
      }
      const deadline = this._deadline(this.transferTimeoutMs);
      await this._writeLine(`SFX_PUT ${slot} ${bytes.byteLength} ${crc32(bytes)}`, deadline);
      const ready = await this._readLine(deadline);
      this._deviceError(ready);
      if (ready !== "READY") throw this._fatal("设备未进入音效上传 READY 状态。");
      for (let offset = 0; offset < bytes.byteLength; offset += this.chunkBytes) {
        await this._write(bytes.subarray(offset, Math.min(offset + this.chunkBytes, bytes.byteLength)), deadline);
        const ack = await this._readLine(deadline);
        this._deviceError(ack);
        if (ack !== "ACK") throw this._fatal("设备未确认音效数据块。");
      }
      const final = await this._readLine(deadline);
      this._deviceError(final);
      const match = /^OK ([0-9]+)$/.exec(final);
      if (!match) throw this._fatal("设备音效上传完成应答无效。");
      const saved = Number(match[1]);
      if (saved !== slot) throw this._fatal("设备返回的音效槽位编号不匹配。");
      return saved;
    });
  }
}
