/**
 * Pause requests owned by the library (design §5.3): `user` (the pause button) and `redline` (auto pause
 * when entering the redline mode). The host is paused while at least one request is alive and resumed
 * when the last one is released. EG-LR-1: only the library's own requests are released; a pause taken by
 * someone else (host.isPaused() without our requests) is shown as「停止中 (他の要求)」and left alone.
 */
export function createPauseControl(host) {
  const reasons = new Set();
  let epoch = 0;
  const canPause = typeof host?.pause === 'function' && typeof host?.resume === 'function';

  function hostPaused() {
    try {
      return Boolean(host?.isPaused?.());
    } catch {
      return false;
    }
  }

  return {
    canPause,
    /** Increases every time the app becomes paused (one shared shot per pause, §6.3). */
    get epoch() { return epoch; },
    has: (reason) => reasons.has(reason),
    get paused() { return reasons.size > 0 || hostPaused(); },
    get pausedByOther() { return reasons.size === 0 && hostPaused(); },
    /** Take a request. Returns false when the host cannot pause (or refused). */
    acquire(reason) {
      if (!canPause) return false;
      if (reasons.has(reason)) return true;
      if (reasons.size === 0) {
        const wasPaused = hostPaused();
        let accepted;
        try {
          accepted = host.pause();
        } catch {
          accepted = false;
        }
        if (accepted === false) return false;
        if (!wasPaused) epoch += 1;
      }
      reasons.add(reason);
      return true;
    },
    /** Release one of our requests (idempotent). */
    release(reason) {
      if (!reasons.delete(reason) || reasons.size > 0) return;
      try {
        host.resume();
      } catch {
        // The host failed to resume; nothing else to release.
      }
    },
    releaseAll() {
      if (reasons.size === 0) return;
      reasons.clear();
      try {
        host.resume();
      } catch {
        // see release()
      }
    },
  };
}
