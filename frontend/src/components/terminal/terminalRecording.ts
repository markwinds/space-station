export interface RecordingEntry {
  at: Date;
  data: string;
}

export interface RecordingOptions {
  stripAnsi: boolean;
  timestamps: boolean;
}

export interface TerminalRecordingTarget {
  recording: boolean;
  recordingStartedAt: string;
  recordingContent: string;
  recordingEntries: RecordingEntry[];
  recordingDecoder?: TextDecoder;
  recordingStripAnsi: boolean;
  recordingTimestamps: boolean;
  recordingSizeBytes: number;
  recordingLimitReached: boolean;
}

export function createEmptyRecordingFields(): TerminalRecordingTarget {
  return {
    recording: false,
    recordingStartedAt: "",
    recordingContent: "",
    recordingEntries: [],
    recordingDecoder: undefined,
    recordingStripAnsi: true,
    recordingTimestamps: false,
    recordingSizeBytes: 0,
    recordingLimitReached: false,
  };
}

export function stripAnsi(value: string): string {
  return value
    .replace(/\x1B(?:\[[0-?]*[ -/]*[@-~]|\][^\x07]*(?:\x07|\x1B\\)|[@-_])/g, "")
    .replace(/\x9B[0-?]*[ -/]*[@-~]/g, "")
    .replace(/[\x00-\x08\x0B\x0C\x0E-\x1A\x1C-\x1F\x7F]/g, "");
}

export function normalizeRecordingText(value: string): string {
  return value.replace(/\r\n/g, "\n").replace(/\r/g, "");
}

export function formatRecordingTime(value: Date): string {
  const pad = (part: number, length = 2) => String(part).padStart(length, "0");
  return `${value.getFullYear()}-${pad(value.getMonth() + 1)}-${pad(value.getDate())} ${pad(value.getHours())}:${pad(value.getMinutes())}:${pad(value.getSeconds())}.${pad(value.getMilliseconds(), 3)}`;
}

export function formatFilenameTimestamp(value: Date): string {
  const pad = (part: number, length = 2) => String(part).padStart(length, "0");
  const offsetMinutes = -value.getTimezoneOffset();
  const offsetSign = offsetMinutes >= 0 ? "+" : "-";
  const offsetHours = Math.floor(Math.abs(offsetMinutes) / 60);
  const offsetRemainder = Math.abs(offsetMinutes) % 60;
  return `${value.getFullYear()}-${pad(value.getMonth() + 1)}-${pad(value.getDate())}T${pad(value.getHours())}-${pad(value.getMinutes())}-${pad(value.getSeconds())}.${pad(value.getMilliseconds(), 3)}${offsetSign}${pad(offsetHours)}-${pad(offsetRemainder)}`;
}

export function safeFilename(value: string): string {
  return value.replace(/[\\/:*?"<>|]/g, "_");
}

export function downloadTextFile(filename: string, content: string, type = "text/plain;charset=utf-8") {
  const url = URL.createObjectURL(new Blob([content], { type }));
  const link = document.createElement("a");
  link.href = url;
  link.download = filename;
  link.click();
  window.setTimeout(() => URL.revokeObjectURL(url), 1000);
}

export function formatTimestampedRecording(entries: RecordingEntry[], filterAnsi: boolean): string {
  let output = "";
  let pending = "";
  let pendingTime = "";
  for (const entry of entries) {
    const value = normalizeRecordingText(filterAnsi ? stripAnsi(entry.data) : entry.data);
    const parts = value.split("\n");
    for (let index = 0; index < parts.length; ++index) {
      if (!pendingTime && parts[index]) pendingTime = formatRecordingTime(entry.at);
      pending += parts[index];
      if (index < parts.length - 1) {
        output += `${pendingTime ? `[${pendingTime}] ` : ""}${pending}\n`;
        pending = "";
        pendingTime = "";
      }
    }
  }
  if (pending) output += `${pendingTime ? `[${pendingTime}] ` : ""}${pending}`;
  return output;
}

export function beginTargetRecording(target: TerminalRecordingTarget, options: RecordingOptions) {
  target.recording = true;
  target.recordingStartedAt = new Date().toISOString();
  target.recordingContent = "";
  target.recordingEntries = [];
  target.recordingDecoder = new TextDecoder();
  target.recordingStripAnsi = options.stripAnsi;
  target.recordingTimestamps = options.timestamps;
  target.recordingSizeBytes = 0;
  target.recordingLimitReached = false;
}

/**
 * Appends received bytes to an active recording.
 * Returns true if the recording limit was just reached for the first time.
 */
export function appendTargetRecording(
  target: TerminalRecordingTarget,
  bytes: Uint8Array,
  maxMiB: number,
): boolean {
  if (!target.recording) return false;
  const limit = maxMiB * 1024 * 1024;
  if (target.recordingSizeBytes + bytes.byteLength > limit) {
    const firstHit = !target.recordingLimitReached;
    target.recordingLimitReached = true;
    return firstHit;
  }
  const decoded = target.recordingDecoder?.decode(bytes, { stream: true }) ?? new TextDecoder().decode(bytes);
  if (target.recordingTimestamps) {
    target.recordingEntries.push({ at: new Date(), data: decoded });
  } else {
    target.recordingContent += decoded;
  }
  target.recordingSizeBytes += bytes.byteLength;
  return false;
}

export function finishTargetRecording(
  target: TerminalRecordingTarget,
  options: { label: string; includeHeader?: boolean },
): { filename: string; content: string } {
  target.recording = false;
  const tail = target.recordingDecoder?.decode() ?? "";
  if (tail) {
    if (target.recordingTimestamps) target.recordingEntries.push({ at: new Date(), data: tail });
    else target.recordingContent += tail;
  }
  const body = target.recordingTimestamps
    ? formatTimestampedRecording(target.recordingEntries, target.recordingStripAnsi)
    : normalizeRecordingText(target.recordingStripAnsi ? stripAnsi(target.recordingContent) : target.recordingContent);
  const startedDate = target.recordingStartedAt ? new Date(target.recordingStartedAt) : new Date();
  const content = options.includeHeader
    ? `# ${options.label} ${target.recordingStartedAt ? formatRecordingTime(startedDate) : ""}\n${body}`
    : body;
  const filename = `${safeFilename(options.label)}-${formatFilenameTimestamp(startedDate)}.log`;

  target.recordingContent = "";
  target.recordingEntries = [];
  target.recordingDecoder = undefined;
  target.recordingSizeBytes = 0;
  target.recordingLimitReached = false;
  return { filename, content };
}
