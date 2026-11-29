const utf8Encoder = new TextEncoder();

export const MAX_CUSTOM_TAGS = 4;
export const MAX_NICKNAME_BYTES = 18;
export const DEFAULT_GAME_MASK_HEX = '000000000000000f';

// Matches BadgeRadar::kPresetGames[0..23] in src/radar_protocol.h bit-for-bit.
export const PRESET_GAMES = Object.freeze([
  { bit: 0,  id: 'genshin',   name: '原神',            shortLabel: 'GENSHIN',      color: '#E8C670', featured: true },
  { bit: 1,  id: 'arknights', name: '明日方舟',        shortLabel: 'ARKNIGHTS',    color: '#38D9F5', featured: true },
  { bit: 2,  id: 'wuwa',      name: '鸣潮',            shortLabel: 'WUWA',         color: '#4DA6FF', featured: true },
  { bit: 3,  id: 'endfield',  name: '明日方舟：终末地', shortLabel: 'ENDFIELD',     color: '#F4D03F', featured: true },
  { bit: 4,  id: 'hsr',       name: '崩坏：星穹铁道',   shortLabel: 'STAR RAIL',    color: '#9B8CFF', featured: false },
  { bit: 5,  id: 'zzz',       name: '绝区零',          shortLabel: 'ZZZ',          color: '#C5F244', featured: false },
  { bit: 6,  id: 'hi3',       name: '崩坏3',           shortLabel: 'HONKAI 3RD',   color: '#B48EFF', featured: false },
  { bit: 7,  id: 'ba',        name: '蔚蓝档案',        shortLabel: 'BLUE ARCHIVE', color: '#3ECFFF', featured: false },
  { bit: 8,  id: 'r1999',     name: '重返未来：1999',   shortLabel: 'REVERSE:1999', color: '#E5A852', featured: false },
  { bit: 9,  id: 'gfl2',      name: '少女前线2',       shortLabel: 'GFL 2',        color: '#FFA640', featured: false },
  { bit: 10, id: 'snowbreak', name: '尘白禁区',        shortLabel: 'SNOWBREAK',    color: '#8CE2FF', featured: false },
  { bit: 11, id: 'nikke',     name: '胜利女神 NIKKE',  shortLabel: 'NIKKE',        color: '#F5706C', featured: false },
  { bit: 12, id: 'fgo',       name: 'FGO',             shortLabel: 'FGO',          color: '#4D8BFF', featured: false },
  { bit: 13, id: 'azurlane',  name: '碧蓝航线',        shortLabel: 'AZUR LANE',    color: '#3BB3FF', featured: false },
  { bit: 14, id: 'pgr',       name: '战双帕弥什',      shortLabel: 'PGR',          color: '#F55A52', featured: false },
  { bit: 15, id: 'nikki',     name: '无限暖暖',        shortLabel: 'INF. NIKKI',   color: '#FF93CA', featured: false },
  { bit: 16, id: 'lads',      name: '恋与深空',        shortLabel: 'DEEP SPACE',   color: '#8E8EFF', featured: false },
  { bit: 17, id: 'onmyoji',   name: '阴阳师',          shortLabel: 'ONMYOJI',      color: '#E67873', featured: false },
  { bit: 18, id: 'idv',       name: '第五人格',        shortLabel: 'IDENTITY V',   color: '#C7B293', featured: false },
  { bit: 19, id: 'pjsk',      name: '世界计划 PJSK',   shortLabel: 'PJSK',         color: '#3FE6DB', featured: false },
  { bit: 20, id: 'bangdream', name: 'BanG Dream',      shortLabel: 'BANG DREAM',   color: '#F562B5', featured: false },
  { bit: 21, id: 'vocaloid',  name: 'VOCALOID',        shortLabel: 'VOCALOID',     color: '#3FE6DB', featured: false },
  { bit: 22, id: 'touhou',    name: '东方 Project',    shortLabel: 'TOUHOU',       color: '#F55552', featured: false },
  { bit: 23, id: 'uma',       name: '赛马娘',          shortLabel: 'UMAMUSUME',    color: '#5FD692', featured: false },
].map(entry => Object.freeze(entry)));

export const GAME_BY_ID = new Map(PRESET_GAMES.map(game => [game.id, game]));
export const GAME_BY_BIT = new Map(PRESET_GAMES.map(game => [game.bit, game]));

export const ALERT_MODE_VALUES = Object.freeze(['full', 'rim', 'quiet']);
export const ALERT_MODE_LABELS = Object.freeze({
  full: '完整磨砂卡片 + 边缘光环',
  rim: '极简边缘极光脉冲',
  quiet: '静默模式（仅后台记录）',
});

export const WAKE_MODE_VALUES = Object.freeze(['silent', 'audio', 'pulse']);
export const WAKE_MODE_LABELS = Object.freeze({
  silent: '静默记录（最省电）',
  audio: '仅播放提示音（不亮屏）',
  pulse: '亮屏展示 6 秒 + 提示音',
});

export const TIER_LABELS = Object.freeze({
  1: 'Lv.1 发现同好',
  2: 'Lv.2 多坑共振',
  3: 'Lv.3 灵魂同调',
});

export const STRIKE_LIMIT = 3;
export const PEER_STATUS_VALUES = Object.freeze(['normal', 'muted', 'whitelist']);
export const PEER_STATUS_LABELS = Object.freeze({
  normal: '正常计数',
  muted: '已出局（静音）',
  whitelist: '白名单保留',
});

const HASH_SALT_BYTES = utf8Encoder.encode('BR1:');

// Matches BadgeRadar::hashCustomTag() in src/radar_protocol.h bit-for-bit.
export function hashCustomTag(text) {
  if (typeof text !== 'string') return 0;
  const trimmed = text.replace(/^[ \t\r\n]+|[ \t\r\n]+$/g, '');
  if (!trimmed) return 0;
  let hash = 0x811c9dc5;
  for (const byte of HASH_SALT_BYTES) {
    hash ^= byte;
    hash = Math.imul(hash, 0x01000193) >>> 0;
  }
  const bytes = utf8Encoder.encode(trimmed);
  for (let i = 0; i < bytes.byteLength; i++) {
    let byte = bytes[i];
    if (byte >= 0x41 && byte <= 0x5a) byte = byte - 0x41 + 0x61;
    hash ^= byte;
    hash = Math.imul(hash, 0x01000193) >>> 0;
  }
  const folded = ((hash ^ (hash >>> 24)) & 0xffffff) >>> 0;
  return folded === 0 ? 1 : folded;
}

export function formatHash24(value) {
  const num = Number(value) >>> 0;
  if (!Number.isInteger(num) || num > 0xffffff) {
    throw new RangeError('24 位哈希值超出范围（0x000000–0xffffff）。');
  }
  return num.toString(16).padStart(6, '0');
}

export function parseHex24(text) {
  if (typeof text !== 'string') throw new TypeError('十六进制字段必须是文本。');
  const cleaned = text.trim().replace(/^#|^0x/i, '');
  if (!/^[0-9a-f]{1,6}$/i.test(cleaned)) {
    throw new Error(`无效的 6 位十六进制值：${text}`);
  }
  return Number.parseInt(cleaned, 16) >>> 0;
}

export function encodeGameMaskHex(bits) {
  let mask = 0n;
  for (const bit of bits) {
    if (!Number.isInteger(bit) || bit < 0 || bit > 63) {
      throw new RangeError(`游戏位索引超出范围：${bit}`);
    }
    mask |= (1n << BigInt(bit));
  }
  return mask.toString(16).padStart(16, '0');
}

export function decodeGameMaskBits(hex16) {
  if (typeof hex16 !== 'string') throw new TypeError('游戏掩码必须是十六进制字符串。');
  const cleaned = hex16.trim().replace(/^0x/i, '');
  if (!/^[0-9a-f]{1,16}$/i.test(cleaned)) {
    throw new Error(`无效的 64 位游戏掩码：${hex16}`);
  }
  const mask = BigInt('0x' + cleaned);
  const bits = [];
  for (let bit = 0; bit < 64; bit++) {
    if ((mask & (1n << BigInt(bit))) !== 0n) bits.push(bit);
  }
  return bits;
}

export function decodeEncounterGames(hex16) {
  return decodeGameMaskBits(hex16)
    .map(bit => GAME_BY_BIT.get(bit))
    .filter(Boolean);
}

export function utf8ByteLength(text) {
  return utf8Encoder.encode(String(text ?? '')).byteLength;
}

export function truncateUtf8Bytes(text, maxBytes = MAX_NICKNAME_BYTES) {
  const input = String(text ?? '');
  if (maxBytes <= 0) return { text: '', bytes: new Uint8Array(0), truncated: input.length > 0 };
  let out = '';
  let used = 0;
  let truncated = false;
  for (const ch of input) {
    const encoded = utf8Encoder.encode(ch);
    if (used + encoded.byteLength > maxBytes) {
      truncated = true;
      break;
    }
    out += ch;
    used += encoded.byteLength;
  }
  return { text: out, bytes: utf8Encoder.encode(out), truncated };
}

export function encodeNicknameToken(nickname) {
  const { bytes } = truncateUtf8Bytes(String(nickname ?? '').replace(/[\r\n]/g, ''), MAX_NICKNAME_BYTES);
  let hex = '';
  for (const byte of bytes) hex += byte.toString(16).padStart(2, '0');
  return 'hex:' + hex;
}

export function formatRadarProfileCommand({ gameBits = [], customHashes = [0, 0, 0, 0], accentHex = '000000', nickname = '' }) {
  const maskHex = encodeGameMaskHex(gameBits);
  const hashes = Array.from({ length: MAX_CUSTOM_TAGS }, (_, idx) => {
    const raw = customHashes[idx] ?? 0;
    return typeof raw === 'string' ? formatHash24(parseHex24(raw)) : formatHash24(raw);
  });
  const accent = typeof accentHex === 'string'
    ? formatHash24(accentHex.trim() ? parseHex24(accentHex) : 0)
    : formatHash24(accentHex ?? 0);
  const nickToken = encodeNicknameToken(nickname);
  return `RADAR_PROFILE ${maskHex} ${hashes.join(' ')} ${accent} ${nickToken}`;
}

export function formatRadarSimCommand({ gameBits = [0, 1], customHash = 0, rssi = -56, nickname = 'Amiya', uid = '' }) {
  const maskHex = encodeGameMaskHex(gameBits);
  const c0 = typeof customHash === 'string' ? formatHash24(parseHex24(customHash)) : formatHash24(customHash ?? 0);
  const clampedRssi = Math.max(-120, Math.min(0, Math.round(Number(rssi))));
  const nickToken = encodeNicknameToken(nickname);
  if (uid && String(uid).trim()) {
    return `RADAR_SIM ${maskHex} ${c0} ${clampedRssi} ${nickToken} ${normalizePeerUid(uid)}`;
  }
  return `RADAR_SIM ${maskHex} ${c0} ${clampedRssi} ${nickToken}`;
}

export function normalizePeerUid(uid) {
  const raw = typeof uid === 'number'
    ? (uid >>> 0).toString(16)
    : String(uid ?? '').trim().replace(/^#|^0x/i, '');
  if (!/^[0-9a-f]{1,8}$/i.test(raw) || Number.parseInt(raw, 16) === 0) {
    throw new Error(`无效的徽章 UID：${uid}`);
  }
  return raw.toLowerCase().padStart(8, '0');
}

export function formatPeerUidDisplay(uid) {
  return '#' + normalizePeerUid(uid).toUpperCase();
}

export function formatStrikeSummary(status, strikes = 0, limit = STRIKE_LIMIT) {
  const count = Math.max(0, Number(strikes) || 0);
  if (status === 'whitelist') return count > 0 ? `★ 白名单 · ${count} 次` : '★ 白名单保留';
  if (status === 'muted') return count >= limit ? `${Math.min(count, limit)}/${limit} 已出局` : '手动静音';
  return count > 0 ? `${count}/${limit} 次` : '新相遇';
}

export function formatRadarPeerSetCommand(uid, status, nickname = '') {
  const uidHex = normalizePeerUid(uid);
  if (!PEER_STATUS_VALUES.includes(status)) {
    throw new Error(`无效的熟人状态：${status}`);
  }
  const cleanNick = String(nickname ?? '').trim();
  return cleanNick
    ? `RADAR_PEER_SET ${uidHex} ${status} ${encodeNicknameToken(cleanNick)}`
    : `RADAR_PEER_SET ${uidHex} ${status}`;
}

export function formatRadarPeerDeleteCommand(uid) {
  return `RADAR_PEER_DELETE ${normalizePeerUid(uid)}`;
}

export function classifyProximity(rssi) {
  const value = Number(rssi);
  if (value >= -58) return { code: 'close', label: '极近（约 1–2 米）' };
  if (value >= -74) return { code: 'near', label: '较近（约 3–8 米）' };
  return { code: 'far', label: '远处（约 8 米外）' };
}

export function formatEncounterTime(tsSec, synced) {
  const seconds = Number(tsSec);
  if (!Number.isFinite(seconds) || seconds < 0) return '时间未知';
  if (synced && seconds > 1577836800) {
    return new Date(seconds * 1000).toLocaleString('zh-CN', {
      month: '2-digit',
      day: '2-digit',
      hour: '2-digit',
      minute: '2-digit',
      second: '2-digit',
      hour12: false,
    });
  }
  const mins = Math.floor(seconds / 60);
  const rem = Math.floor(seconds % 60);
  return mins > 0 ? `开机后 ${mins} 分 ${rem} 秒` : `开机后 ${rem} 秒`;
}
