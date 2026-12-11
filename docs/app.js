import {
  CskBurner,
  BurnError,
  FLASH_ADDR,
  FLASH_LIMITS,
  md5Bytes,
  toHex,
  formatSerialError,
} from './cskburn.js';

// ---------------------------------------------------------------------------
// Default Manifest Fallback (used if ./firmware/manifest.json is unavailable)
// ---------------------------------------------------------------------------
const DEFAULT_MANIFEST = {
  version: 'Ultra 62',
  updated: null,
  burner: {
    file: 'burner_venus.bin',
    size: null,
    md5: null,
  },
  dsp: {
    file: 'dsp_firmware.bin',
    address: FLASH_ADDR.DSP,
    size: 466832,
    md5: null,
  },
  variants: [
    {
      id: 'full',
      name: 'Ultra 62 Full',
      badge: 'Recommended',
      tagline: 'All Modes + Digital Voice + TX',
      description:
        'FM, Band Scope, APRS RX/TX, P25 Phase 1 + Trunking + Voice/TX, YSF DN/VW + TX, DMR Voice/TX, TETRA, NXDN, and M17.',
      file: 'ultra62-full.bin',
      address: FLASH_ADDR.FIRMWARE,
      size: null,
      md5: null,
    },
    {
      id: 'novoice',
      name: 'Ultra 62 No-Voice',
      badge: 'Patent-Free',
      tagline: 'All Modes without AMBE/IMBE Vocoders',
      description:
        'FM, Band Scope, APRS RX/TX, M17, TETRA, plus P25, YSF, DMR, and NXDN digital metadata without vocoder audio.',
      file: 'ultra62-novoice.bin',
      address: FLASH_ADDR.FIRMWARE,
      size: null,
      md5: null,
    },
  ],
};

// ---------------------------------------------------------------------------
// Application State
// ---------------------------------------------------------------------------
const state = {
  serialSupported: typeof navigator !== 'undefined' && 'serial' in navigator,
  busy: false,
  manifest: structuredClone(DEFAULT_MANIFEST),
  selectedVariant: 'full', // 'full' | 'novoice' | 'custom'
  customFirmware: null, // { name: string, bytes: Uint8Array } | null
  channelsFile: null, // { name: string, bytes: Uint8Array, hasChlsMagic: boolean } | null
  restoreFile: null, // { name: string, bytes: Uint8Array } | null
  lastBackupUrl: null,
  logLines: [],
};

// ---------------------------------------------------------------------------
// DOM References
// ---------------------------------------------------------------------------
const $ = (id) => document.getElementById(id);

const els = {
  browserBanner: $('browser-banner'),
  btnBackup: $('btn-backup'),
  btnRestore: $('btn-restore'),
  btnFlash: $('btn-flash'),

  restoreFileInput: $('restore-file-input'),
  restoreFileMeta: $('restore-file-meta'),

  backupProgressBox: $('backup-progress-box'),
  backupStatusText: $('backup-status-text'),
  backupEtaText: $('backup-eta-text'),
  backupProgressBarWrap: $('backup-progress-bar-wrap'),
  backupProgressFill: $('backup-progress-fill'),
  backupBytesText: $('backup-bytes-text'),
  backupPctText: $('backup-pct-text'),
  backupResult: $('backup-result'),

  variantCards: Array.from(document.querySelectorAll('.variant-card')),
  variantRadios: Array.from(document.querySelectorAll('input[name="fw-variant"]')),
  customFwBox: $('custom-fw-box'),
  customFwInput: $('custom-fw-input'),
  customFwMeta: $('custom-fw-meta'),
  variantCustomMeta: $('variant-custom-meta'),

  chkIncludeDsp: $('chk-include-dsp'),
  dspHelperText: $('dsp-helper-text'),

  channelsFileInput: $('channels-file-input'),
  channelsFileMeta: $('channels-file-meta'),
  btnClearChannels: $('btn-clear-channels'),

  flashPlanSummary: $('flash-plan-summary'),
  flashPhases: $('flash-phases'),
  flashProgressBox: $('flash-progress-box'),
  flashStatusText: $('flash-status-text'),
  flashEtaText: $('flash-eta-text'),
  flashProgressBarWrap: $('flash-progress-bar-wrap'),
  flashProgressFill: $('flash-progress-fill'),
  flashBytesText: $('flash-bytes-text'),
  flashPctText: $('flash-pct-text'),
  flashResult: $('flash-result'),

  logDetails: $('log-details'),
  logCount: $('log-count'),
  activityLog: $('activity-log'),
  btnCopyLog: $('btn-copy-log'),
  btnClearLog: $('btn-clear-log'),
};

// ---------------------------------------------------------------------------
// Formatting Helpers
// ---------------------------------------------------------------------------
function formatBytes(bytes) {
  if (bytes >= 1048576) return `${(bytes / 1048576).toFixed(2)} MB`;
  if (bytes >= 1024) return `${(bytes / 1024).toFixed(1)} KB`;
  return `${bytes} B`;
}

function formatAddr(addr) {
  return `0x${addr.toString(16).toUpperCase().padStart(6, '0')}`;
}

function formatDuration(seconds) {
  if (!Number.isFinite(seconds) || seconds < 0) return '';
  const s = Math.ceil(seconds);
  if (s < 60) return `~${s}s left`;
  const m = Math.floor(s / 60);
  const rem = s % 60;
  return `~${m}m ${String(rem).padStart(2, '0')}s left`;
}

function todayDateStamp() {
  const d = new Date();
  const y = d.getFullYear();
  const m = String(d.getMonth() + 1).padStart(2, '0');
  const day = String(d.getDate()).padStart(2, '0');
  return `${y}-${m}-${day}`;
}

function escapeHtml(str) {
  return String(str)
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;');
}

function hasChlsMagic(bytes) {
  return (
    bytes.length >= 4 &&
    bytes[0] === 0x43 && // C
    bytes[1] === 0x48 && // H
    bytes[2] === 0x4c && // L
    bytes[3] === 0x53    // S
  );
}

// ---------------------------------------------------------------------------
// Activity Log
// ---------------------------------------------------------------------------
function appendLog(message) {
  const now = new Date();
  const stamp = [now.getHours(), now.getMinutes(), now.getSeconds()]
    .map((n) => String(n).padStart(2, '0'))
    .join(':');
  state.logLines.push(`[${stamp}] ${message}`);
  els.activityLog.textContent = state.logLines.join('\n');
  els.activityLog.scrollTop = els.activityLog.scrollHeight;
  const count = state.logLines.length;
  els.logCount.textContent = `${count} ${count === 1 ? 'entry' : 'entries'}`;
}

function clearLog() {
  state.logLines = [];
  els.activityLog.textContent = 'Log cleared.';
  els.logCount.textContent = '0 entries';
}

// ---------------------------------------------------------------------------
// Busy State & Safety Lock
// ---------------------------------------------------------------------------
function setBusy(busy) {
  state.busy = busy;
  updateActionButtons();
}

function updateActionButtons() {
  const blocked = !state.serialSupported || state.busy;
  els.btnBackup.disabled = blocked;
  els.btnFlash.disabled = blocked;
  els.btnRestore.disabled = blocked || !state.restoreFile;

  for (const radio of els.variantRadios) {
    radio.disabled = state.busy;
  }
  els.chkIncludeDsp.disabled = state.busy;
  els.customFwInput.disabled = state.busy;
  els.channelsFileInput.disabled = state.busy;
  els.restoreFileInput.disabled = state.busy;
}

window.addEventListener('beforeunload', (e) => {
  if (!state.busy) return;
  e.preventDefault();
  e.returnValue = '';
});

// ---------------------------------------------------------------------------
// Progress & Phase UI Helpers
// ---------------------------------------------------------------------------
function createProgressController(prefix) {
  const box = els[`${prefix}ProgressBox`];
  const statusEl = els[`${prefix}StatusText`];
  const etaEl = els[`${prefix}EtaText`];
  const barWrap = els[`${prefix}ProgressBarWrap`];
  const fillEl = els[`${prefix}ProgressFill`];
  const bytesEl = els[`${prefix}BytesText`];
  const pctEl = els[`${prefix}PctText`];

  let transferStartMs = 0;

  return {
    show(statusText) {
      box.classList.remove('hidden');
      fillEl.classList.remove('done', 'error');
      fillEl.style.width = '0%';
      barWrap.setAttribute('aria-valuenow', '0');
      statusEl.textContent = statusText;
      etaEl.textContent = '';
      bytesEl.textContent = '';
      pctEl.textContent = '0%';
      transferStartMs = 0;
    },
    startTimer() {
      transferStartMs = performance.now();
    },
    update({ status, current, total, showEta = true }) {
      if (status !== undefined) statusEl.textContent = status;
      const pct = total > 0 ? Math.min(100, Math.max(0, (current / total) * 100)) : 0;
      const pctRounded = Math.round(pct);
      fillEl.style.width = `${pct.toFixed(1)}%`;
      barWrap.setAttribute('aria-valuenow', String(pctRounded));
      pctEl.textContent = `${pctRounded}%`;
      if (total > 0) {
        bytesEl.textContent = `${formatBytes(current)} / ${formatBytes(total)}`;
      }
      if (showEta && transferStartMs > 0 && current > 4096 && current < total) {
        const elapsedSec = (performance.now() - transferStartMs) / 1000;
        const rate = current / elapsedSec;
        if (rate > 0) {
          etaEl.textContent = formatDuration((total - current) / rate);
        }
      } else if (current >= total && total > 0) {
        etaEl.textContent = '';
      }
    },
    complete(statusText) {
      fillEl.classList.add('done');
      fillEl.style.width = '100%';
      barWrap.setAttribute('aria-valuenow', '100');
      statusEl.textContent = statusText;
      etaEl.textContent = '';
      pctEl.textContent = '100%';
    },
    fail(statusText) {
      fillEl.classList.add('error');
      statusEl.textContent = statusText;
      etaEl.textContent = '';
    },
  };
}

const PHASE_ORDER = ['connect', 'burner', 'write', 'verify', 'done'];

function setFlashPhase(activePhase, isError = false) {
  els.flashPhases.classList.remove('hidden');
  const activeIdx = PHASE_ORDER.indexOf(activePhase);
  const items = els.flashPhases.querySelectorAll('li');
  items.forEach((li) => {
    const phase = li.dataset.phase;
    const idx = PHASE_ORDER.indexOf(phase);
    li.classList.remove('active', 'done', 'error');
    if (activePhase === 'done') {
      li.classList.add('done');
    } else if (idx < activeIdx) {
      li.classList.add('done');
    } else if (idx === activeIdx) {
      li.classList.add(isError ? 'error' : 'active');
    }
  });
}

function showResult(container, kind, html) {
  container.classList.remove('hidden', 'success', 'error');
  container.classList.add(kind);
  container.innerHTML = html;
}

function hideResult(container) {
  container.classList.add('hidden');
  container.classList.remove('success', 'error');
  container.innerHTML = '';
}

// ---------------------------------------------------------------------------
// Manifest Loading & Firmware Selection UI
// ---------------------------------------------------------------------------
function getManifestVariant(id) {
  return state.manifest.variants.find((v) => v.id === id) || null;
}

async function loadManifest() {
  try {
    const res = await fetch('./firmware/manifest.json', { cache: 'no-cache' });
    if (!res.ok) throw new Error(`HTTP ${res.status}`);
    const data = await res.json();
    if (data && Array.isArray(data.variants)) {
      state.manifest = {
        ...DEFAULT_MANIFEST,
        ...data,
        burner: { ...DEFAULT_MANIFEST.burner, ...(data.burner || {}) },
        dsp: { ...DEFAULT_MANIFEST.dsp, ...(data.dsp || {}) },
      };
    }
  } catch (_) {
    // Graceful fallback to DEFAULT_MANIFEST
  }
  renderManifestMeta();
  updateFlashPlanSummary();
}

function renderManifestMeta() {
  for (const id of ['full', 'novoice']) {
    const variant = getManifestVariant(id);
    if (!variant) continue;

    const nameEl = $(`variant-${id}-name`);
    const badgeEl = $(`variant-${id}-badge`);
    const taglineEl = $(`variant-${id}-tagline`);
    const descEl = $(`variant-${id}-desc`);
    const metaEl = $(`variant-${id}-meta`);

    if (nameEl && variant.name) nameEl.textContent = variant.name;
    if (badgeEl && variant.badge) badgeEl.textContent = variant.badge;
    if (taglineEl && variant.tagline) taglineEl.textContent = variant.tagline;
    if (descEl && variant.description) descEl.textContent = variant.description;
    if (metaEl) {
      const sizeStr = typeof variant.size === 'number' && variant.size > 0
        ? ` · ${formatBytes(variant.size)}`
        : '';
      metaEl.textContent = `${variant.file}${sizeStr}`;
    }
  }

  const dsp = state.manifest.dsp;
  if (dsp && typeof dsp.size === 'number' && dsp.size > 0 && els.dspHelperText) {
    els.dspHelperText.textContent = `Includes ${dsp.file} (${formatBytes(dsp.size)}). Uncheck if you already have Ultra 62 or Super62 installed to flash faster.`;
  }
}

function updateVariantSelectionUI() {
  for (const card of els.variantCards) {
    card.classList.toggle('selected', card.dataset.variant === state.selectedVariant);
  }
  els.customFwBox.classList.toggle('hidden', state.selectedVariant !== 'custom');
  updateFlashPlanSummary();
}

function updateFlashPlanSummary() {
  const parts = [];
  if (els.chkIncludeDsp.checked) {
    parts.push(`DSP Firmware (${formatAddr(FLASH_ADDR.DSP)})`);
  }
  if (state.channelsFile) {
    parts.push(`Channel List (${formatAddr(FLASH_ADDR.CHANNELS)})`);
  }

  if (state.selectedVariant === 'custom') {
    const label = state.customFirmware ? state.customFirmware.name : 'Custom .bin (pick a file above)';
    parts.push(`${label} (${formatAddr(FLASH_ADDR.FIRMWARE)})`);
  } else {
    const v = getManifestVariant(state.selectedVariant);
    parts.push(`${v ? v.name : state.selectedVariant} (${formatAddr(FLASH_ADDR.FIRMWARE)})`);
  }

  els.flashPlanSummary.textContent = `Will write: ${parts.join(' \u2192 ')}`;
}

// ---------------------------------------------------------------------------
// Remote Binary Fetcher (with optional manifest MD5 verification)
// ---------------------------------------------------------------------------
async function fetchFirmwareBinary(fileName, expectedMd5, friendlyLabel) {
  const url = `./firmware/${encodeURIComponent(fileName)}`;
  appendLog(`Downloading ${friendlyLabel} (${fileName})...`);
  let res;
  try {
    res = await fetch(url, { cache: 'no-cache' });
  } catch (err) {
    throw new BurnError(
      `Could not download ${friendlyLabel} (${fileName}). Check your internet connection and try again.`,
      'FETCH_FAILED'
    );
  }

  if (!res.ok) {
    throw new BurnError(
      `${friendlyLabel} (${fileName}) is not available on the server yet (HTTP ${res.status}).`,
      'FETCH_HTTP_ERROR'
    );
  }

  const bytes = new Uint8Array(await res.arrayBuffer());
  if (bytes.length === 0) {
    throw new BurnError(`${friendlyLabel} (${fileName}) is empty.`, 'EMPTY_BINARY');
  }

  if (expectedMd5 && typeof expectedMd5 === 'string') {
    const actualMd5 = toHex(md5Bytes(bytes));
    if (actualMd5 !== expectedMd5.toLowerCase()) {
      throw new BurnError(
        `Downloaded ${friendlyLabel} failed integrity check (expected ${expectedMd5.toLowerCase()}, got ${actualMd5}). Please refresh the page and try again.`,
        'DOWNLOAD_MD5_MISMATCH'
      );
    }
  }

  return bytes;
}

// ---------------------------------------------------------------------------
// File Input Handlers
// ---------------------------------------------------------------------------
async function handleCustomFirmwareChange(e) {
  const file = e.target.files?.[0];
  if (!file) {
    state.customFirmware = null;
    els.customFwMeta.textContent = 'No custom firmware selected';
    els.customFwMeta.className = 'file-meta';
    els.variantCustomMeta.textContent = 'Max 1,048,576 bytes';
    updateFlashPlanSummary();
    return;
  }

  if (file.size === 0 || file.size > FLASH_LIMITS.FIRMWARE_MAX) {
    state.customFirmware = null;
    els.customFwMeta.textContent = `Invalid size (${file.size.toLocaleString()} bytes) — must be 1 to ${FLASH_LIMITS.FIRMWARE_MAX.toLocaleString()} bytes.`;
    els.customFwMeta.className = 'file-meta invalid';
    updateFlashPlanSummary();
    return;
  }

  const bytes = new Uint8Array(await file.arrayBuffer());
  state.customFirmware = { name: file.name, bytes };
  els.customFwMeta.textContent = `${file.name} (${formatBytes(bytes.length)}) — Ready`;
  els.customFwMeta.className = 'file-meta valid';
  els.variantCustomMeta.textContent = `${file.name} · ${formatBytes(bytes.length)}`;
  updateFlashPlanSummary();
}

async function handleChannelsFileChange(e) {
  const file = e.target.files?.[0];
  if (!file) {
    clearChannelsFile();
    return;
  }

  if (file.size === 0 || file.size > FLASH_LIMITS.CHANNELS_MAX) {
    state.channelsFile = null;
    els.channelsFileMeta.textContent = `Invalid size (${file.size.toLocaleString()} bytes) — max is ${FLASH_LIMITS.CHANNELS_MAX.toLocaleString()} bytes (64 KB).`;
    els.channelsFileMeta.className = 'file-meta invalid';
    els.btnClearChannels.classList.remove('hidden');
    updateFlashPlanSummary();
    return;
  }

  const bytes = new Uint8Array(await file.arrayBuffer());
  const validMagic = hasChlsMagic(bytes);
  state.channelsFile = { name: file.name, bytes, hasChlsMagic: validMagic };

  if (validMagic) {
    els.channelsFileMeta.textContent = `${file.name} (${formatBytes(bytes.length)}) — Valid CHLS channel list`;
    els.channelsFileMeta.className = 'file-meta valid';
  } else {
    els.channelsFileMeta.textContent = `${file.name} (${formatBytes(bytes.length)}) — Note: no "CHLS" header detected; double-check this is a channel list file`;
    els.channelsFileMeta.className = 'file-meta warn';
  }
  els.btnClearChannels.classList.remove('hidden');
  updateFlashPlanSummary();
}

function clearChannelsFile() {
  state.channelsFile = null;
  els.channelsFileInput.value = '';
  els.channelsFileMeta.textContent = 'None selected (keeps existing channels)';
  els.channelsFileMeta.className = 'file-meta';
  els.btnClearChannels.classList.add('hidden');
  updateFlashPlanSummary();
}

async function handleRestoreFileChange(e) {
  const file = e.target.files?.[0];
  if (!file) {
    state.restoreFile = null;
    els.restoreFileMeta.textContent = 'No file selected';
    els.restoreFileMeta.className = 'file-meta';
    updateActionButtons();
    return;
  }

  if (file.size !== FLASH_LIMITS.FULL_SIZE) {
    state.restoreFile = null;
    els.restoreFileMeta.textContent = `Wrong size (${file.size.toLocaleString()} bytes) — backup must be exactly ${FLASH_LIMITS.FULL_SIZE.toLocaleString()} bytes (4 MB).`;
    els.restoreFileMeta.className = 'file-meta invalid';
    updateActionButtons();
    return;
  }

  const bytes = new Uint8Array(await file.arrayBuffer());
  state.restoreFile = { name: file.name, bytes };
  els.restoreFileMeta.textContent = `${file.name} (4.00 MB) — Ready to restore`;
  els.restoreFileMeta.className = 'file-meta valid';
  updateActionButtons();
}

// ---------------------------------------------------------------------------
// Backup (4 MB Read + Hardware MD5 Verification)
// ---------------------------------------------------------------------------
function triggerBlobDownload(url, filename) {
  const a = document.createElement('a');
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  a.remove();
}

async function runBackup() {
  if (!state.serialSupported || state.busy) return;

  hideResult(els.backupResult);
  let port;
  try {
    // Must be called synchronously from user gesture
    port = await navigator.serial.requestPort();
  } catch (err) {
    if (err && err.name === 'NotFoundError') return; // User cancelled port picker
    showResult(els.backupResult, 'error', `<div class="result-title">Could not select port</div>${escapeHtml(formatSerialError(err))}`);
    return;
  }

  setBusy(true);
  const progress = createProgressController('backup');
  progress.show('Preparing RAM burner...');
  appendLog('--- Starting 4 MB radio backup ---');

  const burner = new CskBurner({ onLog: appendLog });
  try {
    const burnerBytes = await fetchFirmwareBinary(
      state.manifest.burner.file,
      state.manifest.burner.md5,
      'RAM burner'
    );

    progress.update({ status: 'Connecting to radio in Burn Mode...', current: 0, total: 100, showEta: false });
    await burner.connect(port);

    progress.update({ status: 'Loading RAM burner...', current: 0, total: burnerBytes.length, showEta: false });
    await burner.loadBurner(burnerBytes, {
      onProgress: (sent, total) => {
        progress.update({ status: 'Loading RAM burner...', current: sent, total, showEta: false });
      },
    });

    progress.startTimer();
    const { data, md5 } = await burner.readAndVerify(FLASH_ADDR.FULL, FLASH_LIMITS.FULL_SIZE, {
      onProgress: (read, total) => {
        progress.update({ status: 'Backing up 4 MB radio flash...', current: read, total, showEta: true });
      },
      onVerifyStart: () => {
        progress.update({
          status: 'Verifying backup MD5 with radio hardware...',
          current: FLASH_LIMITS.FULL_SIZE,
          total: FLASH_LIMITS.FULL_SIZE,
          showEta: false,
        });
      },
    });

    const filename = `c62-backup-${todayDateStamp()}.bin`;
    if (state.lastBackupUrl) URL.revokeObjectURL(state.lastBackupUrl);
    const blob = new Blob([data], { type: 'application/octet-stream' });
    state.lastBackupUrl = URL.createObjectURL(blob);
    triggerBlobDownload(state.lastBackupUrl, filename);

    progress.complete('Backup complete & verified!');
    appendLog(`Saved backup as ${filename} (MD5: ${md5}).`);

    showResult(
      els.backupResult,
      'success',
      `
        <div class="result-title">Backup Complete &amp; MD5 Verified</div>
        <div>
          Your 4&nbsp;MB stock backup (<code>${escapeHtml(filename)}</code>) has been downloaded. Keep it in a safe place!
          <br><strong>Next:</strong> Turn the radio OFF and re-enter Burn Mode before flashing Ultra 62 in Step 3.
        </div>
        <div class="result-hashes">MD5 (0x000000 &ndash; 0x3FFFFF): ${escapeHtml(md5)}</div>
        <div class="result-actions">
          <button type="button" id="btn-redownload-backup" class="btn btn-secondary">Download Again</button>
        </div>
      `
    );

    const redownloadBtn = $('btn-redownload-backup');
    if (redownloadBtn) {
      redownloadBtn.addEventListener('click', () => {
        if (state.lastBackupUrl) triggerBlobDownload(state.lastBackupUrl, filename);
      });
    }
  } catch (err) {
    const msg = formatSerialError(err);
    appendLog(`ERROR: ${msg}`);
    progress.fail('Backup failed');
    els.logDetails.open = true;
    showResult(
      els.backupResult,
      'error',
      `<div class="result-title">Backup Failed</div><div>${escapeHtml(msg)}</div>`
    );
  } finally {
    await burner.disconnect();
    setBusy(false);
  }
}

// ---------------------------------------------------------------------------
// Restore (4 MB Full Write + Hardware MD5 Verification)
// ---------------------------------------------------------------------------
async function runRestore() {
  if (!state.serialSupported || state.busy || !state.restoreFile) return;

  const confirmed = window.confirm(
    `Restore "${state.restoreFile.name}" (4 MB) to your radio?\n\nThis overwrites the entire flash memory (firmware, DSP, channels, and calibration). Make sure your radio is in Burn Mode.`
  );
  if (!confirmed) return;

  hideResult(els.backupResult);
  let port;
  try {
    port = await navigator.serial.requestPort();
  } catch (err) {
    if (err && err.name === 'NotFoundError') return;
    showResult(els.backupResult, 'error', `<div class="result-title">Could not select port</div>${escapeHtml(formatSerialError(err))}`);
    return;
  }

  setBusy(true);
  const progress = createProgressController('backup');
  progress.show('Preparing RAM burner...');
  appendLog(`--- Starting 4 MB restore (${state.restoreFile.name}) ---`);

  const burner = new CskBurner({ onLog: appendLog });
  try {
    const burnerBytes = await fetchFirmwareBinary(
      state.manifest.burner.file,
      state.manifest.burner.md5,
      'RAM burner'
    );

    progress.update({ status: 'Connecting to radio in Burn Mode...', current: 0, total: 100, showEta: false });
    await burner.connect(port);

    progress.update({ status: 'Loading RAM burner...', current: 0, total: burnerBytes.length, showEta: false });
    await burner.loadBurner(burnerBytes, {
      onProgress: (sent, total) => {
        progress.update({ status: 'Loading RAM burner...', current: sent, total, showEta: false });
      },
    });

    progress.startTimer();
    const { md5 } = await burner.writeAndVerify(FLASH_ADDR.FULL, state.restoreFile.bytes, {
      onProgress: (sent, total) => {
        progress.update({ status: 'Restoring 4 MB backup to flash...', current: sent, total, showEta: true });
      },
      onVerifyStart: () => {
        progress.update({
          status: 'Verifying restored 4 MB flash MD5...',
          current: FLASH_LIMITS.FULL_SIZE,
          total: FLASH_LIMITS.FULL_SIZE,
          showEta: false,
        });
      },
    });

    progress.complete('Stock backup restored & verified!');
    appendLog(`Restore complete (MD5: ${md5}).`);
    showResult(
      els.backupResult,
      'success',
      `
        <div class="result-title">Backup Restored &amp; MD5 Verified</div>
        <div>Done! Turn your radio <strong>OFF</strong>, unplug the cable, and turn it back <strong>ON</strong>.</div>
        <div class="result-hashes">MD5 (0x000000 &ndash; 0x3FFFFF): ${escapeHtml(md5)}</div>
      `
    );
  } catch (err) {
    const msg = formatSerialError(err);
    appendLog(`ERROR: ${msg}`);
    progress.fail('Restore failed');
    els.logDetails.open = true;
    showResult(
      els.backupResult,
      'error',
      `<div class="result-title">Restore Failed</div><div>${escapeHtml(msg)}</div>`
    );
  } finally {
    await burner.disconnect();
    setBusy(false);
  }
}

// ---------------------------------------------------------------------------
// Flash Ultra 62 Firmware (DSP -> Optional Channels -> Firmware last)
// ---------------------------------------------------------------------------
async function runFlash() {
  if (!state.serialSupported || state.busy) return;

  hideResult(els.flashResult);

  // Validate local selections before requesting serial port
  if (state.selectedVariant === 'custom' && !state.customFirmware) {
    showResult(
      els.flashResult,
      'error',
      `<div class="result-title">No custom firmware selected</div><div>Please choose a local <code>.bin</code> firmware file (up to 1&nbsp;MB) first.</div>`
    );
    return;
  }

  let port;
  try {
    port = await navigator.serial.requestPort();
  } catch (err) {
    if (err && err.name === 'NotFoundError') return;
    showResult(els.flashResult, 'error', `<div class="result-title">Could not select port</div>${escapeHtml(formatSerialError(err))}`);
    return;
  }

  setBusy(true);
  const progress = createProgressController('flash');
  let currentPhase = 'connect';
  setFlashPhase('connect');
  progress.show('Downloading firmware files...');
  appendLog('--- Starting Ultra 62 flash ---');

  const burner = new CskBurner({ onLog: appendLog });
  try {
    // 1. Gather all binaries before touching the radio's flash
    const burnerBytes = await fetchFirmwareBinary(
      state.manifest.burner.file,
      state.manifest.burner.md5,
      'RAM burner'
    );

    /** @type {Array<{ label: string, addr: number, bytes: Uint8Array }>} */
    const writeQueue = [];

    // Order: DSP (0x100000) -> Optional Channels (0x2C0000) -> Firmware (0x000000) last!
    if (els.chkIncludeDsp.checked) {
      const dspBytes = await fetchFirmwareBinary(
        state.manifest.dsp.file,
        state.manifest.dsp.md5,
        'DSP Firmware'
      );
      writeQueue.push({
        label: 'DSP Firmware',
        addr: FLASH_ADDR.DSP,
        bytes: dspBytes,
      });
    }

    if (state.channelsFile) {
      writeQueue.push({
        label: `Channel List (${state.channelsFile.name})`,
        addr: FLASH_ADDR.CHANNELS,
        bytes: state.channelsFile.bytes,
      });
    }

    if (state.selectedVariant === 'custom') {
      writeQueue.push({
        label: `Custom Firmware (${state.customFirmware.name})`,
        addr: FLASH_ADDR.FIRMWARE,
        bytes: state.customFirmware.bytes,
      });
    } else {
      const variant = getManifestVariant(state.selectedVariant);
      if (!variant) {
        throw new BurnError('Selected firmware variant was not found in manifest.', 'BAD_VARIANT');
      }
      const fwBytes = await fetchFirmwareBinary(variant.file, variant.md5, variant.name);
      if (fwBytes.length > FLASH_LIMITS.FIRMWARE_MAX) {
        throw new BurnError(
          `${variant.name} is ${fwBytes.length.toLocaleString()} bytes, exceeding the 1 MB firmware slot.`,
          'FW_TOO_LARGE'
        );
      }
      writeQueue.push({
        label: variant.name,
        addr: FLASH_ADDR.FIRMWARE,
        bytes: fwBytes,
      });
    }

    // 2. Connect & sync with CSK6 bootloader
    currentPhase = 'connect';
    setFlashPhase('connect');
    progress.update({ status: 'Connecting to radio in Burn Mode...', current: 0, total: 100, showEta: false });
    await burner.connect(port);

    // 3. Load RAM burner
    currentPhase = 'burner';
    setFlashPhase('burner');
    progress.update({ status: 'Loading RAM burner...', current: 0, total: burnerBytes.length, showEta: false });
    await burner.loadBurner(burnerBytes, {
      onProgress: (sent, total) => {
        progress.update({ status: 'Loading RAM burner...', current: sent, total, showEta: false });
      },
    });

    // 4. Write & verify each region in safe order
    const totalWriteBytes = writeQueue.reduce((sum, item) => sum + item.bytes.length, 0);
    let completedBytes = 0;
    const verifiedResults = [];

    progress.startTimer();
    for (const item of writeQueue) {
      currentPhase = 'write';
      setFlashPhase('write');
      const { md5 } = await burner.writeAndVerify(item.addr, item.bytes, {
        onProgress: (sent) => {
          progress.update({
            status: `Writing ${item.label} (${formatAddr(item.addr)})...`,
            current: completedBytes + sent,
            total: totalWriteBytes,
            showEta: true,
          });
        },
        onVerifyStart: () => {
          currentPhase = 'verify';
          setFlashPhase('verify');
          progress.update({
            status: `Verifying ${item.label} MD5...`,
            current: completedBytes + item.bytes.length,
            total: totalWriteBytes,
            showEta: false,
          });
        },
      });
      completedBytes += item.bytes.length;
      verifiedResults.push({ label: item.label, addr: item.addr, md5, size: item.bytes.length });
    }

    // 5. Done!
    currentPhase = 'done';
    setFlashPhase('done');
    progress.complete('All regions written & MD5 verified!');
    appendLog('Flash finished successfully!');

    const hashLines = verifiedResults
      .map((r) => `${formatAddr(r.addr)}  ${r.label} (${formatBytes(r.size)})  MD5: ${r.md5}`)
      .join('\n');

    showResult(
      els.flashResult,
      'success',
      `
        <div class="result-title">Ultra 62 Flash Complete!</div>
        <div>
          <strong>Next step:</strong> Turn the radio <strong>OFF</strong>, unplug the cable, and turn it back <strong>ON</strong> &mdash;
          you should see the <strong>ULTRA 62</strong> splash screen!
        </div>
        <div class="result-hashes">${escapeHtml(hashLines)}</div>
      `
    );
  } catch (err) {
    const msg = formatSerialError(err);
    appendLog(`ERROR: ${msg}`);
    setFlashPhase(currentPhase, true);
    progress.fail('Flashing stopped');
    els.logDetails.open = true;
    showResult(
      els.flashResult,
      'error',
      `<div class="result-title">Flashing Failed</div><div>${escapeHtml(msg)}</div>`
    );
  } finally {
    await burner.disconnect();
    setBusy(false);
  }
}

// ---------------------------------------------------------------------------
// Initialization & Event Wiring
// ---------------------------------------------------------------------------
function init() {
  if (!state.serialSupported) {
    els.browserBanner.classList.remove('hidden');
    for (const btn of document.querySelectorAll('[data-serial-action]')) {
      btn.title = 'Requires desktop Chrome, Edge, or Opera with Web Serial support';
    }
    appendLog('Web Serial API not detected in this browser. Open in desktop Chrome, Edge, or Opera.');
  } else {
    appendLog('Ready. Put your Retevis C62 in Burn Mode to begin.');
  }

  for (const radio of els.variantRadios) {
    radio.addEventListener('change', () => {
      if (radio.checked) {
        state.selectedVariant = radio.value;
        updateVariantSelectionUI();
      }
    });
  }

  els.chkIncludeDsp.addEventListener('change', updateFlashPlanSummary);
  els.customFwInput.addEventListener('change', handleCustomFirmwareChange);
  els.channelsFileInput.addEventListener('change', handleChannelsFileChange);
  els.btnClearChannels.addEventListener('click', clearChannelsFile);
  els.restoreFileInput.addEventListener('change', handleRestoreFileChange);

  els.btnBackup.addEventListener('click', runBackup);
  els.btnRestore.addEventListener('click', runRestore);
  els.btnFlash.addEventListener('click', runFlash);

  els.btnCopyLog.addEventListener('click', async () => {
    try {
      await navigator.clipboard.writeText(els.activityLog.textContent || '');
      els.btnCopyLog.textContent = 'Copied!';
      setTimeout(() => { els.btnCopyLog.textContent = 'Copy Log'; }, 1500);
    } catch (_) {
      els.btnCopyLog.textContent = 'Copy failed';
      setTimeout(() => { els.btnCopyLog.textContent = 'Copy Log'; }, 1500);
    }
  });

  els.btnClearLog.addEventListener('click', clearLog);

  updateVariantSelectionUI();
  updateActionButtons();
  loadManifest();
}

init();
