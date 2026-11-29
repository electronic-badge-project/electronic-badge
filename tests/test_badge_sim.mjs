import test from "node:test";
import assert from "node:assert/strict";
import {
  BadgeFirmwareSim,
  DEMO_PEERS,
  MENU_BUTTONS,
  hitTestMenu,
  easeUnit,
  fadeBrightness,
  formatTimeout,
} from "../docs/assets/badge_sim.mjs";

test("easeUnit and fadeBrightness match firmware curves", () => {
  assert.equal(easeUnit(0), 0);
  assert.ok(Math.abs(easeUnit(0.5) - 0.5) < 0.01);
  assert.equal(easeUnit(1), 1);

  assert.equal(fadeBrightness(0), 1);
  assert.ok(fadeBrightness(130 / 300) < 0.01);
  assert.equal(fadeBrightness(1), 1);
});

test("picture tap, swipe navigation, and 6-item history", () => {
  const sim = new BadgeFirmwareSim({ photoCount: 4 });
  assert.equal(sim.current, 0);

  // Tap screen in picture mode advances photo with default fade transition
  assert.equal(sim.handleTap(233, 233, 1000), "next_photo");
  assert.equal(sim.current, 1);
  assert.equal(sim.transitionAnim?.mode, "fade");

  // Swipe left advances again
  assert.equal(sim.handleSwipe("left", 300, 233, 1500), "next_photo");
  assert.equal(sim.current, 2);

  // Swipe right pops history back to 1
  assert.equal(sim.handleSwipe("right", 120, 233, 2000), "prev_photo");
  assert.equal(sim.current, 1);
});

test("6-page native menu hit-testing matches src/native_menu.h geometry", () => {
  const sim = new BadgeFirmwareSim({ photoCount: 4 });
  assert.equal(sim.menuOpen, false);

  // Swipe up opens main BADGE MENU
  assert.equal(sim.handleSwipe("up", 233, 380, 100), "open_menu");
  assert.equal(sim.menuOpen, true);
  assert.equal(sim.menuPage, "main");

  // Tap DISPLAY button (x: 93..373, y: 156..198)
  assert.equal(sim.handleTap(200, 175, 200), "menu:display");
  assert.equal(sim.menuPage, "display");

  // Tap ANIMATION button (x: 93..373, y: 228..274)
  assert.equal(sim.handleTap(200, 250, 300), "menu:animation");
  assert.equal(sim.menuPage, "animation");

  // Default motion is 2 (rotate), so rotation_faster is allowed
  assert.equal(sim.rotationPeriod, 24);
  assert.equal(sim.handleTap(120, 290, 400), "menu:rotation_faster");
  assert.equal(sim.rotationPeriod, 18);

  // Switch motion to 3 (gravity) -> rotation_faster must now be disabled
  assert.equal(sim.handleTap(200, 195, 500), "menu:motion_next");
  assert.equal(sim.motion, 3);
  assert.equal(sim.menuActionAllowed("rotation_faster"), false);

  // Left-edge swipe right (not starting on button) goes back: animation -> display -> main
  assert.equal(sim.handleSwipe("right", 30, 233, 600), "menu_back");
  assert.equal(sim.menuPage, "display");
  assert.equal(sim.handleSwipe("right", 30, 233, 700), "menu_back");
  assert.equal(sim.menuPage, "main");

  // Down swipe closes menu completely
  assert.equal(sim.handleSwipe("down", 233, 120, 800), "menu_close");
  assert.equal(sim.menuOpen, false);
});

test("radar menu, live scope, default muted SFX, three-strikes-out and whitelist", () => {
  const chimes = [];
  const sim = new BadgeFirmwareSim({
    photoCount: 4,
    onChime: (tier) => chimes.push(tier),
  });

  // Firmware default: SFX muted
  assert.equal(sim.sfxEnabled, false);

  // Open menu via physical BOOT key -> enter RADAR page
  assert.equal(sim.pressBootKey(100), "open_menu");
  assert.equal(sim.handleTap(200, 225, 200), "menu:radar");
  assert.equal(sim.menuPage, "radar");

  // Open LIVE SCOPE (x: 93..373, y: 152..194), tap exits
  assert.equal(sim.handleTap(200, 170, 300), "menu:radar_scope");
  assert.equal(sim.radarScopeOpen, true);
  assert.equal(sim.handleTap(233, 233, 400), "exit_scope");
  assert.equal(sim.radarScopeOpen, false);

  // Three-strikes-out on peer 0 (Dr.Amiya): 1/3 -> 2/3 -> 3/3 AUTO MUTE -> 4th blocked
  const r1 = sim.triggerEncounter(1000, 0);
  assert.equal(r1.fired, true);
  assert.equal(r1.strikeCount, 1);
  assert.equal(r1.autoMutedNow, false);
  assert.equal(chimes.length, 0); // still muted

  const r2 = sim.triggerEncounter(6000, 0);
  assert.equal(r2.fired, true);
  assert.equal(r2.strikeCount, 2);

  const r3 = sim.triggerEncounter(11000, 0);
  assert.equal(r3.fired, true);
  assert.equal(r3.strikeCount, 3);
  assert.equal(r3.autoMutedNow, true);
  assert.equal(r3.peerStatus, "muted");

  const r4 = sim.triggerEncounter(16000, 0);
  assert.equal(r4.fired, false);
  assert.equal(r4.reason, "muted");

  // Whitelist restores notifications permanently & enable SFX triggers chime
  assert.equal(sim.togglePeerWhitelist(DEMO_PEERS[0].id), "whitelisted");
  sim.sfxEnabled = true;
  const r5 = sim.triggerEncounter(20000, 0);
  assert.equal(r5.fired, true);
  assert.equal(r5.peerStatus, "whitelisted");
  assert.deepEqual(chimes, [DEMO_PEERS[0].tier]);
});

test("80 MHz radar standby sleep wakes on encounter and returns to sleep; POWER OFF blocks tap", () => {
  const sim = new BadgeFirmwareSim({ photoCount: 4 });
  assert.equal(sim.radarStandbyEnabled, true);

  // Press POWER enters 80 MHz standby sleep
  assert.equal(sim.pressPowerKey(100), "sleep");
  assert.equal(sim.sleeping, true);
  assert.equal(sim.radarStandbyActive, true);

  // Encounter wakes display temporarily, then step() returns to standby after duration
  const res = sim.triggerEncounter(500, 2);
  assert.equal(res.fired, true);
  assert.equal(sim.sleeping, false);
  sim.step(6000, 0.016);
  assert.equal(sim.alert, null);
  assert.equal(sim.sleeping, true);

  // PMIC POWER OFF blocks screen tap until POWER side key cold-wakes
  sim.powerOff();
  assert.equal(sim.poweredOff, true);
  assert.equal(sim.handleTap(233, 233, 6200), "powered_off");
  assert.equal(sim.poweredOff, true);
  assert.equal(sim.pressPowerKey(6300), "wake");
  assert.equal(sim.poweredOff, false);
  assert.equal(sim.sleeping, false);
});

test("transitions preserve continuous rotation and gravity angles without vertical snap", () => {
  const sim = new BadgeFirmwareSim({ photoCount: 4 });
  assert.equal(sim.motion, 2); // clockwise rotation
  assert.equal(sim.rotationPeriod, 24);

  // Advance 6 seconds -> exact quarter turn (PI/2)
  sim.step(6000, 6);
  const poseBeforeSwitch = sim.currentPose();
  assert.ok(Math.abs(poseBeforeSwitch.angleRad - Math.PI / 2) < 1e-6);

  // Switching photo mid-rotation must snapshot non-zero outgoing pose (never 0°)
  sim.switchPhoto(1, 6000);
  assert.ok(sim.transitionAnim);
  assert.ok(Math.abs(sim.transitionAnim.fromPose.angleRad - Math.PI / 2) < 1e-6);

  // Changing rotation speed mid-rotation must preserve exact phase without jumping
  const phaseBeforeSpeedChange = sim.rotationPhase;
  sim.rotationPeriod = 8;
  assert.equal(sim.rotationPhase, phaseBeforeSpeedChange);

  // Gravity mode also preserves exact live gravityAngle across transitions
  sim.motion = 3;
  sim.transition = 2; // slide
  sim.setGravityAngle(0.75);
  sim.switchPhoto(2, 7000);
  assert.equal(sim.transitionAnim.mode, "slide");
  assert.ok(Math.abs(sim.transitionAnim.fromPose.angleRad - 0.75) < 1e-6);
});

test("all 6 menu pages define valid buttons inside 466x466 panel", () => {
  for (const [page, buttons] of Object.entries(MENU_BUTTONS)) {
    assert.ok(buttons.length >= 5, `${page} has buttons`);
    for (const b of buttons) {
      assert.equal(hitTestMenu(page, b.x + 1, b.y + 1), b);
      assert.ok(b.x >= 0 && b.y >= 0 && b.x + b.width <= 466 && b.y + b.height <= 466);
    }
  }
  assert.equal(formatTimeout(0), "OFF");
  assert.equal(formatTimeout(15), "15 sec");
  assert.equal(formatTimeout(300), "5 min");
  assert.equal(formatTimeout(3600), "1 hr");
});
