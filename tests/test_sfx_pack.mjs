import assert from 'node:assert/strict';
import test from 'node:test';
import { deflateRawSync } from 'node:zlib';
import {
  SFX_HEADER_BYTES,
  SFX_CODEC_IMA_ADPCM,
  SFX_PACK_SCHEMA,
  crc32,
  encodeImaAdpcm,
  decodeImaAdpcm,
  encodeBsfx,
  parseBsfxHeader,
  preparePcm16Mono,
  parseBindTarget,
  parseZipEntries,
  parseSfxPackZip,
} from '../docs/console/sfx_pack.mjs';

function buildZip(files) {
  const enc = new TextEncoder();
  const localParts = [];
  const centralParts = [];
  let offset = 0;

  for (const file of files) {
    const nameBytes = enc.encode(file.name);
    const data = file.data instanceof Uint8Array ? file.data : enc.encode(file.data);
    const method = file.deflate ? 8 : 0;
    const compressed = file.deflate ? new Uint8Array(deflateRawSync(data)) : data;
    const crc = crc32(data);

    const local = new Uint8Array(30 + nameBytes.byteLength + compressed.byteLength);
    const lv = new DataView(local.buffer);
    lv.setUint32(0, 0x04034b50, true);
    lv.setUint16(4, 20, true);
    lv.setUint16(8, method, true);
    lv.setUint32(14, crc, true);
    lv.setUint32(18, compressed.byteLength, true);
    lv.setUint32(22, data.byteLength, true);
    lv.setUint16(26, nameBytes.byteLength, true);
    local.set(nameBytes, 30);
    local.set(compressed, 30 + nameBytes.byteLength);
    localParts.push(local);

    const central = new Uint8Array(46 + nameBytes.byteLength);
    const cv = new DataView(central.buffer);
    cv.setUint32(0, 0x02014b50, true);
    cv.setUint16(4, 20, true);
    cv.setUint16(6, 20, true);
    cv.setUint16(10, method, true);
    cv.setUint32(16, crc, true);
    cv.setUint32(20, compressed.byteLength, true);
    cv.setUint32(24, data.byteLength, true);
    cv.setUint16(28, nameBytes.byteLength, true);
    cv.setUint32(42, offset, true);
    central.set(nameBytes, 46);
    centralParts.push(central);

    offset += local.byteLength;
  }

  const cdOffset = offset;
  const cdSize = centralParts.reduce((sum, part) => sum + part.byteLength, 0);
  const eocd = new Uint8Array(22);
  const ev = new DataView(eocd.buffer);
  ev.setUint32(0, 0x06054b50, true);
  ev.setUint16(8, files.length, true);
  ev.setUint16(10, files.length, true);
  ev.setUint32(12, cdSize, true);
  ev.setUint32(16, cdOffset, true);

  const total = cdOffset + cdSize + eocd.byteLength;
  const out = new Uint8Array(total);
  let pos = 0;
  for (const part of [...localParts, ...centralParts, eocd]) {
    out.set(part, pos);
    pos += part.byteLength;
  }
  return out;
}

test('IMA-ADPCM encoder matches C++ BadgeSfx::ImaAdpcmEncoder golden bytes bit-for-bit', () => {
  const pcm = new Int16Array([0, 1200, 4800, 9600, 12000, 9600, 4800, 1200, -1200, -4800, -9600, -12000]);
  const encoded = encodeImaAdpcm(pcm);
  const hex = Array.from(encoded.payload, b => b.toString(16).padStart(2, '0')).join('');
  assert.equal(hex, '777777f0ff0a');
  assert.equal(encoded.initialPredictor, 0);
  assert.equal(encoded.initialStepIndex, 0);
});

test('BSFX encode/decode round-trips sine wave with > 22 dB SNR and rejects corruption', () => {
  const n = 4000;
  const src = new Int16Array(n);
  for (let i = 0; i < n; i++) {
    src[i] = Math.round(Math.sin((2 * Math.PI * 880 * i) / 16000) * 18000);
  }
  const bsfx = encodeBsfx(src, 16000);
  const header = parseBsfxHeader(bsfx);
  assert.equal(header.codec, SFX_CODEC_IMA_ADPCM);
  assert.equal(header.sampleRate, 16000);
  assert.equal(header.sampleCount, n);
  assert.equal(bsfx.byteLength, SFX_HEADER_BYTES + Math.ceil((n - 1) / 2));

  const decoded = decodeImaAdpcm(
    bsfx.subarray(SFX_HEADER_BYTES),
    header.sampleCount,
    header.initialPredictor,
    header.initialStepIndex,
  );
  let sigPow = 0;
  let errPow = 0;
  for (let i = 0; i < n; i++) {
    sigPow += src[i] * src[i];
    const d = src[i] - decoded[i];
    errPow += d * d;
  }
  const snrDb = 10 * Math.log10(sigPow / Math.max(1, errPow));
  assert.ok(snrDb > 22, `Expected SNR > 22 dB, got ${snrDb.toFixed(2)} dB`);

  const corrupted = bsfx.slice();
  corrupted[SFX_HEADER_BYTES + 10] ^= 0x55;
  assert.throws(() => parseBsfxHeader(corrupted), /CRC32/);

  const badMagic = bsfx.slice();
  badMagic[0] = 0x58;
  assert.throws(() => parseBsfxHeader(badMagic), /BSFX/);
});

test('preparePcm16Mono resamples, normalizes peak, and trims overlong audio cleanly', () => {
  const srcRate = 48000;
  const src = new Float32Array(srcRate * 8); // 8 seconds @ 48 kHz
  for (let i = 0; i < src.length; i++) {
    src[i] = Math.sin((2 * Math.PI * 440 * i) / srcRate) * 0.25;
  }
  const { pcm, sampleRate, clipped, durationSec } = preparePcm16Mono(src, srcRate, { maxSeconds: 2 });
  assert.equal(sampleRate, 16000);
  assert.equal(pcm.length, 32000);
  assert.equal(clipped, true);
  assert.equal(durationSec, 2);
  let maxAbs = 0;
  for (let i = 0; i < pcm.length; i++) maxAbs = Math.max(maxAbs, Math.abs(pcm[i]));
  assert.ok(maxAbs > 26000 && maxAbs <= 32768, `expected normalized peak, got ${maxAbs}`);
});

test('parseBindTarget maps pack manifest bindings to firmware SFX_BIND targets', () => {
  assert.deepEqual(parseBindTarget('default')?.target, 'default');
  assert.deepEqual(parseBindTarget('tier:3')?.target, 'tier3');
  assert.deepEqual(parseBindTarget('tier2')?.target, 'tier2');
  assert.deepEqual(parseBindTarget('game:arknights')?.target, 'arknights');
  assert.deepEqual(parseBindTarget('game:0')?.target, 'genshin');
  assert.deepEqual(parseBindTarget('wuwa')?.target, 'wuwa');
  assert.equal(parseBindTarget('unknown_game'), null);
});

test('parseSfxPackZip unpacks stored and deflated manifest packs (including nested folder)', async () => {
  const samplePcm = new Int16Array([0, 500, 1000, 500, 0, -500, -1000, -500]);
  const sampleBsfx = encodeBsfx(samplePcm, 16000);
  const manifest = JSON.stringify({
    schema: SFX_PACK_SCHEMA,
    name: '罗德岛语音包',
    author: 'RhodesLab',
    version: '1.2.0',
    sounds: [
      { id: 'ark', label: '干员抵达', file: 'sounds/arknights.bsfx', bind: 'game:arknights' },
      { id: 'lv3', label: '满潜同调', file: 'sounds/soul.mp3', bind: 'tier:3' },
    ],
  });
  const zip = buildZip([
    { name: 'rhodes-pack/manifest.json', data: manifest, deflate: true },
    { name: 'rhodes-pack/sounds/arknights.bsfx', data: sampleBsfx, deflate: false },
    { name: 'rhodes-pack/sounds/soul.mp3', data: new Uint8Array([0x49, 0x44, 0x33, 0x03, 0x00]), deflate: true },
  ]);

  const pack = await parseSfxPackZip(zip, 'rhodes-pack.zip');
  assert.equal(pack.mode, 'manifest');
  assert.equal(pack.name, '罗德岛语音包');
  assert.equal(pack.author, 'RhodesLab');
  assert.equal(pack.tracks.length, 2);
  assert.equal(pack.tracks[0].isBsfx, true);
  assert.equal(pack.tracks[0].bindTarget, 'arknights');
  assert.equal(pack.tracks[1].isBsfx, false);
  assert.equal(pack.tracks[1].bindTarget, 'tier3');
});

test('parseSfxPackZip auto-discovers audio in raw third-party ZIP without manifest and rejects path traversal', async () => {
  const rawZip = buildZip([
    { name: 'genshin.wav', data: new Uint8Array([0x52, 0x49, 0x46, 0x46]), deflate: true },
    { name: '__MACOSX/._genshin.wav', data: new Uint8Array([1, 2, 3]), deflate: false },
  ]);
  const pack = await parseSfxPackZip(rawZip, 'my-pack.zip');
  assert.equal(pack.mode, 'auto-discovered');
  assert.equal(pack.tracks.length, 1);
  assert.equal(pack.tracks[0].bindTarget, 'genshin');

  const evilZip = buildZip([
    { name: '../escape.wav', data: new Uint8Array([1, 2, 3]), deflate: false },
  ]);
  await assert.rejects(parseZipEntries(evilZip), /目录穿越/);
});
