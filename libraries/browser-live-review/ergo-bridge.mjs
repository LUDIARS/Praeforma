/**
 * The Ergo C bridge as this library sees it (design §5.4): the single name table and the reading of the
 * bridge's answers. Ergo's header `include/ergo/live_review/c_bridge.h` is the source of truth; the host
 * adapter (`ergo-wasm-host.mjs`) does the calls and the memory handling.
 */

/**
 * The single name table: library feature → exported C function (Module property, with Emscripten's `_`).
 * Signatures (C, Ergo `c_bridge.h`):
 *   uint32_t ergo_lr_pause_acquire(const char* reason);                    // 0 = cannot pause
 *   void     ergo_lr_pause_release(uint32_t token);                        // only bridge-issued tokens
 *   int32_t  ergo_lr_is_paused(void);                                       // 1 = paused
 *   int32_t  ergo_lr_jump_targets_json(char* buffer, int32_t capacity);    // JSON [{id,label,layoutId}]
 *   int32_t  ergo_lr_jump(const char* id);                                  // 1 = jumped
 *   int32_t  ergo_lr_boundaries_json(float css_x, float css_y, char* buffer, int32_t capacity);
 *                                       // JSON [{kind,id,path,label,rect:[x,y,w,h],attrs,editable}] innermost first
 *   int32_t  ergo_lr_scene_json(char* buffer, int32_t capacity);           // JSON {layoutId,frameId,name}
 *   int32_t  ergo_lr_viewport_json(char* buffer, int32_t capacity);        // JSON {x,y,width,height,scale}
 *   int32_t  ergo_lr_capture_request(void);                                 // 1 = accepted
 *   int32_t  ergo_lr_capture_poll(int32_t* width, int32_t* height);        // 1 ready, 0 pending, -1 none/failed
 *   int32_t  ergo_lr_capture_copy(uint8_t* buffer, int32_t capacity);      // byte size; copies only when it fits; -1 none
 *   int32_t  ergo_lr_layout_editable(const char* target_id);               // 1 = editable
 *   int32_t  ergo_lr_layout_apply(const char* target_id, float x, float y, float w, float h,
 *                                 char* buffer, int32_t capacity);         // JSON {unit,x,y,w,h}, -1 = refused
 *   void     ergo_lr_layout_revert(const char* target_id);
 *   void     ergo_lr_set_input_capture(int32_t mode);                      // 0 none, 1 pointer, 2 all
 * JSON functions return the JSON length in bytes without the NUL (-1 = no bridge installed). When
 * length + 1 > capacity they write an empty string and the caller retries with length + 1 bytes.
 * Not called by this library: ergo_lr_state_json (diagnostics) and ergo_lr_input_capture (getter).
 */
export const ERGO_BRIDGE = Object.freeze({
  acquirePause: '_ergo_lr_pause_acquire',
  releasePause: '_ergo_lr_pause_release',
  isPaused: '_ergo_lr_is_paused',
  jumpTargets: '_ergo_lr_jump_targets_json',
  jump: '_ergo_lr_jump',
  boundariesAt: '_ergo_lr_boundaries_json',
  scene: '_ergo_lr_scene_json',
  viewport: '_ergo_lr_viewport_json',
  requestCapture: '_ergo_lr_capture_request',
  captureSize: '_ergo_lr_capture_poll',
  captureCopy: '_ergo_lr_capture_copy',
  layoutEditable: '_ergo_lr_layout_editable',
  layoutApply: '_ergo_lr_layout_apply',
  layoutRevert: '_ergo_lr_layout_revert',
  setInputCapture: '_ergo_lr_set_input_capture',
});

/** `ERGO_LR_INPUT_CAPTURE_*` of the header. */
export const INPUT_CAPTURE_CODES = Object.freeze({ none: 0, pointer: 1, all: 2 });

/** Largest JSON answer the adapter reads (bytes, without the NUL). */
export const MAX_BRIDGE_JSON = 1024 * 1024;

/**
 * What to do with a JSON function's return value for a buffer of `capacity` bytes.
 * `read` = the JSON (length bytes + NUL) is in the buffer; `grow` = call again with `capacity` bytes;
 * `none` = no answer (no bridge, empty answer, or larger than the limit).
 */
export function bridgeJsonStep(length, capacity) {
  const size = Number(length);
  if (!Number.isInteger(size) || size <= 0) return { action: 'none' };
  if (size + 1 <= capacity) return { action: 'read', length: size };
  if (size > MAX_BRIDGE_JSON) return { action: 'none' };
  return { action: 'grow', capacity: size + 1 };
}

/** `ergo_lr_capture_poll`'s return value and sizes → `ready` / `pending` / `failed`. */
export function captureStep(code, width, height) {
  const value = Number(code);
  if (value === 0) return 'pending';
  if (value === 1 && width > 0 && height > 0) return 'ready';
  return 'failed';
}

/** `ergo_lr_layout_apply`'s JSON `{unit,x,y,w,h}` → the library's `{ unit, rect: [x, y, w, h] }`, or null. */
export function layoutResultFromBridge(json) {
  if (!json || typeof json !== 'object' || Array.isArray(json)) return null;
  const rect = [json.x, json.y, json.w, json.h].map(Number);
  if (!rect.every(Number.isFinite)) return null;
  const unit = typeof json.unit === 'string' && json.unit ? json.unit.slice(0, 32) : 'px';
  return { unit, rect };
}
