/**
 * Pause for pages without their own time control (design §8.5): pauses running Web Animations
 * (CSS animations and transitions included) and playing <video> / <audio>, and resumes exactly those.
 * requestAnimationFrame loops and timers cannot be stopped this way.
 */
export function createDomTimeHost(options = {}) {
  const doc = options.document ?? globalThis.document;
  let paused = false;
  let animations = [];
  let media = [];
  return {
    pause() {
      if (paused) return;
      paused = true;
      animations = (typeof doc.getAnimations === 'function' ? doc.getAnimations() : []).filter((item) => item.playState === 'running');
      for (const item of animations) item.pause();
      media = Array.from(doc.querySelectorAll('video, audio')).filter((item) => !item.paused);
      for (const item of media) item.pause();
    },
    resume() {
      if (!paused) return;
      paused = false;
      for (const item of animations) {
        if (item.playState === 'paused') item.play();
      }
      for (const item of media) void item.play()?.catch?.(() => {});
      animations = [];
      media = [];
    },
    isPaused: () => paused,
  };
}
