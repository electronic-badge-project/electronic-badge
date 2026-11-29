import assert from 'node:assert/strict';
import test from 'node:test';
import {
  PRESET_GAMES,
  DEFAULT_GAME_MASK_HEX,
  MAX_NICKNAME_BYTES,
  hashCustomTag,
  formatHash24,
  parseHex24,
  encodeGameMaskHex,
  decodeGameMaskBits,
  decodeEncounterGames,
  truncateUtf8Bytes,
  encodeNicknameToken,
  formatRadarProfileCommand,
  formatRadarSimCommand,
  normalizePeerUid,
  formatPeerUidDisplay,
  formatStrikeSummary,
  formatRadarPeerSetCommand,
  formatRadarPeerDeleteCommand,
  classifyProximity,
  formatEncounterTime,
} from '../docs/console/radar_tags.mjs';

test('preset game table matches firmware 24-game layout', () => {
  assert.equal(PRESET_GAMES.length, 24);
  assert.deepEqual(
    PRESET_GAMES.slice(0, 4).map(g => [g.bit, g.id]),
    [[0, 'genshin'], [1, 'arknights'], [2, 'wuwa'], [3, 'endfield']],
  );
  assert.equal(encodeGameMaskHex([0, 1, 2, 3]), DEFAULT_GAME_MASK_HEX);
});

test('hashCustomTag matches C++ BadgeRadar::hashCustomTag golden vectors bit-for-bit', () => {
  assert.equal(hashCustomTag(''), 0);
  assert.equal(hashCustomTag('   \t\r\n '), 0);
  assert.equal(formatHash24(hashCustomTag('Amiya')), '368a71');
  assert.equal(formatHash24(hashCustomTag('  amiya  ')), '368a71');
  assert.equal(formatHash24(hashCustomTag('AMIYA')), '368a71');
  assert.equal(formatHash24(hashCustomTag('Furina')), '3bb19f');
  assert.equal(formatHash24(hashCustomTag('今汐')), 'fc3b62');
  assert.equal(formatHash24(hashCustomTag('Endfield:Perlica')), '720104');
  assert.equal(formatHash24(hashCustomTag('阿米娅')), '27c915');
});

test('64-bit game mask encoding/decoding preserves upper bits via BigInt', () => {
  const hex = encodeGameMaskHex([0, 1, 23, 63]);
  assert.equal(hex, '8000000000800003');
  assert.deepEqual(decodeGameMaskBits(hex), [0, 1, 23, 63]);
  assert.deepEqual(decodeEncounterGames(hex).map(g => g.id), ['genshin', 'arknights', 'uma']);
  assert.throws(() => encodeGameMaskHex([64]), RangeError);
  assert.throws(() => decodeGameMaskBits('not-hex'));
});

test('UTF-8 nickname truncation never splits multi-byte codepoints', () => {
  const res = truncateUtf8Bytes('罗德岛博士阿米', MAX_NICKNAME_BYTES);
  assert.equal(res.text, '罗德岛博士阿');
  assert.equal(res.bytes.byteLength, 18);
  assert.equal(res.truncated, true);

  assert.equal(encodeNicknameToken(''), 'hex:');
  assert.equal(encodeNicknameToken('Dr.K'), 'hex:44722e4b');
  assert.equal(encodeNicknameToken('博士'), 'hex:e58d9ae5a3ab');
});

test('formats RADAR_PROFILE and RADAR_SIM commands matching firmware parser', () => {
  const cmd = formatRadarProfileCommand({
    gameBits: [0, 1, 2, 3],
    customHashes: [hashCustomTag('Amiya'), hashCustomTag('今汐'), 0, 0],
    accentHex: '#38D9F5',
    nickname: '博士 Dr.K',
  });
  assert.equal(
    cmd,
    'RADAR_PROFILE 000000000000000f 368a71 fc3b62 000000 000000 38d9f5 hex:e58d9ae5a3ab2044722e4b',
  );
  assert.equal(parseHex24('0x38D9F5'), 0x38d9f5);

  const sim = formatRadarSimCommand({
    gameBits: [1, 3],
    customHash: hashCustomTag('Amiya'),
    rssi: -52,
    nickname: 'Amiya',
  });
  assert.equal(sim, 'RADAR_SIM 000000000000000a 368a71 -52 hex:416d697961');
});

test('proximity classification and encounter timestamp formatting', () => {
  assert.equal(classifyProximity(-50).code, 'close');
  assert.equal(classifyProximity(-68).code, 'near');
  assert.equal(classifyProximity(-85).code, 'far');
  assert.equal(formatEncounterTime(125, false), '开机后 2 分 5 秒');
  assert.match(formatEncounterTime(1760000000, true), /\d{2}:\d{2}:\d{2}/);
});

test('persistent peer UID formatting and three-strikes / whitelist commands', () => {
  assert.equal(normalizePeerUid('0xC0FFEE01'), 'c0ffee01');
  assert.equal(normalizePeerUid('#7777'), '00007777');
  assert.equal(formatPeerUidDisplay('4f8a21c9'), '#4F8A21C9');
  assert.throws(() => normalizePeerUid('00000000'));
  assert.throws(() => normalizePeerUid('xyz'));

  assert.equal(formatStrikeSummary('normal', 2), '2/3 次');
  assert.equal(formatStrikeSummary('muted', 3), '3/3 已出局');
  assert.equal(formatStrikeSummary('muted', 0), '手动静音');
  assert.equal(formatStrikeSummary('whitelist', 4), '★ 白名单 · 4 次');

  assert.equal(
    formatRadarPeerSetCommand('c0ffee01', 'whitelist', '搭子'),
    'RADAR_PEER_SET c0ffee01 whitelist hex:e690ade5ad90',
  );
  assert.equal(formatRadarPeerSetCommand('c0ffee01', 'muted'), 'RADAR_PEER_SET c0ffee01 muted');
  assert.equal(formatRadarPeerDeleteCommand('#c0ffee01'), 'RADAR_PEER_DELETE c0ffee01');
  assert.throws(() => formatRadarPeerSetCommand('c0ffee01', 'bad'));
});
