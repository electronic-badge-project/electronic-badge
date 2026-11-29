// Interactive 3D Firmware Simulator ("百问不如一见")
// Pure firmware state machine + pose-preserving 466x466 Canvas2D renderer + Web Audio SynthChime
// + in-place Three.js stage controller (zero duplicate WebGL context).

export const PANEL_SIZE = 466;
export const CENTER = 233;

export const TRANSITION_NAMES = ["direct", "fade", "slide", "ripple"];
export const TRANSITION_LABELS = ["CUT: DIRECT", "CUT: FADE", "CUT: SLIDE", "CUT: RIPPLE"];
export const TRANSITION_ZH = ["直接切换", "黑场淡变", "水平推入", "径向涟漪"];

export const MOTION_NAMES = ["off", "shift", "rotate", "gravity"];
export const MOTION_LABELS = ["MOTION: OFF", "MOTION: SHIFT", "MOTION: ROTATE", "MOTION: GRAVITY"];
export const MOTION_ZH = ["静止关闭", "像素微移", "缓慢旋转", "重力朝向"];

export const ALERT_MODE_LABELS = ["UI: FULL", "UI: RIM", "UI: OFF"];
export const ALERT_MODE_ZH = ["完整卡片", "极简光环", "仅后台记录"];

export const SLIDESHOW_INTERVALS = [2, 5, 10, 15, 30, 60, 120, 300];
export const SLEEP_INTERVALS = [0, 5, 10, 15, 30, 60, 120, 300, 600, 1800, 3600];
export const ROTATION_PERIODS = [8, 12, 18, 24, 36, 60, 90, 120];
export const DEFAULT_STRIKE_LIMIT = 3;

const SHIFT_RING = [
  [0, 0], [4, 0], [3, 3], [0, 4], [-3, 3], [-4, 0], [-3, -3], [0, -4],
];

// Exact button rectangles from src/native_menu.h (466x466 coordinate space).
export const MENU_BUTTONS = {
  main: [
    { x: 93, y: 104, width: 280, height: 42, action: "playback", label: "PLAYBACK" },
    { x: 93, y: 156, width: 280, height: 42, action: "display", label: "DISPLAY" },
    { x: 93, y: 208, width: 280, height: 42, action: "radar", label: "RADAR" },
    { x: 93, y: 260, width: 280, height: 42, action: "timeout", label: "TIMEOUT" },
    { x: 83, y: 316, width: 142, height: 46, action: "sleep", label: "SLEEP/OFF" },
    { x: 241, y: 316, width: 142, height: 46, action: "back", label: "BACK" },
  ],
  playback: [
    { x: 93, y: 110, width: 280, height: 44, action: "slideshow", label: "AUTO" },
    { x: 93, y: 174, width: 280, height: 44, action: "shuffle", label: "SHUFFLE" },
    { x: 93, y: 264, width: 58, height: 46, action: "interval_down", label: "-" },
    { x: 315, y: 264, width: 58, height: 46, action: "interval_up", label: "+" },
    { x: 83, y: 328, width: 142, height: 46, action: "previous", label: "PREVIOUS" },
    { x: 241, y: 328, width: 142, height: 46, action: "next", label: "NEXT" },
    { x: 158, y: 392, width: 150, height: 38, action: "back", label: "BACK" },
  ],
  display: [
    { x: 93, y: 148, width: 58, height: 46, action: "brightness_down", label: "-" },
    { x: 315, y: 148, width: 58, height: 46, action: "brightness_up", label: "+" },
    { x: 93, y: 228, width: 280, height: 46, action: "animation", label: "ANIMATION" },
    { x: 83, y: 320, width: 142, height: 46, action: "sleep", label: "SLEEP/OFF" },
    { x: 241, y: 320, width: 142, height: 46, action: "back", label: "BACK" },
  ],
  timeout: [
    { x: 93, y: 130, width: 58, height: 46, action: "usb_sleep_down", label: "-" },
    { x: 315, y: 130, width: 58, height: 46, action: "usb_sleep_up", label: "+" },
    { x: 93, y: 230, width: 58, height: 46, action: "battery_sleep_down", label: "-" },
    { x: 315, y: 230, width: 58, height: 46, action: "battery_sleep_up", label: "+" },
    { x: 83, y: 330, width: 142, height: 46, action: "power_off", label: "POWER OFF" },
    { x: 241, y: 330, width: 142, height: 46, action: "back", label: "BACK" },
  ],
  animation: [
    { x: 93, y: 105, width: 280, height: 46, action: "transition_next", label: "CUT" },
    { x: 93, y: 173, width: 280, height: 46, action: "motion_next", label: "MOTION" },
    { x: 93, y: 273, width: 58, height: 46, action: "rotation_faster", label: "-" },
    { x: 315, y: 273, width: 58, height: 46, action: "rotation_slower", label: "+" },
    { x: 158, y: 354, width: 150, height: 46, action: "back", label: "BACK" },
  ],
  radar: [
    { x: 93, y: 102, width: 280, height: 42, action: "radar_toggle", label: "RADAR: OFF" },
    { x: 93, y: 152, width: 280, height: 42, action: "radar_scope", label: "LIVE SCOPE" },
    { x: 93, y: 202, width: 280, height: 42, action: "radar_sound", label: "SFX: OFF" },
    { x: 93, y: 252, width: 280, height: 42, action: "radar_standby", label: "STANDBY: OFF" },
    { x: 83, y: 302, width: 142, height: 42, action: "radar_alert", label: "UI: FULL" },
    { x: 241, y: 302, width: 142, height: 42, action: "radar_demo", label: "TEST" },
    { x: 158, y: 354, width: 150, height: 40, action: "back", label: "BACK" },
  ],
};

export const MENU_TITLES = {
  main: "BADGE MENU",
  playback: "PLAYBACK",
  display: "DISPLAY",
  timeout: "POWER / TIMEOUT",
  animation: "ANIMATION",
  radar: "RADAR",
};

// Simulated nearby ACG peers aligned with src/radar_matcher.h palettes.
export const DEMO_PEERS = [
  {
    id: 0xa1b2c3d4,
    nickname: "Dr.Amiya",
    tier: 1,
    primaryLabel: "ARKNIGHTS",
    secondaryLabel: null,
    sharedGameCount: 1,
    sharedCustomCount: 0,
    matchPercent: 56,
    rssi: -68,
    proximity: "NEAR",
    angleDeg: 38,
    primaryColor: "#38D9FF",
    secondaryColor: "#FFB84D",
  },
  {
    id: 0xb5c6d7e8,
    nickname: "Rover_07",
    tier: 2,
    primaryLabel: "WUWA",
    secondaryLabel: "GENSHIN",
    sharedGameCount: 2,
    sharedCustomCount: 0,
    matchPercent: 78,
    rssi: -56,
    proximity: "CLOSE",
    angleDeg: 152,
    primaryColor: "#5AE6C2",
    secondaryColor: "#F4D078",
  },
  {
    id: 0xc9d0e1f2,
    nickname: "Endmin",
    tier: 3,
    primaryLabel: "ENDFIELD",
    secondaryLabel: "ARKNIGHTS",
    sharedGameCount: 3,
    sharedCustomCount: 1,
    matchPercent: 96,
    rssi: -47,
    proximity: "NEARBY",
    angleDeg: 274,
    primaryColor: "#38D9FF",
    secondaryColor: "#FFD543",
  },
];

// Firmware smoothstep ease (src/picture_animation.h)
export function easeUnit(t) {
  const x = Math.min(255, Math.max(0, t * 255));
  return Math.floor((x * x * (765 - 2 * x) + 32512) / 65025) / 255;
}

// Fade transition brightness curve: 130ms down, swap at black, 170ms up
export function fadeBrightness(t) {
  const out = 130 / 300;
  if (t <= out) return 1 - easeUnit(t / out);
  return easeUnit((t - out) / (1 - out));
}

export function formatTimeout(sec) {
  if (!sec) return "OFF";
  if (sec < 60) return `${sec} sec`;
  if (sec % 3600 === 0) return `${sec / 3600} hr`;
  if (sec % 60 === 0) return `${sec / 60} min`;
  return `${sec} sec`;
}

export function hitTestMenu(page, x, y) {
  const buttons = MENU_BUTTONS[page] || MENU_BUTTONS.main;
  for (const btn of buttons) {
    if (x >= btn.x && x < btn.x + btn.width && y >= btn.y && y < btn.y + btn.height) {
      return btn;
    }
  }
  return null;
}

export class BadgeFirmwareSim {
  constructor(options = {}) {
    this.photoCount = Math.max(1, options.photoCount || 4);
    this.current = 0;
    this.previousIndex = 0;
    this.history = [];
    this.slideshowEnabled = false;
    this.slideshowInterval = 10;
    this.lastSlideshowAt = 0;
    this.shuffle = false;
    this.shuffleBag = [];

    this.transition = 1; // 1 = fade (firmware default)
    this.motion = 2; // 2 = rotate (firmware default)
    this.rotationPeriod = 24;
    this.brightness = 140;
    this.usbSleepSeconds = 15;
    this.batterySleepSeconds = 0;

    this.sleeping = false;
    this.poweredOff = false;
    this.menuOpen = false;
    this.menuPage = "main";
    this.radarEnabled = true;
    this.radarAlertMode = 0; // 0 = FULL, 1 = RIM, 2 = OFF
    this.radarStandbyEnabled = true;
    this.radarStandbyActive = false;
    this.radarScopeOpen = false;
    this.sfxEnabled = false; // Firmware default: muted (zero idle noise)
    this.sfxVolume = 78;

    this.badgeUid = "EF0E79CF";
    this.armedTagCount = 4;
    this.totalEncounters = 3;
    this.nextDemoPeerIdx = 0;
    this.peerMemory = new Map();
    for (const p of DEMO_PEERS) {
      this.peerMemory.set(p.id, { strikes: 0, status: "normal" });
    }

    this.alert = null;
    this.transitionAnim = null; // { from, to, mode, startedAt, durationMs, fromPose }
    this.touchRipple = null;
    this.gravityAngle = 0;
    this.motionClock = 0;
    this.rotationPhase = 0; // Continuous 0..1 turn accumulator (never jumps when period changes!)
    this.lastEventText = "实机模式已接管 · 轻触圆屏切图，点右侧下键进 6 页菜单，拖动可 360° 翻转";
    this.onChime = options.onChime || null;
    this.onStateChange = options.onStateChange || null;
  }

  // Exact current visual pose (angle in radians + anti-burn-in pixel shift)
  // Matches src/picture_animation.h so transitions never snap to vertical 0°.
  currentPose() {
    if (this.motion === 2) {
      return { angleRad: this.rotationPhase * Math.PI * 2, shiftX: 0, shiftY: 0 };
    }
    if (this.motion === 3) {
      return { angleRad: this.gravityAngle, shiftX: 0, shiftY: 0 };
    }
    if (this.motion === 1) {
      const step = Math.floor(this.motionClock / 7.5) % SHIFT_RING.length;
      const [shiftX, shiftY] = SHIFT_RING[step];
      return { angleRad: 0, shiftX, shiftY };
    }
    return { angleRad: 0, shiftX: 0, shiftY: 0 };
  }

  emitChange(summary) {
    if (summary) this.lastEventText = summary;
    if (this.onStateChange) this.onStateChange(this);
  }

  getPeerMemory(peerId) {
    if (!this.peerMemory.has(peerId)) {
      this.peerMemory.set(peerId, { strikes: 0, status: "normal" });
    }
    return this.peerMemory.get(peerId);
  }

  setGravityAngle(rad) {
    this.gravityAngle = Number.isFinite(rad) ? rad : 0;
  }

  step(nowMs, dtSec) {
    if (!this.sleeping && !this.poweredOff && !this.menuOpen && !this.radarScopeOpen) {
      this.motionClock += dtSec;
      if (this.motion === 2 && this.rotationPeriod > 0) {
        this.rotationPhase = (this.rotationPhase + dtSec / this.rotationPeriod) % 1;
      }
    }

    if (this.transitionAnim) {
      const elapsed = nowMs - this.transitionAnim.startedAt;
      if (elapsed >= this.transitionAnim.durationMs) {
        this.transitionAnim = null;
      }
    }

    if (this.alert) {
      const elapsed = nowMs - this.alert.startedAt;
      if (elapsed >= this.alert.durationMs) {
        this.alert = null;
        if (this.radarStandbyActive) {
          this.sleeping = true;
          this.emitChange("息屏后台雷达：提示结束，恢复低功耗暗屏待机");
        } else {
          this.emitChange();
        }
      }
    }

    if (this.touchRipple && nowMs - this.touchRipple.startedAt > 360) {
      this.touchRipple = null;
    }

    if (
      this.slideshowEnabled &&
      !this.sleeping &&
      !this.poweredOff &&
      !this.menuOpen &&
      !this.radarScopeOpen &&
      !this.alert
    ) {
      if (!this.lastSlideshowAt) this.lastSlideshowAt = nowMs;
      if (nowMs - this.lastSlideshowAt >= this.slideshowInterval * 1000) {
        this.lastSlideshowAt = nowMs;
        this.nextPhoto(nowMs, "自动轮播切换下一张");
      }
    }
  }

  menuActionAllowed(action) {
    if (action === "main" || action === "sleep" || action === "back") return true;
    if ((action === "rotation_faster" || action === "rotation_slower") && this.motion !== 2) return false;
    if (action === "previous" && this.history.length === 0) return false;
    const buttons = MENU_BUTTONS[this.menuPage] || MENU_BUTTONS.main;
    return buttons.some((b) => b.action === action);
  }

  buttonLabel(btn) {
    switch (btn.action) {
      case "slideshow": return this.slideshowEnabled ? "AUTO: ON" : "AUTO: OFF";
      case "shuffle": return this.shuffle ? "SHUFFLE: ON" : "SHUFFLE: OFF";
      case "transition_next": return TRANSITION_LABELS[this.transition % 4];
      case "motion_next": return MOTION_LABELS[this.motion % 4];
      case "radar_toggle": return this.radarEnabled ? "RADAR: ON" : "RADAR: OFF";
      case "radar_sound": return this.sfxEnabled ? "SFX: ON" : "SFX: OFF";
      case "radar_standby": return this.radarStandbyEnabled ? "STANDBY: ON" : "STANDBY: OFF";
      case "radar_alert": return ALERT_MODE_LABELS[this.radarAlertMode % 3];
      default: return btn.label;
    }
  }

  buttonHighlighted(btn) {
    return (
      (btn.action === "radar_toggle" && this.radarEnabled) ||
      (btn.action === "radar" && this.radarEnabled) ||
      (btn.action === "radar_sound" && this.sfxEnabled) ||
      (btn.action === "radar_standby" && this.radarStandbyEnabled) ||
      btn.action === "radar_scope" ||
      (btn.action === "slideshow" && this.slideshowEnabled) ||
      (btn.action === "shuffle" && this.shuffle)
    );
  }

  switchPhoto(targetIndex, nowMs, recordHistory = true, note = null) {
    const wrapped = ((targetIndex % this.photoCount) + this.photoCount) % this.photoCount;
    if (wrapped === this.current) return false;
    if (recordHistory) {
      this.history.push(this.current);
      if (this.history.length > 6) this.history.shift();
    }

    // Snapshot the exact live pose of the outgoing image (matches PictureAnimation::commitImage)
    const fromPose = this.currentPose();
    const from = this.current;
    this.previousIndex = from;
    this.current = wrapped;
    this.lastSlideshowAt = nowMs;

    const mode = TRANSITION_NAMES[this.transition % 4];
    const durationMs = mode === "ripple" ? 400 : mode === "direct" ? 0 : 300;
    if (durationMs > 0) {
      this.transitionAnim = { from, to: wrapped, mode, startedAt: nowMs, durationMs, fromPose };
    } else {
      this.transitionAnim = null;
    }
    this.emitChange(note || `切换至图片 ${wrapped + 1} / ${this.photoCount}（${TRANSITION_ZH[this.transition]}）`);
    return true;
  }

  nextPhoto(nowMs, note = null) {
    let target;
    if (this.shuffle && this.photoCount > 1) {
      if (!this.shuffleBag.length) {
        for (let i = 0; i < this.photoCount; i += 1) {
          if (i !== this.current) this.shuffleBag.push(i);
        }
        for (let i = this.shuffleBag.length - 1; i > 0; i -= 1) {
          const j = Math.floor(Math.random() * (i + 1));
          [this.shuffleBag[i], this.shuffleBag[j]] = [this.shuffleBag[j], this.shuffleBag[i]];
        }
      }
      target = this.shuffleBag.pop();
    } else {
      target = (this.current + 1) % this.photoCount;
    }
    return this.switchPhoto(target, nowMs, true, note);
  }

  previousPhoto(nowMs) {
    if (this.history.length > 0) {
      const prev = this.history.pop();
      return this.switchPhoto(prev, nowMs, false, `返回上一张：图片 ${prev + 1} / ${this.photoCount}`);
    }
    const prev = (this.current - 1 + this.photoCount) % this.photoCount;
    return this.switchPhoto(prev, nowMs, false, `切换至上一张：图片 ${prev + 1} / ${this.photoCount}`);
  }

  wake(nowMs, note = "屏幕已唤醒") {
    const wasOff = this.sleeping || this.poweredOff;
    this.sleeping = false;
    this.poweredOff = false;
    this.radarStandbyActive = false;
    this.lastSlideshowAt = nowMs;
    if (wasOff) this.emitChange(note);
    return wasOff;
  }

  enterSleep(nowMs) {
    this.menuOpen = false;
    this.radarScopeOpen = false;
    this.alert = null;
    this.sleeping = true;
    this.poweredOff = false;
    this.radarStandbyActive = this.radarEnabled && this.radarStandbyEnabled;
    this.emitChange(
      this.radarStandbyActive
        ? "已进入 80 MHz 息屏后台雷达待机（轻触或触发相遇即刻唤醒）"
        : "已熄屏（轻触屏面或点击 POWER 侧键唤醒）"
    );
  }

  powerOff() {
    this.menuOpen = false;
    this.radarScopeOpen = false;
    this.alert = null;
    this.sleeping = true;
    this.poweredOff = true;
    this.radarStandbyActive = false;
    this.emitChange("已模拟 AXP2101 PMIC 彻底关机（点击 POWER 侧键冷启动）");
  }

  openMenu(page = "main") {
    if (this.sleeping || this.poweredOff) this.wake(performance.now());
    this.radarScopeOpen = false;
    this.alert = null;
    this.menuOpen = true;
    this.menuPage = page;
    this.emitChange(`打开内置菜单：${MENU_TITLES[page] || "BADGE MENU"}`);
  }

  closeMenu() {
    if (!this.menuOpen) return;
    this.menuOpen = false;
    this.menuPage = "main";
    this.emitChange(`返回图片显示：图片 ${this.current + 1} / ${this.photoCount}`);
  }

  menuBack() {
    if (!this.menuOpen) return;
    if (this.menuPage === "animation") {
      this.menuPage = "display";
      this.emitChange("返回上一级：DISPLAY");
    } else if (this.menuPage !== "main") {
      this.menuPage = "main";
      this.emitChange("返回主菜单：BADGE MENU");
    } else {
      this.closeMenu();
    }
  }

  openRadarScope() {
    if (this.sleeping || this.poweredOff) this.wake(performance.now());
    this.menuOpen = false;
    this.alert = null;
    this.radarEnabled = true;
    this.radarScopeOpen = true;
    this.emitChange("已切入实时雷达表盘（轻触屏面或点 BOOT 侧键退出）");
  }

  triggerEncounter(nowMs, peerIndex = null, options = {}) {
    if (this.poweredOff) {
      this.emitChange("设备已 PMIC 彻底关机，先点击 POWER 侧键开机");
      return { fired: false, reason: "powered_off" };
    }
    if (!this.radarEnabled) {
      this.radarEnabled = true;
    }

    const idx =
      peerIndex !== null && peerIndex >= 0 && peerIndex < DEMO_PEERS.length
        ? peerIndex
        : this.nextDemoPeerIdx++ % DEMO_PEERS.length;
    const peer = DEMO_PEERS[idx];
    const mem = this.getPeerMemory(peer.id);

    if (mem.status === "muted" && !options.ignoreMute) {
      this.emitChange(`三振已静音拦截：${peer.nickname}（点击下方一键加入白名单即可恢复）`);
      return { fired: false, reason: "muted", peer };
    }

    let autoMutedNow = false;
    if (mem.status === "normal") {
      mem.strikes += 1;
      if (mem.strikes >= DEFAULT_STRIKE_LIMIT) {
        mem.status = "muted";
        autoMutedNow = true;
      }
    }

    this.totalEncounters += 1;
    const tierName = peer.tier === 3 ? "Lv.3 SOUL SYNC" : peer.tier === 2 ? "Lv.2 MULTI-MATCH" : "Lv.1 SIGNAL";

    if (this.sleeping && this.radarStandbyActive) {
      this.sleeping = false;
    } else if (this.sleeping) {
      this.wake(nowMs);
    }

    this.menuOpen = false;
    this.radarScopeOpen = false;

    if (this.radarAlertMode !== 2) {
      this.alert = {
        peer,
        startedAt: nowMs,
        durationMs: peer.tier === 3 ? 4600 : 3800,
        sequence: this.totalEncounters,
        strikeCount: mem.strikes,
        autoMutedNow,
        peerStatus: mem.status,
      };
    }

    if (this.sfxEnabled && this.onChime) {
      this.onChime(peer.tier);
    }

    const strikeNote = autoMutedNow
      ? " · 达 3/3 次已自动静音"
      : mem.status === "whitelisted"
        ? " · 白名单永久保留"
        : ` · 熟悉度 ${mem.strikes}/${DEFAULT_STRIKE_LIMIT}`;
    this.emitChange(`同好相遇 ${tierName}：${peer.primaryLabel} ${peer.matchPercent}% (${peer.nickname})${strikeNote}`);
    return { fired: true, peer, autoMutedNow, peerStatus: mem.status, strikeCount: mem.strikes };
  }

  togglePeerWhitelist(peerId) {
    const peer = DEMO_PEERS.find((p) => p.id === peerId) || DEMO_PEERS[0];
    const mem = this.getPeerMemory(peer.id);
    if (mem.status === "whitelisted") {
      mem.status = "normal";
      mem.strikes = 0;
      this.emitChange(`已移出白名单并重置计数：${peer.nickname}`);
    } else {
      mem.status = "whitelisted";
      this.emitChange(`已将 ${peer.nickname} 加入白名单（KEEP 永久提醒）`);
    }
    return mem.status;
  }

  applyMenuAction(action, nowMs) {
    if (!this.menuActionAllowed(action)) return false;

    const stepArray = (arr, cur, delta) => {
      let idx = arr.indexOf(cur);
      if (idx < 0) idx = 0;
      idx = Math.max(0, Math.min(arr.length - 1, idx + delta));
      return arr[idx];
    };

    switch (action) {
      case "playback":
      case "display":
      case "radar":
      case "timeout":
      case "animation":
        this.menuPage = action;
        this.emitChange(`进入菜单页：${MENU_TITLES[action]}`);
        return true;
      case "back":
        this.menuBack();
        return true;
      case "sleep":
        this.enterSleep(nowMs);
        return true;
      case "power_off":
        this.powerOff();
        return true;
      case "slideshow":
        this.slideshowEnabled = !this.slideshowEnabled;
        this.lastSlideshowAt = nowMs;
        this.emitChange(`自动轮播已${this.slideshowEnabled ? "开启" : "关闭"}`);
        return true;
      case "shuffle":
        this.shuffle = !this.shuffle;
        this.shuffleBag = [];
        this.emitChange(`随机袋播放已${this.shuffle ? "开启" : "关闭"}`);
        return true;
      case "interval_down":
        this.slideshowInterval = stepArray(SLIDESHOW_INTERVALS, this.slideshowInterval, -1);
        this.emitChange(`轮播间隔：${this.slideshowInterval} 秒`);
        return true;
      case "interval_up":
        this.slideshowInterval = stepArray(SLIDESHOW_INTERVALS, this.slideshowInterval, 1);
        this.emitChange(`轮播间隔：${this.slideshowInterval} 秒`);
        return true;
      case "previous":
        this.closeMenu();
        this.previousPhoto(nowMs);
        return true;
      case "next":
        this.closeMenu();
        this.nextPhoto(nowMs);
        return true;
      case "brightness_down":
        this.brightness = Math.max(20, this.brightness - 20);
        this.emitChange(`屏幕亮度：${this.brightness} / 180`);
        return true;
      case "brightness_up":
        this.brightness = Math.min(180, this.brightness + 20);
        this.emitChange(`屏幕亮度：${this.brightness} / 180`);
        return true;
      case "usb_sleep_down":
        this.usbSleepSeconds = stepArray(SLEEP_INTERVALS, this.usbSleepSeconds, -1);
        this.emitChange(`USB 闲置熄屏：${formatTimeout(this.usbSleepSeconds)}`);
        return true;
      case "usb_sleep_up":
        this.usbSleepSeconds = stepArray(SLEEP_INTERVALS, this.usbSleepSeconds, 1);
        this.emitChange(`USB 闲置熄屏：${formatTimeout(this.usbSleepSeconds)}`);
        return true;
      case "battery_sleep_down":
        this.batterySleepSeconds = stepArray(SLEEP_INTERVALS, this.batterySleepSeconds, -1);
        this.emitChange(`电池闲置关机：${formatTimeout(this.batterySleepSeconds)}`);
        return true;
      case "battery_sleep_up":
        this.batterySleepSeconds = stepArray(SLEEP_INTERVALS, this.batterySleepSeconds, 1);
        this.emitChange(`电池闲置关机：${formatTimeout(this.batterySleepSeconds)}`);
        return true;
      case "transition_next":
        this.transition = (this.transition + 1) % 4;
        this.emitChange(`切图动效：${TRANSITION_ZH[this.transition]}`);
        return true;
      case "motion_next":
        this.motion = (this.motion + 1) % 4;
        this.emitChange(`静置姿态：${MOTION_ZH[this.motion]}${this.motion === 3 ? "（拖动倾斜 3D 模型试试！）" : ""}`);
        return true;
      case "rotation_faster":
        this.rotationPeriod = stepArray(ROTATION_PERIODS, this.rotationPeriod, -1);
        this.emitChange(`旋转周期：${this.rotationPeriod} 秒 / 圈`);
        return true;
      case "rotation_slower":
        this.rotationPeriod = stepArray(ROTATION_PERIODS, this.rotationPeriod, 1);
        this.emitChange(`旋转周期：${this.rotationPeriod} 秒 / 圈`);
        return true;
      case "radar_toggle":
        this.radarEnabled = !this.radarEnabled;
        this.emitChange(`离线 BLE 同好雷达已${this.radarEnabled ? "开启" : "关闭"}`);
        return true;
      case "radar_scope":
        this.openRadarScope();
        return true;
      case "radar_sound":
        this.sfxEnabled = !this.sfxEnabled;
        if (this.sfxEnabled && this.onChime) this.onChime(1);
        this.emitChange(`ES8311 雷达音效已${this.sfxEnabled ? "开启（播放合成钟声）" : "静音"}`);
        return true;
      case "radar_standby":
        this.radarStandbyEnabled = !this.radarStandbyEnabled;
        this.emitChange(`80 MHz 息屏后台雷达待机已${this.radarStandbyEnabled ? "开启" : "关闭"}`);
        return true;
      case "radar_alert":
        this.radarAlertMode = (this.radarAlertMode + 1) % 3;
        this.emitChange(`相遇提醒样式：${ALERT_MODE_ZH[this.radarAlertMode]}`);
        return true;
      case "radar_demo":
        this.triggerEncounter(nowMs, null, { ignoreMute: true });
        return true;
      default:
        return false;
    }
  }

  handleTap(x466, y466, nowMs) {
    this.touchRipple = { x: x466, y: y466, startedAt: nowMs };

    if (this.poweredOff) {
      this.emitChange("设备已 PMIC 彻底关机，点击右侧上方 POWER 侧键开机");
      return "powered_off";
    }
    if (this.sleeping) {
      this.wake(nowMs, "轻触屏幕唤醒");
      return "wake";
    }
    if (this.alert) {
      this.alert = null;
      this.emitChange("已关闭相遇提示，返回画面");
      return "dismiss_alert";
    }
    if (this.radarScopeOpen) {
      this.radarScopeOpen = false;
      this.emitChange("已退出实时雷达表盘");
      return "exit_scope";
    }
    if (this.menuOpen) {
      const btn = hitTestMenu(this.menuPage, x466, y466);
      if (btn) {
        this.applyMenuAction(btn.action, nowMs);
        return `menu:${btn.action}`;
      }
      return "menu_miss";
    }
    this.nextPhoto(nowMs);
    return "next_photo";
  }

  handleSwipe(dir, startX466, startY466, nowMs) {
    if (this.poweredOff) return "powered_off";
    if (this.sleeping) {
      this.wake(nowMs, "滑动唤醒屏幕");
      return "wake";
    }
    if (this.alert) {
      this.alert = null;
      this.emitChange("滑动关闭相遇提示");
      return "dismiss_alert";
    }
    if (this.radarScopeOpen) {
      this.radarScopeOpen = false;
      this.emitChange("退出实时雷达表盘");
      return "exit_scope";
    }
    if (this.menuOpen) {
      if (dir === "down") {
        this.closeMenu();
        return "menu_close";
      }
      if (
        dir === "right" &&
        startX466 < 72 &&
        startY466 >= 110 &&
        startY466 <= 356 &&
        !hitTestMenu(this.menuPage, startX466, startY466)
      ) {
        this.menuBack();
        return "menu_back";
      }
      return "menu_ignore";
    }
    if (dir === "up") {
      this.openMenu("main");
      return "open_menu";
    }
    if (dir === "left") {
      this.nextPhoto(nowMs);
      return "next_photo";
    }
    if (dir === "right") {
      this.previousPhoto(nowMs);
      return "prev_photo";
    }
    return "noop";
  }

  pressBootKey(nowMs) {
    if (this.poweredOff) {
      this.emitChange("设备已 PMIC 关机，请按上方 POWER 侧键开机");
      return "powered_off";
    }
    if (this.sleeping) {
      this.wake(nowMs, "短按 BOOT 侧键唤醒");
      return "wake";
    }
    if (this.alert) {
      this.alert = null;
      this.emitChange("短按 BOOT 关闭相遇提示");
      return "dismiss_alert";
    }
    if (this.radarScopeOpen) {
      this.radarScopeOpen = false;
      this.emitChange("短按 BOOT 退出雷达表盘");
      return "exit_scope";
    }
    if (this.menuOpen) {
      this.closeMenu();
      return "close_menu";
    }
    this.openMenu("main");
    return "open_menu";
  }

  pressPowerKey(nowMs) {
    if (this.poweredOff || this.sleeping) {
      this.wake(nowMs, this.poweredOff ? "按 POWER 侧键冷启动开机" : "按 POWER 侧键唤醒屏幕");
      return "wake";
    }
    this.enterSleep(nowMs);
    return "sleep";
  }
}

// ── Web Audio SynthChime matching src/sfx_format.h ──
export class SynthChimePlayer {
  constructor() {
    this.ctx = null;
  }

  ensureContext() {
    const AudioCtx = typeof window !== "undefined" && (window.AudioContext || window.webkitAudioContext);
    if (!AudioCtx) return null;
    if (!this.ctx) this.ctx = new AudioCtx();
    if (this.ctx.state === "suspended") {
      this.ctx.resume().catch(() => {});
    }
    return this.ctx;
  }

  play(tier = 1) {
    const ctx = this.ensureContext();
    if (!ctx) return;
    const now = ctx.currentTime + 0.01;
    const notes =
      tier === 3
        ? [
            [0.0, 659.25, 0.16, 0.52],
            [0.09, 987.77, 0.15, 0.54],
            [0.18, 1318.51, 0.16, 0.6],
            [0.27, 1661.22, 0.14, 0.72],
          ]
        : tier === 2
          ? [
              [0.0, 880.0, 0.18, 0.42],
              [0.1, 1108.73, 0.17, 0.46],
              [0.2, 1318.51, 0.19, 0.52],
            ]
          : [
              [0.0, 880.0, 0.2, 0.32],
              [0.09, 1318.51, 0.21, 0.36],
            ];

    for (const [onset, freq, gainVal, dur] of notes) {
      const start = now + onset;
      const osc1 = ctx.createOscillator();
      const osc2 = ctx.createOscillator();
      const g1 = ctx.createGain();
      const g2 = ctx.createGain();
      osc1.type = "sine";
      osc2.type = "sine";
      osc1.frequency.setValueAtTime(freq, start);
      osc2.frequency.setValueAtTime(freq * 2, start);

      g1.gain.setValueAtTime(0.0001, start);
      g1.gain.linearRampToValueAtTime(gainVal, start + 0.006);
      g1.gain.exponentialRampToValueAtTime(0.0001, start + dur);

      g2.gain.setValueAtTime(0.0001, start);
      g2.gain.linearRampToValueAtTime(gainVal * 0.22, start + 0.006);
      g2.gain.exponentialRampToValueAtTime(0.0001, start + dur * 0.65);

      osc1.connect(g1).connect(ctx.destination);
      osc2.connect(g2).connect(ctx.destination);
      osc1.start(start);
      osc2.start(start);
      osc1.stop(start + dur + 0.02);
      osc2.stop(start + dur + 0.02);
    }
  }
}

// ── Pixel-Faithful 466x466 Firmware Canvas2D Renderer (Pose-Preserving!) ──
const MONO_FONT = '"SF Mono", ui-monospace, Menlo, Consolas, monospace';

let _oldPoseCanvas = null;
let _oldPoseCtx = null;
let _newPoseCanvas = null;
let _newPoseCtx = null;

function ensureScratchCanvases() {
  if (_oldPoseCanvas || typeof document === "undefined") return;
  _oldPoseCanvas = document.createElement("canvas");
  _oldPoseCanvas.width = PANEL_SIZE;
  _oldPoseCanvas.height = PANEL_SIZE;
  _oldPoseCtx = _oldPoseCanvas.getContext("2d");

  _newPoseCanvas = document.createElement("canvas");
  _newPoseCanvas.width = PANEL_SIZE;
  _newPoseCanvas.height = PANEL_SIZE;
  _newPoseCtx = _newPoseCanvas.getContext("2d");
}

function drawPosedImage(ctx, img, pose) {
  ctx.fillStyle = "#000000";
  ctx.fillRect(0, 0, PANEL_SIZE, PANEL_SIZE);
  if (!img) return;
  const angle = pose?.angleRad || 0;
  const sx = pose?.shiftX || 0;
  const sy = pose?.shiftY || 0;
  if (Math.abs(angle) > 0.0001) {
    ctx.save();
    ctx.translate(CENTER, CENTER);
    ctx.rotate(angle);
    ctx.drawImage(img, -CENTER, -CENTER, PANEL_SIZE, PANEL_SIZE);
    ctx.restore();
  } else if (sx || sy) {
    ctx.drawImage(img, sx, sy, PANEL_SIZE, PANEL_SIZE);
  } else {
    ctx.drawImage(img, 0, 0, PANEL_SIZE, PANEL_SIZE);
  }
}

function drawGlassPill(ctx, x, y, w, h, r, fillStyle, borderStyle, topSheen = true) {
  ctx.save();
  ctx.beginPath();
  ctx.roundRect(x, y, w, h, Math.min(r, w / 2, h / 2));
  ctx.fillStyle = fillStyle;
  ctx.fill();
  if (topSheen) {
    const sheen = ctx.createLinearGradient(0, y, 0, y + h * 0.42);
    sheen.addColorStop(0, "rgba(255,255,255,0.12)");
    sheen.addColorStop(1, "rgba(255,255,255,0)");
    ctx.fillStyle = sheen;
    ctx.fill();
  }
  if (borderStyle) {
    ctx.lineWidth = 1.5;
    ctx.strokeStyle = borderStyle;
    ctx.stroke();
  }
  ctx.restore();
}

function hexAlpha(hex, alpha) {
  const clean = hex.replace("#", "");
  const r = parseInt(clean.slice(0, 2), 16);
  const g = parseInt(clean.slice(2, 4), 16);
  const b = parseInt(clean.slice(4, 6), 16);
  return `rgba(${r},${g},${b},${alpha.toFixed(3)})`;
}

function drawObsidianBackdrop(ctx, accentHex) {
  ctx.fillStyle = "#020408";
  ctx.fillRect(0, 0, PANEL_SIZE, PANEL_SIZE);
  const grad = ctx.createRadialGradient(CENTER, CENTER, 8, CENTER, CENTER, CENTER);
  grad.addColorStop(0, hexAlpha(accentHex, 0.19));
  grad.addColorStop(0.58, hexAlpha(accentHex, 0.05));
  grad.addColorStop(1, "#020408");
  ctx.fillStyle = grad;
  ctx.fillRect(0, 0, PANEL_SIZE, PANEL_SIZE);
}

function drawStandbyRim(ctx, nowMs, accentHex, nearbyCount) {
  const period = nearbyCount ? 1400 : 3200;
  const phase = (Math.sin((nowMs / period) * Math.PI * 2) + 1) * 0.5;
  const alpha = nearbyCount ? 0.45 + phase * 0.45 : 0.22 + phase * 0.34;
  const span = nearbyCount ? 0.28 : 0.19;
  ctx.save();
  ctx.globalCompositeOperation = "lighter";
  ctx.strokeStyle = hexAlpha(accentHex, alpha);
  ctx.lineWidth = 4.5;
  ctx.lineCap = "round";
  ctx.shadowColor = accentHex;
  ctx.shadowBlur = 12;
  ctx.beginPath();
  ctx.arc(CENTER, CENTER, 228, -Math.PI / 2 - span, -Math.PI / 2 + span);
  ctx.stroke();
  ctx.restore();
}

function drawPhotoBase(ctx, sim, images, nowMs) {
  const livePose = sim.currentPose();

  if (sim.transitionAnim) {
    const anim = sim.transitionAnim;
    const t = Math.max(0, Math.min(1, (nowMs - anim.startedAt) / Math.max(1, anim.durationMs)));
    const oldImg = images[anim.from];
    const newImg = images[anim.to];
    // Outgoing keeps its frozen presented angle; incoming samples live continuous angle!
    const oldPose = anim.fromPose || livePose;

    if (anim.mode === "fade") {
      const b = fadeBrightness(t);
      const isOutgoing = t < 130 / 300;
      drawPosedImage(ctx, isOutgoing ? oldImg : newImg, isOutgoing ? oldPose : livePose);
      if (b < 0.999) {
        ctx.fillStyle = `rgba(0,0,0,${(1 - b).toFixed(3)})`;
        ctx.fillRect(0, 0, PANEL_SIZE, PANEL_SIZE);
      }
      return;
    }

    if (anim.mode === "slide" || anim.mode === "ripple") {
      ensureScratchCanvases();
      if (_oldPoseCtx && _newPoseCtx) {
        drawPosedImage(_oldPoseCtx, oldImg, oldPose);
        drawPosedImage(_newPoseCtx, newImg, livePose);

        if (anim.mode === "slide") {
          const shift = Math.round(easeUnit(t) * PANEL_SIZE);
          const seam = PANEL_SIZE - shift;
          ctx.fillStyle = "#000000";
          ctx.fillRect(0, 0, PANEL_SIZE, PANEL_SIZE);
          if (seam > 0) ctx.drawImage(_oldPoseCanvas, shift, 0, seam, PANEL_SIZE, 0, 0, seam, PANEL_SIZE);
          if (shift > 0) ctx.drawImage(_newPoseCanvas, 0, 0, shift, PANEL_SIZE, seam, 0, shift, PANEL_SIZE);
          return;
        }

        // Ripple with posed old/new sources + dual-ring inner highlight / outer shadow
        ctx.drawImage(_oldPoseCanvas, 0, 0, PANEL_SIZE, PANEL_SIZE);
        const radius = t * PANEL_SIZE;
        if (radius > 0) {
          ctx.save();
          ctx.beginPath();
          ctx.arc(CENTER, CENTER, radius, 0, Math.PI * 2);
          ctx.clip();
          ctx.drawImage(_newPoseCanvas, 0, 0, PANEL_SIZE, PANEL_SIZE);
          ctx.restore();
          const band = 6;
          if (radius > band && radius < PANEL_SIZE - 10) {
            ctx.beginPath();
            ctx.arc(CENTER, CENTER, radius, 0, Math.PI * 2);
            ctx.arc(CENTER, CENTER, radius - band, 0, Math.PI * 2, true);
            ctx.fillStyle = "rgba(255,255,255,0.25)";
            ctx.fill("evenodd");
            ctx.beginPath();
            ctx.arc(CENTER, CENTER, radius + band, 0, Math.PI * 2);
            ctx.arc(CENTER, CENTER, radius, 0, Math.PI * 2, true);
            ctx.fillStyle = "rgba(0,0,0,0.25)";
            ctx.fill("evenodd");
          }
        }
        return;
      }
    }

    drawPosedImage(ctx, newImg, livePose);
    return;
  }

  drawPosedImage(ctx, images[sim.current], livePose);
}

export function drawEncounterOverlay(ctx, alert, mode, nowMs) {
  const elapsed = Math.max(0, nowMs - alert.startedAt);
  const dur = alert.durationMs || 4000;
  let envelope = 1;
  if (elapsed < 240) {
    const inv = 1 - elapsed / 240;
    envelope = 1 - inv * inv * inv;
  } else if (elapsed + 480 > dur) {
    envelope = Math.max(0, (dur - elapsed) / 480);
  }
  if (envelope <= 0.004) return;

  const peer = alert.peer;
  const primary = peer.primaryColor;
  const secondary = peer.tier === 3 ? "#FFD543" : peer.secondaryColor;

  ctx.save();
  ctx.globalAlpha = envelope;

  // 1. Expanding resonance waves
  const waveCount = peer.tier === 3 ? 3 : peer.tier === 2 ? 2 : 1;
  const delays = [0, 240, 480];
  ctx.save();
  ctx.globalCompositeOperation = "lighter";
  for (let w = 0; w < waveCount; w += 1) {
    if (elapsed < delays[w]) continue;
    const wt = elapsed - delays[w];
    if (wt >= 1050) continue;
    const inv = 1 - wt / 1050;
    const prog = 1 - inv * inv * inv;
    const radius = 38 + prog * 190;
    const alpha = (1 - prog) * 0.82 * envelope;
    ctx.strokeStyle = hexAlpha(w === 1 ? secondary : primary, alpha);
    ctx.lineWidth = 10;
    ctx.shadowColor = w === 1 ? secondary : primary;
    ctx.shadowBlur = 18;
    ctx.beginPath();
    ctx.arc(CENTER, CENTER, radius, 0, Math.PI * 2);
    ctx.stroke();
  }

  // 2. Perimeter Aurora Halo hugging circular rim (r = 224)
  const breathe = 0.62 + 0.34 * ((Math.sin((elapsed / 1300) * Math.PI * 2) + 1) * 0.5);
  const rimGrad = ctx.createLinearGradient(40, 40, 426, 426);
  rimGrad.addColorStop(0, hexAlpha(primary, breathe * envelope));
  rimGrad.addColorStop(1, hexAlpha(peer.tier === 1 ? primary : secondary, breathe * envelope));
  ctx.strokeStyle = rimGrad;
  ctx.lineWidth = 13;
  ctx.shadowColor = primary;
  ctx.shadowBlur = 22;
  ctx.beginPath();
  ctx.arc(CENTER, CENTER, 224, 0, Math.PI * 2);
  ctx.stroke();
  ctx.restore();

  // 3. Top floating frosted status pill
  drawGlassPill(ctx, 126, 32, 214, 30, 15, "rgba(9,16,28,0.84)", hexAlpha(primary, 0.72), true);
  const diamonds = peer.tier;
  for (let d = 0; d < diamonds; d += 1) {
    const dx = 144 + d * 10;
    const dy = 47;
    const r = d === 0 ? 4.5 : 3.5;
    ctx.fillStyle = d === 0 ? primary : secondary;
    ctx.beginPath();
    ctx.moveTo(dx, dy - r);
    ctx.lineTo(dx + r, dy);
    ctx.lineTo(dx, dy + r);
    ctx.lineTo(dx - r, dy);
    ctx.closePath();
    ctx.fill();
  }

  const tierLabel = peer.tier === 3 ? "SOUL SYNC" : peer.tier === 2 ? "MULTI-MATCH" : "SIGNAL";
  ctx.fillStyle = "#FFFFFF";
  ctx.font = `700 12px ${MONO_FONT}`;
  ctx.textAlign = "center";
  ctx.textBaseline = "middle";
  ctx.fillText(tierLabel, (144 + diamonds * 10 + 4 + 298) / 2, 47);

  const lit = peer.rssi >= -55 ? 4 : peer.rssi >= -66 ? 3 : peer.rssi >= -78 ? 2 : 1;
  for (let i = 0; i < 4; i += 1) {
    const h = 5 + i * 3;
    ctx.fillStyle = i < lit ? primary : "rgba(41,61,77,0.55)";
    ctx.fillRect(302 + i * 6, 54 - h, 4, h);
  }

  const title =
    peer.sharedGameCount > 1 ? `${peer.primaryLabel} +${peer.sharedGameCount - 1}` : peer.primaryLabel;

  if (mode === 1) {
    const rimText = `${title}  ${peer.matchPercent}%`;
    const pillW = Math.min(256, Math.max(164, rimText.length * 9 + 40));
    drawGlassPill(
      ctx,
      CENTER - pillW / 2,
      392,
      pillW,
      30,
      15,
      "rgba(9,16,28,0.84)",
      hexAlpha(primary, 0.72),
      true
    );
    ctx.fillStyle = "#FFFFFF";
    ctx.font = `700 12px ${MONO_FONT}`;
    ctx.textAlign = "center";
    ctx.textBaseline = "middle";
    ctx.fillText(rimText, CENTER, 407);
    ctx.restore();
    return;
  }

  // 4. FULL bottom floating frosted glass card (y = 288..404)
  const cardX = 82;
  const cardY = 288;
  const cardW = 302;
  const cardH = 116;
  drawGlassPill(ctx, cardX, cardY, cardW, cardH, 24, "rgba(9,16,28,0.86)", hexAlpha(primary, 0.72), true);

  const crownGrad = ctx.createLinearGradient(CENTER - 36, 0, CENTER + 36, 0);
  const crownColor = peer.tier === 3 ? secondary : primary;
  crownGrad.addColorStop(0, hexAlpha(crownColor, 0));
  crownGrad.addColorStop(0.5, crownColor);
  crownGrad.addColorStop(1, hexAlpha(crownColor, 0));
  ctx.fillStyle = crownGrad;
  ctx.fillRect(CENTER - 36, cardY + 6, 72, 3);

  const pct = `${peer.matchPercent}%`;
  const badgeW = 68;
  const badgeX = cardX + cardW - badgeW - 16;
  const badgeY = cardY + 15;
  drawGlassPill(ctx, badgeX, badgeY, badgeW, 30, 15, hexAlpha(primary, 0.34), primary, false);
  ctx.fillStyle = "#FFFFFF";
  ctx.font = `700 17px ${MONO_FONT}`;
  ctx.textAlign = "center";
  ctx.textBaseline = "middle";
  ctx.fillText(pct, badgeX + badgeW / 2, badgeY + 15.5);

  ctx.fillStyle = "#FFFFFF";
  ctx.font = `700 ${title.length > 10 ? 15 : 18}px ${MONO_FONT}`;
  ctx.textAlign = "left";
  ctx.textBaseline = "middle";
  ctx.fillText(title, cardX + 20, cardY + 30);

  ctx.fillStyle = hexAlpha(primary, 0.25);
  ctx.fillRect(cardX + 20, cardY + 51, cardW - 40, 1);

  const row2 = peer.sharedCustomCount > 0 ? `TAG SYNC: ${peer.nickname}` : peer.nickname;
  ctx.fillStyle = peer.sharedCustomCount > 0 ? "#FFD543" : "#DCE3F2";
  ctx.font = `700 ${row2.length > 16 ? 13 : 16}px ${MONO_FONT}`;
  ctx.fillText(row2, cardX + 20, cardY + 69);

  const footerLeft = peer.secondaryLabel
    ? `+${peer.secondaryLabel}  ${peer.proximity} ${peer.rssi}dBm`
    : `${peer.proximity}  ${peer.rssi}dBm`;
  ctx.fillStyle = "#8DA6C5";
  ctx.font = `600 11px ${MONO_FONT}`;
  ctx.fillText(footerLeft, cardX + 20, cardY + 95);

  let seqText = `#${alert.sequence}`;
  let seqColor = primary;
  if (alert.autoMutedNow) {
    seqText = "3/3 AUTO MUTE";
    seqColor = "#FFD543";
  } else if (alert.peerStatus === "whitelisted") {
    seqText = `KEEP #${alert.sequence}`;
    seqColor = "#FFD543";
  } else if (alert.strikeCount > 0 && alert.strikeCount <= DEFAULT_STRIKE_LIMIT) {
    seqText = `${alert.strikeCount}/${DEFAULT_STRIKE_LIMIT} #${alert.sequence}`;
  }
  ctx.fillStyle = seqColor;
  ctx.textAlign = "right";
  ctx.fillText(seqText, cardX + cardW - 20, cardY + 95);

  ctx.restore();
}

export function drawRadarScope(ctx, sim, nowMs) {
  const themePrimary = "#38D9FF";
  const themeSecondary = "#FFB84D";
  drawObsidianBackdrop(ctx, themePrimary);

  const sweepRad = (((nowMs / 10) % 360) * Math.PI) / 180;
  const trailSpan = (54 * Math.PI) / 180;
  const steps = 18;
  ctx.save();
  ctx.globalCompositeOperation = "lighter";
  for (let i = 0; i < steps; i += 1) {
    const f0 = i / steps;
    const f1 = (i + 1) / steps;
    const a0 = sweepRad - trailSpan * (1 - f0);
    const a1 = sweepRad - trailSpan * (1 - f1);
    const tail = f1 * f1 * f1 * 0.32;
    ctx.beginPath();
    ctx.moveTo(CENTER, CENTER);
    ctx.arc(CENTER, CENTER, 204, a0, a1);
    ctx.closePath();
    ctx.fillStyle = hexAlpha(themePrimary, tail);
    ctx.fill();
  }
  ctx.strokeStyle = hexAlpha(themePrimary, 0.85);
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(CENTER, CENTER);
  ctx.lineTo(CENTER + Math.cos(sweepRad) * 204, CENTER + Math.sin(sweepRad) * 204);
  ctx.stroke();
  ctx.restore();

  ctx.save();
  ctx.strokeStyle = hexAlpha(themePrimary, 0.16);
  ctx.lineWidth = 1;
  ctx.setLineDash([2, 3]);
  ctx.beginPath();
  ctx.moveTo(CENTER - 202, CENTER);
  ctx.lineTo(CENTER - 18, CENTER);
  ctx.moveTo(CENTER + 18, CENTER);
  ctx.lineTo(CENTER + 202, CENTER);
  ctx.moveTo(CENTER, CENTER - 202);
  ctx.lineTo(CENTER, CENTER - 18);
  ctx.moveTo(CENTER, CENTER + 18);
  ctx.lineTo(CENTER, CENTER + 202);
  ctx.stroke();
  ctx.restore();

  for (const [r, alpha] of [[58, 0.28], [114, 0.24], [170, 0.2]]) {
    ctx.strokeStyle = hexAlpha(themePrimary, alpha);
    ctx.lineWidth = 1.25;
    ctx.beginPath();
    ctx.arc(CENTER, CENTER, r, 0, Math.PI * 2);
    ctx.stroke();
  }
  ctx.strokeStyle = "rgba(26,41,59,0.75)";
  ctx.lineWidth = 1.5;
  ctx.beginPath();
  ctx.arc(CENTER, CENTER, 206, 0, Math.PI * 2);
  ctx.stroke();

  for (let i = 0; i < 60; i += 1) {
    const rad = (i * 6 * Math.PI) / 180;
    const cardinal = i % 15 === 0;
    const major = i % 5 === 0;
    const r0 = cardinal ? 212 : major ? 216 : 220;
    const r1 = 227;
    ctx.strokeStyle = cardinal ? hexAlpha(themePrimary, 0.85) : major ? "rgba(107,179,166,0.58)" : "rgba(41,61,77,0.45)";
    ctx.lineWidth = cardinal ? 2 : 1.2;
    ctx.beginPath();
    ctx.moveTo(CENTER + Math.cos(rad) * r0, CENTER + Math.sin(rad) * r0);
    ctx.lineTo(CENTER + Math.cos(rad) * r1, CENTER + Math.sin(rad) * r1);
    ctx.stroke();
  }

  const selfPulse = 0.38 + 0.4 * ((Math.sin((nowMs / 2000) * Math.PI * 2) + 1) * 0.5);
  ctx.save();
  ctx.strokeStyle = hexAlpha(themePrimary, selfPulse);
  ctx.lineWidth = 2.5;
  ctx.beginPath();
  ctx.arc(CENTER, CENTER, 12, 0, Math.PI * 2);
  ctx.stroke();
  const hubGrad = ctx.createRadialGradient(CENTER, CENTER, 1, CENTER, CENTER, 11);
  hubGrad.addColorStop(0, "#FFFFFF");
  hubGrad.addColorStop(0.45, themePrimary);
  hubGrad.addColorStop(1, "rgba(56,217,255,0)");
  ctx.fillStyle = hubGrad;
  ctx.beginPath();
  ctx.arc(CENTER, CENTER, 11, 0, Math.PI * 2);
  ctx.fill();
  ctx.restore();

  let featured = null;
  let activeCount = 0;
  DEMO_PEERS.forEach((p, idx) => {
    const mem = sim.getPeerMemory(p.id);
    const muted = mem.status === "muted";
    if (!muted) activeCount += 1;
    if (!featured || (sim.getPeerMemory(featured.id).status === "muted" && !muted) || p.tier > featured.tier) {
      featured = p;
    }
    const clampedRssi = Math.max(-92, Math.min(-42, p.rssi));
    const radius = 36 + ((-42 - clampedRssi) * 144) / 50;
    const rad = (p.angleDeg * Math.PI) / 180;
    const bx = CENTER + Math.cos(rad) * radius;
    const by = CENTER + Math.sin(rad) * radius;

    if (muted) {
      const g = ctx.createRadialGradient(bx, by, 1, bx, by, 9);
      g.addColorStop(0, "#6E7F91");
      g.addColorStop(1, "rgba(41,61,77,0)");
      ctx.fillStyle = g;
      ctx.beginPath();
      ctx.arc(bx, by, 9, 0, Math.PI * 2);
      ctx.fill();
      return;
    }

    const blipColor = p.tier === 3 ? "#FFD543" : p.primaryColor;
    const pingPhase = ((nowMs + idx * 430) % 1600) / 1600;
    const pingR = 8 + pingPhase * 20;
    ctx.strokeStyle = hexAlpha(blipColor, (1 - pingPhase) * 0.8);
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.arc(bx, by, pingR, 0, Math.PI * 2);
    ctx.stroke();

    const orb = ctx.createRadialGradient(bx, by, 1, bx, by, 14);
    orb.addColorStop(0, "#FFFFFF");
    orb.addColorStop(0.35, blipColor);
    orb.addColorStop(1, hexAlpha(blipColor, 0));
    ctx.fillStyle = orb;
    ctx.beginPath();
    ctx.arc(bx, by, 14, 0, Math.PI * 2);
    ctx.fill();
  });

  drawGlassPill(ctx, 139, 36, 188, 28, 14, "rgba(9,16,28,0.88)", hexAlpha(themePrimary, 0.68), true);
  ctx.fillStyle = activeCount ? "#FFD543" : themePrimary;
  ctx.beginPath();
  ctx.arc(156, 50, 4, 0, Math.PI * 2);
  ctx.fill();
  ctx.fillStyle = "#FFFFFF";
  ctx.font = `700 12px ${MONO_FONT}`;
  ctx.textAlign = "center";
  ctx.textBaseline = "middle";
  ctx.fillText(activeCount ? `RADAR  ${activeCount} NEARBY` : "RADAR  SCANNING", 240, 50);

  drawGlassPill(
    ctx,
    110,
    364,
    246,
    50,
    18,
    "rgba(9,16,28,0.88)",
    hexAlpha(featured ? featured.primaryColor : themePrimary, 0.65),
    true
  );
  if (featured) {
    ctx.fillStyle = "#FFFFFF";
    ctx.font = `700 13px ${MONO_FONT}`;
    ctx.fillText(`${featured.primaryLabel}  ${featured.matchPercent}%`, CENTER, 381);
    ctx.fillStyle = "#8DA6C5";
    ctx.font = `600 11px ${MONO_FONT}`;
    ctx.fillText(`${featured.nickname}  ${featured.rssi}dBm  #${sim.totalEncounters}`, CENTER, 400);
  } else {
    ctx.fillStyle = "#DCE3F2";
    ctx.font = `700 12px ${MONO_FONT}`;
    ctx.fillText(`${sim.armedTagCount} TAGS ARMED  LOG #${sim.totalEncounters}`, CENTER, 381);
    ctx.fillStyle = themeSecondary;
    ctx.font = `600 11px ${MONO_FONT}`;
    ctx.fillText("TAP TO EXIT SCOPE", CENTER, 400);
  }
}

export function drawNativeMenu(ctx, sim) {
  const accent = "#38D9FF";
  drawObsidianBackdrop(ctx, accent);

  ctx.strokeStyle = hexAlpha(accent, 0.34);
  ctx.lineWidth = 4;
  ctx.beginPath();
  ctx.arc(CENTER, CENTER, 228, 0, Math.PI * 2);
  ctx.stroke();

  ctx.strokeStyle = "rgba(26,41,59,0.72)";
  ctx.lineWidth = 1.2;
  ctx.beginPath();
  ctx.arc(CENTER, CENTER, 220, 0, Math.PI * 2);
  ctx.stroke();

  ctx.textAlign = "center";
  ctx.textBaseline = "middle";
  ctx.fillStyle = "#FFFFFF";
  ctx.font = `700 18px ${MONO_FONT}`;
  ctx.fillText(MENU_TITLES[sim.menuPage] || "BADGE MENU", CENTER, 38);

  ctx.fillStyle = "#B8C7D9";
  ctx.font = `600 14px ${MONO_FONT}`;
  ctx.fillText("88%  USB", CENTER, 65);

  ctx.fillStyle = "#8DA6C5";
  ctx.font = `600 11px ${MONO_FONT}`;
  const sub =
    sim.menuPage === "radar"
      ? `${sim.armedTagCount} tags  |  ${DEMO_PEERS.length} nearby`
      : `Picture ${sim.current + 1} / ${sim.photoCount}`;
  ctx.fillText(sub, CENTER, 87);

  const buttons = MENU_BUTTONS[sim.menuPage] || MENU_BUTTONS.main;
  for (const btn of buttons) {
    const enabled = sim.menuActionAllowed(btn.action);
    const highlighted = sim.buttonHighlighted(btn);
    const fill = highlighted ? "rgba(18,54,78,0.90)" : "rgba(12,20,34,0.84)";
    const border = highlighted ? accent : enabled ? "rgba(92,126,158,0.58)" : "rgba(42,60,82,0.45)";
    drawGlassPill(ctx, btn.x, btn.y, btn.width, btn.height, 14, fill, border, true);
    ctx.fillStyle = enabled ? "#FFFFFF" : "#6E7F91";
    ctx.font = `700 15px ${MONO_FONT}`;
    ctx.fillText(sim.buttonLabel(btn), btn.x + btn.width / 2, btn.y + btn.height / 2 + 1);
  }

  ctx.fillStyle = "#B8C7D9";
  if (sim.menuPage === "playback") {
    ctx.font = `600 11px ${MONO_FONT}`;
    ctx.fillText("INTERVAL", CENTER, 242);
    ctx.fillStyle = "#FFFFFF";
    ctx.font = `700 17px ${MONO_FONT}`;
    ctx.fillText(`${sim.slideshowInterval} sec`, CENTER, 287);
  } else if (sim.menuPage === "display") {
    ctx.font = `600 11px ${MONO_FONT}`;
    ctx.fillText("BRIGHTNESS", CENTER, 120);
    ctx.fillStyle = "#FFFFFF";
    ctx.font = `700 18px ${MONO_FONT}`;
    ctx.fillText(`${sim.brightness}`, CENTER, 172);
  } else if (sim.menuPage === "timeout") {
    ctx.font = `600 13px ${MONO_FONT}`;
    ctx.fillText("USB SCREEN", CENTER, 112);
    ctx.fillStyle = "#FFFFFF";
    ctx.font = `700 16px ${MONO_FONT}`;
    ctx.fillText(formatTimeout(sim.usbSleepSeconds), CENTER, 154);
    ctx.fillStyle = "#B8C7D9";
    ctx.font = `600 13px ${MONO_FONT}`;
    ctx.fillText("BATTERY OFF", CENTER, 212);
    ctx.fillStyle = "#FFFFFF";
    ctx.font = `700 16px ${MONO_FONT}`;
    ctx.fillText(formatTimeout(sim.batterySleepSeconds), CENTER, 254);
    ctx.fillStyle = "#8DA6C5";
    ctx.font = `600 10px ${MONO_FONT}`;
    ctx.fillText("PWR HOLD 2 SEC TO TURN ON", CENTER, 300);
  } else if (sim.menuPage === "animation") {
    ctx.font = `600 10px ${MONO_FONT}`;
    if (sim.motion === 3) {
      ctx.fillText("TILT 3D MODEL FOR GRAVITY POSE", CENTER, 231);
    }
    ctx.fillText("ROTATE SPEED (SECONDS / TURN)", CENTER, 252);
    ctx.fillStyle = "#FFFFFF";
    ctx.font = `700 16px ${MONO_FONT}`;
    ctx.fillText(`${sim.rotationPeriod} sec`, CENTER, 296);
    ctx.fillStyle = "#8DA6C5";
    ctx.font = `600 10px ${MONO_FONT}`;
    ctx.fillText(
      sim.motion === 3 ? "GRAVITY USES SENSOR, NOT SPEED" : "- FASTER / + SLOWER",
      CENTER,
      334
    );
    ctx.fillText("Motion never renews idle timeout", CENTER, 418);
  } else if (sim.menuPage === "radar") {
    ctx.fillStyle = "#8DA6C5";
    ctx.font = `600 10.5px ${MONO_FONT}`;
    ctx.fillText(
      `BLE ${sim.radarEnabled ? "ON" : "OFF"} | SFX ${sim.sfxEnabled ? sim.sfxVolume : 0} | #${sim.totalEncounters}`,
      CENTER,
      409
    );
  }
}

export function renderFirmwareFrame(ctx, sim, images, nowMs) {
  ctx.save();
  ctx.clearRect(0, 0, PANEL_SIZE, PANEL_SIZE);

  ctx.beginPath();
  ctx.arc(CENTER, CENTER, CENTER, 0, Math.PI * 2);
  ctx.clip();

  if (sim.poweredOff) {
    ctx.fillStyle = "#000000";
    ctx.fillRect(0, 0, PANEL_SIZE, PANEL_SIZE);
    ctx.restore();
    return;
  }

  if (sim.sleeping) {
    ctx.fillStyle = "#000000";
    ctx.fillRect(0, 0, PANEL_SIZE, PANEL_SIZE);
    if (sim.radarStandbyActive) {
      drawStandbyRim(ctx, nowMs, "#38D9FF", DEMO_PEERS.length);
    }
    ctx.restore();
    return;
  }

  if (sim.menuOpen) {
    drawNativeMenu(ctx, sim);
  } else if (sim.radarScopeOpen) {
    drawRadarScope(ctx, sim, nowMs);
  } else {
    drawPhotoBase(ctx, sim, images, nowMs);
    if (sim.alert) {
      drawEncounterOverlay(ctx, sim.alert, sim.radarAlertMode, nowMs);
    } else if (sim.radarEnabled) {
      drawStandbyRim(ctx, nowMs, "#38D9FF", 0);
    }
  }

  const lum = 0.25 + 0.75 * ((sim.brightness - 20) / 160);
  if (lum < 0.995) {
    ctx.fillStyle = `rgba(0,0,0,${(1 - lum).toFixed(3)})`;
    ctx.fillRect(0, 0, PANEL_SIZE, PANEL_SIZE);
  }

  if (sim.touchRipple) {
    const t = Math.min(1, (nowMs - sim.touchRipple.startedAt) / 360);
    ctx.strokeStyle = `rgba(255,255,255,${((1 - t) * 0.55).toFixed(3)})`;
    ctx.lineWidth = 2.5;
    ctx.beginPath();
    ctx.arc(sim.touchRipple.x, sim.touchRipple.y, 10 + t * 28, 0, Math.PI * 2);
    ctx.stroke();
  }

  ctx.restore();
}

// ── In-Place Cinema Stage Controller (binds directly to hero 3D badge on Beat 07!) ──
export function createInPlaceLiveController({
  THREE,
  camera,
  canvas,
  panelRoot,
  getMeshes,
  onPresetAngle,
  onExit,
  onNeedFrame,
}) {
  const chime = new SynthChimePlayer();
  const statusEl = panelRoot.querySelector("#live-status");
  const statEls = {
    view: panelRoot.querySelector("[data-live-stat='view']"),
    fx: panelRoot.querySelector("[data-live-stat='fx']"),
    radar: panelRoot.querySelector("[data-live-stat='radar']"),
    sfx: panelRoot.querySelector("[data-live-stat='sfx']"),
  };

  let interactionMode = "hybrid"; // "hybrid" (click screen/keys + drag orbit) | "swipe" (drag glass = swipe)
  const keyPressState = { power: 0, boot: 0 };
  const keyBasePos = new WeakMap();

  const raycaster = new THREE.Raycaster();
  const ndc = new THREE.Vector2();
  const tmpNormal = new THREE.Vector3();
  const tmpCamDir = new THREE.Vector3();

  const sim = new BadgeFirmwareSim({
    photoCount: 4,
    onChime: (tier) => chime.play(tier),
    onStateChange: () => {
      syncUI();
      if (onNeedFrame) onNeedFrame();
    },
  });

  const syncUI = () => {
    if (statusEl) statusEl.textContent = sim.lastEventText;
    if (statEls.view) {
      statEls.view.textContent = sim.poweredOff
        ? "PMIC 关机"
        : sim.sleeping
          ? sim.radarStandbyActive
            ? "80 MHz 待机"
            : "已熄屏"
          : sim.menuOpen
            ? `菜单·${MENU_TITLES[sim.menuPage]}`
            : sim.radarScopeOpen
              ? "雷达表盘"
              : sim.alert
                ? `相遇 Lv.${sim.alert.peer.tier}`
                : `图片 ${sim.current + 1}/${sim.photoCount}`;
    }
    if (statEls.fx) statEls.fx.textContent = `${TRANSITION_ZH[sim.transition]} · ${MOTION_ZH[sim.motion]}`;
    if (statEls.radar) statEls.radar.textContent = sim.radarEnabled ? ALERT_MODE_ZH[sim.radarAlertMode] : "已关闭";
    if (statEls.sfx) statEls.sfx.textContent = sim.sfxEnabled ? "钟声开启" : "默认静音";

    const sfxBtn = panelRoot.querySelector("[data-live-action='toggle-sfx']");
    if (sfxBtn) {
      sfxBtn.setAttribute("aria-pressed", String(sim.sfxEnabled));
      sfxBtn.classList.toggle("is-active", sim.sfxEnabled);
    }
    const gravBtn = panelRoot.querySelector("[data-live-action='gravity']");
    if (gravBtn) {
      gravBtn.setAttribute("aria-pressed", String(sim.motion === 3));
      gravBtn.classList.toggle("is-active", sim.motion === 3);
    }
    const wlBtn = panelRoot.querySelector("[data-live-action='whitelist']");
    if (wlBtn) {
      const amiya = sim.getPeerMemory(DEMO_PEERS[0].id);
      const kept = amiya.status === "whitelisted";
      wlBtn.setAttribute("aria-pressed", String(kept));
      wlBtn.classList.toggle("is-active", kept);
      wlBtn.textContent = kept
        ? "白名单 KEEP"
        : amiya.status === "muted"
          ? "已三振静音 · 加白名单"
          : `白名单 (${amiya.strikes}/3)`;
    }
  };

  const triggerKeyVisual = (which) => {
    keyPressState[which] = 1;
    if (onNeedFrame) onNeedFrame();
  };

  const raycastPointer = (clientX, clientY) => {
    const meshes = getMeshes();
    if (!meshes || !meshes.screen) return { kind: "body" };
    const rect = canvas.getBoundingClientRect();
    if (!rect.width || !rect.height) return { kind: "body" };
    ndc.x = ((clientX - rect.left) / rect.width) * 2 - 1;
    ndc.y = -((clientY - rect.top) / rect.height) * 2 + 1;
    raycaster.setFromCamera(ndc, camera);

    const targets = [meshes.powerKey, meshes.bootKey, meshes.screen].filter(Boolean);
    const hits = raycaster.intersectObjects(targets, false);
    if (!hits.length) return { kind: "body" };
    const top = hits[0];
    if (top.object === meshes.powerKey) return { kind: "power" };
    if (top.object === meshes.bootKey) return { kind: "boot" };
    if (top.object === meshes.screen && top.uv) {
      tmpNormal.set(0, 0, 1).transformDirection(meshes.screen.matrixWorld);
      tmpCamDir.copy(camera.position).normalize();
      if (tmpNormal.dot(tmpCamDir) > 0.25) {
        return {
          kind: "screen",
          x466: Math.max(0, Math.min(PANEL_SIZE - 1, top.uv.x * PANEL_SIZE)),
          y466: Math.max(0, Math.min(PANEL_SIZE - 1, top.uv.y * PANEL_SIZE)),
        };
      }
    }
    return { kind: "body" };
  };

  const animateKeys = (dt) => {
    const meshes = getMeshes();
    if (!meshes) return;
    for (const [which, mesh, dirX, dirY] of [
      ["power", meshes.powerKey, -0.00075, -0.00068],
      ["boot", meshes.bootKey, -0.00075, 0.00062],
    ]) {
      if (!mesh) continue;
      if (!keyBasePos.has(mesh)) keyBasePos.set(mesh, mesh.position.clone());
      const base = keyBasePos.get(mesh);
      if (keyPressState[which] > 0) {
        keyPressState[which] = Math.max(0, keyPressState[which] - dt * 5.2);
        const push = Math.sin(keyPressState[which] * Math.PI);
        mesh.position.set(base.x + dirX * push, base.y + dirY * push, base.z);
      } else {
        mesh.position.copy(base);
      }
    }
  };

  // Wire panel buttons
  panelRoot.querySelectorAll("[data-live-mode]").forEach((btn) => {
    btn.addEventListener("click", () => {
      interactionMode = btn.dataset.liveMode;
      panelRoot.querySelectorAll("[data-live-mode]").forEach((b) => {
        const active = b === btn;
        b.classList.toggle("is-active", active);
        b.setAttribute("aria-pressed", String(active));
      });
      if (statusEl) {
        statusEl.textContent =
          interactionMode === "swipe"
            ? "屏面滑屏模式：在玻璃屏上左/右/上/下滑操作固件，拖外框 360° 翻转"
            : "默认模式：点击圆屏与物理侧键操作固件，按住拖动 360° 翻转机身";
      }
    });
  });

  panelRoot.querySelectorAll("[data-live-view]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const preset = btn.dataset.liveView;
      if (!onPresetAngle) return;
      if (preset === "front") onPresetAngle(0, 0, "已回正正面视角");
      else if (preset === "keys") onPresetAngle(-0.72, 0.08, "侧键视角：可直接点击右上 POWER 与右下 BOOT 键");
      else if (preset === "ports") onPresetAngle(0.92, 0.22, "声学孔视角：查看 4 处 ES8311 声学孔与磨砂 USB 塞");
      else if (preset === "back") onPresetAngle(Math.PI, 0.06, "背面机身视角：查看 CNC 铝合金后盖与接缝");
    });
  });

  panelRoot.querySelectorAll("[data-live-action]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const act = btn.dataset.liveAction;
      const nowMs = performance.now();
      if (act === "exit") {
        if (onExit) onExit();
      } else if (act === "boot") {
        triggerKeyVisual("boot");
        sim.pressBootKey(nowMs);
      } else if (act === "power") {
        triggerKeyVisual("power");
        sim.pressPowerKey(nowMs);
      } else if (act === "prev") {
        if (sim.menuOpen) sim.closeMenu();
        sim.previousPhoto(nowMs);
      } else if (act === "next") {
        if (sim.menuOpen) sim.closeMenu();
        sim.nextPhoto(nowMs);
      } else if (act === "encounter") {
        sim.triggerEncounter(nowMs, null, { ignoreMute: true });
      } else if (act === "strike-test") {
        sim.triggerEncounter(nowMs, 0, { ignoreMute: false });
      } else if (act === "whitelist") {
        sim.togglePeerWhitelist(DEMO_PEERS[0].id);
      } else if (act === "scope") {
        if (sim.radarScopeOpen) {
          sim.radarScopeOpen = false;
          sim.emitChange("退出实时雷达表盘");
        } else {
          sim.openRadarScope();
        }
      } else if (act === "toggle-sfx") {
        sim.sfxEnabled = !sim.sfxEnabled;
        if (sim.sfxEnabled) chime.play(1);
        sim.emitChange(`ES8311 合成钟声已${sim.sfxEnabled ? "开启" : "关闭（默认静音）"}`);
      } else if (act === "gravity") {
        sim.wake(nowMs);
        sim.menuOpen = false;
        sim.radarScopeOpen = false;
        sim.motion = sim.motion === 3 ? 2 : 3;
        sim.emitChange(
          sim.motion === 3
            ? "已开启 IMU 重力跟随：现在拖动倾斜 3D 徽章，观察画面自动保持水平！"
            : "已恢复 24 秒/圈缓慢旋转"
        );
      }
    });
  });

  // 466x466 offscreen panel canvas rendered cleanly onto hero's 512x512 screenCanvas
  const panelCanvas = document.createElement("canvas");
  panelCanvas.width = PANEL_SIZE;
  panelCanvas.height = PANEL_SIZE;
  const panelCtx = panelCanvas.getContext("2d");

  syncUI();

  return {
    sim,
    getInteractionMode: () => interactionMode,
    raycastPointer,
    triggerKeyVisual,
    syncUI,
    update(nowMs, dt, rigYaw, rigPitch) {
      animateKeys(dt);
      const syntheticTilt = Math.atan2(Math.sin(rigYaw) * 0.85, Math.cos(rigPitch));
      sim.setGravityAngle(-syntheticTilt * 0.9);
      sim.step(nowMs, dt);
    },
    drawTo512(ctx512, images, nowMs) {
      renderFirmwareFrame(panelCtx, sim, images, nowMs);
      ctx512.globalAlpha = 1;
      ctx512.clearRect(0, 0, 512, 512);
      ctx512.drawImage(panelCanvas, 0, 0, 512, 512);
    },
    resetKeys() {
      keyPressState.power = 0;
      keyPressState.boot = 0;
      animateKeys(1);
    },
  };
}
