import { GAME_BY_ID, GAME_BY_BIT } from './radar_tags.mjs';

const utf8Decoder = new TextDecoder('utf-8', { fatal: true });

export const SFX_MAGIC = 'BSFX';
export const SFX_VERSION = 1;
export const SFX_HEADER_BYTES = 24;
export const SFX_MAX_SLOTS = 16;
export const SFX_STANDARD_SAMPLE_RATE = 16000;
export const SFX_VALID_SAMPLE_RATES = Object.freeze([8000, 16000, 22050, 24000]);
export const SFX_MAX_SAMPLES = 16000 * 8;
export const SFX_DEFAULT_MAX_SECONDS = 6;
export const SFX_MAX_FILE_BYTES = 131072;
export const SFX_CODEC_IMA_ADPCM = 1;
export const SFX_CODEC_PCM16 = 2;
export const SFX_PACK_SCHEMA = 'badge-sfx-pack-v1';

const MAX_ZIP_ENTRIES = 128;
const MAX_ZIP_ENTRY_BYTES = 16 * 1024 * 1024;
const AUDIO_EXT_RE = /\.(bsfx|wav|mp3|ogg|m4a|aac|flac|webm)$/i;

const CRC_TABLE = new Uint32Array(256);
for (let n = 0; n < 256; n++) {
  let c = n;
  for (let k = 0; k < 8; k++) c = (c & 1) ? (0xedb88320 ^ (c >>> 1)) : (c >>> 1);
  CRC_TABLE[n] = c >>> 0;
}

export function crc32(bytes) {
  let c = 0xffffffff;
  for (let i = 0; i < bytes.byteLength; i++) {
    c = CRC_TABLE[(c ^ bytes[i]) & 0xff] ^ (c >>> 8);
  }
  return (c ^ 0xffffffff) >>> 0;
}

// Intel/DVI IMA-ADPCM tables — identical to src/sfx_format.h.
export const IMA_INDEX_TABLE = Object.freeze([
  -1, -1, -1, -1, 2, 4, 6, 8,
  -1, -1, -1, -1, 2, 4, 6, 8,
]);

export const IMA_STEP_TABLE = Object.freeze([
  7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31,
  34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
  157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
  724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024,
  3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
  15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
]);

export function encodeImaAdpcm(int16Samples) {
  if (!(int16Samples instanceof Int16Array)) {
    throw new TypeError('IMA-ADPCM 编码需要 Int16Array 采样数组。');
  }
  const sampleCount = int16Samples.length;
  if (sampleCount < 1 || sampleCount > SFX_MAX_SAMPLES) {
    throw new RangeError(`音频采样数超出范围（1–${SFX_MAX_SAMPLES}）：${sampleCount}`);
  }
  const initialPredictor = int16Samples[0];
  const initialStepIndex = 0;
  let predictor = initialPredictor;
  let stepIndex = initialStepIndex;

  const nibbleCount = sampleCount - 1;
  const payload = new Uint8Array(Math.ceil(nibbleCount / 2));

  for (let i = 1; i < sampleCount; i++) {
    let step = IMA_STEP_TABLE[stepIndex];
    let diff = int16Samples[i] - predictor;
    let nibble = 0;
    if (diff < 0) {
      nibble = 8;
      diff = -diff;
    }
    let delta = step >> 3;
    if (diff >= step) { nibble |= 4; diff -= step; delta += step; }
    step >>= 1;
    if (diff >= step) { nibble |= 2; diff -= step; delta += step; }
    step >>= 1;
    if (diff >= step) { nibble |= 1; delta += step; }

    if (nibble & 8) predictor -= delta;
    else predictor += delta;
    if (predictor > 32767) predictor = 32767;
    if (predictor < -32768) predictor = -32768;

    stepIndex += IMA_INDEX_TABLE[nibble];
    if (stepIndex < 0) stepIndex = 0;
    if (stepIndex > 88) stepIndex = 88;

    const nibIdx = i - 1;
    const byteIdx = nibIdx >> 1;
    if ((nibIdx & 1) === 0) payload[byteIdx] = nibble & 0x0f;
    else payload[byteIdx] |= (nibble & 0x0f) << 4;
  }

  return { payload, initialPredictor, initialStepIndex, sampleCount };
}

export function decodeImaAdpcm(payload, sampleCount, initialPredictor = 0, initialStepIndex = 0) {
  if (!(payload instanceof Uint8Array)) throw new TypeError('ADPCM 载荷必须是 Uint8Array。');
  if (!Number.isInteger(sampleCount) || sampleCount < 1 || sampleCount > SFX_MAX_SAMPLES) {
    throw new RangeError('ADPCM 采样数无效。');
  }
  if (!Number.isInteger(initialStepIndex) || initialStepIndex < 0 || initialStepIndex > 88) {
    throw new RangeError('ADPCM 初始步长索引无效。');
  }
  const neededBytes = Math.ceil((sampleCount - 1) / 2);
  if (payload.byteLength < neededBytes) throw new Error('ADPCM 载荷长度不足。');

  const out = new Int16Array(sampleCount);
  let predictor = Math.max(-32768, Math.min(32767, initialPredictor | 0));
  let stepIndex = initialStepIndex;
  out[0] = predictor;

  for (let i = 1; i < sampleCount; i++) {
    const nibIdx = i - 1;
    const byte = payload[nibIdx >> 1];
    const nibble = (nibIdx & 1) === 0 ? (byte & 0x0f) : (byte >> 4);
    const step = IMA_STEP_TABLE[stepIndex];
    let diff = step >> 3;
    if (nibble & 1) diff += step >> 2;
    if (nibble & 2) diff += step >> 1;
    if (nibble & 4) diff += step;
    if (nibble & 8) predictor -= diff;
    else predictor += diff;
    if (predictor > 32767) predictor = 32767;
    if (predictor < -32768) predictor = -32768;

    stepIndex += IMA_INDEX_TABLE[nibble];
    if (stepIndex < 0) stepIndex = 0;
    if (stepIndex > 88) stepIndex = 88;
    out[i] = predictor;
  }
  return out;
}

export function encodeBsfx(int16Samples, sampleRate = SFX_STANDARD_SAMPLE_RATE) {
  if (!SFX_VALID_SAMPLE_RATES.includes(sampleRate)) {
    throw new RangeError(`不支持的采样率：${sampleRate} Hz`);
  }
  const { payload, initialPredictor, initialStepIndex, sampleCount } = encodeImaAdpcm(int16Samples);
  const totalBytes = SFX_HEADER_BYTES + payload.byteLength;
  if (totalBytes > SFX_MAX_FILE_BYTES) {
    throw new RangeError(`编码后体积 ${totalBytes} 字节超出上限 ${SFX_MAX_FILE_BYTES} 字节。`);
  }
  const out = new Uint8Array(totalBytes);
  const view = new DataView(out.buffer);
  out[0] = 0x42; // 'B'
  out[1] = 0x53; // 'S'
  out[2] = 0x46; // 'F'
  out[3] = 0x58; // 'X'
  out[4] = SFX_VERSION;
  out[5] = SFX_CODEC_IMA_ADPCM;
  view.setUint16(6, sampleRate, true);
  view.setUint32(8, sampleCount, true);
  view.setUint32(12, payload.byteLength, true);
  view.setUint32(16, crc32(payload), true);
  view.setInt16(20, initialPredictor, true);
  out[22] = initialStepIndex;
  out[23] = 0;
  out.set(payload, SFX_HEADER_BYTES);
  return out;
}

export function parseBsfxHeader(bytes) {
  if (!(bytes instanceof Uint8Array)) throw new TypeError('BSFX 数据必须是 Uint8Array。');
  if (bytes.byteLength < SFX_HEADER_BYTES || bytes.byteLength > SFX_MAX_FILE_BYTES) {
    throw new Error(`BSFX 文件长度无效（需 24–${SFX_MAX_FILE_BYTES} 字节）。`);
  }
  if (bytes[0] !== 0x42 || bytes[1] !== 0x53 || bytes[2] !== 0x46 || bytes[3] !== 0x58) {
    throw new Error('BSFX 文件头标识无效（应为 BSFX）。');
  }
  if (bytes[4] !== SFX_VERSION) {
    throw new Error(`不支持的 BSFX 版本：${bytes[4]}`);
  }
  const codec = bytes[5];
  if (codec !== SFX_CODEC_IMA_ADPCM && codec !== SFX_CODEC_PCM16) {
    throw new Error(`不支持的 BSFX 编码格式：${codec}`);
  }
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const sampleRate = view.getUint16(6, true);
  const sampleCount = view.getUint32(8, true);
  const payloadBytes = view.getUint32(12, true);
  const payloadCrc32 = view.getUint32(16, true);
  const initialPredictor = view.getInt16(20, true);
  const initialStepIndex = bytes[22];

  if (!SFX_VALID_SAMPLE_RATES.includes(sampleRate)) {
    throw new Error(`BSFX 采样率不受支持：${sampleRate}`);
  }
  if (sampleCount < 1 || sampleCount > SFX_MAX_SAMPLES) {
    throw new Error(`BSFX 采样数超出允许范围：${sampleCount}`);
  }
  if (SFX_HEADER_BYTES + payloadBytes !== bytes.byteLength) {
    throw new Error('BSFX 文件总长度与头声明不一致。');
  }
  if (codec === SFX_CODEC_IMA_ADPCM) {
    if (initialStepIndex > 88) throw new Error('BSFX ADPCM 初始步长无效。');
    const needed = Math.ceil((sampleCount - 1) / 2);
    if (payloadBytes < needed) throw new Error('BSFX ADPCM 载荷字节不足。');
  } else if (payloadBytes !== sampleCount * 2) {
    throw new Error('BSFX PCM16 载荷长度与采样数不匹配。');
  }
  const payload = bytes.subarray(SFX_HEADER_BYTES);
  if (crc32(payload) !== payloadCrc32) {
    throw new Error('BSFX 载荷 CRC32 校验失败。');
  }
  return {
    version: SFX_VERSION,
    codec,
    sampleRate,
    sampleCount,
    durationSec: sampleCount / sampleRate,
    payloadBytes,
    payloadCrc32,
    initialPredictor,
    initialStepIndex,
  };
}

// Resample float32 mono audio, trim trailing/excess duration, normalize peak to -1 dBFS, and quantize to Int16.
export function preparePcm16Mono(floatSamples, srcRate, {
  targetRate = SFX_STANDARD_SAMPLE_RATE,
  maxSeconds = SFX_DEFAULT_MAX_SECONDS,
  targetPeak = 0.89,
} = {}) {
  if (!floatSamples || floatSamples.length === 0) {
    throw new Error('音频为空，无法编码。');
  }
  if (!Number.isFinite(srcRate) || srcRate <= 0) {
    throw new RangeError('源音频采样率无效。');
  }
  const maxOutSamples = Math.min(SFX_MAX_SAMPLES, Math.max(1, Math.floor(targetRate * maxSeconds)));
  const naturalOut = Math.max(1, Math.round((floatSamples.length * targetRate) / srcRate));
  const outCount = Math.min(maxOutSamples, naturalOut);
  const resampled = new Float32Array(outCount);

  if (srcRate === targetRate) {
    resampled.set(floatSamples.subarray(0, outCount));
  } else {
    const ratio = srcRate / targetRate;
    const lastIndex = floatSamples.length - 1;
    for (let i = 0; i < outCount; i++) {
      const pos = i * ratio;
      const idx = Math.floor(pos);
      const frac = pos - idx;
      const s0 = floatSamples[Math.min(idx, lastIndex)];
      const s1 = floatSamples[Math.min(idx + 1, lastIndex)];
      resampled[i] = s0 + (s1 - s0) * frac;
    }
  }

  // Trim gentle silence beyond 80 ms only if clip is non-silent, and normalize peak to targetPeak (-1 dBFS).
  let peak = 0;
  for (let i = 0; i < outCount; i++) {
    const abs = Math.abs(resampled[i]);
    if (abs > peak) peak = abs;
  }
  const gain = peak > 1e-4 ? Math.min(6.0, targetPeak / peak) : 1.0;

  // Apply short 4 ms fade-out at tail if clipped so abrupt trims never click.
  const fadeLen = Math.min(Math.floor(targetRate * 0.004), Math.floor(outCount / 4));
  const clipped = naturalOut > maxOutSamples;
  const pcm = new Int16Array(outCount);
  for (let i = 0; i < outCount; i++) {
    let v = resampled[i] * gain;
    if (clipped && fadeLen > 0 && i >= outCount - fadeLen) {
      v *= (outCount - i) / fadeLen;
    }
    const clamped = Math.max(-1, Math.min(1, v));
    pcm[i] = clamped < 0 ? Math.round(clamped * 32768) : Math.round(clamped * 32767);
  }
  return { pcm, sampleRate: targetRate, clipped, durationSec: outCount / targetRate };
}

export function parseBindTarget(bindSpec) {
  if (typeof bindSpec !== 'string') return null;
  const raw = bindSpec.trim().toLowerCase();
  if (!raw || raw === 'none') return null;
  if (raw === 'default') return { target: 'default', label: '默认相遇音效' };
  const tierMatch = /^tier:?([123])$/.exec(raw);
  if (tierMatch) {
    const tier = Number(tierMatch[1]);
    const labels = { 1: 'Lv.1 发现同好', 2: 'Lv.2 多坑共振', 3: 'Lv.3 灵魂同调（本命彩蛋）' };
    return { target: `tier${tier}`, label: labels[tier] };
  }
  const gameNumMatch = /^game:?([0-9]{1,2})$/.exec(raw);
  if (gameNumMatch) {
    const game = GAME_BY_BIT.get(Number(gameNumMatch[1]));
    if (game) return { target: game.id, label: `游戏 · ${game.name}` };
  }
  const slug = raw.startsWith('game:') ? raw.slice(5) : raw;
  const game = GAME_BY_ID.get(slug);
  if (game) return { target: game.id, label: `游戏 · ${game.name}` };
  return null;
}

function sanitizeZipPath(rawName) {
  const normalized = rawName.replace(/\\/g, '/').replace(/^\.\//, '');
  if (!normalized || normalized.startsWith('/')) {
    throw new Error(`音效包包含不安全的路径：${rawName}`);
  }
  const parts = normalized.split('/');
  for (const part of parts) {
    if (part === '..') throw new Error(`音效包包含目录穿越路径：${rawName}`);
  }
  return normalized;
}

async function inflateRaw(compressedBytes) {
  if (typeof DecompressionStream !== 'function') {
    throw new Error('当前浏览器不支持原生 deflate-raw 解压，请改用无压缩 ZIP 或直接导入音频文件。');
  }
  const ds = new DecompressionStream('deflate-raw');
  const writer = ds.writable.getWriter();
  const writePromise = writer.write(compressedBytes).then(() => writer.close());
  const reader = ds.readable.getReader();
  const chunks = [];
  let total = 0;
  try {
    while (true) {
      const { value, done } = await reader.read();
      if (done) break;
      total += value.byteLength;
      if (total > MAX_ZIP_ENTRY_BYTES) {
        await reader.cancel('zip entry too large');
        throw new Error('音效包内单个文件解压后超过 16 MiB 上限。');
      }
      chunks.push(value);
    }
    await writePromise;
  } catch (err) {
    throw new Error(`ZIP 解压失败：${err.message}`, { cause: err });
  }
  const out = new Uint8Array(total);
  let offset = 0;
  for (const chunk of chunks) {
    out.set(chunk, offset);
    offset += chunk.byteLength;
  }
  return out;
}

export async function parseZipEntries(buffer) {
  const bytes = buffer instanceof Uint8Array
    ? buffer
    : new Uint8Array(buffer instanceof ArrayBuffer ? buffer : buffer.buffer);
  if (bytes.byteLength < 22) throw new Error('ZIP 文件过短或损坏。');

  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const searchStart = Math.max(0, bytes.byteLength - 65557);
  let eocdOffset = -1;
  for (let i = bytes.byteLength - 22; i >= searchStart; i--) {
    if (view.getUint32(i, true) === 0x06054b50) {
      eocdOffset = i;
      break;
    }
  }
  if (eocdOffset < 0) throw new Error('未找到有效的 ZIP 中央目录记录（可能不是标准 .zip 压缩包）。');

  const totalEntries = view.getUint16(eocdOffset + 10, true);
  const cdSize = view.getUint32(eocdOffset + 12, true);
  const cdOffset = view.getUint32(eocdOffset + 16, true);
  if (totalEntries > MAX_ZIP_ENTRIES) {
    throw new Error(`ZIP 内文件数量超过上限（最多 ${MAX_ZIP_ENTRIES} 个）。`);
  }
  if (cdOffset + cdSize > eocdOffset) {
    throw new Error('ZIP 中央目录边界超出文件大小。');
  }

  const entries = new Map();
  let offset = cdOffset;
  for (let idx = 0; idx < totalEntries; idx++) {
    if (offset + 46 > cdOffset + cdSize) throw new Error('ZIP 中央目录项截断。');
    if (view.getUint32(offset, true) !== 0x02014b50) throw new Error('ZIP 中央目录签名无效。');
    const flags = view.getUint16(offset + 8, true);
    const method = view.getUint16(offset + 10, true);
    const expectedCrc = view.getUint32(offset + 16, true);
    const compressedSize = view.getUint32(offset + 20, true);
    const uncompressedSize = view.getUint32(offset + 24, true);
    const nameLen = view.getUint16(offset + 28, true);
    const extraLen = view.getUint16(offset + 30, true);
    const commentLen = view.getUint16(offset + 32, true);
    const localHeaderOffset = view.getUint32(offset + 42, true);
    const nameBytes = bytes.subarray(offset + 46, offset + 46 + nameLen);
    offset += 46 + nameLen + extraLen + commentLen;

    let rawName;
    try {
      rawName = utf8Decoder.decode(nameBytes);
    } catch {
      rawName = new TextDecoder('latin1').decode(nameBytes);
    }
    if (!rawName || rawName.endsWith('/')) continue;
    const safeName = sanitizeZipPath(rawName);
    const baseName = safeName.split('/').at(-1) || '';
    if (safeName.startsWith('__MACOSX/') || baseName.startsWith('._')) continue;

    if ((flags & 1) !== 0) throw new Error(`暂不支持加密 ZIP 条目：${safeName}`);
    if (uncompressedSize > MAX_ZIP_ENTRY_BYTES) {
      throw new Error(`音效包文件过大（超过 16 MiB）：${safeName}`);
    }
    if (localHeaderOffset + 30 > bytes.byteLength || view.getUint32(localHeaderOffset, true) !== 0x04034b50) {
      throw new Error(`ZIP 本地文件头损坏：${safeName}`);
    }
    const localNameLen = view.getUint16(localHeaderOffset + 26, true);
    const localExtraLen = view.getUint16(localHeaderOffset + 28, true);
    const dataStart = localHeaderOffset + 30 + localNameLen + localExtraLen;
    const dataEnd = dataStart + compressedSize;
    if (dataEnd > bytes.byteLength) throw new Error(`ZIP 条目数据越界：${safeName}`);

    const rawSlice = bytes.subarray(dataStart, dataEnd);
    let data;
    if (method === 0) {
      data = rawSlice.slice();
    } else if (method === 8) {
      data = await inflateRaw(rawSlice);
    } else {
      throw new Error(`不支持的 ZIP 压缩方式 (${method})：${safeName}，请使用标准 Deflate 或仅存储模式打包。`);
    }
    if (data.byteLength !== uncompressedSize) {
      throw new Error(`ZIP 解压长度校验失败：${safeName}`);
    }
    if (crc32(data) !== expectedCrc) {
      throw new Error(`ZIP 文件 CRC32 校验失败：${safeName}`);
    }
    entries.set(safeName, data);
  }
  return entries;
}

function resolvePackPath(prefix, relativePath) {
  const safeRel = sanitizeZipPath(relativePath);
  return prefix ? `${prefix}${safeRel}` : safeRel;
}

export async function parseSfxPackZip(buffer, archiveName = 'sound-pack.zip') {
  const entries = await parseZipEntries(buffer);
  if (entries.size === 0) throw new Error('ZIP 压缩包中没有可用文件。');

  // Support manifest.json at archive root OR inside a single top-level folder.
  let manifestPath = null;
  for (const path of entries.keys()) {
    if (path === 'manifest.json' || (/^[^/]+\/manifest\.json$/.test(path) && !manifestPath)) {
      manifestPath = path;
      if (path === 'manifest.json') break;
    }
  }

  if (manifestPath) {
    const prefix = manifestPath.includes('/') ? manifestPath.slice(0, manifestPath.indexOf('/') + 1) : '';
    let manifest;
    try {
      manifest = JSON.parse(utf8Decoder.decode(entries.get(manifestPath)));
    } catch (err) {
      throw new Error(`音效包 manifest.json 解析失败：${err.message}`, { cause: err });
    }
    if (!manifest || typeof manifest !== 'object') {
      throw new Error('音效包 manifest.json 格式无效。');
    }
    if (manifest.schema && manifest.schema !== SFX_PACK_SCHEMA) {
      throw new Error(`不支持的音效包 schema：${manifest.schema}（仅支持 ${SFX_PACK_SCHEMA}）。`);
    }
    if (!Array.isArray(manifest.sounds) || manifest.sounds.length === 0) {
      throw new Error('音效包 manifest.json 缺少有效的 sounds 列表。');
    }

    const tracks = [];
    for (let i = 0; i < manifest.sounds.length; i++) {
      const item = manifest.sounds[i];
      if (!item || typeof item.file !== 'string' || !item.file.trim()) {
        throw new Error(`manifest.json 第 ${i + 1} 项缺少 file 字段。`);
      }
      const fullPath = resolvePackPath(prefix, item.file.trim());
      const fileBytes = entries.get(fullPath);
      if (!fileBytes) {
        throw new Error(`manifest.json 引用的音频不存在：${item.file}`);
      }
      const isBsfx = /\.bsfx$/i.test(fullPath);
      if (isBsfx) parseBsfxHeader(fileBytes);
      const parsedBind = item.bind ? parseBindTarget(String(item.bind)) : null;
      tracks.push({
        id: String(item.id || `track_${i + 1}`),
        label: String(item.label || fullPath.split('/').at(-1)),
        fileName: fullPath.split('/').at(-1),
        path: fullPath,
        bytes: fileBytes,
        isBsfx,
        bindTarget: parsedBind ? parsedBind.target : '',
        bindLabel: parsedBind ? parsedBind.label : '仅导入槽位（不自动绑定）',
      });
    }

    return {
      mode: 'manifest',
      schema: manifest.schema || SFX_PACK_SCHEMA,
      name: String(manifest.name || archiveName.replace(/\.zip$/i, '')),
      author: String(manifest.author || '第三方创作者'),
      version: String(manifest.version || '1.0.0'),
      tracks,
    };
  }

  // Fallback: auto-discover audio clips in any third-party ZIP without manifest.json.
  const audioPaths = [...entries.keys()].filter(path => AUDIO_EXT_RE.test(path)).sort();
  if (audioPaths.length === 0) {
    throw new Error('压缩包中未找到 manifest.json，也未找到可识别的音频文件（.mp3 / .wav / .ogg / .m4a / .bsfx）。');
  }
  const tracks = [];
  for (let i = 0; i < audioPaths.length; i++) {
    const path = audioPaths[i];
    const fileBytes = entries.get(path);
    const fileName = path.split('/').at(-1);
    const stem = fileName.replace(/\.[^.]+$/, '');
    const isBsfx = /\.bsfx$/i.test(fileName);
    if (isBsfx) parseBsfxHeader(fileBytes);
    const inferredBind = parseBindTarget(stem);
    tracks.push({
      id: `auto_${i + 1}`,
      label: stem,
      fileName,
      path,
      bytes: fileBytes,
      isBsfx,
      bindTarget: inferredBind ? inferredBind.target : '',
      bindLabel: inferredBind ? `${inferredBind.label}（按文件名自动识别）` : '仅导入槽位（自由选择绑定）',
    });
  }
  return {
    mode: 'auto-discovered',
    schema: 'raw-audio-zip',
    name: archiveName.replace(/\.zip$/i, ''),
    author: '自由音频包',
    version: '—',
    tracks,
  };
}

export const SAMPLE_PACK_MANIFEST = JSON.stringify({
  schema: SFX_PACK_SCHEMA,
  name: '二游同好精选音效包',
  author: 'Community',
  version: '1.0.0',
  sounds: [
    { id: 'genshin_ping', label: '原神 · 星辉提示', file: 'sounds/genshin.mp3', bind: 'game:genshin' },
    { id: 'ark_radar', label: '明日方舟 · 战术扫描', file: 'sounds/arknights.wav', bind: 'game:arknights' },
    { id: 'wuwa_chime', label: '鸣潮 · 共鸣声骸', file: 'sounds/wuwa.ogg', bind: 'game:wuwa' },
    { id: 'endfield_alert', label: '终末地 · 工业信标', file: 'sounds/endfield.mp3', bind: 'game:endfield' },
    { id: 'lv3_easter', label: 'Lv.3 灵魂同调彩蛋', file: 'sounds/soulmate.mp3', bind: 'tier:3' },
  ],
}, null, 2);
