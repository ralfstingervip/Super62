import {
  CskBurner,
  BurnError,
  FLASH_ADDR,
  FLASH_LIMITS,
  md5Bytes,
  toHex,
  formatSerialError,
} from './cskburn.js';

import {
  OPMODE,
  CTCSS_TONES,
  DCS_CODES,
  MAX_IMAGE_SIZE,
  TF_ALARM,
  SAMPLE_CHANNEL_LIST,
  compileChannelList,
  parseChannelListBin,
  parseChannelListHeader,
  exportChannelListHeader,
} from './chlist.js';

import {
  PclinkClient,
  RadioScreenRenderer,
  WebAudioPlayer,
} from './pclink.js';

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
        'FM, Band Scope, APRS RX/TX, P25 Phase 1 + Trunking + TX, D-STAR RX/TX, YSF DN/VW + TX, DMR Voice/TX, NXDN48 TX, TETRA, and M17.',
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
        'FM, Band Scope, APRS RX/TX, M17, TETRA, plus P25, D-STAR, YSF, DMR, and NXDN digital metadata without vocoder audio.',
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
  activeTab: 'flash', // 'flash' | 'channels' | 'monitor'
  busy: false,
  manifest: structuredClone(DEFAULT_MANIFEST),
  selectedVariant: 'full', // 'full' | 'novoice' | 'custom'
  customFirmware: null, // { name: string, bytes: Uint8Array } | null
  channelsFile: null, // { name: string, bytes: Uint8Array, hasValidMagic: boolean } | null
  restoreFile: null, // { name: string, bytes: Uint8Array } | null
  lastBackupUrl: null,
  logLines: [],
};

const chState = {
  model: null,
  compiledBytes: null,
  compileError: null,
};

const monitor = {
  client: null,
  renderer: null,
  audioPlayer: null,
  audioEnabled: false,
  connected: false,
  filter: 'calls', // 'calls' | 'all'
  feed: [], // { time: string, kind: 'call'|'aprs'|'sds'|'raw', text: string }
  lastStatus: null,
  lastInfo: null,
  lastAprs: null,
  lastCallSig: '',
  lastSdsKey: '',
  hasFrame: false,
};

const MAX_FEED_ENTRIES = 500;

const MODE_LETTER_NAME = Object.freeze({
  F: 'FM',
  D: 'DMR',
  M: 'M17',
  T: 'TETRA',
  N: 'NXDN',
  P: 'P25',
  Y: 'YSF',
  S: 'D-STAR',
});

// ---------------------------------------------------------------------------
// DOM References
// ---------------------------------------------------------------------------
const $ = (id) => document.getElementById(id);

const els = {
  // Navigation & Shared
  tabBtnFlash: $('tab-btn-flash'),
  tabBtnChannels: $('tab-btn-channels'),
  tabBtnMonitor: $('tab-btn-monitor'),
  tabMonitorDot: $('tab-monitor-dot'),
  panelFlash: $('panel-flash'),
  panelChannels: $('panel-channels'),
  panelMonitor: $('panel-monitor'),
  browserBanner: $('browser-banner'),

  flashSerialLock: $('flash-serial-lock'),
  btnFlashDisconnectMonitor: $('btn-flash-disconnect-monitor'),
  chSerialLock: $('ch-serial-lock'),
  btnChDisconnectMonitor: $('btn-ch-disconnect-monitor'),

  // Tab 1: Flash Radio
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

  channelsDetails: $('channels-details'),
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

  // Tab 2: Channel Editor
  btnChLoadSample: $('btn-ch-load-sample'),
  chImportInput: $('ch-import-input'),
  btnChAdd: $('btn-ch-add'),
  btnChClear: $('btn-ch-clear'),
  chSizeBadge: $('ch-size-badge'),
  chValidationError: $('ch-validation-error'),
  chTable: $('ch-table'),
  chTableBody: $('ch-table-body'),
  chEmptyState: $('ch-empty-state'),

  chContactsDetails: $('ch-contacts-details'),
  chContactsSummary: $('ch-contacts-summary'),
  btnAddP25Tg: $('btn-add-p25-tg'),
  p25TgBody: $('p25-tg-body'),
  btnAddDmrId: $('btn-add-dmr-id'),
  btnAddNxdnId: $('btn-add-nxdn-id'),
  dmrNxdnBody: $('dmr-nxdn-body'),
  btnAddTetraId: $('btn-add-tetra-id'),
  tetraIdBody: $('tetra-id-body'),

  btnChFlash: $('btn-ch-flash'),
  btnChDownloadBin: $('btn-ch-download-bin'),
  btnChDownloadH: $('btn-ch-download-h'),
  btnChUseInFlash: $('btn-ch-use-in-flash'),

  chProgressBox: $('ch-progress-box'),
  chStatusText: $('ch-status-text'),
  chEtaText: $('ch-eta-text'),
  chProgressBarWrap: $('ch-progress-bar-wrap'),
  chProgressFill: $('ch-progress-fill'),
  chBytesText: $('ch-bytes-text'),
  chPctText: $('ch-pct-text'),
  chResult: $('ch-result'),

  // Tab 3: Live Monitor
  btnMonitorConnect: $('btn-monitor-connect'),
  btnMonitorAudio: $('btn-monitor-audio'),
  monitorVolume: $('monitor-volume'),
  monitorBatPill: $('monitor-bat-pill'),
  monitorRtxPill: $('monitor-rtx-pill'),
  monitorError: $('monitor-error'),

  btnMonitorRefresh: $('btn-monitor-refresh'),
  monitorCanvas: $('monitor-canvas'),
  monitorCanvasOverlay: $('monitor-canvas-overlay'),
  monitorModeSwitcher: $('monitor-mode-switcher'),
  monitorKeypad: $('monitor-keypad'),

  monFreq: $('mon-freq'),
  monChannel: $('mon-channel'),
  monModeBadge: $('mon-mode-badge'),
  monRssiFill: $('mon-rssi-fill'),
  monRssiText: $('mon-rssi-text'),
  monCallBox: $('mon-call-box'),
  monMetaRow: $('mon-meta-row'),

  btnFeedCalls: $('btn-feed-calls'),
  btnFeedRaw: $('btn-feed-raw'),
  btnFeedSave: $('btn-feed-save'),
  btnFeedClear: $('btn-feed-clear'),
  monitorFeed: $('monitor-feed'),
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

function nowTimeStamp() {
  const now = new Date();
  return [now.getHours(), now.getMinutes(), now.getSeconds()]
    .map((n) => String(n).padStart(2, '0'))
    .join(':');
}

function escapeHtml(str) {
  return String(str)
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;');
}

function hasChannelListMagic(bytes) {
  if (!bytes || bytes.length < 4) return false;
  const isOchl =
    bytes[0] === 0x4f && // O
    bytes[1] === 0x43 && // C
    bytes[2] === 0x48 && // H
    bytes[3] === 0x4c;   // L
  const isChls =
    bytes[0] === 0x43 && // C
    bytes[1] === 0x48 && // H
    bytes[2] === 0x4c && // L
    bytes[3] === 0x53;   // S
  return isOchl || isChls;
}

function formatFreqMhz(hz) {
  if (!Number.isFinite(hz) || hz <= 0) return '';
  const s = (hz / 1e6).toFixed(6).replace(/0+$/, '');
  const [intPart, decPart = ''] = s.split('.');
  return `${intPart}.${decPart.padEnd(4, '0')}`;
}

function parseFreqMhz(text) {
  const clean = String(text ?? '').trim();
  if (!clean) return NaN;
  const val = Number(clean);
  if (!Number.isFinite(val) || val <= 0 || val > 4294) return NaN;
  return Math.round(val * 1e6);
}

function triggerBlobDownload(url, filename) {
  const a = document.createElement('a');
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  a.remove();
}

function downloadBytes(bytes, filename, mime = 'application/octet-stream') {
  const blob = new Blob([bytes], { type: mime });
  const url = URL.createObjectURL(blob);
  triggerBlobDownload(url, filename);
  setTimeout(() => URL.revokeObjectURL(url), 4000);
}

// ---------------------------------------------------------------------------
// 3-Tab Navigation (supports #flash, #channels, #monitor)
// ---------------------------------------------------------------------------
const VALID_TABS = new Set(['flash', 'channels', 'monitor']);

function readTabFromHash() {
  const h = (window.location.hash || '').replace(/^#/, '').toLowerCase();
  return VALID_TABS.has(h) ? h : 'flash';
}

function switchTab(tabId, updateHash = true) {
  const next = VALID_TABS.has(tabId) ? tabId : 'flash';
  state.activeTab = next;

  const tabs = [
    { id: 'flash', btn: els.tabBtnFlash, panel: els.panelFlash },
    { id: 'channels', btn: els.tabBtnChannels, panel: els.panelChannels },
    { id: 'monitor', btn: els.tabBtnMonitor, panel: els.panelMonitor },
  ];

  for (const t of tabs) {
    const active = t.id === next;
    t.btn.classList.toggle('active', active);
    t.btn.setAttribute('aria-selected', active ? 'true' : 'false');
    t.panel.classList.toggle('hidden', !active);
  }

  if (updateHash && window.location.hash !== `#${next}`) {
    try {
      window.history.replaceState(null, '', `#${next}`);
    } catch (_) {
      window.location.hash = `#${next}`;
    }
  }
}

// ---------------------------------------------------------------------------
// Activity Log (Tab 1)
// ---------------------------------------------------------------------------
function appendLog(message) {
  state.logLines.push(`[${nowTimeStamp()}] ${message}`);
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
// Busy State & Serial Mutual Exclusion Lock
// ---------------------------------------------------------------------------
function setBusy(busy) {
  state.busy = busy;
  updateActionButtons();
}

function updateActionButtons() {
  const monitorOn = monitor.connected;
  const flashBlocked = !state.serialSupported || state.busy || monitorOn;

  // Show/hide serial lock banners in Flash & Channel Editor tabs
  els.flashSerialLock.classList.toggle('hidden', !monitorOn);
  els.chSerialLock.classList.toggle('hidden', !monitorOn);
  els.tabMonitorDot.classList.toggle('hidden', !monitorOn);

  // Tab 1 controls
  els.btnBackup.disabled = flashBlocked;
  els.btnFlash.disabled = flashBlocked;
  els.btnRestore.disabled = flashBlocked || !state.restoreFile;

  for (const radio of els.variantRadios) {
    radio.disabled = state.busy;
  }
  els.chkIncludeDsp.disabled = state.busy;
  els.customFwInput.disabled = state.busy;
  els.channelsFileInput.disabled = state.busy;
  els.restoreFileInput.disabled = state.busy;

  // Tab 2 controls
  const hasValidBin = Boolean(chState.compiledBytes && !chState.compileError);
  els.btnChFlash.disabled = flashBlocked || !hasValidBin;
  els.btnChDownloadBin.disabled = !hasValidBin;
  els.btnChDownloadH.disabled = !hasValidBin;
  els.btnChUseInFlash.disabled = !hasValidBin;
  els.btnChLoadSample.disabled = state.busy;
  els.chImportInput.disabled = state.busy;
  els.btnChAdd.disabled = state.busy;
  els.btnChClear.disabled = state.busy;

  // Tab 3 controls
  els.btnMonitorConnect.disabled = !state.serialSupported || state.busy;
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
// Manifest Loading & Firmware Selection UI (Tab 1)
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
        ? ` \u00b7 ${formatBytes(variant.size)}`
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
  } catch (_) {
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
// File Input Handlers (Tab 1)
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
    els.customFwMeta.textContent = `Invalid size (${file.size.toLocaleString()} bytes) \u2014 must be 1 to ${FLASH_LIMITS.FIRMWARE_MAX.toLocaleString()} bytes.`;
    els.customFwMeta.className = 'file-meta invalid';
    updateFlashPlanSummary();
    return;
  }

  const bytes = new Uint8Array(await file.arrayBuffer());
  state.customFirmware = { name: file.name, bytes };
  els.customFwMeta.textContent = `${file.name} (${formatBytes(bytes.length)}) \u2014 Ready`;
  els.customFwMeta.className = 'file-meta valid';
  els.variantCustomMeta.textContent = `${file.name} \u00b7 ${formatBytes(bytes.length)}`;
  updateFlashPlanSummary();
}

function setFlashTabChannelsBinary(name, bytes, sourceNote = '') {
  const validMagic = hasChannelListMagic(bytes);
  state.channelsFile = { name, bytes, hasValidMagic: validMagic };

  if (validMagic) {
    const suffix = sourceNote ? ` (${sourceNote})` : '';
    els.channelsFileMeta.textContent = `${name} (${formatBytes(bytes.length)}) \u2014 Valid channel list${suffix}`;
    els.channelsFileMeta.className = 'file-meta valid';
  } else {
    els.channelsFileMeta.textContent = `${name} (${formatBytes(bytes.length)}) \u2014 Note: no "OCHL" header detected; double-check this file`;
    els.channelsFileMeta.className = 'file-meta warn';
  }
  els.btnClearChannels.classList.remove('hidden');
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
    els.channelsFileMeta.textContent = `Invalid size (${file.size.toLocaleString()} bytes) \u2014 max is ${FLASH_LIMITS.CHANNELS_MAX.toLocaleString()} bytes (64 KB).`;
    els.channelsFileMeta.className = 'file-meta invalid';
    els.btnClearChannels.classList.remove('hidden');
    updateFlashPlanSummary();
    return;
  }

  const bytes = new Uint8Array(await file.arrayBuffer());
  setFlashTabChannelsBinary(file.name, bytes);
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
    els.restoreFileMeta.textContent = `Wrong size (${file.size.toLocaleString()} bytes) \u2014 backup must be exactly ${FLASH_LIMITS.FULL_SIZE.toLocaleString()} bytes (4 MB).`;
    els.restoreFileMeta.className = 'file-meta invalid';
    updateActionButtons();
    return;
  }

  const bytes = new Uint8Array(await file.arrayBuffer());
  state.restoreFile = { name: file.name, bytes };
  els.restoreFileMeta.textContent = `${file.name} (4.00 MB) \u2014 Ready to restore`;
  els.restoreFileMeta.className = 'file-meta valid';
  updateActionButtons();
}

// ---------------------------------------------------------------------------
// Backup (4 MB Read + Hardware MD5 Verification) — Tab 1
// ---------------------------------------------------------------------------
async function runBackup() {
  if (!state.serialSupported || state.busy) return;
  if (monitor.connected) await disconnectMonitor();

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
// Restore (4 MB Full Write + Hardware MD5 Verification) — Tab 1
// ---------------------------------------------------------------------------
async function runRestore() {
  if (!state.serialSupported || state.busy || !state.restoreFile) return;
  if (monitor.connected) await disconnectMonitor();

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
// Flash Ultra 62 Firmware (DSP -> Optional Channels -> Firmware last) — Tab 1
// ---------------------------------------------------------------------------
async function runFlash() {
  if (!state.serialSupported || state.busy) return;
  if (monitor.connected) await disconnectMonitor();

  hideResult(els.flashResult);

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
    const burnerBytes = await fetchFirmwareBinary(
      state.manifest.burner.file,
      state.manifest.burner.md5,
      'RAM burner'
    );

    /** @type {Array<{ label: string, addr: number, bytes: Uint8Array }>} */
    const writeQueue = [];

    if (els.chkIncludeDsp.checked) {
      const dspBytes = await fetchFirmwareBinary(
        state.manifest.dsp.file,
        state.manifest.dsp.md5,
        'DSP Firmware'
      );
      if (dspBytes.length > FLASH_LIMITS.DSP_MAX) {
        throw new BurnError(
          `DSP firmware is too large (${dspBytes.length.toLocaleString()} bytes, max ${FLASH_LIMITS.DSP_MAX.toLocaleString()}).`,
          'TOO_LARGE'
        );
      }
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

    currentPhase = 'connect';
    setFlashPhase('connect');
    progress.update({ status: 'Connecting to radio in Burn Mode...', current: 0, total: 100, showEta: false });
    await burner.connect(port);

    currentPhase = 'burner';
    setFlashPhase('burner');
    progress.update({ status: 'Loading RAM burner...', current: 0, total: burnerBytes.length, showEta: false });
    await burner.loadBurner(burnerBytes, {
      onProgress: (sent, total) => {
        progress.update({ status: 'Loading RAM burner...', current: sent, total, showEta: false });
      },
    });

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

// ===========================================================================
// TAB 2: SIMPLE VISUAL CHANNEL EDITOR
// ===========================================================================

// Cached HTML options for FM RX/TX Tone selectors (Off + 50 CTCSS + 104 DCS N + 104 DCS I)
const TONE_OPTIONS_HTML = (() => {
  const parts = ['<option value="">Off</option>'];
  parts.push('<optgroup label="CTCSS (Hz)">');
  for (const tenths of CTCSS_TONES) {
    const label = `${Math.floor(tenths / 10)}.${tenths % 10}`;
    parts.push(`<option value="${label}">${label} Hz</option>`);
  }
  parts.push('</optgroup><optgroup label="DCS Normal">');
  for (const code of DCS_CODES) {
    parts.push(`<option value="D${code}N">D${code}N</option>`);
  }
  parts.push('</optgroup><optgroup label="DCS Inverted">');
  for (const code of DCS_CODES) {
    parts.push(`<option value="D${code}I">D${code}I</option>`);
  }
  parts.push('</optgroup>');
  return parts.join('');
})();

const CHANNEL_MODES = [
  { value: 'FM', label: 'FM' },
  { value: 'DMR', label: 'DMR' },
  { value: 'P25', label: 'P25' },
  { value: 'P25_SITE', label: 'P25 Site' },
  { value: 'YSF', label: 'YSF' },
  { value: 'DSTAR', label: 'D-STAR' },
  { value: 'TETRA', label: 'TETRA' },
  { value: 'NXDN', label: 'NXDN' },
  { value: 'M17', label: 'M17' },
];

function createEmptyModel() {
  return {
    channels: [],
    dmrContacts: [],
    nxdnContacts: [],
    p25Tgs: [],
    p25Rids: [],
    p25Sites: [],
    tetraFilters: [],
    tetraIds: [],
    tetraLas: [],
    tetraRanges: [],
  };
}

function cloneChannelModel(src) {
  const base = createEmptyModel();
  if (!src) return base;
  const copy = {
    channels: (src.channels || []).map((ch) => ({
      name: String(ch.name ?? ''),
      mode: ch.mode ?? OPMODE.FM,
      rxHz: Number(ch.rxHz ?? 146520000),
      txHz: Number(ch.txHz ?? ch.rxHz ?? 146520000),
      bw: ch.bw ?? 25000,
      rxOnly: Boolean(ch.rxOnly),
      rxTone: String(ch.rxTone ?? ''),
      txTone: String(ch.txTone ?? ''),
      dmrKey: String(ch.dmrKey ?? ''),
      dmrKeyId: ch.dmrKeyId ?? 1,
      nac: ch.nac !== undefined && ch.nac !== null ? Number(ch.nac) : null,
      p25Site: Boolean(ch.p25Site),
      siteIndex: ch.siteIndex ?? null,
      siteCcs: Array.isArray(ch.siteCcs)
        ? [...ch.siteCcs]
        : (ch.p25Site && src.p25Sites?.[ch.siteIndex]?.ccs
            ? [...src.p25Sites[ch.siteIndex].ccs]
            : []),
      dgId: Number(ch.dgId ?? 0),
    })),
    dmrContacts: (src.dmrContacts || []).map((c) => ({ id: Number(c.id), name: String(c.name ?? '') })),
    nxdnContacts: (src.nxdnContacts || []).map((c) => ({ id: Number(c.id), name: String(c.name ?? '') })),
    p25Tgs: (src.p25Tgs || []).map((t) => ({
      tgid: Number(t.tgid),
      alias: String(t.alias ?? ''),
      allow: Boolean(t.allow),
      block: Boolean(t.block),
      save: Boolean(t.save),
      priority: Number(t.priority ?? 0),
      nac: Number(t.nac ?? 0),
      sysId: Number(t.sysId ?? 0),
    })),
    p25Rids: (src.p25Rids || []).map((r) => ({ rid: Number(r.rid), name: String(r.name ?? '') })),
    p25Sites: (src.p25Sites || []).map((s) => ({ name: String(s.name ?? ''), ccs: [...(s.ccs || [])] })),
    tetraFilters: (src.tetraFilters || []).map((f) => ({ id: f.id, name: String(f.name ?? '') })),
    tetraIds: (src.tetraIds || []).map((t) => ({
      ssi: Number(t.ssi),
      name: String(t.name ?? ''),
      mask: Number(t.mask ?? 0),
      priority: Number(t.priority ?? 0),
    })),
    tetraLas: (src.tetraLas || []).map((l) => ({ la: Number(l.la), name: String(l.name ?? '') })),
    tetraRanges: (src.tetraRanges || []).map((r) => ({ ...r })),
  };
  return copy;
}

function getChannelModeKey(ch) {
  if (ch.mode === OPMODE.P25 && ch.p25Site) return 'P25_SITE';
  switch (ch.mode) {
    case OPMODE.FM: return 'FM';
    case OPMODE.DMR: return 'DMR';
    case OPMODE.P25: return 'P25';
    case OPMODE.YSF: return 'YSF';
    case OPMODE.DSTAR: return 'DSTAR';
    case OPMODE.TETRA: return 'TETRA';
    case OPMODE.NXDN: return 'NXDN';
    case OPMODE.M17: return 'M17';
    default: return 'FM';
  }
}

function applyModeToChannel(ch, modeKey) {
  delete ch._nacInvalid;
  delete ch._ccsInvalid;
  delete ch._dgIdInvalid;
  ch.p25Site = false;
  ch.siteIndex = null;

  switch (modeKey) {
    case 'FM':
      ch.mode = OPMODE.FM;
      ch.bw = 25000;
      ch.rxOnly = false;
      ch.txHz = ch.rxHz;
      break;
    case 'DMR':
      ch.mode = OPMODE.DMR;
      ch.bw = 12500;
      ch.rxOnly = false;
      ch.txHz = ch.rxHz;
      break;
    case 'P25':
      ch.mode = OPMODE.P25;
      ch.bw = 12500;
      ch.rxOnly = true;
      ch.txHz = ch.rxHz;
      break;
    case 'P25_SITE':
      ch.mode = OPMODE.P25;
      ch.p25Site = true;
      ch.bw = 12500;
      ch.rxOnly = true;
      if (!Array.isArray(ch.siteCcs) || ch.siteCcs.length === 0) {
        const baseHz = Number.isInteger(ch.rxHz) && ch.rxHz > 0 ? ch.rxHz : 851012500;
        ch.siteCcs = [baseHz];
      }
      ch.rxHz = ch.siteCcs[0];
      ch.txHz = ch.siteCcs[0];
      break;
    case 'YSF':
      ch.mode = OPMODE.YSF;
      ch.bw = 12500;
      ch.rxOnly = true;
      ch.txHz = ch.rxHz;
      ch.dgId = Number.isInteger(ch.dgId) ? ch.dgId : 0;
      break;
    case 'DSTAR':
      ch.mode = OPMODE.DSTAR;
      ch.bw = 12500;
      ch.rxOnly = false;
      ch.txHz = ch.rxHz;
      break;
    case 'TETRA':
      ch.mode = OPMODE.TETRA;
      ch.bw = 25000;
      ch.rxOnly = true;
      ch.txHz = ch.rxHz;
      break;
    case 'NXDN':
      ch.mode = OPMODE.NXDN;
      ch.bw = 12500;
      ch.rxOnly = true;
      ch.txHz = ch.rxHz;
      break;
    case 'M17':
      ch.mode = OPMODE.M17;
      ch.bw = 25000;
      ch.rxOnly = true;
      ch.txHz = ch.rxHz;
      break;
    default:
      ch.mode = OPMODE.FM;
  }
}

function buildNormalizedChannelModel() {
  const m = chState.model;
  const p25Sites = [];
  const channels = [];

  for (let i = 0; i < m.channels.length; i++) {
    const ch = m.channels[i];
    const rowNum = i + 1;
    if (ch._nacInvalid) {
      throw new Error(`Channel ${rowNum} (${ch.name || 'unnamed'}): P25 NAC "${ch._nacInvalid}" must be hex 000 to FFF`);
    }
    if (ch._ccsInvalid) {
      throw new Error(`Channel ${rowNum} (${ch.name || 'unnamed'}): ${ch._ccsInvalid}`);
    }
    if (ch.mode === OPMODE.YSF && ch._dgIdInvalid) {
      throw new Error(`Channel ${rowNum} (${ch.name || 'unnamed'}): YSF DG-ID must be 0 to 99`);
    }

    const out = { ...ch };
    if (out.mode === OPMODE.P25 && out.p25Site) {
      const ccs = Array.isArray(out.siteCcs) && out.siteCcs.length > 0 ? out.siteCcs : [];
      if (ccs.length === 0) {
        throw new Error(`Channel ${rowNum} (${out.name || 'unnamed'}): P25 Site needs at least 1 control channel frequency`);
      }
      const siteIdx = p25Sites.length;
      p25Sites.push({ name: out.name || `Site ${siteIdx + 1}`, ccs: [...ccs] });
      out.siteIndex = siteIdx;
      out.rxHz = ccs[0];
      out.txHz = ccs[0];
    } else {
      out.siteIndex = null;
    }
    channels.push(out);
  }

  return {
    channels,
    dmrContacts: m.dmrContacts,
    nxdnContacts: m.nxdnContacts,
    p25Tgs: m.p25Tgs,
    p25Rids: m.p25Rids,
    p25Sites,
    tetraFilters: m.tetraFilters,
    tetraIds: m.tetraIds,
    tetraLas: m.tetraLas,
    tetraRanges: m.tetraRanges,
  };
}

function updateChannelCompileStatus() {
  const count = chState.model.channels.length;
  const contactsCount =
    chState.model.p25Tgs.length +
    chState.model.dmrContacts.length +
    chState.model.nxdnContacts.length +
    chState.model.tetraIds.length;
  els.chContactsSummary.textContent = `${contactsCount} ${contactsCount === 1 ? 'entry' : 'entries'}`;

  try {
    const normalized = buildNormalizedChannelModel();
    const bytes = compileChannelList(normalized);
    chState.compiledBytes = bytes;
    chState.compileError = null;

    els.chSizeBadge.classList.remove('invalid');
    els.chSizeBadge.textContent = `${count} ${count === 1 ? 'channel' : 'channels'} \u00b7 ${formatBytes(bytes.length)} / ${Math.round(MAX_IMAGE_SIZE / 1024)} KB`;
    els.chValidationError.classList.add('hidden');
    els.chValidationError.textContent = '';
  } catch (err) {
    chState.compiledBytes = null;
    chState.compileError = err.message || String(err);

    els.chSizeBadge.classList.add('invalid');
    els.chSizeBadge.textContent = `${count} ${count === 1 ? 'channel' : 'channels'} \u00b7 Error`;
    els.chValidationError.textContent = chState.compileError;
    els.chValidationError.classList.remove('hidden');
  }

  updateActionButtons();
}

function renderChannelTxCell(ch) {
  const modeKey = getChannelModeKey(ch);
  if (modeKey === 'FM') {
    const txVal = ch.rxOnly ? '' : formatFreqMhz(ch.txHz);
    return `<input type="text" class="ch-input mono" data-field="txMhz" value="${escapeHtml(txVal)}" placeholder="${ch.rxOnly ? 'RX Only' : 'Same as RX'}" ${ch.rxOnly ? 'disabled' : ''}>`;
  }
  if (modeKey === 'P25_SITE') {
    const n = Array.isArray(ch.siteCcs) ? ch.siteCcs.length : 0;
    return `<span class="tx-badge">Trunked (${n} CC${n === 1 ? '' : 's'})</span>`;
  }
  if (modeKey === 'DMR' || modeKey === 'NXDN' || modeKey === 'DSTAR') {
    return ch.rxOnly
      ? '<span class="tx-badge" data-tx-badge>RX Only</span>'
      : '<span class="tx-badge tx-on" data-tx-badge>TX Enabled</span>';
  }
  return '<span class="tx-badge">RX Only</span>';
}

function renderChannelDetailsCell(ch) {
  const modeKey = getChannelModeKey(ch);

  if (modeKey === 'FM') {
    return `
      <div class="details-inline">
        <label class="details-field">
          <span>BW</span>
          <select class="ch-select" data-field="bw">
            <option value="12500"${ch.bw === 12500 ? ' selected' : ''}>12.5k</option>
            <option value="25000"${ch.bw !== 12500 ? ' selected' : ''}>25k</option>
          </select>
        </label>
        <label class="details-field">
          <span>RX</span>
          <select class="ch-select tone-select" data-field="rxTone">${TONE_OPTIONS_HTML}</select>
        </label>
        <label class="details-field">
          <span>TX</span>
          <select class="ch-select tone-select" data-field="txTone">${TONE_OPTIONS_HTML}</select>
        </label>
        <label class="inline-check">
          <input type="checkbox" data-field="fmRxOnly"${ch.rxOnly ? ' checked' : ''}>
          <span>RX Only</span>
        </label>
      </div>
    `;
  }

  if (modeKey === 'P25') {
    const nacStr = ch._nacInvalid ?? (ch.nac !== null && ch.nac !== undefined ? ch.nac.toString(16).toUpperCase().padStart(3, '0') : '');
    return `
      <div class="details-inline">
        <label class="details-field">
          <span>NAC 0x</span>
          <input type="text" class="ch-input mono nac-input" data-field="nac" maxlength="5" value="${escapeHtml(nacStr)}" placeholder="Any">
        </label>
      </div>
    `;
  }

  if (modeKey === 'P25_SITE') {
    const ccsStr = (ch.siteCcs || []).map(formatFreqMhz).join(', ');
    return `
      <div class="details-inline">
        <label class="details-field" style="flex:1">
          <span>CCs</span>
          <input type="text" class="ch-input mono ccs-input" data-field="siteCcs" value="${escapeHtml(ccsStr)}" placeholder="851.0125, 851.5125">
        </label>
      </div>
    `;
  }

  if (modeKey === 'YSF') {
    const dgStr = Number.isInteger(ch.dgId) ? String(ch.dgId) : '0';
    return `
      <div class="details-inline">
        <label class="details-field">
          <span>DG-ID</span>
          <input type="number" class="ch-input mono dgid-input" data-field="dgId" min="0" max="99" value="${escapeHtml(dgStr)}">
          <span class="mono-muted">(0=Any)</span>
        </label>
      </div>
    `;
  }

  if (modeKey === 'DMR') {
    return `
      <div class="details-inline">
        <label class="details-field">
          <select class="ch-select" data-field="digitalTx">
            <option value="tx"${!ch.rxOnly ? ' selected' : ''}>TX</option>
            <option value="rx"${ch.rxOnly ? ' selected' : ''}>RX-Only</option>
          </select>
        </label>
        <label class="details-field">
          <span>Key</span>
          <input type="text" class="ch-input mono key-input" data-field="dmrKey" maxlength="10" value="${escapeHtml(ch.dmrKey || '')}" placeholder="Optional hex">
        </label>
      </div>
    `;
  }

  if (modeKey === 'NXDN' || modeKey === 'DSTAR') {
    return `
      <div class="details-inline">
        <label class="details-field">
          <select class="ch-select" data-field="digitalTx">
            <option value="tx"${!ch.rxOnly ? ' selected' : ''}>TX</option>
            <option value="rx"${ch.rxOnly ? ' selected' : ''}>RX-Only</option>
          </select>
        </label>
      </div>
    `;
  }

  return '<span class="mono-muted">25 kHz</span>';
}

function renderChannelsTable() {
  const channels = chState.model.channels;
  els.chEmptyState.classList.toggle('hidden', channels.length > 0);
  els.chTable.classList.toggle('hidden', channels.length === 0);

  els.chTableBody.innerHTML = '';

  const modeOptsHtml = (selectedKey) =>
    CHANNEL_MODES.map((m) => `<option value="${m.value}"${m.value === selectedKey ? ' selected' : ''}>${m.label}</option>`).join('');

  channels.forEach((ch, idx) => {
    const modeKey = getChannelModeKey(ch);
    const tr = document.createElement('tr');
    tr.dataset.chIndex = String(idx);
    tr.innerHTML = `
      <td class="col-idx">${idx + 1}</td>
      <td class="col-name">
        <input type="text" class="ch-input" data-field="name" maxlength="16" value="${escapeHtml(ch.name)}" placeholder="Channel name">
      </td>
      <td class="col-mode">
        <select class="ch-select" data-field="mode">${modeOptsHtml(modeKey)}</select>
      </td>
      <td class="col-freq">
        <input type="text" class="ch-input mono" data-field="rxMhz" value="${escapeHtml(formatFreqMhz(ch.rxHz))}" placeholder="146.5200">
      </td>
      <td class="col-tx">${renderChannelTxCell(ch)}</td>
      <td class="col-details">${renderChannelDetailsCell(ch)}</td>
      <td class="col-del">
        <button type="button" class="btn-row-del" data-action="delete-ch" title="Delete channel" aria-label="Delete channel ${idx + 1}">&times;</button>
      </td>
    `;

    // Apply selected tone values for FM channels after DOM insertion
    if (modeKey === 'FM') {
      const rxToneSel = tr.querySelector('[data-field="rxTone"]');
      const txToneSel = tr.querySelector('[data-field="txTone"]');
      if (rxToneSel) rxToneSel.value = ch.rxTone || '';
      if (txToneSel) txToneSel.value = ch.txTone || '';
    }

    els.chTableBody.appendChild(tr);
  });

  updateChannelCompileStatus();
}

function handleChannelTableEvent(e) {
  const tr = e.target.closest('tr[data-ch-index]');
  if (!tr) return;
  const idx = Number(tr.dataset.chIndex);
  const ch = chState.model.channels[idx];
  if (!ch) return;

  const field = e.target.dataset.field;
  if (!field) return;

  if (field === 'name') {
    ch.name = e.target.value;
    updateChannelCompileStatus();
    return;
  }

  if (field === 'mode') {
    applyModeToChannel(ch, e.target.value);
    renderChannelsTable();
    return;
  }

  if (field === 'rxMhz') {
    const prevRx = ch.rxHz;
    const hz = parseFreqMhz(e.target.value);
    ch.rxHz = hz;

    if (Number.isInteger(hz)) {
      if (ch.mode === OPMODE.FM) {
        if (!ch.rxOnly && ch.txHz === prevRx) {
          ch.txHz = hz;
          const txInput = tr.querySelector('[data-field="txMhz"]');
          if (txInput) txInput.value = formatFreqMhz(hz);
        }
      } else if (ch.mode === OPMODE.P25 && ch.p25Site) {
        if (!Array.isArray(ch.siteCcs) || ch.siteCcs.length === 0) ch.siteCcs = [hz];
        else ch.siteCcs[0] = hz;
        delete ch._ccsInvalid;
        const ccsInput = tr.querySelector('[data-field="siteCcs"]');
        if (ccsInput) ccsInput.value = ch.siteCcs.map(formatFreqMhz).join(', ');
      } else {
        ch.txHz = hz;
      }
    }
    updateChannelCompileStatus();
    return;
  }

  if (field === 'txMhz') {
    const raw = e.target.value.trim();
    if (raw === '' || raw === '0') {
      ch.txHz = ch.rxHz;
      ch.rxOnly = true;
      const rxOnlyChk = tr.querySelector('[data-field="fmRxOnly"]');
      if (rxOnlyChk) rxOnlyChk.checked = true;
    } else {
      ch.txHz = parseFreqMhz(raw);
      ch.rxOnly = false;
      const rxOnlyChk = tr.querySelector('[data-field="fmRxOnly"]');
      if (rxOnlyChk) rxOnlyChk.checked = false;
    }
    updateChannelCompileStatus();
    return;
  }

  if (field === 'fmRxOnly') {
    ch.rxOnly = Boolean(e.target.checked);
    const txInput = tr.querySelector('[data-field="txMhz"]');
    if (txInput) {
      txInput.disabled = ch.rxOnly;
      txInput.placeholder = ch.rxOnly ? 'RX Only' : 'Same as RX';
      if (ch.rxOnly) {
        txInput.value = '';
      } else {
        if (!Number.isInteger(ch.txHz) || ch.txHz <= 0) ch.txHz = ch.rxHz;
        txInput.value = formatFreqMhz(ch.txHz);
      }
    }
    updateChannelCompileStatus();
    return;
  }

  if (field === 'bw') {
    ch.bw = Number(e.target.value);
    updateChannelCompileStatus();
    return;
  }

  if (field === 'rxTone') {
    ch.rxTone = e.target.value;
    updateChannelCompileStatus();
    return;
  }

  if (field === 'txTone') {
    ch.txTone = e.target.value;
    updateChannelCompileStatus();
    return;
  }

  if (field === 'nac') {
    const raw = e.target.value.trim().replace(/^0x/i, '');
    if (!raw) {
      ch.nac = null;
      delete ch._nacInvalid;
    } else if (/^[0-9a-fA-F]{1,3}$/.test(raw)) {
      ch.nac = parseInt(raw, 16);
      delete ch._nacInvalid;
    } else {
      ch._nacInvalid = e.target.value.trim();
    }
    updateChannelCompileStatus();
    return;
  }

  if (field === 'siteCcs') {
    const tokens = e.target.value
      .split(/[,\s]+/)
      .map((s) => s.trim())
      .filter(Boolean);
    if (tokens.length === 0) {
      ch.siteCcs = [];
      ch._ccsInvalid = 'enter 1 to 16 control channel frequencies (MHz)';
    } else if (tokens.length > 16) {
      ch._ccsInvalid = 'at most 16 control channel frequencies per P25 site';
    } else {
      const parsed = [];
      let bad = null;
      for (const tok of tokens) {
        const hz = parseFreqMhz(tok);
        if (!Number.isInteger(hz)) {
          bad = tok;
          break;
        }
        parsed.push(hz);
      }
      if (bad !== null) {
        ch._ccsInvalid = `invalid control channel frequency "${bad}"`;
      } else {
        delete ch._ccsInvalid;
        ch.siteCcs = parsed;
        ch.rxHz = parsed[0];
        ch.txHz = parsed[0];
        const rxInput = tr.querySelector('[data-field="rxMhz"]');
        if (rxInput) rxInput.value = formatFreqMhz(parsed[0]);
        const badge = tr.querySelector('.col-tx .tx-badge');
        if (badge) badge.textContent = `Trunked (${parsed.length} CC${parsed.length === 1 ? '' : 's'})`;
      }
    }
    updateChannelCompileStatus();
    return;
  }

  if (field === 'dgId') {
    const raw = e.target.value.trim();
    if (raw === '') {
      ch.dgId = 0;
      delete ch._dgIdInvalid;
    } else {
      const n = Number(raw);
      if (Number.isInteger(n) && n >= 0 && n <= 99) {
        ch.dgId = n;
        delete ch._dgIdInvalid;
      } else {
        ch._dgIdInvalid = true;
      }
    }
    updateChannelCompileStatus();
    return;
  }

  if (field === 'digitalTx') {
    ch.rxOnly = e.target.value === 'rx';
    const badge = tr.querySelector('[data-tx-badge]');
    if (badge) {
      badge.textContent = ch.rxOnly ? 'RX Only' : 'TX Enabled';
      badge.classList.toggle('tx-on', !ch.rxOnly);
    }
    updateChannelCompileStatus();
    return;
  }

  if (field === 'dmrKey') {
    ch.dmrKey = e.target.value.trim();
    updateChannelCompileStatus();
  }
}

function handleChannelTableClick(e) {
  const delBtn = e.target.closest('[data-action="delete-ch"]');
  if (!delBtn) return;
  const tr = delBtn.closest('tr[data-ch-index]');
  if (!tr) return;
  const idx = Number(tr.dataset.chIndex);
  chState.model.channels.splice(idx, 1);
  renderChannelsTable();
}

// --- Optional Contacts / Talkgroups Mini-Tables ---
function renderContactTables() {
  // 1. P25 Talkgroups
  els.p25TgBody.innerHTML = '';
  if (chState.model.p25Tgs.length === 0) {
    els.p25TgBody.innerHTML = '<tr><td colspan="5" class="mono-muted" style="text-align:center;padding:12px">No P25 talkgroups yet</td></tr>';
  } else {
    chState.model.p25Tgs.forEach((tg, i) => {
      const tr = document.createElement('tr');
      tr.dataset.idx = String(i);
      tr.innerHTML = `
        <td><input type="number" class="ch-input mono" data-cfield="tgid" min="1" max="65535" value="${tg.tgid}"></td>
        <td><input type="text" class="ch-input" data-cfield="alias" maxlength="24" value="${escapeHtml(tg.alias)}" placeholder="Talkgroup name"></td>
        <td><input type="number" class="ch-input mono" data-cfield="priority" min="0" max="15" value="${tg.priority}" style="width:68px"></td>
        <td>
          <div class="flag-checks">
            <label class="inline-check"><input type="checkbox" data-cfield="allow"${tg.allow ? ' checked' : ''}>Allow</label>
            <label class="inline-check"><input type="checkbox" data-cfield="block"${tg.block ? ' checked' : ''}>Block</label>
            <label class="inline-check"><input type="checkbox" data-cfield="save"${tg.save ? ' checked' : ''}>Save</label>
          </div>
        </td>
        <td class="col-del"><button type="button" class="btn-row-del" data-cdel="p25tg" aria-label="Delete P25 talkgroup">&times;</button></td>
      `;
      els.p25TgBody.appendChild(tr);
    });
  }

  // 2. DMR + NXDN Contacts
  els.dmrNxdnBody.innerHTML = '';
  const combined = [
    ...chState.model.dmrContacts.map((c, idx) => ({ kind: 'dmr', idx, id: c.id, name: c.name })),
    ...chState.model.nxdnContacts.map((c, idx) => ({ kind: 'nxdn', idx, id: c.id, name: c.name })),
  ];
  if (combined.length === 0) {
    els.dmrNxdnBody.innerHTML = '<tr><td colspan="4" class="mono-muted" style="text-align:center;padding:12px">No DMR or NXDN contacts yet</td></tr>';
  } else {
    combined.forEach((row) => {
      const tr = document.createElement('tr');
      tr.dataset.kind = row.kind;
      tr.dataset.idx = String(row.idx);
      tr.innerHTML = `
        <td><span class="tag ${row.kind === 'dmr' ? 'tag-accent' : 'tag-muted'}">${row.kind.toUpperCase()}</span></td>
        <td><input type="number" class="ch-input mono" data-cfield="id" min="1" max="${row.kind === 'dmr' ? 16777215 : 65535}" value="${row.id}"></td>
        <td><input type="text" class="ch-input" data-cfield="name" maxlength="24" value="${escapeHtml(row.name)}" placeholder="Contact name"></td>
        <td class="col-del"><button type="button" class="btn-row-del" data-cdel="dmrnxdn" aria-label="Delete contact">&times;</button></td>
      `;
      els.dmrNxdnBody.appendChild(tr);
    });
  }

  // 3. TETRA Talkgroups
  els.tetraIdBody.innerHTML = '';
  if (chState.model.tetraIds.length === 0) {
    els.tetraIdBody.innerHTML = '<tr><td colspan="5" class="mono-muted" style="text-align:center;padding:12px">No TETRA talkgroups yet</td></tr>';
  } else {
    chState.model.tetraIds.forEach((item, i) => {
      const isAlarm = Boolean((item.mask >>> 0) & TF_ALARM);
      const tr = document.createElement('tr');
      tr.dataset.idx = String(i);
      tr.innerHTML = `
        <td><input type="number" class="ch-input mono" data-cfield="ssi" min="0" max="16777215" value="${item.ssi}"></td>
        <td><input type="text" class="ch-input" data-cfield="name" maxlength="24" value="${escapeHtml(item.name)}" placeholder="Talkgroup name"></td>
        <td><input type="number" class="ch-input mono" data-cfield="priority" min="0" max="15" value="${item.priority}" style="width:68px"></td>
        <td><label class="inline-check"><input type="checkbox" data-cfield="alarm"${isAlarm ? ' checked' : ''}>Alarm</label></td>
        <td class="col-del"><button type="button" class="btn-row-del" data-cdel="tetraid" aria-label="Delete TETRA talkgroup">&times;</button></td>
      `;
      els.tetraIdBody.appendChild(tr);
    });
  }

  updateChannelCompileStatus();
}

function renderAllChannelEditor() {
  renderChannelsTable();
  renderContactTables();
}

async function handleChannelImport(e) {
  const file = e.target.files?.[0];
  e.target.value = '';
  if (!file) return;

  hideResult(els.chResult);
  try {
    const bytes = new Uint8Array(await file.arrayBuffer());
    const isOchlBin =
      (bytes.length >= 4 &&
        bytes[0] === 0x4f &&
        bytes[1] === 0x43 &&
        bytes[2] === 0x48 &&
        bytes[3] === 0x4c) ||
      file.name.toLowerCase().endsWith('.bin');

    const parsed = isOchlBin
      ? parseChannelListBin(bytes)
      : parseChannelListHeader(new TextDecoder().decode(bytes));

    chState.model = cloneChannelModel(parsed);
    renderAllChannelEditor();
    showResult(
      els.chResult,
      'success',
      `<div class="result-title">Imported ${escapeHtml(file.name)}</div><div>Loaded <strong>${chState.model.channels.length}</strong> channels into the editor.</div>`
    );
  } catch (err) {
    showResult(
      els.chResult,
      'error',
      `<div class="result-title">Import Failed</div><div>${escapeHtml(err.message || String(err))}</div>`
    );
  }
}

async function runChannelListFlash() {
  if (!state.serialSupported || state.busy || !chState.compiledBytes) return;
  if (monitor.connected) await disconnectMonitor();

  hideResult(els.chResult);
  const bytesToFlash = new Uint8Array(chState.compiledBytes);

  let port;
  try {
    port = await navigator.serial.requestPort();
  } catch (err) {
    if (err && err.name === 'NotFoundError') return;
    showResult(els.chResult, 'error', `<div class="result-title">Could not select port</div>${escapeHtml(formatSerialError(err))}`);
    return;
  }

  setBusy(true);
  const progress = createProgressController('ch');
  progress.show('Preparing RAM burner...');
  appendLog(`--- Flashing Channel List (${bytesToFlash.length} bytes) to 0x2C0000 ---`);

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
    const { md5 } = await burner.writeAndVerify(FLASH_ADDR.CHANNELS, bytesToFlash, {
      onProgress: (sent, total) => {
        progress.update({ status: 'Writing Channel List (0x2C0000)...', current: sent, total, showEta: true });
      },
      onVerifyStart: () => {
        progress.update({
          status: 'Verifying Channel List MD5...',
          current: bytesToFlash.length,
          total: bytesToFlash.length,
          showEta: false,
        });
      },
    });

    progress.complete('Channel list flashed & verified!');
    appendLog(`Channel list flash complete (MD5: ${md5}).`);
    showResult(
      els.chResult,
      'success',
      `
        <div class="result-title">Channel List Flashed &amp; MD5 Verified!</div>
        <div>
          Wrote <strong>${chState.model.channels.length} channels</strong> (${formatBytes(bytesToFlash.length)}) to <code>0x2C0000</code>.
          Your firmware and settings were left untouched!
          <br>Turn the radio <strong>OFF</strong>, unplug the cable, and turn it back <strong>ON</strong>.
        </div>
        <div class="result-hashes">0x2C0000  channels.bin (${formatBytes(bytesToFlash.length)})  MD5: ${escapeHtml(md5)}</div>
      `
    );
  } catch (err) {
    const msg = formatSerialError(err);
    appendLog(`ERROR: ${msg}`);
    progress.fail('Channel list flash failed');
    showResult(
      els.chResult,
      'error',
      `<div class="result-title">Channel List Flash Failed</div><div>${escapeHtml(msg)}</div>`
    );
  } finally {
    await burner.disconnect();
    setBusy(false);
  }
}

// ===========================================================================
// TAB 3: SIMPLE LIVE MONITOR
// ===========================================================================

function decodeAx25Callsign(bytes, offset) {
  let call = '';
  for (let i = 0; i < 6; i++) {
    const ch = bytes[offset + i] >>> 1;
    if (ch >= 0x20 && ch <= 0x7e) call += String.fromCharCode(ch);
  }
  call = call.trim();
  const ssidByte = bytes[offset + 6];
  const ssid = (ssidByte >>> 1) & 0x0f;
  const repeated = Boolean(ssidByte & 0x80);
  const last = Boolean(ssidByte & 0x01);
  const full = ssid > 0 ? `${call}-${ssid}` : call;
  return { full, repeated, last };
}

function decodeAx25Frame(frame) {
  if (!frame || frame.length < 16) {
    return { formatted: `[raw ${frame ? frame.length : 0} B]`, src: '', dst: '', path: '', info: '' };
  }
  const dst = decodeAx25Callsign(frame, 0);
  const src = decodeAx25Callsign(frame, 7);
  const digis = [];
  let pos = 14;
  let last = src.last;

  while (!last && pos + 7 <= frame.length && digis.length < 8) {
    const d = decodeAx25Callsign(frame, pos);
    digis.push(d.repeated ? `${d.full}*` : d.full);
    last = d.last;
    pos += 7;
  }

  // Skip AX.25 control (0x03) and PID (0xF0) bytes if present
  if (pos + 2 <= frame.length) pos += 2;

  let info = '';
  for (let i = pos; i < frame.length; i++) {
    const b = frame[i];
    if (b >= 0x20 && b <= 0x7e) info += String.fromCharCode(b);
    else if (b === 0x0a || b === 0x0d) info += ' ';
  }
  info = info.trim();
  const pathStr = digis.length ? `,${digis.join(',')}` : '';
  return {
    src: src.full,
    dst: dst.full,
    path: digis.join(','),
    info,
    formatted: `${src.full}>${dst.full}${pathStr}:${info}`,
  };
}

function setMonitorError(msg) {
  if (!msg) {
    els.monitorError.classList.add('hidden');
    els.monitorError.textContent = '';
  } else {
    els.monitorError.textContent = msg;
    els.monitorError.classList.remove('hidden');
  }
}

function updateMonitorControlsEnabled() {
  const on = monitor.connected;
  els.btnMonitorRefresh.disabled = !on;
  for (const btn of els.monitorModeSwitcher.querySelectorAll('.mode-btn')) {
    btn.disabled = !on;
    if (!on) btn.classList.remove('active');
  }
  for (const btn of els.monitorKeypad.querySelectorAll('.kp-btn')) {
    btn.disabled = !on;
  }

  if (on) {
    els.btnMonitorConnect.textContent = 'Disconnect';
    els.btnMonitorConnect.classList.remove('btn-primary');
    els.btnMonitorConnect.classList.add('btn-danger-outline');
  } else {
    els.btnMonitorConnect.textContent = 'Connect Radio (Live Monitor)';
    els.btnMonitorConnect.classList.add('btn-primary');
    els.btnMonitorConnect.classList.remove('btn-danger-outline');
  }

  updateActionButtons();
}

function pushFeedEntry(kind, text) {
  const entry = { time: nowTimeStamp(), kind, text };
  monitor.feed.push(entry);
  if (monitor.feed.length > MAX_FEED_ENTRIES) {
    monitor.feed.shift();
  }
  const shouldShow = monitor.filter === 'all' || kind !== 'raw';
  if (shouldShow) {
    renderMonitorFeed();
  }
}

function renderMonitorFeed() {
  const items = monitor.filter === 'all'
    ? monitor.feed
    : monitor.feed.filter((item) => item.kind !== 'raw');

  if (items.length === 0) {
    const emptyMsg = monitor.connected
      ? (monitor.filter === 'all' ? 'Waiting for radio logs...' : 'Listening for calls and APRS packets...')
      : 'Connect your radio to see live calls, decoded APRS packets, and radio logs.';
    els.monitorFeed.innerHTML = `<div class="feed-empty">${escapeHtml(emptyMsg)}</div>`;
    return;
  }

  const tagMap = {
    call: { cls: 'feed-tag-call', label: 'CALL' },
    aprs: { cls: 'feed-tag-aprs', label: 'APRS' },
    sds: { cls: 'feed-tag-sds', label: 'SDS' },
    raw: { cls: 'feed-tag-raw', label: 'LOG' },
  };

  els.monitorFeed.innerHTML = items
    .map((item) => {
      const t = tagMap[item.kind] || tagMap.raw;
      const rowCls = item.kind === 'raw' ? 'feed-item feed-item-raw' : 'feed-item';
      return `<div class="${rowCls}"><span class="feed-time">${escapeHtml(item.time)}</span><span class="feed-tag ${t.cls}">${t.label}</span><span class="feed-text">${escapeHtml(item.text)}</span></div>`;
    })
    .join('');

  els.monitorFeed.scrollTop = els.monitorFeed.scrollHeight;
}

function renderMonitorCallDetails() {
  const st = monitor.lastStatus;
  const info = monitor.lastInfo;
  if (!st) {
    els.monCallBox.innerHTML = '<div class="call-idle-msg">Waiting for radio telemetry&hellip;</div>';
    els.monMetaRow.textContent = '';
    return;
  }

  const m = st.m || '';
  const kvs = [];
  const badges = [];

  if (st.tx === '1') badges.push({ cls: 'call-badge-emg', text: 'Transmitting' });
  else if (st.call === '1' || st.rx === '1') badges.push({ cls: 'call-badge-rx', text: 'Active RX' });
  if (st.enc === '1') badges.push({ cls: 'call-badge-enc', text: st.alg ? `Encrypted (${st.alg})` : 'Encrypted' });
  if (st.emg === '1' || st.alarm === '1') badges.push({ cls: 'call-badge-emg', text: 'Emergency' });
  if (st.g === '1') badges.push({ cls: 'call-badge-info', text: 'Group Call' });
  else if (st.g === '0' && (st.src || st.dst)) badges.push({ cls: 'call-badge-info', text: 'Private Call' });

  const fmtParty = (id, name) => {
    if (name && id) return `${name} (${id})`;
    return name || id || '';
  };

  if (m === 'S') {
    // D-STAR
    if (st.src || st.dst) kvs.push({ label: 'D-STAR MY \u2192 UR', val: `${st.src || '?'} \u2192 ${st.dst || '?'}` });
    if (st.rpt1 || st.rpt2) kvs.push({ label: 'Repeaters', val: [st.rpt1, st.rpt2].filter(Boolean).join(' / ') });
    if (st.txt) kvs.push({ label: 'Slow Data Text', val: st.txt, wide: true });
  } else if (m === 'P') {
    // P25
    const dst = fmtParty(st.dst, st.dstn);
    const src = fmtParty(st.src, st.srcn);
    if (dst) kvs.push({ label: st.g === '0' ? 'Target RID' : 'Talkgroup', val: dst });
    if (src) kvs.push({ label: 'Caller', val: src });
    const net = [
      st.nac ? `NAC 0x${st.nac}` : '',
      st.sys ? `SYS 0x${st.sys}` : '',
      st.site ? `Site ${st.site}` : '',
      st.cch === '1' ? 'Control Ch' : '',
    ].filter(Boolean).join(' \u00b7 ');
    if (net) kvs.push({ label: 'P25 Network', val: net, wide: true });
  } else if (m === 'D') {
    // DMR
    const dst = fmtParty(st.dst, st.dstn);
    const src = fmtParty(st.src, st.srcn);
    if (dst) kvs.push({ label: 'Talkgroup / Dst', val: dst });
    if (src) kvs.push({ label: 'Caller', val: src });
    const dmrNet = [
      st.cc !== undefined ? `CC ${st.cc}` : '',
      st.slot ? `Slot ${st.slot}` : '',
      st.lock === '1' ? 'Locked' : '',
    ].filter(Boolean).join(' \u00b7 ');
    if (dmrNet) kvs.push({ label: 'DMR Sync', val: dmrNet, wide: true });
  } else if (m === 'Y') {
    // YSF
    if (st.src || st.dst) kvs.push({ label: 'Caller \u2192 Dest', val: `${st.src || '?'} \u2192 ${st.dst || '?'}` });
    if (st.dgid !== undefined) kvs.push({ label: 'DG-ID', val: st.dgid });
    if (st.up || st.dn) kvs.push({ label: 'Uplink / Downlink', val: [st.up, st.dn].filter(Boolean).join(' / '), wide: true });
  } else if (m === 'N') {
    // NXDN
    const dst = fmtParty(st.dst, st.dstn);
    const src = fmtParty(st.src, st.srcn);
    if (dst) kvs.push({ label: 'Talkgroup / Dst', val: dst });
    if (src) kvs.push({ label: 'Caller', val: src });
    const nxdnNet = [
      st.ran !== undefined ? `RAN ${st.ran}` : '',
      st.cch === '1' ? 'Control Ch' : '',
      st.lock === '1' ? 'Locked' : '',
    ].filter(Boolean).join(' \u00b7 ');
    if (nxdnNet) kvs.push({ label: 'NXDN Sync', val: nxdnNet, wide: true });
  } else if (m === 'T') {
    // TETRA
    const dst = fmtParty(st.dst, st.dstn);
    const src = fmtParty(st.src, st.srcn);
    if (dst) kvs.push({ label: 'Talkgroup', val: dst });
    if (src) kvs.push({ label: 'Talker', val: src });
    const cellParts = [
      st.mcc && st.mnc ? `MCC ${st.mcc} MNC ${st.mnc}` : '',
      st.la ? `LA ${st.la}${st.lan ? ` (${st.lan})` : ''}` : '',
      st.sync === '1' ? 'Synced' : '',
    ].filter(Boolean).join(' \u00b7 ');
    if (cellParts) kvs.push({ label: 'TETRA Cell', val: cellParts, wide: true });
  } else if (m === 'M') {
    // M17
    if (st.src || st.dst) kvs.push({ label: 'M17 Call', val: `${st.src || '?'} \u2192 ${st.dst || st.m17d || '?'}` });
    if (st.mt) kvs.push({ label: 'Meta Text', val: st.mt, wide: true });
  } else if (m === 'F') {
    // FM
    const fmBw = st.bw === '125' ? '12.5 kHz' : st.bw === '250' ? '25 kHz' : '';
    const tones = [
      st.rte === '1' && st.rt ? `RX ${st.rt}` : '',
      st.tte === '1' && st.tt ? `TX ${st.tt}` : '',
    ].filter(Boolean).join(' \u00b7 ');
    if (fmBw) kvs.push({ label: 'Bandwidth', val: fmBw });
    if (tones) kvs.push({ label: 'Tones', val: tones });
    if (st.txf && st.txf !== st.f) kvs.push({ label: 'TX Freq', val: `${formatFreqMhz(Number(st.txf))} MHz` });
  }

  if (monitor.lastAprs) {
    kvs.push({ label: 'Last APRS Packet', val: monitor.lastAprs.formatted, wide: true });
  }

  if (kvs.length === 0 && badges.length === 0) {
    els.monCallBox.innerHTML = '<div class="call-idle-msg">Standing by &mdash; no active call.</div>';
  } else {
    const gridHtml = kvs.length
      ? `<div class="call-kv-grid">${kvs
          .map(
            (kv) =>
              `<div class="call-kv${kv.wide ? ' call-kv-wide' : ''}"><span class="call-kv-label">${escapeHtml(kv.label)}</span><span class="call-kv-val">${escapeHtml(kv.val)}</span></div>`
          )
          .join('')}</div>`
      : '';
    const badgesHtml = badges.length
      ? `<div class="call-flags-row">${badges
          .map((b) => `<span class="call-badge ${b.cls}">${escapeHtml(b.text)}</span>`)
          .join('')}</div>`
      : '';
    els.monCallBox.innerHTML = gridHtml + badgesHtml;
  }

  // Secondary telemetry row from PCLINK_INFO
  const meta = [];
  if (info) {
    if (info.se !== undefined) meta.push(`SE: ${info.se}%`);
    if (info.good !== undefined || info.bad !== undefined) {
      meta.push(`Frames: ${info.good ?? 0} ok / ${info.bad ?? 0} bad`);
    }
    if (info.aprs === '1') {
      meta.push(`APRS ON (RX ${info.arx ?? 0} / TX ${info.atx ?? 0})`);
    } else if (Number(info.arx) > 0 || Number(info.atx) > 0) {
      meta.push(`APRS RX ${info.arx ?? 0} / TX ${info.atx ?? 0}`);
    }
  }
  els.monMetaRow.textContent = meta.join('  \u00b7  ');
}

function handleMonitorStatus(st) {
  monitor.lastStatus = st;

  const freqHz = Number(st.f);
  els.monFreq.textContent = Number.isFinite(freqHz) && freqHz > 0
    ? `${formatFreqMhz(freqHz)} MHz`
    : '---.---- MHz';

  const chName = st.ch ? st.ch : (st.vm === '0' ? 'VFO Mode' : 'Memory Channel');
  const cn = Number(st.cn);
  els.monChannel.textContent = st.vm !== '0' && cn > 0 && st.ch ? `#${cn} \u00b7 ${chName}` : chName;

  const modeLetter = st.m || '';
  const modeName = MODE_LETTER_NAME[modeLetter] || modeLetter || '--';
  els.monModeBadge.textContent = modeName;

  // Highlight active mode button
  for (const btn of els.monitorModeSwitcher.querySelectorAll('.mode-btn')) {
    btn.classList.toggle('active', btn.dataset.modeChar === modeLetter);
  }

  // RSSI meter (-130 dBm .. -50 dBm)
  const rssi = Number(st.r);
  if (Number.isFinite(rssi)) {
    const pct = Math.max(0, Math.min(100, ((rssi + 130) / 80) * 100));
    els.monRssiFill.style.width = `${pct.toFixed(0)}%`;
    els.monRssiText.textContent = `${rssi} dBm`;
  }

  // RX / TX / IDLE pill
  els.monitorRtxPill.classList.remove('pill-offline', 'pill-idle', 'pill-rx', 'pill-tx');
  if (st.tx === '1') {
    els.monitorRtxPill.textContent = 'TX';
    els.monitorRtxPill.classList.add('pill-tx');
  } else if (st.call === '1' || st.rx === '1') {
    els.monitorRtxPill.textContent = 'RX';
    els.monitorRtxPill.classList.add('pill-rx');
  } else {
    els.monitorRtxPill.textContent = 'IDLE';
    els.monitorRtxPill.classList.add('pill-idle');
  }

  renderMonitorCallDetails();

  // Log unique call transitions into the Live Call & APRS feed
  const activeCall = st.call === '1' || ((modeLetter === 'F' || modeLetter === 'M') && st.rx === '1');
  if (activeCall) {
    const sig = [modeLetter, st.f, st.src, st.dst, st.nac, st.dgid, st.slot, st.txt].join('|');
    if (sig !== monitor.lastCallSig) {
      monitor.lastCallSig = sig;
      const freqLabel = Number.isFinite(freqHz) && freqHz > 0 ? `${formatFreqMhz(freqHz)} MHz` : '';
      const parts = [modeName, freqLabel];
      if (st.ch) parts.push(st.ch);
      if (st.src || st.srcn) parts.push(`From: ${st.srcn ? `${st.srcn} (${st.src})` : st.src}`);
      if (st.dst || st.dstn) parts.push(`To: ${st.dstn ? `${st.dstn} (${st.dst})` : st.dst}`);
      if (st.nac) parts.push(`NAC 0x${st.nac}`);
      if (st.dgid !== undefined && modeLetter === 'Y') parts.push(`DG-ID ${st.dgid}`);
      if (st.slot) parts.push(`TS${st.slot}`);
      if (st.txt) parts.push(`"${st.txt}"`);
      if (st.enc === '1') parts.push('[ENC]');
      pushFeedEntry('call', parts.filter(Boolean).join(' \u00b7 '));
    }
  } else {
    monitor.lastCallSig = '';
  }
}

function handleMonitorInfo(info) {
  monitor.lastInfo = info;

  if (info.bat !== undefined) {
    const bat = Number(info.bat);
    els.monitorBatPill.textContent = Number.isFinite(bat) ? `BAT ${bat}%` : 'BAT --%';
    els.monitorBatPill.classList.remove('pill-muted', 'pill-bat-ok', 'pill-bat-warn', 'pill-bat-low');
    if (!Number.isFinite(bat)) els.monitorBatPill.classList.add('pill-muted');
    else if (bat >= 40) els.monitorBatPill.classList.add('pill-bat-ok');
    else if (bat >= 20) els.monitorBatPill.classList.add('pill-bat-warn');
    else els.monitorBatPill.classList.add('pill-bat-low');
  }

  if (info.sds) {
    const sdsKey = `${info.sdss || ''}|${info.sds}`;
    if (sdsKey !== monitor.lastSdsKey) {
      monitor.lastSdsKey = sdsKey;
      const from = info.sdsn ? `${info.sdsn} (${info.sdss})` : (info.sdss || 'Unknown');
      pushFeedEntry('sds', `From ${from}: ${info.sds}`);
    }
  }

  renderMonitorCallDetails();
}

function handleMonitorAprs({ frame }) {
  const decoded = decodeAx25Frame(frame);
  monitor.lastAprs = decoded;
  pushFeedEntry('aprs', decoded.formatted);
  renderMonitorCallDetails();
}

function handleMonitorFrame() {
  if (!monitor.hasFrame) {
    monitor.hasFrame = true;
    els.monitorCanvasOverlay.classList.add('hidden');
  }
}

function initMonitorObjects() {
  monitor.renderer = new RadioScreenRenderer(els.monitorCanvas);
  monitor.audioPlayer = new WebAudioPlayer({ muted: true, volume: 0.8 });

  monitor.client = new PclinkClient({
    baudRate: 115200,
    screenRenderer: monitor.renderer,
    audioPlayer: monitor.audioPlayer,
    onStatus: handleMonitorStatus,
    onInfo: handleMonitorInfo,
    onAprs: handleMonitorAprs,
    onDraw: handleMonitorFrame,
    onScreen: handleMonitorFrame,
    onLogLine: (line) => {
      const trimmed = line.trim();
      if (trimmed) pushFeedEntry('raw', trimmed);
    },
    onConnect: () => {
      monitor.connected = true;
      monitor.hasFrame = false;
      setMonitorError('');
      els.monitorCanvasOverlay.textContent = 'Connected \u2014 waiting for radio screen...';
      els.monitorCanvasOverlay.classList.remove('hidden');
      els.monitorRtxPill.textContent = 'IDLE';
      els.monitorRtxPill.className = 'status-pill pill-idle';
      updateMonitorControlsEnabled();
      renderMonitorFeed();
      // Request immediate full screen + settings snapshot
      monitor.client.requestScreen().catch(() => {});
      monitor.client.requestSettings().catch(() => {});
    },
    onDisconnect: (err) => {
      monitor.connected = false;
      monitor.hasFrame = false;
      monitor.lastCallSig = '';
      els.monitorCanvasOverlay.textContent = 'Connect your powered-on radio to mirror its screen live';
      els.monitorCanvasOverlay.classList.remove('hidden');
      els.monitorRtxPill.textContent = 'OFFLINE';
      els.monitorRtxPill.className = 'status-pill pill-offline';
      els.monitorBatPill.textContent = 'BAT --%';
      els.monitorBatPill.className = 'status-pill pill-muted';
      if (err) {
        setMonitorError(`Disconnected: ${formatSerialError(err)}`);
      }
      updateMonitorControlsEnabled();
    },
    onError: () => {
      // Transient UART framing/CRC noise is handled silently by demux resync
    },
  });
}

async function connectMonitor() {
  if (!state.serialSupported || state.busy || monitor.connected) return;
  setMonitorError('');
  try {
    await monitor.client.connect();
  } catch (err) {
    if (err && err.name === 'NotFoundError') return; // User cancelled port picker
    setMonitorError(formatSerialError(err));
  }
}

async function disconnectMonitor() {
  if (!monitor.client || !monitor.connected) return;
  try {
    await monitor.client.disconnect();
  } catch (_) {
    // Ignore close errors
  }
}

async function toggleMonitorAudio() {
  monitor.audioEnabled = !monitor.audioEnabled;
  if (monitor.audioEnabled) {
    try {
      await monitor.audioPlayer.resume();
    } catch (_) {
      // Ignore if AudioContext cannot start
    }
    monitor.audioPlayer.setMuted(false);
    els.btnMonitorAudio.textContent = 'Audio: ON';
    els.btnMonitorAudio.setAttribute('aria-pressed', 'true');
    els.btnMonitorAudio.classList.add('btn-audio-on');
  } else {
    monitor.audioPlayer.setMuted(true);
    els.btnMonitorAudio.textContent = 'Audio: OFF';
    els.btnMonitorAudio.setAttribute('aria-pressed', 'false');
    els.btnMonitorAudio.classList.remove('btn-audio-on');
  }
}

// ---------------------------------------------------------------------------
// Initialization & Event Wiring
// ---------------------------------------------------------------------------
function init() {
  // Web Serial banner
  if (!state.serialSupported) {
    els.browserBanner.classList.remove('hidden');
    for (const btn of document.querySelectorAll('[data-serial-action]')) {
      btn.title = 'Requires desktop Chrome, Edge, or Opera with Web Serial support';
    }
    appendLog('Web Serial API not detected in this browser. Open in desktop Chrome, Edge, or Opera.');
  } else {
    appendLog('Ready. Put your Retevis C62 in Burn Mode to begin.');
  }

  // Tab navigation + URL hash routing
  for (const btn of [els.tabBtnFlash, els.tabBtnChannels, els.tabBtnMonitor]) {
    btn.addEventListener('click', () => switchTab(btn.dataset.tab, true));
  }
  window.addEventListener('hashchange', () => switchTab(readTabFromHash(), false));
  switchTab(readTabFromHash(), false);

  // Quick disconnect monitor buttons in Flash & Channel Editor serial-lock bars
  els.btnFlashDisconnectMonitor.addEventListener('click', disconnectMonitor);
  els.btnChDisconnectMonitor.addEventListener('click', disconnectMonitor);

  // --- Tab 1 Events ---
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

  // --- Tab 2 Events (Channel Editor) ---
  chState.model = cloneChannelModel(SAMPLE_CHANNEL_LIST);

  els.chTableBody.addEventListener('input', handleChannelTableEvent);
  els.chTableBody.addEventListener('change', handleChannelTableEvent);
  els.chTableBody.addEventListener('click', handleChannelTableClick);

  els.btnChLoadSample.addEventListener('click', () => {
    hideResult(els.chResult);
    chState.model = cloneChannelModel(SAMPLE_CHANNEL_LIST);
    renderAllChannelEditor();
  });

  els.chImportInput.addEventListener('change', handleChannelImport);

  els.btnChAdd.addEventListener('click', () => {
    hideResult(els.chResult);
    const n = chState.model.channels.length + 1;
    chState.model.channels.push({
      name: `Channel ${n}`,
      mode: OPMODE.FM,
      rxHz: 146520000,
      txHz: 146520000,
      bw: 25000,
      rxOnly: false,
      rxTone: '',
      txTone: '',
      dmrKey: '',
      dmrKeyId: 1,
      nac: null,
      p25Site: false,
      siteIndex: null,
      siteCcs: [],
      dgId: 0,
    });
    renderChannelsTable();
  });

  els.btnChClear.addEventListener('click', () => {
    if (chState.model.channels.length > 0 && !window.confirm('Clear all channels and contact names from the editor?')) {
      return;
    }
    hideResult(els.chResult);
    chState.model = createEmptyModel();
    renderAllChannelEditor();
  });

  // Contact table add/edit/delete handlers
  els.btnAddP25Tg.addEventListener('click', () => {
    const used = new Set(chState.model.p25Tgs.map((t) => t.tgid));
    let nextId = 100;
    while (used.has(nextId)) nextId++;
    chState.model.p25Tgs.push({
      tgid: nextId,
      alias: `TG ${nextId}`,
      allow: true,
      block: false,
      save: false,
      priority: 0,
      nac: 0,
      sysId: 0,
    });
    renderContactTables();
  });

  els.btnAddDmrId.addEventListener('click', () => {
    const used = new Set(chState.model.dmrContacts.map((c) => c.id));
    let nextId = 91;
    while (used.has(nextId)) nextId++;
    chState.model.dmrContacts.push({ id: nextId, name: `DMR ${nextId}` });
    renderContactTables();
  });

  els.btnAddNxdnId.addEventListener('click', () => {
    const used = new Set(chState.model.nxdnContacts.map((c) => c.id));
    let nextId = 100;
    while (used.has(nextId)) nextId++;
    chState.model.nxdnContacts.push({ id: nextId, name: `NXDN ${nextId}` });
    renderContactTables();
  });

  els.btnAddTetraId.addEventListener('click', () => {
    const used = new Set(chState.model.tetraIds.map((t) => t.ssi));
    let nextSsi = 1001;
    while (used.has(nextSsi)) nextSsi++;
    chState.model.tetraIds.push({ ssi: nextSsi, name: `Group ${nextSsi}`, mask: 0, priority: 0 });
    renderContactTables();
  });

  // P25 TG edits & delete
  const onP25TgChange = (e) => {
    const tr = e.target.closest('tr[data-idx]');
    if (!tr) return;
    const item = chState.model.p25Tgs[Number(tr.dataset.idx)];
    if (!item) return;
    const f = e.target.dataset.cfield;
    if (f === 'tgid') item.tgid = Number(e.target.value);
    else if (f === 'alias') item.alias = e.target.value;
    else if (f === 'priority') item.priority = Number(e.target.value);
    else if (f === 'allow') item.allow = e.target.checked;
    else if (f === 'block') item.block = e.target.checked;
    else if (f === 'save') item.save = e.target.checked;
    updateChannelCompileStatus();
  };
  els.p25TgBody.addEventListener('input', onP25TgChange);
  els.p25TgBody.addEventListener('change', onP25TgChange);
  els.p25TgBody.addEventListener('click', (e) => {
    if (!e.target.closest('[data-cdel="p25tg"]')) return;
    const tr = e.target.closest('tr[data-idx]');
    if (!tr) return;
    chState.model.p25Tgs.splice(Number(tr.dataset.idx), 1);
    renderContactTables();
  });

  // DMR / NXDN contact edits & delete
  const onDmrNxdnChange = (e) => {
    const tr = e.target.closest('tr[data-idx]');
    if (!tr) return;
    const list = tr.dataset.kind === 'dmr' ? chState.model.dmrContacts : chState.model.nxdnContacts;
    const item = list[Number(tr.dataset.idx)];
    if (!item) return;
    const f = e.target.dataset.cfield;
    if (f === 'id') item.id = Number(e.target.value);
    else if (f === 'name') item.name = e.target.value;
    updateChannelCompileStatus();
  };
  els.dmrNxdnBody.addEventListener('input', onDmrNxdnChange);
  els.dmrNxdnBody.addEventListener('click', (e) => {
    if (!e.target.closest('[data-cdel="dmrnxdn"]')) return;
    const tr = e.target.closest('tr[data-idx]');
    if (!tr) return;
    const list = tr.dataset.kind === 'dmr' ? chState.model.dmrContacts : chState.model.nxdnContacts;
    list.splice(Number(tr.dataset.idx), 1);
    renderContactTables();
  });

  // TETRA ID edits & delete
  const onTetraChange = (e) => {
    const tr = e.target.closest('tr[data-idx]');
    if (!tr) return;
    const item = chState.model.tetraIds[Number(tr.dataset.idx)];
    if (!item) return;
    const f = e.target.dataset.cfield;
    if (f === 'ssi') item.ssi = Number(e.target.value);
    else if (f === 'name') item.name = e.target.value;
    else if (f === 'priority') item.priority = Number(e.target.value);
    else if (f === 'alarm') {
      item.mask = e.target.checked
        ? ((item.mask | TF_ALARM) >>> 0)
        : ((item.mask & ~TF_ALARM) >>> 0);
    }
    updateChannelCompileStatus();
  };
  els.tetraIdBody.addEventListener('input', onTetraChange);
  els.tetraIdBody.addEventListener('change', onTetraChange);
  els.tetraIdBody.addEventListener('click', (e) => {
    if (!e.target.closest('[data-cdel="tetraid"]')) return;
    const tr = e.target.closest('tr[data-idx]');
    if (!tr) return;
    chState.model.tetraIds.splice(Number(tr.dataset.idx), 1);
    renderContactTables();
  });

  // Channel Editor bottom actions
  els.btnChFlash.addEventListener('click', runChannelListFlash);

  els.btnChDownloadBin.addEventListener('click', () => {
    if (!chState.compiledBytes) return;
    downloadBytes(chState.compiledBytes, 'channels.bin', 'application/octet-stream');
  });

  els.btnChDownloadH.addEventListener('click', () => {
    if (!chState.compiledBytes) return;
    try {
      const text = exportChannelListHeader(buildNormalizedChannelModel());
      downloadBytes(text, 'channels.h', 'text/plain;charset=utf-8');
    } catch (err) {
      showResult(els.chResult, 'error', `<div class="result-title">Export Error</div><div>${escapeHtml(err.message)}</div>`);
    }
  });

  els.btnChUseInFlash.addEventListener('click', () => {
    if (!chState.compiledBytes) return;
    const copy = new Uint8Array(chState.compiledBytes);
    setFlashTabChannelsBinary('channels.bin', copy, 'from Channel Editor');
    els.channelsDetails.open = true;
    switchTab('flash', true);
    els.channelsDetails.scrollIntoView({ behavior: 'smooth', block: 'center' });
  });

  // --- Tab 3 Events (Live Monitor) ---
  initMonitorObjects();

  els.btnMonitorConnect.addEventListener('click', () => {
    if (monitor.connected) disconnectMonitor();
    else connectMonitor();
  });

  els.btnMonitorAudio.addEventListener('click', toggleMonitorAudio);

  els.monitorVolume.addEventListener('input', () => {
    const vol = Number(els.monitorVolume.value) / 100;
    monitor.audioPlayer.setVolume(vol);
  });

  els.btnMonitorRefresh.addEventListener('click', () => {
    if (!monitor.connected) return;
    monitor.client.requestScreen().catch((err) => setMonitorError(formatSerialError(err)));
  });

  els.monitorModeSwitcher.addEventListener('click', (e) => {
    const btn = e.target.closest('.mode-btn[data-mode-char]');
    if (!btn || !monitor.connected) return;
    monitor.client.setMode(btn.dataset.modeChar).catch((err) => setMonitorError(formatSerialError(err)));
  });

  els.monitorKeypad.addEventListener('click', (e) => {
    const btn = e.target.closest('.kp-btn[data-key]');
    if (!btn || !monitor.connected) return;
    monitor.client.pressKey(btn.dataset.key, e.shiftKey).catch((err) => setMonitorError(formatSerialError(err)));
  });

  const setFeedFilter = (filter) => {
    monitor.filter = filter;
    els.btnFeedCalls.classList.toggle('active', filter === 'calls');
    els.btnFeedRaw.classList.toggle('active', filter === 'all');
    renderMonitorFeed();
  };
  els.btnFeedCalls.addEventListener('click', () => setFeedFilter('calls'));
  els.btnFeedRaw.addEventListener('click', () => setFeedFilter('all'));

  els.btnFeedClear.addEventListener('click', () => {
    monitor.feed = [];
    renderMonitorFeed();
  });

  els.btnFeedSave.addEventListener('click', () => {
    const items = monitor.filter === 'all'
      ? monitor.feed
      : monitor.feed.filter((item) => item.kind !== 'raw');
    const text = items
      .map((item) => `[${item.time}] [${item.kind.toUpperCase()}] ${item.text}`)
      .join('\n');
    downloadBytes(text || 'No log entries recorded.\n', `ultra62-monitor-${todayDateStamp()}.txt`, 'text/plain;charset=utf-8');
  });

  // Initial renders
  renderAllChannelEditor();
  updateVariantSelectionUI();
  updateMonitorControlsEnabled();
  updateActionButtons();
  loadManifest();
}

init();
