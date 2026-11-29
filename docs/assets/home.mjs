import * as THREE from "three";
import { GLTFLoader } from "three/addons/loaders/GLTFLoader.js";
import { RoomEnvironment } from "three/addons/environments/RoomEnvironment.js";

const reduced = matchMedia("(prefers-reduced-motion: reduce)");
const shortViewport = matchMedia("(max-height: 520px)");

setupNav();
setupScrollFrost();
setupRevealFallback();
setupStage();
setupStudioDemo();

function clamp01(value) {
  return Math.max(0, Math.min(1, value));
}

function mapRange(value, inA, inB, outA, outB) {
  const t = clamp01((value - inA) / (inB - inA));
  return outA + t * (outB - outA);
}

function setupNav() {
  const header = document.querySelector(".site-header");
  const inner = header.querySelector(".header-inner");
  const menu = document.getElementById("site-menu");
  let lastWidth = 0;

  const sync = () => {
    const wasOpen = menu.matches(":popover-open");
    header.classList.add("is-measuring");
    header.classList.add("is-wide");
    const fits = inner.scrollWidth <= inner.clientWidth + 1;
    header.classList.toggle("is-wide", fits);
    if (fits) {
      menu.removeAttribute("popover");
    } else if (!menu.hasAttribute("popover")) {
      menu.setAttribute("popover", "auto");
      if (wasOpen) menu.showPopover();
    }
    requestAnimationFrame(() => header.classList.remove("is-measuring"));
    document.documentElement.style.setProperty("--header-block", `${header.offsetHeight}px`);
  };

  const observer = new ResizeObserver(() => {
    const width = header.clientWidth;
    if (header.classList.contains("is-wide") || width > lastWidth) sync();
    lastWidth = width;
  });
  observer.observe(header);
  observer.observe(menu);
  sync();

  menu.addEventListener("click", (event) => {
    if (event.target.closest("a") && menu.hasAttribute("popover")) menu.hidePopover();
  });
}

function setupScrollFrost() {
  if (CSS.supports("container-type", "scroll-state")) return;
  const sentinel = document.querySelector(".scroll-sentinel");
  if (!sentinel) return;
  const observer = new IntersectionObserver((entries) => {
    for (const entry of entries) {
      document.documentElement.classList.toggle("is-scrolled", !entry.isIntersecting);
    }
  });
  observer.observe(sentinel);
}

function setupRevealFallback() {
  const nativeViewTimeline = CSS.supports("(animation-timeline: view()) and (animation-range: entry)");
  if (nativeViewTimeline || reduced.matches) return;

  const items = [...document.querySelectorAll(".reveal")];
  if (!items.length) return;

  document.documentElement.classList.add("has-reveal-js");
  const observer = new IntersectionObserver(
    (entries) => {
      let batch = 0;
      for (const entry of entries) {
        if (!entry.isIntersecting) continue;
        const delay = Math.min(batch * 40, 160);
        entry.target.style.transitionDelay = `${delay}ms`;
        entry.target.classList.add("is-visible");
        observer.unobserve(entry.target);
        batch += 1;
      }
    },
    { threshold: 0.12, rootMargin: "0px 0px -36px 0px" }
  );

  for (const el of items) observer.observe(el);
}

function wrapAnglePi(rad) {
  const twoPi = Math.PI * 2;
  return ((((rad + Math.PI) % twoPi) + twoPi) % twoPi) - Math.PI;
}

function setupStage() {
  const film = document.getElementById("film");
  const stage = document.querySelector(".stage");
  const canvas = document.getElementById("badge-stage");
  const status = document.getElementById("stage-status");
  const dragHint = document.getElementById("stage-drag-hint");
  const motionToggle = document.getElementById("stage-motion-toggle");
  const capLive = document.getElementById("cap-live");
  const liveIntro = document.getElementById("live-intro");
  const liveConsole = document.getElementById("live-console");
  const liveEnterBtn = document.getElementById("live-enter-btn");
  const cinemaDock = document.querySelector(".cinema-dock");
  const view = canvas.parentElement;
  const frame = stage.querySelector(".stage-frame");
  const glow = frame.querySelector(".stage-glow");
  const capCards = [...document.querySelectorAll(".cap-card")];
  const radarWord = document.getElementById("radar-game");
  const radarLine = document.querySelector(".radar-underline");
  let lineStretch;
  const radarGames = [
    ["原神", "#ffe7a1"], ["明日方舟", "#9cdeff"],
    ["鸣潮", "#5489ff"], ["终末地", "#ffe43b"],
    ["异环", "#ef9dff"], ["FGO", "#ffbe82"],
    ["绝区零", "#c5f244"], ["崩铁", "#bbaaff"],
  ];
  const radarPeriod = 3;
  const radarIntroDuration = 1.1;
  // Drive the word and its exit from the stage clock so pausing freezes both.
  const radarBounce = radarWord.animate([
    { offset: 0, opacity: 0, transform: "translateY(.24em) scale(.94, .88)", easing: "ease-out" },
    { offset: .08, opacity: 1, transform: "translateY(-.09em) scale(.98, 1.07)", easing: "ease-in-out" },
    { offset: .14, transform: "translateY(.025em) scale(1.025, .97)", easing: "ease-out" },
    { offset: .2, transform: "none" },
    { offset: .94, opacity: 1, transform: "none", easing: "ease-in" },
    { offset: 1, opacity: 0, transform: "translateY(.08em) scale(.96, .90)" },
  ], radarPeriod * 1000);
  radarBounce.pause();
  let radarElapsed = 0;
  let radarIndex = 0;
  const chapterPills = [...document.querySelectorAll(".chapter-pill")];
  const pointerQuery = matchMedia("(pointer: fine) and (prefers-reduced-motion: no-preference)");

  const BEAT_TARGETS = [0.17, 0.30, 0.43, 0.56, 0.69, 0.81, 0.94];
  const BEAT_IDS = ["place", "fade", "slide", "ripple", "spin", "radar-beat", "try-live"];
  const DEFAULT_DRAG_HINT = "拖动徽章看看背面，往下滚动继续看演示";

  // Declare all mutable state up front (no TDZ hazards from synchronous image-load callbacks)
  let clock = 0;
  let placeTurnRad = 0; // Smooth hero rotation angle (decays shortest-arc to 0 on scroll; zero snap)
  let userPaused = false;
  let last = performance.now();
  let lastHeroOut = -1;
  let lastCinemaIn = -1;
  let lastCinemaProg = -1;

  let filmStart = 0;
  let filmSpan = 1;
  let targetProgress = 0;
  let lastScrollTarget = 0;
  let manualOverride = null;
  let shown = 0;
  let activeBeat = 0;

  // In-place Beat 07 Live Firmware Simulator state (lazy-loaded on demand)
  let liveActive = false;
  let liveLoading = false;
  let liveCtrl = null;
  let screenMesh = null;
  let powerKeyMesh = null;
  let bootKeyMesh = null;
  let presetTarget = null; // { yaw, pitch } smooth angle animation in live mode

  // Hover tilt & dynamic cursor studio lighting state
  let tiltX = 0;
  let tiltY = 0;
  let targetTiltX = 0;
  let targetTiltY = 0;
  let hoverActive = false;
  let lastClientX = -9999;
  let lastClientY = -9999;
  let ptrNx = 0;
  let ptrNy = 0;
  let lightX = 0;
  let lightY = 0;
  let lightIntensity = 0;

  // Anytime 360° free drag + inertia + seamless shortest-arc return on scroll
  let userYaw = 0;
  let userPitch = 0;
  let velYaw = 0;
  let velPitch = 0;
  let isDragging = false;
  let dragPointerId = null;
  let dragMode = null; // "pending" | "orbit" | "scroll" | "live_pending" | "live_swipe"
  let liveDownHit = null;
  let startPtrX = 0;
  let startPtrY = 0;
  let lastPtrX = 0;
  let lastPtrY = 0;
  let returningToScroll = false;

  let filmVisible = true;
  let rafId = 0;
  let modelLoaded = false;

  const isPlaying = () => !reduced.matches && !userPaused;
  const cinemaAllowed = () => !reduced.matches && !shortViewport.matches;

  const syncLiveInert = () => {
    if (!capLive) return;
    if (!cinemaAllowed()) {
      capLive.inert = false;
      return;
    }
    capLive.inert = activeBeat !== 6;
  };

  const exitLiveMode = (keepAngle = false) => {
    if (!liveActive) return;
    liveActive = false;
    presetTarget = null;
    document.documentElement.classList.remove("is-live-sim");
    if (capLive) capLive.classList.remove("is-live-open");
    if (liveIntro) liveIntro.inert = false;
    if (liveConsole) liveConsole.inert = true;
    if (cinemaDock) cinemaDock.inert = false;
    if (liveCtrl) liveCtrl.resetKeys();
    frame.dataset.cursor = "grab";
    if (dragHint) {
      dragHint.textContent = DEFAULT_DRAG_HINT;
      dragHint.classList.remove("is-faded");
    }
    if (!keepAngle) beginSmoothReturn();
    ensureLoop();
  };

  const enterLiveMode = async () => {
    if (liveActive || liveLoading || !capLive || !liveIntro || !liveConsole) return;
    liveLoading = true;
    const origText = liveEnterBtn ? liveEnterBtn.textContent : "";
    if (liveEnterBtn) {
      liveEnterBtn.disabled = true;
      liveEnterBtn.textContent = "正在载入实机固件引擎…";
    }
    try {
      if (!liveCtrl) {
        const { createInPlaceLiveController } = await import("./badge_sim.mjs");
        liveCtrl = createInPlaceLiveController({
          THREE,
          camera,
          canvas,
          panelRoot: liveConsole,
          getMeshes: () => ({ screen: screenMesh, powerKey: powerKeyMesh, bootKey: bootKeyMesh }),
          onPresetAngle: (yaw, pitch, note) => {
            returningToScroll = false;
            velYaw = 0;
            velPitch = 0;
            presetTarget = { yaw, pitch };
            const st = document.getElementById("live-status");
            if (st && note) st.textContent = note;
            ensureLoop();
          },
          onExit: () => exitLiveMode(false),
          onNeedFrame: () => ensureLoop(),
        });
        window.__badgeSim = liveCtrl;
      }

      // Keep the 3D model completely fixed in its current position/pose; smoothly pop open the console window.
      liveActive = true;
      presetTarget = null;
      returningToScroll = false;
      velYaw = 0;
      velPitch = 0;
      document.documentElement.classList.add("is-live-sim");
      capLive.classList.add("is-live-open");
      liveIntro.inert = true;
      liveConsole.inert = false;
      if (cinemaDock) cinemaDock.inert = true;
      liveCtrl.syncUI();
      if (dragHint) {
        dragHint.textContent = "点击圆屏与物理侧键操作固件 · 按住拖动可 360° 翻转机身";
        dragHint.classList.remove("is-faded");
      }
      requestAnimationFrame(() => {
        const firstControl = liveConsole.querySelector(".live-seg-btn");
        if (firstControl && liveActive) firstControl.focus({ preventScroll: true });
      });
      ensureLoop();
    } catch (err) {
      const hint = capLive.querySelector(".live-enter-hint");
      if (hint) hint.textContent = `加载失败（${err?.message || "请重试"}）`;
    } finally {
      liveLoading = false;
      if (liveEnterBtn) {
        liveEnterBtn.disabled = false;
        liveEnterBtn.textContent = origText;
      }
    }
  };

  if (liveEnterBtn) {
    liveEnterBtn.addEventListener("click", () => {
      enterLiveMode();
    });
  }

  const syncMotionButton = () => {
    if (!motionToggle) return;
    if (reduced.matches) {
      motionToggle.hidden = true;
      return;
    }
    motionToggle.hidden = false;
    motionToggle.textContent = userPaused ? "继续演示动画" : "暂停演示动画";
    view.style.animationPlayState = userPaused ? "paused" : "running";
  };
  if (motionToggle) {
    motionToggle.addEventListener("click", () => {
      userPaused = !userPaused;
      syncMotionButton();
      ensureLoop();
    });
  }
  syncMotionButton();
  reduced.addEventListener("change", syncMotionButton);

  const beginSmoothReturn = () => {
    if (isDragging) return;
    if (
      Math.abs(userYaw) > 0.001 ||
      Math.abs(userPitch) > 0.001 ||
      Math.abs(velYaw) > 0.001 ||
      Math.abs(velPitch) > 0.001
    ) {
      userYaw = wrapAnglePi(userYaw);
      velYaw *= 0.2;
      velPitch *= 0.2;
      returningToScroll = true;
      ensureLoop();
    }
  };

  const measureFilm = () => {
    filmStart = film.offsetTop;
    filmSpan = Math.max(1, film.offsetHeight - window.innerHeight);
    if (manualOverride === null) {
      targetProgress = clamp01((window.scrollY - filmStart) / filmSpan);
      lastScrollTarget = targetProgress;
    }
  };

  const syncCinemaMode = () => {
    const enabled = cinemaAllowed();
    document.documentElement.classList.toggle("is-cinema-ready", enabled);
    if (!enabled) {
      document.documentElement.classList.remove("is-dark-beat", "is-hero-hidden");
      film.style.removeProperty("--cinema-in");
      film.style.removeProperty("--hero-out");
      film.style.removeProperty("--cinema-progress");
      shown = 0;
      targetProgress = 0;
      lastScrollTarget = 0;
    } else {
      measureFilm();
    }
    syncLiveInert();
    ensureLoop();
  };

  const scrollToBeat = (beatIndex) => {
    const idx = Math.max(0, Math.min(BEAT_TARGETS.length - 1, beatIndex));
    if (idx !== 6 && liveActive) exitLiveMode(true);
    beginSmoothReturn();
    if (!cinemaAllowed()) {
      if (idx === 6) {
        window.scrollTo({ top: 0, behavior: reduced.matches ? "auto" : "smooth" });
        enterLiveMode();
        return;
      }
      const targetEl = document.getElementById(BEAT_IDS[idx]);
      if (targetEl) targetEl.scrollIntoView({ behavior: reduced.matches ? "auto" : "smooth" });
      return;
    }
    measureFilm();
    const top = filmStart + filmSpan * BEAT_TARGETS[idx];
    window.scrollTo({ top, behavior: "smooth" });
  };

  chapterPills.forEach((btn) => {
    btn.addEventListener("click", () => {
      scrollToBeat(Number(btn.dataset.beat));
    });
  });

  document.addEventListener("click", (event) => {
    const anchor = event.target.closest('a[href^="#"]');
    if (!anchor || !cinemaAllowed()) return;
    const id = anchor.getAttribute("href").slice(1);
    const beatIndex = BEAT_IDS.indexOf(id);
    if (beatIndex === -1) return;
    event.preventDefault();
    scrollToBeat(beatIndex);
  });

  const syncHoverFromCursor = () => {
    if (isDragging || !hoverActive) return;
    const rect = frame.getBoundingClientRect();
    const inside =
      lastClientX >= rect.left &&
      lastClientX <= rect.right &&
      lastClientY >= rect.top &&
      lastClientY <= rect.bottom;
    if (!inside) {
      hoverActive = false;
      targetTiltX = 0;
      targetTiltY = 0;
    }
  };

  window.addEventListener(
    "scroll",
    () => {
      syncHoverFromCursor();
      if (manualOverride !== null) return;
      const nextProgress = clamp01((window.scrollY - filmStart) / filmSpan);
      if (Math.abs(nextProgress - lastScrollTarget) > 0.0004) {
        if (liveActive && cinemaAllowed()) {
          if (nextProgress < 0.82) exitLiveMode(false);
        } else {
          beginSmoothReturn();
        }
        lastScrollTarget = nextProgress;
      }
      targetProgress = nextProgress;
      if (filmVisible) ensureLoop();
    },
    { passive: true }
  );

  window.addEventListener("blur", () => {
    if (!isDragging) {
      hoverActive = false;
      targetTiltX = 0;
      targetTiltY = 0;
    }
  });

  window.addEventListener("resize", measureFilm, { passive: true });
  reduced.addEventListener("change", syncCinemaMode);
  shortViewport.addEventListener("change", syncCinemaMode);

  const updatePointerCoords = (event) => {
    lastClientX = event.clientX;
    lastClientY = event.clientY;
    const rect = frame.getBoundingClientRect();
    const w = Math.max(rect.width, 1);
    const h = Math.max(rect.height, 1);
    ptrNx = Math.max(-1.2, Math.min(1.2, ((event.clientX - rect.left) / w) * 2 - 1));
    ptrNy = Math.max(-1.2, Math.min(1.2, ((event.clientY - rect.top) / h) * 2 - 1));
    if (pointerQuery.matches && !isDragging) {
      targetTiltY = ptrNx * 0.1;
      targetTiltX = -ptrNy * 0.07;
    }
  };

  frame.addEventListener("pointerdown", (event) => {
    if (event.pointerType === "mouse" && event.button !== 0 && event.button !== 2) return;
    returningToScroll = false;
    presetTarget = null;
    velYaw = 0;
    velPitch = 0;
    dragPointerId = event.pointerId;
    startPtrX = event.clientX;
    startPtrY = event.clientY;
    lastPtrX = event.clientX;
    lastPtrY = event.clientY;
    hoverActive = true;
    updatePointerCoords(event);

    if (liveActive && liveCtrl) {
      liveDownHit = liveCtrl.raycastPointer(event.clientX, event.clientY);
      const forceOrbit = event.button === 2 || !liveDownHit || liveDownHit.kind === "body";
      if (forceOrbit) {
        dragMode = "orbit";
        isDragging = true;
        targetTiltX = 0;
        targetTiltY = 0;
        frame.classList.add("is-dragging");
      } else if (
        liveDownHit.kind === "screen" &&
        (liveCtrl.getInteractionMode() === "swipe" || event.shiftKey)
      ) {
        dragMode = "live_swipe";
      } else {
        dragMode = "live_pending";
      }
      try { frame.setPointerCapture(event.pointerId); } catch (_) {}
      ensureLoop();
      return;
    }

    if (event.pointerType === "mouse" && event.button !== 0) return;

    if (event.pointerType === "touch") {
      dragMode = "pending";
    } else if (activeBeat === 6 && cinemaAllowed()) {
      // On Beat 07 preview: short click enters live mode, drag >= 7px orbits 360°!
      dragMode = "beat7_click_or_orbit";
      try { frame.setPointerCapture(event.pointerId); } catch (_) {}
    } else {
      dragMode = "orbit";
      isDragging = true;
      targetTiltX = 0;
      targetTiltY = 0;
      frame.classList.add("is-dragging");
      try { frame.setPointerCapture(event.pointerId); } catch (_) {}
      if (dragHint) dragHint.classList.add("is-faded");
    }
    ensureLoop();
  });

  frame.addEventListener("pointermove", (event) => {
    if (event.pointerType === "mouse" || event.pointerType === "pen") {
      hoverActive = true;
      updatePointerCoords(event);
      if (liveActive && liveCtrl && dragPointerId === null) {
        const hit = liveCtrl.raycastPointer(event.clientX, event.clientY);
        if (hit.kind === "power") {
          frame.dataset.cursor = "pointer";
          if (dragHint) dragHint.textContent = "点击物理侧键 · POWER（熄屏 / 唤醒）";
        } else if (hit.kind === "boot") {
          frame.dataset.cursor = "pointer";
          if (dragHint) dragHint.textContent = "点击物理侧键 · BOOT（开 / 关 6 页内置菜单）";
        } else if (hit.kind === "screen") {
          const swipeMode = liveCtrl.getInteractionMode() === "swipe";
          frame.dataset.cursor = swipeMode ? "touch" : "pointer";
          if (dragHint) {
            dragHint.textContent = swipeMode
              ? "屏面滑动手势：左/右切图 · 上滑开菜单 · 下滑关菜单 · 拖外框旋转"
              : "轻点屏面操作固件 UI · 按住拖动可 360° 翻转机身";
          }
        } else {
          frame.dataset.cursor = "grab";
          if (dragHint) dragHint.textContent = "按住徽章拖动，看看侧面和背面";
        }
      }
      ensureLoop();
    }

    if (dragPointerId !== event.pointerId) return;

    const totalDx = event.clientX - startPtrX;
    const totalDy = event.clientY - startPtrY;
    const moved = Math.hypot(totalDx, totalDy);

    if (dragMode === "live_pending" || dragMode === "beat7_click_or_orbit") {
      if (moved < 8) return;
      dragMode = "orbit";
      isDragging = true;
      targetTiltX = 0;
      targetTiltY = 0;
      frame.classList.add("is-dragging");
      lastPtrX = event.clientX;
      lastPtrY = event.clientY;
    }

    if (dragMode === "pending") {
      if (moved < 7) return;
      if (Math.abs(totalDx) >= Math.abs(totalDy) * 0.85) {
        dragMode = "orbit";
        isDragging = true;
        targetTiltX = 0;
        targetTiltY = 0;
        frame.classList.add("is-dragging");
        try { frame.setPointerCapture(event.pointerId); } catch (_) {}
        if (dragHint) dragHint.classList.add("is-faded");
        lastPtrX = event.clientX;
        lastPtrY = event.clientY;
      } else {
        dragMode = "scroll";
        return;
      }
    }

    if (dragMode !== "orbit") return;

    const dx = event.clientX - lastPtrX;
    const dy = event.clientY - lastPtrY;
    lastPtrX = event.clientX;
    lastPtrY = event.clientY;

    const size = Math.max(frame.clientWidth, 180);
    const dYaw = (dx / size) * Math.PI * 1.65;
    const dPitch = (dy / size) * Math.PI * 1.25;

    userYaw += dYaw;
    userPitch = Math.max(-1.42, Math.min(1.42, userPitch + dPitch));
    velYaw = Math.max(-0.18, Math.min(0.18, velYaw * 0.5 + dYaw * 0.5));
    velPitch = Math.max(-0.14, Math.min(0.14, velPitch * 0.5 + dPitch * 0.5));
    ensureLoop();
  });

  const endOrbitDrag = (event) => {
    if (dragPointerId !== event.pointerId) return;
    try { frame.releasePointerCapture(event.pointerId); } catch (_) {}

    const dx = event.clientX - startPtrX;
    const dy = event.clientY - startPtrY;
    const dist = Math.hypot(dx, dy);
    const nowMs = performance.now();

    if (liveActive && liveCtrl) {
      if (dragMode === "live_swipe" && liveDownHit?.kind === "screen" && dist >= 22) {
        const dir = Math.abs(dx) >= Math.abs(dy) ? (dx > 0 ? "right" : "left") : dy > 0 ? "down" : "up";
        liveCtrl.sim.handleSwipe(dir, liveDownHit.x466, liveDownHit.y466, nowMs);
      } else if ((dragMode === "live_pending" || dragMode === "live_swipe") && dist < 10 && liveDownHit) {
        if (liveDownHit.kind === "boot") {
          liveCtrl.triggerKeyVisual("boot");
          liveCtrl.sim.pressBootKey(nowMs);
        } else if (liveDownHit.kind === "power") {
          liveCtrl.triggerKeyVisual("power");
          liveCtrl.sim.pressPowerKey(nowMs);
        } else if (liveDownHit.kind === "screen") {
          liveCtrl.sim.handleTap(liveDownHit.x466, liveDownHit.y466, nowMs);
        }
      }
    } else if (dragMode === "beat7_click_or_orbit" && dist < 8) {
      enterLiveMode();
    }

    isDragging = false;
    dragPointerId = null;
    dragMode = null;
    liveDownHit = null;
    frame.classList.remove("is-dragging");
    if (event.pointerType === "touch") {
      hoverActive = false;
    } else {
      lastClientX = event.clientX;
      lastClientY = event.clientY;
      syncHoverFromCursor();
    }
    ensureLoop();
  };

  frame.addEventListener("contextmenu", (event) => {
    if (liveActive) event.preventDefault();
  });

  frame.addEventListener("pointerup", endOrbitDrag);
  frame.addEventListener("pointercancel", endOrbitDrag);
  frame.addEventListener("pointerleave", () => {
    if (!isDragging) {
      hoverActive = false;
      targetTiltX = 0;
      targetTiltY = 0;
      ensureLoop();
    }
  });

  let renderer;
  try {
    renderer = new THREE.WebGLRenderer({ canvas, antialias: true, alpha: true, powerPreference: "high-performance" });
  } catch (error) {
    showStatus(status, "这个浏览器没法显示三维模型，先显示演示图。");
    syncCinemaMode();
    return;
  }
  renderer.setPixelRatio(Math.min(devicePixelRatio || 1, 2));
  renderer.outputColorSpace = THREE.SRGBColorSpace;
  renderer.toneMapping = THREE.ACESFilmicToneMapping;
  renderer.toneMappingExposure = 0.96;

  const scene = new THREE.Scene();
  const camera = new THREE.PerspectiveCamera(30, 1, 0.01, 10);
  camera.position.set(0, 0.008, 0.168);
  camera.lookAt(0, 0, 0);
  camera.up.set(0, 1, 0);

  const pmrem = new THREE.PMREMGenerator(renderer);
  scene.environment = pmrem.fromScene(new RoomEnvironment(), 0.04).texture;
  scene.environmentIntensity = 0.62;

  // Sculpted Apple studio key + cool rim lighting for CNC Satin Aluminium housing
  const keyLight = new THREE.DirectionalLight(0xffffff, 0.42);
  keyLight.position.set(0.4, 0.55, 0.5);
  scene.add(keyLight);

  const rimLight = new THREE.DirectionalLight(0xc8deff, 0.34);
  rimLight.position.set(-0.55, 0.25, -0.35);
  scene.add(rimLight);

  const portFillLight = new THREE.DirectionalLight(0xffe9cf, 0.2);
  portFillLight.position.set(-0.42, -0.45, 0.28);
  scene.add(portFillLight);

  // Dynamic cursor-following directional studio lights (distance-independent: smooth metallic sheen, zero white-out)
  const cursorLight = new THREE.DirectionalLight(0xe4f0ff, 0);
  cursorLight.position.set(0, 0, 0.35);
  scene.add(cursorLight);

  const cursorBackRim = new THREE.DirectionalLight(0xfff3e4, 0);
  cursorBackRim.position.set(0, 0, -0.3);
  scene.add(cursorBackRim);

  const rig = new THREE.Group();
  rig.rotation.order = "YXZ";
  scene.add(rig);

  const screenCanvas = document.createElement("canvas");
  screenCanvas.width = 512;
  screenCanvas.height = 512;
  const screenContext = screenCanvas.getContext("2d");
  const texture = new THREE.CanvasTexture(screenCanvas);
  texture.colorSpace = THREE.SRGBColorSpace;
  texture.flipY = false;
  texture.generateMipmaps = false;
  texture.minFilter = THREE.LinearFilter;
  texture.magFilter = THREE.LinearFilter;

  let dataTexture = null;
  let useDataTexture = false;
  let blackUploadRetries = 0;

  const uploadScreenTexture = () => {
    if (useDataTexture && dataTexture) {
      const imgData = screenContext.getImageData(0, 0, 512, 512);
      dataTexture.image.data.set(imgData.data);
      dataTexture.needsUpdate = true;
    } else {
      texture.needsUpdate = true;
    }
  };

  const switchToDataTexture = () => {
    if (useDataTexture || !screenMesh) return;
    dataTexture = new THREE.DataTexture(new Uint8Array(512 * 512 * 4), 512, 512, THREE.RGBAFormat);
    dataTexture.colorSpace = THREE.SRGBColorSpace;
    dataTexture.flipY = false;
    dataTexture.generateMipmaps = false;
    dataTexture.minFilter = THREE.LinearFilter;
    dataTexture.magFilter = THREE.LinearFilter;
    screenMesh.material.map = dataTexture;
    screenMesh.material.needsUpdate = true;
    useDataTexture = true;
    uploadScreenTexture();
  };

  const webglScreenHasVisiblePixels = () => {
    const gl = renderer.getContext();
    if (!gl || gl.isContextLost()) return false;
    const w = gl.drawingBufferWidth;
    const h = gl.drawingBufferHeight;
    if (w < 8 || h < 8) return false;
    const cx = w >> 1;
    const cy = h >> 1;
    const dx = Math.max(2, Math.round(w * 0.1));
    const dy = Math.max(2, Math.round(h * 0.1));
    const px = new Uint8Array(4);
    const points = [[cx, cy], [cx - dx, cy], [cx + dx, cy], [cx, cy - dy], [cx, cy + dy]];
    try {
      for (const [x, y] of points) {
        gl.readPixels(x, y, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, px);
        if (px[3] > 200 && px[0] + px[1] + px[2] > 12) return true;
      }
    } catch (_) {
      return true;
    }
    return false;
  };

  const baked = [null, null, null, null];
  window.__badgeBaked = baked;
  const DEMO_FRAME_URLS = [
    ["assets/demo/01.webp", "assets/demo/01.jpg"],
    ["assets/demo/02.webp", "assets/demo/02.jpg"],
    ["assets/demo/03.webp", "assets/demo/03.jpg"],
    ["assets/demo/04.webp", "assets/demo/04.jpg"],
  ];
  let radarEntryTurns = 0;
  let radarEntryElapsed = 1;
  let effect = { name: "place", dark: false, turns: 0 };

  const firstPhoto = document.querySelector(".stage-fallback");
  const SAMPLE_POINTS = [[256, 256], [160, 160], [352, 160], [160, 352], [352, 352]];
  const canvasHasVisiblePixels = (ctx) => {
    try {
      for (const [x, y] of SAMPLE_POINTS) {
        const px = ctx.getImageData(x, y, 1, 1).data;
        if (px[3] > 200 && px[0] + px[1] + px[2] > 12) return true;
      }
    } catch (_) {
      return true;
    }
    return false;
  };

  const bakeDrawable = (source) => {
    const copy = document.createElement("canvas");
    copy.width = 512;
    copy.height = 512;
    const ctx = copy.getContext("2d");
    ctx.drawImage(source, 0, 0, 512, 512);
    return canvasHasVisiblePixels(ctx) ? copy : null;
  };

  const loadViaImageTag = (url) =>
    new Promise((resolve) => {
      const img = new Image();
      img.decoding = "sync";
      let settled = false;
      const done = (val) => {
        if (settled) return;
        settled = true;
        resolve(val);
      };
      const finish = async () => {
        if (settled) return;
        if (!img.naturalWidth) { done(null); return; }
        try { if (typeof img.decode === "function") await img.decode(); } catch (_) {}
        done(bakeDrawable(img));
      };
      img.addEventListener("load", finish, { once: true });
      img.addEventListener("error", () => done(null), { once: true });
      img.src = url;
      if (img.complete && img.naturalWidth) finish();
    });

  const loadFrameFromUrls = async (urls) => {
    for (const url of urls) {
      for (let attempt = 0; attempt < 2; attempt += 1) {
        if (attempt > 0) await new Promise((r) => setTimeout(r, 350 * attempt));
        if (typeof fetch === "function" && typeof createImageBitmap === "function") {
          try {
            const res = await fetch(url, { cache: "default" });
            if (res.ok) {
              const blob = await res.blob();
              const bitmap = await createImageBitmap(blob);
              const bakedCanvas = bitmap.width > 0 && bitmap.height > 0 ? bakeDrawable(bitmap) : null;
              bitmap.close();
              if (bakedCanvas) return bakedCanvas;
            }
          } catch (_) {}
        }
        const bakedFromTag = await loadViaImageTag(url);
        if (bakedFromTag) return bakedFromTag;
      }
    }
    return null;
  };

  const loadingFrames = [false, false, false, false];
  const loadDemoFrame = async (index) => {
    if (loadingFrames[index]) return;
    loadingFrames[index] = true;
    try {
      // Fast path for index 0: reuse the already-decoded fallback <img> if it has visible pixels.
      if (index === 0 && firstPhoto && firstPhoto.complete && firstPhoto.naturalWidth) {
        try { if (typeof firstPhoto.decode === "function") await firstPhoto.decode(); } catch (_) {}
        const fromFallback = bakeDrawable(firstPhoto);
        if (fromFallback) {
          baked[0] = fromFallback;
          uploadScreenTexture();
          ensureLoop();
          return;
        }
      }
      const canvasCopy = await loadFrameFromUrls(DEMO_FRAME_URLS[index]);
      if (canvasCopy) {
        baked[index] = canvasCopy;
        uploadScreenTexture();
        ensureLoop();
      }
    } finally {
      loadingFrames[index] = false;
    }
  };

  const ensureDemoFramesAlive = () => {
    for (let i = 0; i < baked.length; i += 1) {
      if (baked[i] && !canvasHasVisiblePixels(baked[i].getContext("2d"))) {
        baked[i] = null;
      }
    }
    if (!baked[0]) {
      loadDemoFrame(0).then(() => {
        for (let i = 1; i < DEMO_FRAME_URLS.length; i += 1) {
          if (!baked[i]) void loadDemoFrame(i);
        }
      });
    } else {
      for (let i = 1; i < DEMO_FRAME_URLS.length; i += 1) {
        if (!baked[i]) void loadDemoFrame(i);
      }
    }
  };

  if (firstPhoto) {
    firstPhoto.addEventListener("load", () => {
      if (!baked[0]) ensureDemoFramesAlive();
    });
  }
  window.addEventListener("online", () => {
    if (baked.some((frame) => !frame)) ensureDemoFramesAlive();
  });

  canvas.addEventListener("webglcontextlost", (event) => {
    event.preventDefault();
    blackUploadRetries = 0;
    view.classList.remove("is-ready");
    firstPhoto.removeAttribute("aria-hidden");
    showStatus(status, "三维画面暂时中断，先显示演示图。");
  });
  canvas.addEventListener("webglcontextrestored", () => {
    blackUploadRetries = 0;
    uploadScreenTexture();
    ensureDemoFramesAlive();
    ensureLoop();
  });
  ensureDemoFramesAlive();

  const loader = new GLTFLoader();
  loader.load(
    "assets/picture-badge.glb",
    (gltf) => {
      rig.add(gltf.scene);
      const screen = gltf.scene.getObjectByName("Screen");
      screenMesh = screen;
      powerKeyMesh = gltf.scene.getObjectByName("Side key 42");
      bootKeyMesh = gltf.scene.getObjectByName("Side key -40");
      // Treat the panel as a display: keep scene lighting and tone mapping on the casing.
      screen.material = new THREE.MeshBasicMaterial({
        map: texture,
        color: 0xeeeeee,
        toneMapped: false,
      });

      const front = new THREE.Vector3(0, 0, 1).transformDirection(screen.matrixWorld);
      if (front.z < 0.9) showStatus(status, "模型朝向和屏幕法线不一致。");
      modelLoaded = true;
      uploadScreenTexture();

      window.__badge = {
        ready: true,
        frontZ: front.z,
        shown: () => shown,
        rotation: () => ({ x: rig.rotation.x, y: rig.rotation.y, z: rig.rotation.z }),
        setOrbit(value) {
          manualOverride = clamp01(Number(value));
          targetProgress = manualOverride;
          beginSmoothReturn();
          ensureLoop();
        },
        effect: () => effect,
        sample() {
          const px = screenContext.getImageData(256, 256, 1, 1).data;
          return [px[0], px[1], px[2]];
        },
      };
      ensureLoop();
    },
    undefined,
    () => {
      showStatus(status, "模型没有载入，先显示演示图。");
    }
  );

  const resize = () => {
    const width = Math.max(view.clientWidth, 1);
    const height = Math.max(view.clientHeight, 1);
    camera.aspect = width / height;
    camera.zoom = matchMedia("(max-width: 38rem) and (orientation: portrait)").matches ? 1.24 : 1;
    camera.updateProjectionMatrix();
    renderer.setSize(width, height, false);
    if (modelLoaded && view.classList.contains("is-ready")) renderer.render(scene, camera);
  };
  new ResizeObserver(resize).observe(view);
  resize();

  // Pause Three.js loop when the cinema section scrolls off-screen (conserves GPU/battery)
  const visObserver = new IntersectionObserver(
    (entries) => {
      for (const entry of entries) {
        filmVisible = entry.isIntersecting;
        if (!filmVisible) {
          document.documentElement.classList.remove("is-dark-beat");
        } else {
          ensureLoop();
        }
      }
    },
    { rootMargin: "200px 0px" }
  );
  visObserver.observe(film);

  const setActiveBeat = (index) => {
    if (index === activeBeat) return;
    activeBeat = index;
    capCards.forEach((card, i) => card.classList.toggle("is-active", i === index));
    chapterPills.forEach((btn, i) => {
      const isCurrent = i === index;
      btn.classList.toggle("is-active", isCurrent);
      if (isCurrent) btn.setAttribute("aria-current", "step");
      else btn.removeAttribute("aria-current");
    });
    syncLiveInert();
    if (index !== 6 && liveActive && cinemaAllowed()) {
      exitLiveMode(true);
    }
  };

  function ensureLoop() {
    if (rafId || document.hidden || !filmVisible) return;
    last = performance.now();
    rafId = requestAnimationFrame(loop);
  }

  function loop(now) {
    rafId = 0;
    if (document.hidden || !filmVisible || renderer.getContext().isContextLost()) return;

    const dt = Math.min(0.05, Math.max(0.001, (now - last) / 1000));
    last = now;
    const playing = isPlaying();
    if (playing) clock += dt;

    const allowCinema = cinemaAllowed();
    const target = allowCinema ? targetProgress : 0;
    const damping = allowCinema ? 1 - Math.pow(0.0018, dt) : 1;
    shown += (target - shown) * damping;
    if (Math.abs(target - shown) < 0.0005) shown = target;

    if (allowCinema) {
      const heroOut = mapRange(shown, 0.015, 0.13, 0, 1);
      const cinemaIn = mapRange(shown, 0.05, 0.18, 0, 1);
      const cinemaProg = mapRange(shown, 0.16, 0.98, 0, 1);

      if (Math.abs(heroOut - lastHeroOut) > 0.002) {
        film.style.setProperty("--hero-out", heroOut.toFixed(3));
        document.documentElement.classList.toggle("is-hero-hidden", heroOut > 0.96);
        lastHeroOut = heroOut;
      }
      if (Math.abs(cinemaIn - lastCinemaIn) > 0.002) {
        film.style.setProperty("--cinema-in", cinemaIn.toFixed(3));
        lastCinemaIn = cinemaIn;
        if (hoverActive && !isDragging) syncHoverFromCursor();
      }
      if (Math.abs(cinemaProg - lastCinemaProg) > 0.002) {
        film.style.setProperty("--cinema-progress", cinemaProg.toFixed(3));
        lastCinemaProg = cinemaProg;
      }

      const leavingBottom = window.scrollY > filmStart + filmSpan - window.innerHeight * 0.12;
      document.documentElement.classList.toggle("is-dark-beat", cinemaIn > 0.45 && !leavingBottom);

      const beatIdx = beatIndexAt(shown);
      if (beatIdx === 5) {
        if (activeBeat !== 5) radarElapsed = 0;
        else if (playing) radarElapsed += dt;
        const isIntro = radarElapsed < radarIntroDuration;
        const afterIntro = radarElapsed - radarIntroDuration;
        const index = isIntro ? 0 : (1 + Math.floor(afterIntro / radarPeriod)) % radarGames.length;
        if (index !== radarIndex) {
          radarIndex = index;
          const [name, color] = radarGames[index];
          const previousWidth = radarWord.offsetWidth;
          radarWord.textContent = name;
          radarWord.style.color = color;
          lineStretch?.cancel();
          lineStretch = null;
          const nextWidth = radarWord.offsetWidth;
          if (activeBeat === 5 && previousWidth && nextWidth && previousWidth !== nextWidth) {
            lineStretch = radarLine.animate(
              [{ transform: `scaleX(${previousWidth / nextWidth})` }, { transform: "scaleX(1)" }],
              { duration: 600, easing: "cubic-bezier(.22, 1, .36, 1)" }
            );
            lineStretch.pause();
          }
        }
        const phase = isIntro ? radarPeriod - radarIntroDuration + radarElapsed : afterIntro % radarPeriod;
        if (lineStretch) lineStretch.currentTime = Math.min(600, phase * 1000);
        // First visit opens on the fully readable punchline.
        radarBounce.currentTime = phase * 1000;
      }
      setActiveBeat(beatIdx);
    }

    // Smooth continuous hero rotation that eases shortest-arc back to 0 on scroll (never snaps!)
    if (playing && !liveActive && shown < 0.08) {
      placeTurnRad = wrapAnglePi(placeTurnRad + (dt / 14) * Math.PI * 2);
    } else if (Math.abs(placeTurnRad) > 0.0008) {
      placeTurnRad *= Math.pow(0.002, dt);
      if (Math.abs(placeTurnRad) < 0.0008) placeTurnRad = 0;
    }

    // Release inertia, live preset easing, or seamless shortest-arc return to scroll choreography
    if (!isDragging) {
      if (presetTarget) {
        const k = 1 - Math.pow(0.0005, dt);
        const diffYaw = wrapAnglePi(presetTarget.yaw - userYaw);
        userYaw += diffYaw * k;
        userPitch += (presetTarget.pitch - userPitch) * k;
        if (Math.abs(diffYaw) < 0.0015 && Math.abs(presetTarget.pitch - userPitch) < 0.0015) {
          userYaw = presetTarget.yaw;
          userPitch = presetTarget.pitch;
          presetTarget = null;
        }
      } else if (returningToScroll) {
        const ret = Math.pow(0.05, dt);
        userYaw *= ret;
        userPitch *= ret;
        velYaw *= ret;
        velPitch *= ret;
        if (Math.abs(userYaw) < 0.0008 && Math.abs(userPitch) < 0.0008) {
          userYaw = 0;
          userPitch = 0;
          velYaw = 0;
          velPitch = 0;
          returningToScroll = false;
        }
      } else if (Math.abs(velYaw) > 0.0003 || Math.abs(velPitch) > 0.0003) {
        const frameScale = dt * 60;
        const friction = Math.pow(0.0006, dt);
        userYaw += velYaw * frameScale;
        userPitch = Math.max(-1.42, Math.min(1.42, userPitch + velPitch * frameScale));
        velYaw *= friction;
        velPitch *= friction;
        if (Math.abs(velYaw) < 0.0003) velYaw = 0;
        if (Math.abs(velPitch) < 0.0003) velPitch = 0;
      }
    }

    // Responsive hover tilt + dynamic cursor studio lighting (disable hover tilt in live mode for razor-exact clicks!)
    const tiltOn = pointerQuery.matches && !isDragging && hoverActive && !liveActive;
    const tiltLerp = 1 - Math.pow(0.0008, dt);
    tiltX += ((tiltOn ? targetTiltX : 0) - tiltX) * tiltLerp;
    tiltY += ((tiltOn ? targetTiltY : 0) - tiltY) * tiltLerp;

    const targetLightIntensity = hoverActive || isDragging ? 0.78 : 0;
    const lightLerp = 1 - Math.pow(0.0004, dt);
    lightX += (ptrNx * 0.48 - lightX) * lightLerp;
    lightY += (-ptrNy * 0.48 - lightY) * lightLerp;
    lightIntensity += (targetLightIntensity - lightIntensity) * lightLerp;
    if (Math.abs(targetLightIntensity - lightIntensity) < 0.004) lightIntensity = targetLightIntensity;

    cursorLight.position.set(lightX, lightY, 0.36);
    cursorLight.intensity = lightIntensity;
    cursorBackRim.position.set(-lightX * 0.9, -lightY * 0.9, -0.3);
    cursorBackRim.intensity = lightIntensity * 0.55;

    if (glow) {
      const boost = clamp01(lightIntensity / 0.78);
      glow.style.setProperty("--glow-x", `${(50 + (lightX / 0.48) * 18).toFixed(1)}%`);
      glow.style.setProperty("--glow-y", `${(50 - (lightY / 0.48) * 18).toFixed(1)}%`);
      glow.style.setProperty("--glow-boost", boost.toFixed(3));
    }

    const showcase = reduced.matches || liveActive ? { x: 0, y: 0 } : hardwareAngleAt(shown);
    rig.rotation.set(showcase.x + userPitch + tiltX, showcase.y + userYaw + tiltY, 0);

    let screenPainted = false;
    if (liveActive && liveCtrl) {
      liveCtrl.update(now, dt, rig.rotation.y, rig.rotation.x);
      effect = { name: "live", index: liveCtrl.sim.current, mode: "live", dark: liveCtrl.sim.sleeping, turns: 0 };
      try {
        liveCtrl.drawTo512(screenContext, baked, now);
        uploadScreenTexture();
        screenPainted = true;
      } catch (error) {
        window.__badgeError = `${error.message} effect=live`;
      }
    } else if (activeBeat === 6 && liveCtrl) {
      // Preserve last live firmware frame while paused on Beat 07 intro so re-entering never flashes
      effect = { name: "live-paused", index: liveCtrl.sim.current, mode: "live", dark: liveCtrl.sim.sleeping, turns: 0 };
      try {
        liveCtrl.drawTo512(screenContext, baked, now);
        uploadScreenTexture();
        screenPainted = true;
      } catch (error) {
        window.__badgeError = `${error.message} effect=live-paused`;
      }
    } else {
      const previous = effect;
      effect = effectAt(shown, playing ? clock : 0, placeTurnRad / (Math.PI * 2));
      if (effect.mode === "radar") {
        if (previous.name === "spin" && playing) {
          radarEntryTurns = wrapAnglePi(previous.turns * Math.PI * 2) / (Math.PI * 2);
          radarEntryElapsed = 0;
        } else if (previous.mode !== "radar" || !playing) {
          radarEntryElapsed = 1;
        } else {
          radarEntryElapsed += dt;
        }
        const t = clamp01(radarEntryElapsed / 0.48);
        effect.turns = radarEntryTurns * (1 - t) ** 3;
        effect.overlayOpacity = clamp01((radarEntryElapsed - 0.36) / 0.28);
      }
      try {
        paintScreen(screenContext, effect);
        uploadScreenTexture();
        screenPainted = true;
      } catch (error) {
        window.__badgeError = `${error.message} effect=${effect.name}`;
      }
    }
    // Before hiding the fallback photo, flush & verify 2D canvas pixels AND confirm the WebGL
    // framebuffer center actually rendered non-black pixels (auto-falling back to DataTexture if
    // a mobile WebGL driver drops CanvasTexture uploads).
    const needsReadyCheck =
      modelLoaded &&
      baked[0] &&
      screenPainted &&
      !view.classList.contains("is-ready") &&
      !renderer.getContext().isContextLost();
    const canvasReady = needsReadyCheck && canvasHasVisiblePixels(screenContext);
    if (canvasReady) uploadScreenTexture();
    renderer.render(scene, camera);
    if (canvasReady) {
      const centerFacesFront = !isDragging && Math.abs(userYaw) < 0.6 && Math.abs(userPitch) < 0.6 && !effect.dark;
      if (!centerFacesFront || webglScreenHasVisiblePixels()) {
        blackUploadRetries = 0;
        view.classList.add("is-ready");
        firstPhoto.setAttribute("aria-hidden", "true");
        if (window.__badge.frontZ >= 0.9) showStatus(status, "演示图已经在圆屏上。");
      } else {
        blackUploadRetries += 1;
        if (blackUploadRetries === 3 && !useDataTexture) {
          switchToDataTexture();
        } else {
          uploadScreenTexture();
        }
      }
    }

    const settling =
      liveActive ||
      isDragging ||
      Boolean(presetTarget) ||
      returningToScroll ||
      Math.abs(placeTurnRad) > 0.0008 ||
      Math.abs(target - shown) > 0.0005 ||
      Math.abs(velYaw) > 0.0003 ||
      Math.abs(velPitch) > 0.0003 ||
      Math.abs((tiltOn ? targetTiltX : 0) - tiltX) > 0.0005 ||
      Math.abs((tiltOn ? targetTiltY : 0) - tiltY) > 0.0005 ||
      Math.abs(targetLightIntensity - lightIntensity) > 0.004 ||
      (hoverActive && (Math.abs(ptrNx * 0.48 - lightX) > 0.001 || Math.abs(-ptrNy * 0.48 - lightY) > 0.001));

    const waitingForReady = !view.classList.contains("is-ready") && blackUploadRetries < 8;
    if (playing || settling || !modelLoaded || !baked[0] || waitingForReady) {
      rafId = requestAnimationFrame(loop);
    }
  }

  document.addEventListener("visibilitychange", () => {
    if (!document.hidden && filmVisible) {
      ensureDemoFramesAlive();
      uploadScreenTexture();
      ensureLoop();
    }
  });
  window.addEventListener("pageshow", (event) => {
    if (event.persisted) {
      ensureDemoFramesAlive();
      uploadScreenTexture();
      ensureLoop();
    }
  });

  syncCinemaMode();
  measureFilm();
  ensureLoop();
}

function beatIndexAt(orbit) {
  if (orbit < 0.24) return 0;
  if (orbit < 0.37) return 1;
  if (orbit < 0.50) return 2;
  if (orbit < 0.63) return 3;
  if (orbit < 0.75) return 4;
  if (orbit < 0.87) return 5;
  return 6;
}

// Gentle 3/4 hardware reveal on Beat 0, face-on for crisp 1:1 firmware transition inspection,
// subtle right tilt on Beat 5 (Radar) to show acoustic ports & USB plug, settling clean face-on
// on Beat 6 ("百闻不如一见") ready for seamless in-place interaction.
function hardwareAngleAt(orbit) {
  if (orbit < 0.09) return { x: 0, y: 0 };
  if (orbit < 0.24) {
    const t = (orbit - 0.09) / 0.15;
    const arc = Math.sin(t * Math.PI);
    return { x: -0.08 * arc, y: 0.36 * arc };
  }
  if (orbit < 0.63) {
    const t = (orbit - 0.24) / 0.39;
    return { x: 0.02 * Math.sin(t * Math.PI * 2), y: 0.06 * Math.sin(t * Math.PI * 2) };
  }
  if (orbit < 0.75) {
    const t = clamp01((orbit - 0.63) / 0.12);
    const arc = Math.sin(t * Math.PI);
    return { x: 0.05 * arc, y: -0.16 * arc };
  }
  if (orbit < 0.87) {
    const t = clamp01((orbit - 0.75) / 0.12);
    const arc = Math.sin(t * Math.PI);
    return { x: 0.06 * arc, y: 0.26 * arc };
  }
  return { x: 0, y: 0 };
}

function showStatus(status, text) {
  status.textContent = text;
  const failed = text.includes("没法") || text.includes("没有载入") || text.includes("不一致");
  status.classList.toggle("is-quiet", !failed);
}

// Firmware ease: smoothstep on 0..255, rounded. picture_animation.h.
function easeUnit(t) {
  const x = Math.min(255, Math.max(0, t * 255));
  return Math.floor((x * x * (765 - 2 * x) + 32512) / 65025) / 255;
}

// Fade is a brightness dip, not a crossfade. 130ms down, swap at black, 170ms up.
function fadeBrightness(t) {
  const out = 130 / 300;
  if (t <= out) return 1 - easeUnit(t / out);
  return easeUnit((t - out) / (1 - out));
}

function effectAt(orbit, clock, smoothHeroTurns = 0) {
  const hold = (name, index, turns = 0) => ({ name, index, turns, brightness: 1, dark: false, mode: "still" });
  if (orbit < 0.24) return hold("place", 0, smoothHeroTurns);
  if (orbit < 0.34) {
    const t = clamp01((orbit - 0.24) / 0.10);
    const brightness = fadeBrightness(t);
    return {
      name: "fade",
      index: t < 130 / 300 ? 0 : 1,
      next: 1,
      t,
      brightness,
      dark: brightness < 0.28,
      mode: "fade",
      turns: 0,
    };
  }
  if (orbit < 0.37) return hold("fade", 1);
  if (orbit < 0.47) {
    const t = clamp01((orbit - 0.37) / 0.10);
    return {
      name: "slide",
      index: 1,
      next: 2,
      offset: easeUnit(t) * 512,
      dark: false,
      mode: "slide",
      brightness: 1,
      turns: 0,
    };
  }
  if (orbit < 0.50) return hold("slide", 2);
  if (orbit < 0.60) {
    const t = clamp01((orbit - 0.50) / 0.10);
    return {
      name: "ripple",
      index: 2,
      next: 3,
      radius: t * 512,
      dark: false,
      mode: "ripple",
      brightness: 1,
      turns: 0,
    };
  }
  if (orbit < 0.63) return hold("ripple", 3);
  if (orbit < 0.75) {
    const spinScroll = clamp01((orbit - 0.63) / 0.12) * 0.25;
    const spinIdle = clock > 0 ? (clock % 24) / 24 : 0;
    return hold("spin", 3, spinScroll + spinIdle);
  }
  if (orbit < 0.87) {
    return {
      name: "radar",
      index: 3,
      mode: "radar",
      phase: clock > 0 ? (clock % 3.2) / 3.2 : 0.35,
      brightness: 1,
      dark: false,
      turns: 0,
    };
  }
  return {
    name: "live-ready",
    index: 0,
    mode: "live-ready",
    phase: clock > 0 ? (clock % 3.2) / 3.2 : 0.25,
    brightness: 1,
    dark: false,
    turns: 0,
  };
}

function paintScreen(context, effect) {
  context.globalAlpha = 1;
  context.clearRect(0, 0, 512, 512);
  context.fillStyle = "#000";
  context.fillRect(0, 0, 512, 512);
  const current = bakedImage(effect.index);
  const next = bakedImage(effect.next);
  if (effect.mode === "fade") {
    drawDim(context, effect.t < 130 / 300 ? current : next, effect.brightness);
    return;
  }
  if (effect.mode === "slide") {
    drawSlide(context, current, next, effect.offset);
    return;
  }
  if (effect.mode === "ripple") {
    drawRipple(context, current, next, effect.radius);
    return;
  }
  if (effect.mode === "radar") {
    drawRotated(context, current, effect.turns);
    drawRadarBeat(context, effect.phase, effect.overlayOpacity);
    return;
  }
  if (effect.mode === "live-ready") {
    if (current) context.drawImage(current, 0, 0, 512, 512);
    // Subtle cyan top standby rim hinting the badge is live and ready to interact
    const pulse = 0.28 + 0.34 * ((Math.sin(effect.phase * Math.PI * 2) + 1) * 0.5);
    context.save();
    context.globalCompositeOperation = "lighter";
    context.strokeStyle = `rgba(56,217,255,${pulse.toFixed(3)})`;
    context.lineWidth = 5;
    context.lineCap = "round";
    context.shadowColor = "#38D9FF";
    context.shadowBlur = 14;
    context.beginPath();
    context.arc(256, 256, 250, -Math.PI / 2 - 0.22, -Math.PI / 2 + 0.22);
    context.stroke();
    context.restore();
    return;
  }
  if (effect.turns) drawRotated(context, current, effect.turns);
  else if (current) context.drawImage(current, 0, 0);
}

// Lightweight Lv.3 Soul Sync encounter preview for Hero Beat 06 (keeps full simulator lazy-loaded)
function drawRadarBeat(ctx, phase, opacity) {
  if (!opacity) return;
  ctx.save();
  ctx.globalAlpha = opacity;
  ctx.scale(512 / 466, 512 / 466);

  // Expanding additive aurora resonance rings
  ctx.save();
  ctx.globalCompositeOperation = "lighter";
  const waves = [0, 0.24, 0.48];
  waves.forEach((delay, idx) => {
    const wt = (phase - delay + 1) % 1;
    if (wt > 0.65) return;
    const prog = wt / 0.65;
    const ease = 1 - Math.pow(1 - prog, 3);
    const r = 40 + ease * 188;
    const alpha = (1 - ease) * 0.72;
    ctx.strokeStyle = idx === 1 ? `rgba(255,213,67,${alpha.toFixed(3)})` : `rgba(56,217,255,${alpha.toFixed(3)})`;
    ctx.lineWidth = 9;
    ctx.shadowColor = idx === 1 ? "#FFD543" : "#38D9FF";
    ctx.shadowBlur = 16;
    ctx.beginPath();
    ctx.arc(233, 233, r, 0, Math.PI * 2);
    ctx.stroke();
  });

  // Perimeter dual-tone aurora halo
  const breathe = 0.68 + 0.28 * Math.sin(phase * Math.PI * 2);
  const rim = ctx.createLinearGradient(40, 40, 426, 426);
  rim.addColorStop(0, `rgba(56,217,255,${breathe.toFixed(3)})`);
  rim.addColorStop(1, `rgba(255,213,67,${breathe.toFixed(3)})`);
  ctx.strokeStyle = rim;
  ctx.lineWidth = 12;
  ctx.shadowColor = "#38D9FF";
  ctx.shadowBlur = 20;
  ctx.beginPath();
  ctx.arc(233, 233, 224, 0, Math.PI * 2);
  ctx.stroke();
  ctx.restore();

  // Top frosted status pill
  const mono = '"SF Mono", ui-monospace, Menlo, monospace';
  ctx.beginPath();
  ctx.roundRect(126, 32, 214, 30, 15);
  ctx.fillStyle = "rgba(9,16,28,0.84)";
  ctx.fill();
  ctx.lineWidth = 1.5;
  ctx.strokeStyle = "rgba(56,217,255,0.75)";
  ctx.stroke();
  for (let d = 0; d < 3; d += 1) {
    const dx = 144 + d * 10;
    const r = d === 0 ? 4.5 : 3.5;
    ctx.fillStyle = d === 0 ? "#38D9FF" : "#FFD543";
    ctx.beginPath();
    ctx.moveTo(dx, 47 - r);
    ctx.lineTo(dx + r, 47);
    ctx.lineTo(dx, 47 + r);
    ctx.lineTo(dx - r, 47);
    ctx.closePath();
    ctx.fill();
  }
  ctx.fillStyle = "#FFFFFF";
  ctx.font = `700 12px ${mono}`;
  ctx.textAlign = "center";
  ctx.textBaseline = "middle";
  ctx.fillText("SOUL SYNC", 236, 47);

  // Bottom frosted glass encounter card
  ctx.beginPath();
  ctx.roundRect(82, 288, 302, 116, 24);
  ctx.fillStyle = "rgba(9,16,28,0.88)";
  ctx.fill();
  ctx.lineWidth = 1.5;
  ctx.strokeStyle = "rgba(56,217,255,0.72)";
  ctx.stroke();

  ctx.fillStyle = "#FFD543";
  ctx.fillRect(197, 294, 72, 3);

  ctx.beginPath();
  ctx.roundRect(300, 303, 68, 30, 15);
  ctx.fillStyle = "rgba(56,217,255,0.28)";
  ctx.fill();
  ctx.strokeStyle = "#38D9FF";
  ctx.stroke();

  ctx.fillStyle = "#FFFFFF";
  ctx.font = `700 17px ${mono}`;
  ctx.textAlign = "center";
  ctx.fillText("96%", 334, 319);

  ctx.textAlign = "left";
  ctx.font = `700 17px ${mono}`;
  ctx.fillText("ENDFIELD +2", 102, 319);

  ctx.fillStyle = "rgba(56,217,255,0.25)";
  ctx.fillRect(102, 339, 262, 1);

  ctx.fillStyle = "#FFD543";
  ctx.font = `700 15px ${mono}`;
  ctx.fillText("TAG SYNC: Endmin", 102, 358);

  ctx.fillStyle = "#8DA6C5";
  ctx.font = `600 11px ${mono}`;
  ctx.fillText("+ARKNIGHTS  NEARBY -47dBm", 102, 383);

  ctx.fillStyle = "#FFD543";
  ctx.textAlign = "right";
  ctx.fillText("KEEP #4", 364, 383);

  ctx.restore();
}

function bakedImage(index) {
  const frames = window.__badgeBaked;
  return frames && Number.isInteger(index) ? (frames[index] ?? frames[0]) : null;
}

function drawRotated(context, image, turns) {
  if (!image) return;
  context.save();
  context.translate(256, 256);
  context.rotate(turns * Math.PI * 2);
  context.drawImage(image, -256, -256);
  context.restore();
}

function drawDim(context, image, brightness) {
  if (!image) return;
  context.drawImage(image, 0, 0);
  if (brightness < 0.999) {
    context.fillStyle = `rgba(0, 0, 0, ${1 - brightness})`;
    context.fillRect(0, 0, 512, 512);
  }
}

function drawSlide(context, oldImage, newImage, offset) {
  const shift = Math.max(0, Math.min(512, Math.round(offset)));
  const seam = 512 - shift;
  if (oldImage && seam > 0) context.drawImage(oldImage, shift, 0, seam, 512, 0, 0, seam, 512);
  if (newImage && shift > 0) context.drawImage(newImage, 0, 0, shift, 512, seam, 0, shift, 512);
}

function drawRipple(context, oldImage, newImage, radius) {
  if (oldImage) context.drawImage(oldImage, 0, 0);
  if (!newImage || radius <= 0) return;
  context.save();
  context.beginPath();
  context.arc(256, 256, radius, 0, Math.PI * 2);
  context.clip();
  context.drawImage(newImage, 0, 0);
  context.restore();
  const band = 6 * (512 / 466);
  if (radius <= band || radius >= 500) return;
  context.beginPath();
  context.arc(256, 256, radius, 0, Math.PI * 2);
  context.arc(256, 256, radius - band, 0, Math.PI * 2, true);
  context.fillStyle = "rgba(255, 255, 255, 0.25)";
  context.fill("evenodd");
  context.beginPath();
  context.arc(256, 256, radius + band, 0, Math.PI * 2);
  context.arc(256, 256, radius, 0, Math.PI * 2, true);
  context.fillStyle = "rgba(0, 0, 0, 0.25)";
  context.fill("evenodd");
}

function setupStudioDemo() {
  const root = document.getElementById("studio-demo");
  const wrap = document.getElementById("studio-canvas-wrap");
  const cropCanvas = document.getElementById("studio-crop-canvas");
  const badgeCanvas = document.getElementById("studio-badge-canvas");
  if (!root || !wrap || !cropCanvas || !badgeCanvas) return;

  const cropCtx = cropCanvas.getContext("2d");
  const badgeCtx = badgeCanvas.getContext("2d");
  const zoomInput = document.getElementById("studio-zoom");
  const zoomOut = document.getElementById("studio-zoom-out");
  const brightInput = document.getElementById("studio-bright");
  const brightOut = document.getElementById("studio-bright-out");
  const fxLabel = document.getElementById("studio-fx-label");
  const fileInput = document.getElementById("studio-local-file");
  const thumbButtons = [...root.querySelectorAll(".studio-thumb")];
  const fxButtons = [...root.querySelectorAll("[data-studio-fx]")];

  const FX_META = {
    fade: { label: "黑场淡变 · 300 ms", duration: 300 },
    slide: { label: "水平推入 · 300 ms", duration: 300 },
    ripple: { label: "径向涟漪 · 400 ms", duration: 400 },
    direct: { label: "直接切换 · 即时", duration: 0 },
  };

  const DEMO_SOURCES = [
    ["assets/demo/01.webp", "assets/demo/01.jpg"],
    ["assets/demo/02.webp", "assets/demo/02.jpg"],
    ["assets/demo/03.webp", "assets/demo/03.jpg"],
    ["assets/demo/04.webp", "assets/demo/04.jpg"],
  ];

  const loadedDemos = new Array(DEMO_SOURCES.length).fill(null);
  let customImage = null;
  let customObjectUrl = null;
  let activeDemoIndex = 0;
  let currentImage = null;

  // Normalized crop center (0..1 of image) and zoom (1..2.4)
  let cx = 0.5;
  let cy = 0.5;
  let zoom = Number(zoomInput.value) || 1.08;
  let brightness = Number(brightInput.value) || 140;
  let activeFx = "fade";
  let dragging = false;
  let dragStart = null;
  let layoutRect = { x: 0, y: 0, w: 0, h: 0, r: 100 };

  // Offscreen 512x512 buffers for exact firmware transition rendering
  const prevBuf = document.createElement("canvas");
  prevBuf.width = 512;
  prevBuf.height = 512;
  const prevCtx = prevBuf.getContext("2d");

  const nextBuf = document.createElement("canvas");
  nextBuf.width = 512;
  nextBuf.height = 512;
  const nextCtx = nextBuf.getContext("2d");

  const compBuf = document.createElement("canvas");
  compBuf.width = 512;
  compBuf.height = 512;
  const compCtx = compBuf.getContext("2d");

  let fxAnim = null;
  let fxRaf = 0;

  const ensureDemoImage = (index, onReady) => {
    const existing = loadedDemos[index];
    if (existing && existing.complete && existing.naturalWidth) {
      onReady(existing);
      return;
    }
    const candidates = DEMO_SOURCES[index];
    let pos = 0;
    const tryNext = () => {
      if (pos >= candidates.length) return;
      const img = new Image();
      img.decoding = "sync";
      let settled = false;
      const finish = async () => {
        if (settled) return;
        settled = true;
        if (!img.naturalWidth) { tryNext(); return; }
        try { if (typeof img.decode === "function") await img.decode(); } catch (_) {}
        loadedDemos[index] = img;
        onReady(img);
      };
      img.addEventListener("load", finish, { once: true });
      img.addEventListener("error", () => {
        if (settled) return;
        settled = true;
        tryNext();
      }, { once: true });
      img.src = candidates[pos++];
      if (img.complete && img.naturalWidth) finish();
    };
    tryNext();
  };

  const clampCenter = (img) => {
    if (!img || !img.naturalWidth) return;
    const minSide = Math.min(img.naturalWidth, img.naturalHeight);
    const cropSize = minSide / zoom;
    const halfW = (cropSize * 0.5) / img.naturalWidth;
    const halfH = (cropSize * 0.5) / img.naturalHeight;
    cx = Math.max(halfW, Math.min(1 - halfW, cx));
    cy = Math.max(halfH, Math.min(1 - halfH, cy));
  };

  const renderCroppedTo = (targetCtx, img) => {
    targetCtx.clearRect(0, 0, 512, 512);
    targetCtx.fillStyle = "#000";
    targetCtx.fillRect(0, 0, 512, 512);
    if (!img || !img.naturalWidth) return;
    clampCenter(img);
    const minSide = Math.min(img.naturalWidth, img.naturalHeight);
    const cropSize = minSide / zoom;
    const sx = cx * img.naturalWidth - cropSize * 0.5;
    const sy = cy * img.naturalHeight - cropSize * 0.5;
    targetCtx.drawImage(img, sx, sy, cropSize, cropSize, 0, 0, 512, 512);
  };

  const blitToBadge = (sourceCanvas) => {
    badgeCtx.clearRect(0, 0, 466, 466);
    badgeCtx.drawImage(sourceCanvas, 0, 0, 466, 466);
    const lum = 0.28 + 0.72 * ((brightness - 30) / 150);
    if (lum < 0.995) {
      badgeCtx.fillStyle = `rgba(0, 0, 0, ${(1 - lum).toFixed(3)})`;
      badgeCtx.fillRect(0, 0, 466, 466);
    }
  };

  const drawCropper = () => {
    const W = cropCanvas.width;
    const H = cropCanvas.height;
    cropCtx.clearRect(0, 0, W, H);
    cropCtx.fillStyle = "#0f0f11";
    cropCtx.fillRect(0, 0, W, H);
    if (!currentImage || !currentImage.naturalWidth) return;

    clampCenter(currentImage);
    const pad = 28;
    const scale = Math.min((W - pad * 2) / currentImage.naturalWidth, (H - pad * 2) / currentImage.naturalHeight);
    const drawW = currentImage.naturalWidth * scale;
    const drawH = currentImage.naturalHeight * scale;
    const drawX = (W - drawW) * 0.5;
    const drawY = (H - drawH) * 0.5;

    const minSide = Math.min(currentImage.naturalWidth, currentImage.naturalHeight);
    const radius = ((minSide / zoom) * 0.5) * scale;
    const circleX = drawX + cx * drawW;
    const circleY = drawY + cy * drawH;
    layoutRect = { x: drawX, y: drawY, w: drawW, h: drawH, r: radius };

    // Source image
    cropCtx.save();
    cropCtx.beginPath();
    cropCtx.roundRect(drawX, drawY, drawW, drawH, 10);
    cropCtx.clip();
    cropCtx.drawImage(currentImage, drawX, drawY, drawW, drawH);

    // Dimmed exterior outside circular crop area
    cropCtx.beginPath();
    cropCtx.rect(drawX, drawY, drawW, drawH);
    cropCtx.arc(circleX, circleY, radius, 0, Math.PI * 2, true);
    cropCtx.fillStyle = "rgba(0, 0, 0, 0.58)";
    cropCtx.fill("evenodd");
    cropCtx.restore();

    // Subtle rule-of-thirds guides while dragging
    if (dragging) {
      cropCtx.save();
      cropCtx.beginPath();
      cropCtx.arc(circleX, circleY, radius, 0, Math.PI * 2);
      cropCtx.clip();
      cropCtx.strokeStyle = "rgba(255, 255, 255, 0.45)";
      cropCtx.lineWidth = 1;
      cropCtx.setLineDash([4, 4]);
      const d = radius * 2;
      const left = circleX - radius;
      const top = circleY - radius;
      for (const frac of [1 / 3, 2 / 3]) {
        cropCtx.beginPath();
        cropCtx.moveTo(left + d * frac, top);
        cropCtx.lineTo(left + d * frac, top + d);
        cropCtx.moveTo(left, top + d * frac);
        cropCtx.lineTo(left + d, top + d * frac);
        cropCtx.stroke();
      }
      cropCtx.restore();
    }

    // Crisp Apple-blue circular crop bezel + subtle white inner hairline
    cropCtx.beginPath();
    cropCtx.arc(circleX, circleY, radius, 0, Math.PI * 2);
    cropCtx.strokeStyle = dragging ? "#409cff" : "#0a84ff";
    cropCtx.lineWidth = 2.5;
    cropCtx.stroke();

    cropCtx.beginPath();
    cropCtx.arc(circleX, circleY, Math.max(2, radius - 2), 0, Math.PI * 2);
    cropCtx.strokeStyle = "rgba(255, 255, 255, 0.55)";
    cropCtx.lineWidth = 1;
    cropCtx.stroke();
  };

  const renderStatic = () => {
    drawCropper();
    renderCroppedTo(nextCtx, currentImage);
    if (!fxAnim) blitToBadge(nextBuf);
  };

  const stepTransition = (now) => {
    fxRaf = 0;
    if (!fxAnim) return;
    const elapsed = now - fxAnim.start;
    const t = fxAnim.duration <= 0 ? 1 : clamp01(elapsed / fxAnim.duration);

    compCtx.globalAlpha = 1;
    compCtx.fillStyle = "#000";
    compCtx.fillRect(0, 0, 512, 512);

    if (fxAnim.mode === "fade") {
      const b = fadeBrightness(t);
      drawDim(compCtx, t < 130 / 300 ? prevBuf : nextBuf, b);
    } else if (fxAnim.mode === "slide") {
      drawSlide(compCtx, prevBuf, nextBuf, easeUnit(t) * 512);
    } else if (fxAnim.mode === "ripple") {
      drawRipple(compCtx, prevBuf, nextBuf, t * 512);
    } else {
      compCtx.drawImage(nextBuf, 0, 0);
    }

    blitToBadge(compBuf);
    if (t < 1) {
      fxRaf = requestAnimationFrame(stepTransition);
    } else {
      fxAnim = null;
      blitToBadge(nextBuf);
    }
  };

  const triggerTransition = (nextImg, mode = activeFx) => {
    if (!nextImg || !nextImg.naturalWidth) return;
    // Snapshot current badge image into prevBuf before switching
    prevCtx.clearRect(0, 0, 512, 512);
    if (currentImage && currentImage.naturalWidth) {
      prevCtx.drawImage(nextBuf, 0, 0);
    }
    currentImage = nextImg;
    cx = 0.5;
    cy = 0.5;
    drawCropper();
    renderCroppedTo(nextCtx, currentImage);

    const duration = reduced.matches ? 0 : (FX_META[mode]?.duration ?? 300);
    if (duration <= 0 || !prevBuf.width) {
      fxAnim = null;
      if (fxRaf) {
        cancelAnimationFrame(fxRaf);
        fxRaf = 0;
      }
      blitToBadge(nextBuf);
      return;
    }
    fxAnim = { mode, start: performance.now(), duration };
    if (!fxRaf) fxRaf = requestAnimationFrame(stepTransition);
  };

  const selectDemo = (index, fxMode = activeFx) => {
    activeDemoIndex = ((index % DEMO_SOURCES.length) + DEMO_SOURCES.length) % DEMO_SOURCES.length;
    customImage = null;
    thumbButtons.forEach((btn, i) => btn.classList.toggle("is-active", i === activeDemoIndex));
    ensureDemoImage(activeDemoIndex, (img) => {
      if (customImage) return;
      triggerTransition(img, fxMode);
    });
  };

  thumbButtons.forEach((btn) => {
    btn.addEventListener("click", () => {
      selectDemo(Number(btn.dataset.demoIndex), activeFx);
    });
  });

  fxButtons.forEach((btn) => {
    btn.addEventListener("click", () => {
      const mode = btn.dataset.studioFx;
      activeFx = mode;
      fxButtons.forEach((b) => b.classList.toggle("is-active", b === btn));
      if (fxLabel && FX_META[mode]) fxLabel.textContent = FX_META[mode].label;
      // Switch to next sample image using the chosen transition so user immediately sees it live!
      selectDemo(activeDemoIndex + 1, mode);
    });
  });

  zoomInput.addEventListener("input", () => {
    zoom = Number(zoomInput.value);
    zoomOut.textContent = `${zoom.toFixed(2)}×`;
    renderStatic();
  });

  brightInput.addEventListener("input", () => {
    brightness = Number(brightInput.value);
    brightOut.textContent = `${brightness} / 180`;
    if (!fxAnim) blitToBadge(nextBuf);
  });

  fileInput.addEventListener("change", () => {
    const file = fileInput.files && fileInput.files[0];
    if (!file) return;
    if (customObjectUrl) URL.revokeObjectURL(customObjectUrl);
    customObjectUrl = URL.createObjectURL(file);
    const img = new Image();
    img.onload = () => {
      customImage = img;
      thumbButtons.forEach((btn) => btn.classList.remove("is-active"));
      zoom = 1.05;
      zoomInput.value = String(zoom);
      zoomOut.textContent = `${zoom.toFixed(2)}×`;
      wrap.classList.add("has-interacted");
      triggerTransition(img, activeFx);
    };
    img.src = customObjectUrl;
    fileInput.value = "";
  });

  // Pointer drag inside the circular cropper
  wrap.addEventListener("pointerdown", (event) => {
    if (!currentImage || !layoutRect.w) return;
    dragging = true;
    wrap.classList.add("is-dragging", "has-interacted");
    wrap.setPointerCapture(event.pointerId);
    dragStart = { x: event.clientX, y: event.clientY, cx, cy };
    drawCropper();
  });

  wrap.addEventListener("pointermove", (event) => {
    if (!dragging || !dragStart || !layoutRect.w) return;
    const rect = cropCanvas.getBoundingClientRect();
    const scaleX = cropCanvas.width / Math.max(rect.width, 1);
    const scaleY = cropCanvas.height / Math.max(rect.height, 1);
    const dx = (event.clientX - dragStart.x) * scaleX;
    const dy = (event.clientY - dragStart.y) * scaleY;
    cx = dragStart.cx + dx / layoutRect.w;
    cy = dragStart.cy + dy / layoutRect.h;
    renderStatic();
  });

  const endDrag = () => {
    if (!dragging) return;
    dragging = false;
    dragStart = null;
    wrap.classList.remove("is-dragging");
    drawCropper();
  };
  wrap.addEventListener("pointerup", endDrag);
  wrap.addEventListener("pointercancel", endDrag);

  // Initial load of sample 01 (and pre-warm 02 for instant transition click)
  ensureDemoImage(0, (img) => {
    currentImage = img;
    renderStatic();
    ensureDemoImage(1, () => {});
  });
}
